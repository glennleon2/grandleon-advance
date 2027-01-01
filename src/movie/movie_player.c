/* The native movie player: four decoded pictures in EWRAM, a mode 3 screen and
   predictive sound, all counted in VBlanks. docs/movie-playback.md describes it. */
#include "movie_player.h"
#include "movie_decode.h"
#include "movie_memory.h"
#include "platform.h"

extern const uint16_t ct_movie_colours[];
extern const uint8_t ct_movie_patterns[];

/* The blocks for movie_convert to write: a word for each block row, its columns
   from the top bit down and then a set bit. src/movie/movie_convert.s knows this layout. */
typedef struct {
    uint32_t packed[MOVIE_ROWS];  /* blocks whose colours can simply be added */
    uint32_t clamped[MOVIE_ROWS]; /* and those whose colours must be clamped */
    uint32_t start;               /* FOLLOW_LCD or AHEAD_OF_LCD */
} MovieWork;

void movie_convert(const uint8_t *picture, uint16_t *screen, const uint16_t *colours,
                   const MovieWork *work);
void movie_irq(void);
void movie_interrupt(unsigned flags);
/* The movie code's place in IWRAM and in the cartridge (gba.ld). */
extern char _movie_code[], _movie_code_src[], _movie_code_size[];

enum {
    SCREEN_TOP = 12,
    VBLANKS_PER_PICTURE = 4,
    SOUND_BLOCK = 264, /* samples a VBlank */
    SOUND_BLOCKS = 10, /* together a whole number of slices and of FIFO transfers */
    SOUND_AHEAD = 3,   /* blocks kept decoded past the playing one */
    SOUND_RING = SOUND_BLOCKS * SOUND_BLOCK,
    FIFO_TRANSFER = 16,
    SOUND_PERIOD = 1064,
    TRACE_PICTURES = 2400,
    LINE_CYCLES = 1232,
    PREPARE_LINE = SCREEN_TOP - 6, /* leaves time for find_changes */
    BLANK_LINES = 228 - 160 + SCREEN_TOP,
    /* The most movie_convert needs for a 16x16 block of either kind, for a row's
       list of either kind and for the row; EstimateShowing in tools/MovieEncode.cs
       counts the same. */
    PACKED_CONVERT_CYCLES = 2300,
    CLAMPED_CONVERT_CYCLES = 3550,
    LIST_CONVERT_CYCLES = 1400,
    ROW_CONVERT_CYCLES = 400,
    FOLLOW_LCD = 0,
    AHEAD_OF_LCD = 1024,
    IRQ_VBLANK = 1,
    IRQ_VCOUNT = 4,
    ALL_KEYS = 0x3FF,
    DMA_CHANNELS = 4,
    BG2_BITMAP = 0x0403,
    BLACK_BACKDROP = 0
};

typedef struct MovieStatus {
    uint32_t decoded;      /* pictures decoded */
    uint32_t shown;        /* pictures converted to the screen */
    uint32_t clock;        /* VBlanks since the sound started */
    uint32_t late_vblanks; /* sum of VBlanks by which pictures were late */
    uint32_t late_pictures;
    uint32_t dropped;
    uint32_t convert_cycles; /* longest conversion, interrupts included */
    uint32_t sound_cycles;   /* longest sound refill */
    uint32_t convert_total;  /* cycles of every conversion together */
    uint32_t finished;
} MovieStatus;

volatile MovieStatus g_movie_status MOVIE_RAM;
/* Cycles each picture took to decode, without interrupt time. */
uint32_t g_movie_decode_cycles[TRACE_PICTURES] MOVIE_RAM;
MoviePicture g_movie_pictures[MOVIE_PICTURES] MOVIE_RAM __attribute__((aligned(4)));

/* The sound DMA reads round the blocks. The empty FIFO takes one transfer too
   many the first time round, so silence follows the last block. */
static struct {
    int8_t samples[SOUND_RING];
    int8_t after[FIFO_TRANSFER];
} sound MOVIE_FAST_DATA __attribute__((aligned(4))) = {{0}, {0}};

static volatile uint32_t interrupt_cycles MOVIE_FAST_DATA = 0;
static volatile int playing MOVIE_FAST_DATA = 0;
static int nested MOVIE_FAST_DATA = 0; /* a picture interrupt is running */
static uint32_t sound_ready MOVIE_FAST_DATA =
    0; /* samples decoded, silence after the last included */
static const MovieHeader *movie MOVIE_FAST_DATA = 0;

static uint32_t cycles(void)
{
    uint32_t high = REG16(0x0400010C);
    uint32_t low = REG16(0x04000108);
    uint32_t again = REG16(0x0400010C);
    if (again != high) {
        low = REG16(0x04000108);
    }
    return again << 16 | low;
}

/* At each VBlank: count it, and restart the sound DMA when the ring wraps. */
static void step_sound(void)
{
    unsigned clock = g_movie_status.clock;
    if (clock % SOUND_BLOCKS == 0) {
        platform_dma_stop(1);
        REG32(0x040000BC) = (uint32_t)sound.samples;
        REG32(0x040000C0) = 0x040000A0;
        REG32(0x040000C4) = 0xB6000000;
    }
    g_movie_status.clock = clock + 1;
}

/* The slices that fit before both `limit` and the end of the ring. */
static uint32_t slices_until(uint32_t limit)
{
    uint32_t room = SOUND_RING - sound_ready % SOUND_RING;
    if (sound_ready >= limit) {
        return 0;
    }
    if (room > limit - sound_ready) {
        room = limit - sound_ready;
    }
    return room / MOVIE_SLICE_SAMPLES;
}

/* Decode sound for the blocks ahead of the playing one. Converting a picture
   spans under two VBlanks, so SOUND_AHEAD of them outlast it. */
static void fill_sound(void)
{
    uint32_t start = cycles();
    uint32_t limit = (g_movie_status.clock + SOUND_AHEAD) * SOUND_BLOCK;
    uint32_t slices = slices_until(limit);
    while (slices) {
        int8_t *out = &sound.samples[sound_ready % SOUND_RING];
        if (sound_ready < movie->sound_samples) {
            uint32_t left = (movie->sound_samples - sound_ready + MOVIE_SLICE_SAMPLES - 1) /
                            MOVIE_SLICE_SAMPLES;
            slices = slices < left ? slices : left;
            movie_sound_decode(out, slices);
        } else {
            for (uint32_t i = 0; i < slices * MOVIE_SLICE_SAMPLES; i++) {
                out[i] = 0;
            }
        }
        sound_ready += slices * MOVIE_SLICE_SAMPLES;
        slices = slices_until(limit);
    }
    uint32_t spent = cycles() - start;
    if (spent > g_movie_status.sound_cycles) {
        g_movie_status.sound_cycles = spent;
    }
}

/* List for movie_convert the blocks that changed since the picture `age` places
   back. Work short enough to stay ahead of the LCD from VBlank starts there. */
static void find_changes(const MoviePicture *picture, unsigned age, MovieWork *work)
{
    int spare = (BLANK_LINES - 10) * LINE_CYCLES;
    work->start = AHEAD_OF_LCD;
    for (int y = 0; y < MOVIE_ROWS; y++) {
        uint32_t changed = 0;
        uint32_t clamped = picture->clamped[y];
        spare -= ROW_CONVERT_CYCLES;
        for (int x = 0; x < MOVIE_COLUMNS; x++) {
            changed <<= 1;
            if (picture->still[y][x] < age) {
                changed |= 1;
                spare -= clamped >> (MOVIE_COLUMNS - 1 - x) & 1 ? CLAMPED_CONVERT_CYCLES
                                                                : PACKED_CONVERT_CYCLES;
            }
        }
        if (changed & ~clamped) {
            spare -= LIST_CONVERT_CYCLES;
        }
        if (changed & clamped) {
            spare -= LIST_CONVERT_CYCLES;
        }
        work->packed[y] = ((changed & ~clamped) << 1 | 1) << 16;
        work->clamped[y] = ((changed & clamped) << 1 | 1) << 16;
        if (spare < 0) {
            work->start = FOLLOW_LCD;
        }
        spare += 16 * LINE_CYCLES;
    }
}

/* Only the displayed pixels change. The decoder keeps its reference pictures
   intact, including on the held frames where movie_convert skips whole blocks. */
static const uint8_t *sword_caption MOVIE_RAM;
enum { WORD_FIRST = 326, WORD_TYPED = 335, WORD_FADE = 367, WORD_END = 382 };

static void original_caption(uint16_t *screen, unsigned frame)
{
    enum { LEFT = 146, TOP = 44, WIDTH = 70, HEIGHT = 16, WHITE = 0x421 };
    /* Peak caption intensity in the encoded fade, in thirty-seconds. */
    static const uint8_t light[] = {32, 31, 27, 27, 25, 22, 22, 21, 14, 14, 12, 6, 6, 5, 0};
    unsigned level = frame < WORD_FADE ? 32 : light[frame - WORD_FADE];
    unsigned edge = (frame - WORD_FIRST) * 2;
    unsigned ink = frame < WORD_TYPED ? sword_caption[edge] : WIDTH;
    unsigned end = frame < WORD_TYPED ? sword_caption[edge + 1] : WIDTH;
    const uint8_t *mask = sword_caption + (WORD_TYPED - WORD_FIRST) * 2;
    screen += TOP * CTA_SCREEN_W + LEFT;
    for (unsigned y = 0; y < HEIGHT; ++y) {
        for (unsigned x = 0; x < end; ++x) {
            if (mask[x]) {
                unsigned grey = x < ink ? mask[x] : 1;
                screen[x] = (uint16_t)((grey * level >> 5) * WHITE);
            }
        }
        mask += WIDTH;
        screen += CTA_SCREEN_W;
    }
}

/* Show the picture that is due, if it is decoded. Called at VBlank, which
   takes only pictures that can be written ahead of the LCD, and again once
   the LCD has drawn the picture's first lines. */
static void show_picture(int at_vblank)
{
    uint32_t next = g_movie_status.shown;
    uint32_t clock = g_movie_status.clock;
    if (next >= g_movie_status.decoded || clock < next * VBLANKS_PER_PICTURE) {
        return;
    }
    uint32_t start = cycles();
    uint32_t skipped = 0;
    while (next + 1 < g_movie_status.decoded && clock >= (next + 1) * VBLANKS_PER_PICTURE) {
        next++;
        skipped++;
    }
    const MoviePicture *picture = &g_movie_pictures[next % MOVIE_PICTURES];
    MovieWork work;
    find_changes(picture, next + 1 - g_movie_status.shown, &work);
    int caption = sword_caption && next >= WORD_FIRST && next < WORD_END;
    if (at_vblank && (caption || work.start == FOLLOW_LCD)) {
        return;
    }
    if (!at_vblank) {
        work.start = FOLLOW_LCD;
    }
    uint32_t late = clock - next * VBLANKS_PER_PICTURE;
    /* Picture 0 has no deadline: the clock is already 1 when it first may show. */
    if (late && next) {
        g_movie_status.late_pictures++;
        g_movie_status.late_vblanks += late;
    }
    movie_convert(picture->pixels, (uint16_t *)0x06000000 + SCREEN_TOP * CTA_SCREEN_W,
                  ct_movie_colours, &work);
    if (caption) {
        original_caption((uint16_t *)0x06000000 + SCREEN_TOP * CTA_SCREEN_W, next);
    }
    uint32_t spent = cycles() - start;
    if (spent > g_movie_status.convert_cycles) {
        g_movie_status.convert_cycles = spent;
    }
    g_movie_status.convert_total += spent;
    g_movie_status.dropped += skipped;
    g_movie_status.shown = next + 1;
}

void movie_interrupt(unsigned flags)
{
    if (!playing) {
        return;
    }
    if (flags & IRQ_VBLANK) {
        step_sound();
    }
    if (nested) {
        return;
    }
    /* Only the short VBlank step above may interrupt what follows. */
    nested = 1;
    uint32_t start = cycles();
    REG16(0x04000200) = IRQ_VBLANK;
    if (flags & IRQ_VBLANK) {
        show_picture(1);
    }
    if (flags & IRQ_VCOUNT) {
        show_picture(0);
        fill_sound();
    }
    REG16(0x04000200) = IRQ_VBLANK | IRQ_VCOUNT;
    interrupt_cycles += cycles() - start;
    nested = 0;
}

/* Stop every interrupt, DMA channel and sound timer, and show black. */
static void quiet_hardware(void)
{
    REG16(0x04000208) = 0;
    REG16(0x04000200) = 0;
    REG16(0x04000004) = 0;
    for (unsigned channel = 0; channel < DMA_CHANNELS; channel++) {
        platform_dma_stop(channel);
    }
    REG16(0x04000102) = 0;
    REG16(0x04000106) = 0;
    REG16(0x04000202) = 0xFFFF;
    REG16(0x05000000) = 0;
    REG_DISPCNT = BLACK_BACKDROP;
    REG16(0x04000050) = 0;
}

static void load_fast_code(void)
{
    volatile uint32_t *to = (volatile uint32_t *)_movie_code;
    const uint32_t *from = (const uint32_t *)_movie_code_src;
    for (uint32_t words = (uint32_t)_movie_code_size / 4; words; words--) {
        *to++ = *from++;
    }
}

static void init_hardware(void)
{
    volatile uint32_t *screen = (volatile uint32_t *)0x06000000;
    for (unsigned i = 0; i < CTA_SCREEN_W * CTA_SCREEN_H / 2; i++) {
        screen[i] = 0;
    }
    REG16(0x04000204) = 0x4317;
    /* BG2 unscaled, without mosaic. */
    REG16(0x0400000C) = 0;
    REG16(0x04000020) = 0x0100;
    REG16(0x04000022) = 0;
    REG16(0x04000024) = 0;
    REG16(0x04000026) = 0x0100;
    REG32(0x04000028) = 0;
    REG32(0x0400002C) = 0;
    REG16(0x0400004C) = 0;
    REG_DISPCNT = BG2_BITMAP;
    REG32(0x03007FFC) = (uint32_t)movie_irq;
    /* A free-running 32-bit cycle counter. */
    REG16(0x0400010A) = 0x80;
    REG16(0x0400010E) = 0x84;
    /* Sound A at full volume on both sides, clocked by timer 0. */
    REG16(0x04000084) = 0x80;
    REG16(0x04000082) = 0x0B04;
    REG16(0x04000100) = 65536 - SOUND_PERIOD;
    REG16(0x04000004) = PREPARE_LINE << 8 | 0x28;
    REG16(0x04000200) = IRQ_VBLANK | IRQ_VCOUNT;
    REG16(0x04000208) = 1;
}

static void clear_status(void)
{
    volatile uint32_t *word = (volatile uint32_t *)&g_movie_status;
    for (unsigned i = 0; i < sizeof(g_movie_status) / 4; i++) {
        word[i] = 0;
    }
}

static void decode_next(void)
{
    uint32_t n = g_movie_status.decoded;
    uint32_t interrupted = interrupt_cycles;
    uint32_t start = cycles();
    movie_decode_picture(g_movie_pictures, n);
    uint32_t spent = cycles() - start - (interrupt_cycles - interrupted);
    if (n < TRACE_PICTURES) {
        g_movie_decode_cycles[n] = spent;
    }
    g_movie_status.decoded = n + 1;
}

/* 1 when a stop key goes down; keys held from before the movie do not count. */
static int stop_pressed(uint16_t stop_keys, uint16_t *held)
{
    uint16_t keys = (uint16_t)~REG_KEYINPUT & ALL_KEYS;
    uint16_t pressed = keys & (uint16_t)~*held;
    *held = keys;
    return (pressed & stop_keys) != 0;
}

/* Show every picture and play the sound out; 0 when a stop key cut it short. */
static int run_movie(uint16_t stop_keys)
{
    uint16_t held = ALL_KEYS;
    while (g_movie_status.decoded < MOVIE_PICTURES && g_movie_status.decoded < movie->pictures) {
        decode_next();
    }
    fill_sound();
    while (REG_VCOUNT != 159) {}
    REG16(0x04000102) = 0x80;
    playing = 1;
    while (g_movie_status.shown < movie->pictures) {
        if (stop_pressed(stop_keys, &held)) {
            return 0;
        }
        if (g_movie_status.decoded < movie->pictures &&
            g_movie_status.decoded - g_movie_status.shown < MOVIE_PICTURES) {
            decode_next();
        }
    }
    while (g_movie_status.clock * SOUND_BLOCK < movie->sound_samples + 2 * SOUND_BLOCK) {
        if (stop_pressed(stop_keys, &held)) {
            return 0;
        }
    }
    return 1;
}

int movie_play(const void *file, uint16_t stop_keys, const uint8_t *caption)
{
    int completed = 0;
    quiet_hardware();
    load_fast_code();
    clear_status();
    movie = file;
    sword_caption = caption;
    if (movie_decode_begin(movie, ct_movie_patterns)) {
        init_hardware();
        movie_sound_begin(movie);
        completed = run_movie(stop_keys);
        playing = 0;
    }
    quiet_hardware();
    g_movie_status.finished = 1;
    return completed;
}
