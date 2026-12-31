#include "platform.h"
#include "window_shades.h"
#include <stddef.h>
#include <string.h>

volatile uint32_t g_debug[32] __attribute__((section(".mailbox"), aligned(4)));
VideoState g_video;
static volatile uint8_t video_ready;
static volatile uint32_t vblank_count;
static volatile uint16_t vblank_keys[PLATFORM_KEY_HISTORY];
static volatile uint8_t vblank_irq_enabled;
static void (*serial_handler)(void);

void platform_serial_handler(void (*handler)(void))
{
    serial_handler = handler;
}

void platform_serial_irq(void)
{
    if (serial_handler) {
        serial_handler();
    }
}

static void (*vblank_early)(void), (*vblank_late)(void);

enum { COPY_QUEUE = 96 };

static struct {
    const void *src;
    volatile void *dest;
    uint32_t words;
    const uint32_t *pool;
} copies[COPY_QUEUE];

static unsigned copy_count;
static const uint16_t *active_win0h;
static const uint32_t *active_affine_window;
static const uint32_t *active_raster, *active_raster_lines, *active_window_lines;
static uint8_t active_raster_first, active_raster_width;

enum { PALETTE_ROW_WORDS = VIDEO_TINT_COLOURS / 2 };

static const uint32_t *active_palette_raster;
static uint32_t palette_raster[2][VIDEO_RASTER_LINES * PALETTE_ROW_WORDS];
const uint32_t *platform_hblank_palette;
static volatile uint8_t wave_owns_dma3;
static uint8_t active_hblank_guard, active_window_lines_word;

void platform_irq(void);

/* A presented frame's window stream replaces the shown one's, whose DMA3 the frame's
   copies need. In the cartridge: IWRAM has no room for it. */
static __attribute__((noinline)) void window_stream_latch(void)
{
    if (active_window_lines) {
        REG32(0x040000dc) = 0;
        wave_owns_dma3 = 0;
    }
    active_window_lines = g_video.window_lines;
    active_window_lines_word = g_video.window_lines_word;
    g_video.window_lines = 0;
    g_video.window_lines_word = 0;
    window_shades_latch();
}

static __attribute__((section(".iwram"), target("arm"), noinline)) void apply_video(void)
{
    unsigned i;
    window_stream_latch();
    REG_DISPCNT = g_video.dispcnt;
    for (i = 0; i < 4; ++i) {
        REG16(0x04000008 + i * 2) = g_video.bgcnt[i];
        REG32(0x04000010 + i * 4) = g_video.scroll[i][0] | ((uint32_t)g_video.scroll[i][1] << 16);
    }
    REG16(0x04000050) = g_video.bldcnt;
    REG16(0x04000052) = g_video.bldalpha;
    REG16(0x04000054) = g_video.bldy;
    REG16(0x0400004C) = g_video.mosaic;
    REG16(0x04000044) = g_video.win0v;
    REG16(0x04000048) = g_video.winin;
    REG16(0x0400004a) = g_video.winout;
    active_win0h = (g_video.dispcnt & 0x2000) ? g_video.win0h : 0;
    if ((active_affine_window && !g_video.affine_window) || (active_raster && !g_video.raster)) {
        /* Bitmap menus use identity BG2 after the tunnel releases DMA0. */
        REG32(0x04000020) = 0x00000100;
        REG32(0x04000024) = 0x01000000;
        REG32(0x04000028) = 0;
        REG32(0x0400002c) = 0;
    }
    active_affine_window = g_video.affine_window;
    active_raster = g_video.raster;
    active_raster_lines = g_video.raster_lines;
    active_raster_first = g_video.raster_first;
    active_raster_width = g_video.raster_width;
    active_palette_raster = g_video.palette_raster;
    active_hblank_guard = g_video.hblank_guard;
    g_video.palette_raster = 0;
    for (i = 0; i < copy_count; ++i) {
        if (copies[i].pool) {
            platform_copy_tiles(copies[i].src, copies[i].pool, copies[i].dest, copies[i].words);
            continue;
        }
        if (serial_handler) {
            platform_copy32(copies[i].src, copies[i].dest, copies[i].words);
            continue;
        }
        REG32(0x040000d4) = (uint32_t)copies[i].src;
        REG32(0x040000d8) = (uint32_t)copies[i].dest;
        REG32(0x040000dc) = copies[i].words | 0x84000000u;
    }
    copy_count = 0;
}

/* Repeat-HBlank DMA increments its source on every visible scanline. Reset
   it EVERY VBlank, including frames where the game has not presented a new
   image. DMA0 serves the field's WIN0H or the tunnel's affine/window raster;
   audio keeps DMA1/2, copies keep DMA3. Setup runs once per VBlank in ROM,
   leaving scarce IWRAM for the field and audio hot loops. */
/* DISPSTAT: HBlank and VCount interrupt enables, and the VCount line in bits 8-15. */
static void platform_hblank_arm(void);

enum { DISPSTAT_HBLANK_IRQ = 0x0010, DISPSTAT_VCOUNT_IRQ = 0x0020 };

enum { HBLANK_ARM_LINE = 0, HBLANK_STOP_LINE = VIDEO_RASTER_LINES - 2 };

enum { BG_HOFS = 0x04000010, BG_SCROLL_BYTES = 4 };

/* The palette raster as a ring of rows, one a scanline: published with the page
   (pending_ring), taken at the VBlank that presents it (shown_ring). A linear page is a
   ring of VIDEO_RASTER_LINES rows that never wraps. */
typedef struct PaletteRing {
    uint16_t rows, first;
} PaletteRing;

static PaletteRing pending_ring = {VIDEO_RASTER_LINES, 0}, shown_ring = {VIDEO_RASTER_LINES, 0};
static const uint32_t *hblank_start_row;
static uint8_t hblank_stop_line;

/* A layer's horizontal scroll per line (platform_scroll_wave_publish): published with a
   frame (pending_wave_*), taken at the VBlank that presents it (hblank_wave_*), and
   written by the HBlank interrupt next to the palette rows. */
static const int8_t *pending_wave, *hblank_wave;
static uint16_t pending_wave_base, hblank_wave_base;
static uint8_t pending_wave_layer, pending_wave_mask, pending_wave_first;
static uint8_t hblank_wave_layer, hblank_wave_mask, hblank_wave_first, hblank_wave_index,
    hblank_wave_start;
static uint32_t wave_present_serial;

/* HBlank and VCount interrupts (irq.s) while DMA0 streams a register raster: the
   VCount interrupt at line 227 arms the HBlank one, which then writes the palette
   ring's row for the next line at lines 0-159, as DMA0 writes a page, and disarms
   itself after line 159, so the VBlank lines cost nothing. */
/* Line + 1's palette row, at line's HBlank. */
static inline __attribute__((always_inline)) void hblank_palette_row(void)
{
    const uint32_t *row = platform_palette_row.next;
    REG32(0x05000000u + VIDEO_TINT_FIRST * 2u) = row[0];
    REG32(0x05000000u + VIDEO_TINT_FIRST * 2u + 4u) = row[1];
    REG32(0x05000000u + VIDEO_TINT_FIRST * 2u + 8u) = row[2];
    REG32(0x05000000u + VIDEO_TINT_FIRST * 2u + 12u) = row[3];
    row += PALETTE_ROW_WORDS;
    platform_palette_row.next = row == platform_palette_row.end ? platform_palette_row.start : row;
}

void platform_hblank(void)
{
    /* The VCount interrupt, a line before the first row it needs. */
    if (platform_hblank_palette) {
        platform_palette_row.next = hblank_start_row;
        platform_hblank_handler = platform_hblank_palette_row;
        REG16(0x04000004) |= DISPSTAT_HBLANK_IRQ;
    }
}

/* platform_hblank with a scroll wave: the palette row when there is one, then line + 1's
   scroll. A separate handler keeps the palette-only lines as cheap as before. */
static void platform_hblank_wave(void)
{
    unsigned line = REG16(0x04000006);
    if (line > hblank_stop_line) {
        return;
    }
    unsigned index = hblank_wave_index;
    if (platform_hblank_palette) {
        hblank_palette_row();
    } else {
        /* A palette DMA page can occupy the scroll scratch without needing an IRQ. */
        index = (hblank_wave_start + line) & hblank_wave_mask;
    }
    REG16(BG_HOFS + hblank_wave_layer * BG_SCROLL_BYTES) =
        (uint16_t)(hblank_wave_base + hblank_wave[index]);
    hblank_wave_index = (uint8_t)((index + 1u) & hblank_wave_mask);
    if (line == hblank_stop_line) {
        REG16(0x04000004) &= (uint16_t)~DISPSTAT_HBLANK_IRQ;
    }
}

/* VCount prepares the shared palette and wave interrupt once per refresh. */
static void platform_hblank_wave_prepare(void)
{
    platform_palette_row.next = hblank_start_row;
    hblank_wave_index = hblank_wave_start;
    platform_hblank_handler = platform_hblank_wave;
    REG16(0x04000004) |= DISPSTAT_HBLANK_IRQ;
}

/* One period of scroll values leaves DMA3 free while DMA0 writes the window.
   The leaf handler in src/core/irq.s indexes it by the scanline and mask. */
struct ScrollIrqPage {
    const uint16_t *lines;
    volatile uint16_t *dest;
    unsigned mask;
};
struct ScrollIrqPage platform_scroll_irq_page;
typedef uint16_t ScrollLine __attribute__((may_alias));
static uint16_t *pending_wave_raster;
static const uint16_t *active_wave_raster;

/* The first interrupt is VCount. Later HBlank interrupts need only VCOUNT
   to select the next scroll register value. */
static void platform_hblank_wave_arm(void)
{
    platform_hblank_handler = platform_hblank_scroll_page;
    REG16(0x04000004) |= DISPSTAT_HBLANK_IRQ;
}

/* The raster's VCount line and the windows' next palette write share the interrupt: it
   comes at the first of the two. VCOUNT never reaches VCOUNT_NONE. */
enum { VCOUNT_NONE = WINDOW_SHADES_NO_LINE, DISPSTAT_KEPT = 0x00df, IRQ_HBLANK = 2 };

static uint8_t raster_vcount = VCOUNT_NONE, shades_vcount = VCOUNT_NONE;

static unsigned vcount_next(void)
{
    return raster_vcount < shades_vcount ? raster_vcount : shades_vcount;
}

static void vcount_arm(void)
{
    unsigned status = REG16(0x04000004) & (DISPSTAT_KEPT & ~DISPSTAT_VCOUNT_IRQ);
    unsigned line = vcount_next();

    if (line != VCOUNT_NONE) {
        status |= DISPSTAT_VCOUNT_IRQ | line << 8;
    }
    REG16(0x04000004) = (uint16_t)status;
}

static void raster_vcount_at(unsigned line)
{
    raster_vcount = (uint8_t)line;
    vcount_arm();
}

/* From line 160 on the lines belong to the next frame, but for one that was missed. */
static int raster_vcount_due(unsigned line)
{
    return line >= raster_vcount &&
           (line < VIDEO_RASTER_LINES - 1 || raster_vcount != HBLANK_ARM_LINE);
}

static int shades_vcount_due(unsigned line)
{
    return line >= shades_vcount && line < VIDEO_RASTER_LINES - 1;
}

void platform_vcount(uint32_t io, uint32_t due)
{
    unsigned line = REG16(0x04000006);

    (void)io;
    if ((due & IRQ_HBLANK) && !raster_vcount_due(line)) {
        platform_hblank_handler();
    }
    /* Again when a line came up while the ones before it were served. */
    do {
        if (raster_vcount_due(line)) {
            raster_vcount = VCOUNT_NONE;
            platform_hblank_handler();
        }
        if (shades_vcount_due(line)) {
            shades_vcount = (uint8_t)window_shades_line(line);
        }
        vcount_arm();
        line = REG16(0x04000006);
    } while (raster_vcount_due(line) || shades_vcount_due(line));
}

/* VBlank: line 1's row is written at line 0's HBlank, so the VCount interrupt arms
   at line 0; the last row written is line 160's, at line 159. */
static void hblank_arm_lines(void)
{
    REG16(0x04000004) &= (uint16_t)~DISPSTAT_HBLANK_IRQ;
    hblank_stop_line = HBLANK_STOP_LINE;
    raster_vcount_at(HBLANK_ARM_LINE);
}

/* The palette ring's row for line 1, then the interrupts. */
static void platform_hblank_arm(void)
{
    unsigned index = (shown_ring.first + HBLANK_ARM_LINE + 1) % shown_ring.rows;
    hblank_start_row = platform_palette_row.start + index * PALETTE_ROW_WORDS;
    hblank_arm_lines();
}

/* DMA0 still owns WIN0H. DMA3 can write the scroll until the last
   visible line has received its value. */
enum { WAVE_WINDOW_REGISTER = 16, WAVE_LAST_VISIBLE_LINE = 159 };

static void wave_dma3_release(void)
{
    if (wave_owns_dma3) {
        REG32(0x040000dc) = 0;
        wave_owns_dma3 = 0;
    }
}

void platform_scroll_wave_publish(unsigned layer, unsigned base, const int8_t *wave, unsigned mask,
                                  unsigned first)
{
    pending_wave_layer = (uint8_t)layer;
    pending_wave_base = (uint16_t)base;
    pending_wave_mask = (uint8_t)mask;
    pending_wave_first = (uint8_t)(first & mask);
    pending_wave = wave;
    pending_wave_raster = 0;
    if (!g_video.palette_raster) {
        ScrollLine *lines = (ScrollLine *)(void *)platform_palette_raster_begin();
        unsigned period = mask + 1;
        for (unsigned line = 0; line < period; ++line) {
            lines[line] = (uint16_t)(base + wave[(first + line + 1) & mask]);
        }
        /* A standalone wave can use DMA0. It advances once at every HBlank,
           including the one after line 159, so supply the full stream. */
        if (vblank_irq_enabled &&
            (!g_video.raster || g_video.hblank_guard ||
             (g_video.raster_width == 1 && g_video.raster_first == WAVE_WINDOW_REGISTER))) {
            enum { WAVE_TRANSFERS = VIDEO_RASTER_LINES - 1 };
            for (unsigned filled = period; filled < WAVE_TRANSFERS;) {
                unsigned count = WAVE_TRANSFERS - filled;
                if (count > filled) {
                    count = filled;
                }
                memcpy(lines + filled, lines, count * sizeof(*lines));
                filled += count;
            }
        }
        pending_wave_raster = lines;
    }
}

/* At a VBlank that presents a frame, that frame's wave, or none, replaces the shown one. */
static void wave_latch(void)
{
    if (g_present_debug[0] == wave_present_serial) {
        return;
    }
    wave_present_serial = g_present_debug[0];
    shown_ring = pending_ring;
    hblank_wave = pending_wave;
    active_wave_raster = pending_wave_raster;
    pending_wave_raster = 0;
    hblank_wave_base = pending_wave_base;
    hblank_wave_layer = pending_wave_layer;
    hblank_wave_mask = pending_wave_mask;
    hblank_wave_first = pending_wave_first;
    pending_wave = 0;
}

/* Every VBlank, after the raster's row 0: line 0's scroll, and the interrupt writes
   lines 1-160 from the next entry on. */
static void wave_restart(void)
{
    platform_hblank_handler = hblank_wave ? platform_hblank_wave_prepare : platform_hblank;
    if (!hblank_wave) {
        return;
    }
    REG16(BG_HOFS + hblank_wave_layer * BG_SCROLL_BYTES) =
        (uint16_t)(hblank_wave_base + hblank_wave[hblank_wave_first]);
    hblank_wave_start = (uint8_t)((hblank_wave_first + 1u) & hblank_wave_mask);
    if (active_wave_raster && !platform_hblank_palette) {
        /* A delayed IRQ can change the scroll in the middle of a line. When
           no window, palette or register stream needs DMA0, let it write the
           offset at HBlank, independent of foreground copies on DMA3. */
        if (vblank_irq_enabled && !active_raster && !active_win0h && !active_affine_window &&
            !active_palette_raster && !active_hblank_guard) {
            REG32(0x040000b0) = (uint32_t)active_wave_raster;
            REG32(0x040000b4) = BG_HOFS + hblank_wave_layer * BG_SCROLL_BYTES;
            REG32(0x040000b8) = 0xa2400001u;
            return;
        }
        if (vblank_irq_enabled && !serial_handler && !active_window_lines &&
            (active_hblank_guard || (active_raster && active_raster_width == 1 &&
                                     active_raster_first == WAVE_WINDOW_REGISTER))) {
            REG32(0x040000d4) = (uint32_t)active_wave_raster;
            REG32(0x040000d8) = BG_HOFS + hblank_wave_layer * BG_SCROLL_BYTES;
            REG32(0x040000dc) = 0xa2400001u;
            wave_owns_dma3 = 1;
            platform_hblank_handler = wave_dma3_release;
            REG16(0x04000004) &= (uint16_t)~DISPSTAT_HBLANK_IRQ;
            raster_vcount_at(WAVE_LAST_VISIBLE_LINE);
            return;
        }
        platform_scroll_irq_page.lines = active_wave_raster;
        platform_scroll_irq_page.mask = hblank_wave_mask;
        platform_scroll_irq_page.dest =
            (volatile uint16_t *)(BG_HOFS + hblank_wave_layer * BG_SCROLL_BYTES);
        platform_hblank_handler = platform_hblank_wave_arm;
    }
    hblank_arm_lines();
}

/* The palette ring on DMA3, while DMA0 streams a register raster: each HBlank moves one
   row, with no interrupt. A ring's buffer repeats its first rows after its last, up to
   VIDEO_RASTER_LINES rows, so the VCount interrupt that sends the DMA back to the start
   may come any time in the repeated rows. The last one frees DMA3 for the copies. */
enum { PALETTE_ROW_DMA = (int)0xa6600000u | PALETTE_ROW_WORDS, RING_RESTART_SLACK = 4 };

static uint8_t palette_on_dma3;

static int palette_dma3_free(void)
{
    return vblank_irq_enabled && !serial_handler && !active_window_lines && !hblank_wave;
}

static void palette_dma3_from(unsigned row)
{
    REG32(0x040000dc) = 0;
    REG32(0x040000d4) = (uint32_t)(active_palette_raster + row * PALETTE_ROW_WORDS);
    REG32(0x040000d8) = 0x05000000u + VIDEO_TINT_FIRST * 2u;
    REG32(0x040000dc) = (uint32_t)PALETTE_ROW_DMA;
}

static void palette_dma3_next(unsigned line)
{
    if (line > WAVE_LAST_VISIBLE_LINE) {
        line = WAVE_LAST_VISIBLE_LINE;
    }
    REG16(0x04000004) &= (uint16_t)~DISPSTAT_HBLANK_IRQ;
    raster_vcount_at(line);
}

static void palette_dma3_line(void)
{
    unsigned line = REG16(0x04000006);
    if (line >= WAVE_LAST_VISIBLE_LINE) {
        wave_dma3_release();
        return;
    }
    palette_dma3_from((shown_ring.first + line + 1) % shown_ring.rows);
    palette_dma3_next(line + shown_ring.rows);
}

static void palette_dma3_start(void)
{
    palette_dma3_from(shown_ring.first + 1);
    wave_owns_dma3 = 1;
    platform_hblank_handler = palette_dma3_line;
    palette_dma3_next(shown_ring.rows == VIDEO_RASTER_LINES
                          ? WAVE_LAST_VISIBLE_LINE
                          : shown_ring.rows - shown_ring.first + RING_RESTART_SLACK);
}

static __attribute__((noinline)) void restart_dma(void)
{
    REG32(0x040000b8) = 0;
    /* A register raster holds DMA0, so the HBlank interrupt (irq.s) writes a palette
       raster's rows instead; DISPSTAT bit 4 gates it, IE keeps bit 1 set. */
    platform_hblank_palette = 0;
    palette_on_dma3 = 0;
    raster_vcount = VCOUNT_NONE;
    REG16(0x04000004) &= (uint16_t)~(DISPSTAT_HBLANK_IRQ | DISPSTAT_VCOUNT_IRQ);
    if (active_raster && active_raster_width && active_palette_raster) {
        unsigned i;
        platform_palette_row.start = active_palette_raster;
        platform_palette_row.end = active_palette_raster + shown_ring.rows * PALETTE_ROW_WORDS;
        for (i = 0; i < PALETTE_ROW_WORDS; ++i) {
            REG32(0x05000000u + VIDEO_TINT_FIRST * 2u + i * 4u) =
                active_palette_raster[shown_ring.first * PALETTE_ROW_WORDS + i];
        }
        palette_on_dma3 = (uint8_t)palette_dma3_free();
        if (!palette_on_dma3) {
            platform_hblank_palette = active_palette_raster;
            platform_hblank_arm();
        }
    }
    if (active_raster) {
        unsigned i;
        for (i = 0; i < VIDEO_RASTER_WORDS; i++) {
            REG32(0x04000000 + i * 4) = active_raster[i];
        }
        /* Row 0's second word is DISPSTAT: keep the HBlank palette interrupt on. */
        if (platform_hblank_palette) {
            platform_hblank_arm();
        }
        if (active_raster_width) {
            REG32(0x040000b0) = (uint32_t)active_raster_lines;
            REG32(0x040000b4) = 0x04000000u + active_raster_first * 4u;
            REG32(0x040000b8) = 0xa6600000u | active_raster_width;
            return;
        }
    }
    if (active_palette_raster) {
        unsigned i;
        for (i = 0; i < PALETTE_ROW_WORDS; ++i) {
            REG32(0x05000000u + VIDEO_TINT_FIRST * 2u + i * 4u) = active_palette_raster[i];
        }
        REG32(0x040000b0) = (uint32_t)(active_palette_raster + PALETTE_ROW_WORDS);
        REG32(0x040000b4) = 0x05000000u + VIDEO_TINT_FIRST * 2u;
        REG32(0x040000b8) = 0xa6600000u | PALETTE_ROW_WORDS;
        return;
    }
    if (active_raster) {
        return;
    }
    if (active_affine_window) {
        unsigned i;
        for (i = 0; i < 9; i++) {
            REG32(0x04000020 + i * 4) = active_affine_window[i];
        }
        REG32(0x040000b0) = (uint32_t)(active_affine_window + 9);
        REG32(0x040000b4) = 0x04000020;
        /* 32-bit,source increment,destination increment/reload,HBlank,repeat. */
        REG32(0x040000b8) = 0xa6600009u;
        return;
    }
    if (!active_win0h) {
        return;
    }
    REG16(0x04000040) = active_win0h[0];
    REG32(0x040000b0) = (uint32_t)(active_win0h + 1);
    REG32(0x040000b4) = 0x04000040;
    REG32(0x040000b8) = 0xa2400001u;
}

/* Every VBlank: DMA0's stream and the HBlank interrupt for the frame now shown. */
static __attribute__((noinline)) void restart_window(void)
{
    wave_latch();
    restart_dma();
    wave_restart();
    if (palette_on_dma3) {
        palette_dma3_start();
    }
    shades_vcount = (uint8_t)window_shades_restart();
    if (shades_vcount != VCOUNT_NONE) {
        vcount_arm();
    }
    if (active_window_lines) {
        enum { REGISTERS = 0x04000000, WINDOW_WORD = 0x40 / 4 };

        unsigned word = active_window_lines_word ? active_window_lines_word : WINDOW_WORD;
        const uint32_t one_word_each_hblank = 0xa6400001u;
        REG32(0x040000dc) = 0;
        REG32(0x040000d4) = (uint32_t)active_window_lines;
        REG32(0x040000d8) = REGISTERS + word * 4u;
        REG32(0x040000dc) = one_word_each_hblank;
        wave_owns_dma3 = 1;
    }
}

static unsigned palette_raster_fills;

unsigned platform_palette_raster_fills(void)
{
    return palette_raster_fills;
}

uint32_t *platform_palette_raster_begin(void)
{
    ++palette_raster_fills;
    return palette_raster[active_palette_raster == palette_raster[0] ||
                          (const void *)active_wave_raster == palette_raster[0]];
}

static __attribute__((target("arm"), optimize("O2"))) uint32_t palette_tint_pair(uint32_t colour,
                                                                                 uint32_t tint)
{
    const uint32_t red_blue = 0x7c1f7c1fu, green_mask = 0x03e003e0u;

    enum { CHANNEL_BITS = 5 };

    /* Separate carry bits for each channel in both packed RGB555 colours. */
    uint32_t rb = (colour & red_blue) + (tint & red_blue);
    uint32_t green = (colour & green_mask) + (tint & green_mask);
    uint32_t rb_carry = rb & 0x80208020u;
    uint32_t green_carry = green & 0x04000400u;
    rb |= rb_carry - (rb_carry >> CHANNEL_BITS);
    green |= green_carry - (green_carry >> CHANNEL_BITS);
    return (rb & red_blue) | (green & green_mask);
}

__attribute__((target("arm"), optimize("O2"))) void
platform_palette_raster_row(uint32_t row[], uint32_t tint, const uint16_t base[VIDEO_TINT_COLOURS])
{
    uint32_t pair_tint = (tint & 0x7fffu) | (tint & 0x7fffu) << 16;
    for (unsigned word = 0; word < PALETTE_ROW_WORDS; ++word) {
        uint32_t pair = base[word * 2] | (uint32_t)base[word * 2 + 1] << 16;
        row[word] =
            pair ? palette_tint_pair(pair, pair_tint) : pair_tint; /* over black, the tint itself */
    }
}

void platform_palette_raster_publish(uint32_t *page)
{
    pending_ring.rows = VIDEO_RASTER_LINES;
    pending_ring.first = 0;
    g_video.palette_raster = page;
}

void platform_palette_ring_publish(const uint32_t *ring, unsigned rows, unsigned first)
{
    pending_ring.rows = (uint16_t)rows;
    pending_ring.first = (uint16_t)first;
    g_video.palette_raster = ring;
}

/* Called from src/core/irq.s at VBlank start on the system stack, IRQs masked. */
/* Total cycles spent in the VBlank interrupt, for profiling a frame net of it. */
volatile uint32_t g_vblank_cycles;
/* Presentation timing is latched before the audio IRQ work. Main-loop
   snapshots can straddle the emulator's video callback as mixer cost varies;
   these counters measure actual display commits instead. */
volatile uint32_t g_present_debug[4];    /* serial, VBlank, gap, max gap */
volatile uint32_t g_present_history[32]; /* gaps indexed by commit serial */
volatile uint32_t g_frame_costs[32][5];  /* net work, logic, render, previous IRQ, scene/UI */
static volatile uint32_t last_irq_cycles;

__attribute__((section(".iwram"), target("arm"), noinline)) void platform_vblank(void)
{
    uint32_t start = platform_cycles();
    vblank_keys[(vblank_count + 1) & (PLATFORM_KEY_HISTORY - 1)] = (uint16_t)~REG_KEYINPUT & 0x3FF;
    if (vblank_early) {
        vblank_early();
    }
    if (video_ready) {
        apply_video();
        g_present_debug[2] = vblank_count + 1 - g_present_debug[1];
        g_present_history[(g_present_debug[0] + 1) & 31] = g_present_debug[2];
        if (g_present_debug[0] && g_present_debug[2] > g_present_debug[3]) {
            g_present_debug[3] = g_present_debug[2];
        }
        g_present_debug[1] = vblank_count + 1;
        ++g_present_debug[0];
        video_ready = 0;
    }
    restart_window();
    ++vblank_count;
    if (vblank_late) {
        vblank_late();
    }
    last_irq_cycles = platform_cycles() - start;
    g_vblank_cycles += last_irq_cycles;
}

void platform_frame_cost(uint32_t irq_start, uint32_t logic, uint32_t render, uint32_t context)
{
    unsigned index = (g_present_debug[0] + 1) & 31;
    uint16_t ime = REG16(0x04000208);
    uint32_t now, irq;
    REG16(0x04000208) = 0;
    now = platform_cycles();
    irq = g_vblank_cycles;
    g_frame_costs[index][0] = now - g_debug[18] - (irq - irq_start);
    g_frame_costs[index][1] = logic;
    g_frame_costs[index][2] = render;
    g_frame_costs[index][3] = last_irq_cycles;
    g_frame_costs[index][4] = context;
    REG16(0x04000208) = ime;
}

uint32_t platform_frame_work(void)
{
    /* The frame is presented by now or still waits for its VBlank. */
    enum { RECENT_FRAMES = 4 };

    unsigned index = g_present_debug[0] + (video_ready ? 1u : 0u);
    uint32_t work = 0;
    for (unsigned age = 0; age < RECENT_FRAMES; ++age) {
        uint32_t cost = g_frame_costs[(index - age) & 31][0];
        if (cost > work) {
            work = cost;
        }
    }
    return work;
}

uint32_t platform_work_cycles(void)
{
    uint16_t ime = REG16(0x04000208);
    uint32_t value;
    REG16(0x04000208) = 0;
    value = platform_cycles() - g_vblank_cycles;
    REG16(0x04000208) = ime;
    return value;
}

void platform_enable_vblank_irq(void (*early)(void), void (*late)(void))
{
    vblank_early = early;
    vblank_late = late;
    *(void (**)(void))0x03007FFC = platform_irq;
    REG16(0x04000004) |= 0x0008;
    /* HBlank and VCount (bits 1-2) stay enabled here; DISPSTAT turns their requests on and off. */
    REG16(0x04000200) |= 0x0007;
    vblank_irq_enabled = 1;
    REG16(0x04000208) = 1;
}

void platform_queue_copy(const void *src, volatile void *dest, unsigned words)
{
    if (!words) {
        return;
    }
    if (copy_count == COPY_QUEUE) {
        /* Rare overflow: copy now rather than lose it. */
        platform_copy32(src, dest, words);
        return;
    }
    copies[copy_count].src = src;
    copies[copy_count].dest = dest;
    copies[copy_count].words = words;
    copies[copy_count].pool = 0;
    ++copy_count;
}

void platform_queue_tiles(const uint16_t *indices, const uint32_t *pool, volatile void *dest,
                          unsigned count)
{
    if (!count) {
        return;
    }
    if (copy_count == COPY_QUEUE) {
        platform_copy_tiles(indices, pool, dest, count);
        return;
    }
    copies[copy_count].src = indices;
    copies[copy_count].dest = dest;
    copies[copy_count].words = count;
    copies[copy_count].pool = pool;
    ++copy_count;
}

enum { SERIAL_DMA_UNITS = 256 };

/* DMA must yield between bursts while multiplayer serial IRQs are active. */
static int serial_dma(const void *src, volatile void *dest, unsigned units, uint32_t control)
{
    enum { DMA_WORD = 0x04000000, DMA_FIXED_SOURCE = 0x01000000 };

    unsigned stride = control & DMA_WORD ? sizeof(uint32_t) : sizeof(uint16_t);
    while (units) {
        unsigned count = units > SERIAL_DMA_UNITS ? SERIAL_DMA_UNITS : units;
        uint16_t ime = REG16(0x04000208);
        REG16(0x04000208) = 0;
        REG32(0x040000d4) = (uint32_t)src;
        REG32(0x040000d8) = (uint32_t)dest;
        REG32(0x040000dc) = count | control;
        REG16(0x04000208) = ime;
        if (!(control & DMA_FIXED_SOURCE)) {
            src = (const uint8_t *)src + count * stride;
        }
        dest = (volatile uint8_t *)dest + count * stride;
        units -= count;
    }
    return 1;
}

/* A long immediate DMA stalls the CPU even with IRQs enabled. Source copies
   must remain interruptible while HBlank updates scroll or palette rows. */
static inline __attribute__((always_inline)) int display_copy_needs_cpu(void)
{
    return wave_owns_dma3 || (active_hblank_guard && (hblank_wave || platform_hblank_palette));
}

/* Only a long copy during a serial link is split; most copies are a few tiles long. */
static inline __attribute__((always_inline)) int copy_splits(unsigned units)
{
    return units > SERIAL_DMA_UNITS && serial_handler && !display_copy_needs_cpu();
}

__attribute__((optimize("O2"))) void platform_copy32(const void *src, volatile void *dest,
                                                     unsigned words)
{
    if (!words || (copy_splits(words) && serial_dma(src, dest, words, 0x84000000u))) {
        return;
    }
    /* The foreground and VBlank upload queue share DMA3. */
    uint16_t ime = REG16(0x04000208);
    REG16(0x04000208) = 0;
    if (display_copy_needs_cpu()) {
        REG16(0x04000208) = ime;
        /* DMA ignores the low address bits for a word transfer. */
        void *aligned_dest = (void *)((uintptr_t)dest & ~(uintptr_t)3);
        const void *aligned_src = (const void *)((uintptr_t)src & ~(uintptr_t)3);
        memcpy(aligned_dest, aligned_src, words * sizeof(uint32_t));
        return;
    }
    REG32(0x040000d4) = (uint32_t)src;
    REG32(0x040000d8) = (uint32_t)dest;
    REG32(0x040000dc) = words | 0x84000000u;
    REG16(0x04000208) = ime;
}

__attribute__((optimize("O2"))) void platform_copy16(const void *src, volatile void *dest,
                                                     unsigned halfwords)
{
    if (!halfwords ||
        (copy_splits(halfwords) && serial_dma(src, dest, halfwords, 0x80000000u))) {
        return;
    }
    uint16_t ime = REG16(0x04000208);
    REG16(0x04000208) = 0;
    if (display_copy_needs_cpu()) {
        REG16(0x04000208) = ime;
        for (unsigned i = 0; i < halfwords; ++i) {
            ((volatile uint16_t *)dest)[i] = ((const uint16_t *)src)[i];
        }
        return;
    }
    REG32(0x040000d4) = (uint32_t)src;
    REG32(0x040000d8) = (uint32_t)dest;
    REG32(0x040000dc) = halfwords | 0x80000000u;
    REG16(0x04000208) = ime;
}

__attribute__((optimize("O2"))) void platform_fill32(uint32_t value, volatile void *dest,
                                                     unsigned words)
{
    /* DMA reads this word after the register setup has completed. */
    volatile uint32_t source = value;
    if (!words || (copy_splits(words) &&
                   serial_dma((const void *)&source, dest, words, 0x85000000u))) {
        return;
    }
    uint16_t ime = REG16(0x04000208);
    REG16(0x04000208) = 0;
    if (display_copy_needs_cpu()) {
        REG16(0x04000208) = ime;
        for (unsigned i = 0; i < words; ++i) {
            ((volatile uint32_t *)dest)[i] = value;
        }
        return;
    }
    REG32(0x040000d4) = (uint32_t)&source;
    REG32(0x040000d8) = (uint32_t)dest;
    REG32(0x040000dc) = words | 0x85000000u;
    REG16(0x04000208) = ime;
}

extern uint32_t _fast_code[];
extern const uint32_t _field_code_src[], _sequence_code_src[],
    _lavos_code_src[], _stage_code_src[], _epoch_code_src[], _ending_code_src[],
    _portal_code_src[];
extern char _field_code_size, _sequence_code_size, _lavos_code_size,
    _stage_code_size, _epoch_code_size, _ending_code_size, _portal_code_size;

static const struct {
    const uint32_t *source;
    const char *bytes;
} frame_banks[] = {
    [PLATFORM_BANK_FIELD] = {_field_code_src, &_field_code_size},
    [PLATFORM_BANK_SEQUENCE] = {_sequence_code_src, &_sequence_code_size},
    [PLATFORM_BANK_LAVOS] = {_lavos_code_src, &_lavos_code_size},
    [PLATFORM_BANK_STAGE] = {_stage_code_src, &_stage_code_size},
    [PLATFORM_BANK_EPOCH] = {_epoch_code_src, &_epoch_code_size},
    [PLATFORM_BANK_ENDING] = {_ending_code_src, &_ending_code_size},
    [PLATFORM_BANK_PORTAL] = {_portal_code_src, &_portal_code_size},
};

static uint8_t active_frame_bank = 0xff;

static void load_foreground_bank(const uint32_t *source, uint32_t *destination, unsigned words)
{
    enum { CHUNK_WORDS = 128 };

    /* Audio and display IRQs can run between chunks of the foreground copy. */
    for (unsigned offset = 0; offset < words; offset += CHUNK_WORDS) {
        unsigned remaining = words - offset;
        platform_copy32(source + offset, destination + offset,
                        remaining < CHUNK_WORDS ? remaining : CHUNK_WORDS);
    }
}

void platform_frame_bank(PlatformFrameBank bank)
{
    if (active_frame_bank == bank) {
        return;
    }
    active_frame_bank = 0xff;
    load_foreground_bank(frame_banks[bank].source, _fast_code,
                         (unsigned)(uintptr_t)frame_banks[bank].bytes / 4);
    active_frame_bank = (uint8_t)bank;
}

extern uint32_t _work_code[];
extern const uint32_t _storage_code_src[], _battle_code_src[], _render_code_src[], _wave_code_src[],
    _epoch_work_src[], _window_code_src[], _mask_code_src[];
extern char _storage_code_size, _battle_code_size, _render_code_size, _wave_code_size,
    _epoch_work_size, _window_code_size, _mask_code_size;
static uint8_t active_work_bank = 0xff;

void platform_work_bank(PlatformWorkBank bank)
{
    const uint32_t *source;
    unsigned words;

    if (active_work_bank == bank) {
        return;
    }
    if (bank == PLATFORM_WORK_BATTLE) {
        source = _battle_code_src;
        words = (unsigned)(uintptr_t)&_battle_code_size / 4;
    } else if (bank == PLATFORM_WORK_RENDER) {
        source = _render_code_src;
        words = (unsigned)(uintptr_t)&_render_code_size / 4;
    } else if (bank == PLATFORM_WORK_WAVE) {
        source = _wave_code_src;
        words = (unsigned)(uintptr_t)&_wave_code_size / 4;
    } else if (bank == PLATFORM_WORK_EPOCH) {
        source = _epoch_work_src;
        words = (unsigned)(uintptr_t)&_epoch_work_size / 4;
    } else if (bank == PLATFORM_WORK_WINDOW) {
        source = _window_code_src;
        words = (unsigned)(uintptr_t)&_window_code_size / 4;
    } else if (bank == PLATFORM_WORK_MASK) {
        source = _mask_code_src;
        words = (unsigned)(uintptr_t)&_mask_code_size / 4;
    } else {
        source = _storage_code_src;
        words = (unsigned)(uintptr_t)&_storage_code_size / 4;
    }
    load_foreground_bank(source, _work_code, words);
    active_work_bank = (uint8_t)bank;
}

PlatformWorkBank platform_work_bank_loaded(void)
{
    return (PlatformWorkBank)active_work_bank;
}

int platform_frame_bank_loaded(void)
{
    return active_frame_bank == 0xff ? -1 : active_frame_bank;
}

void platform_init(void)
{
    unsigned i;
    /* Standard GBA cartridge WS0 3/1 timing and instruction prefetch. */
    REG16(0x04000204) = 0x4317;
    platform_frame_bank(PLATFORM_BANK_FIELD);
    for (i = 0; i < 32; ++i) {
        g_debug[i] = 0;
    }
    g_debug[0] = 0x43544144u;
    g_debug[1] = 1;
    REG_DISPCNT = 0x0080; /* Forced blank until the first completed frame. */
    g_video.dispcnt = 0x0080;
    /* Identity BG2 affine for the Mode4 interface pages. */
    REG16(0x04000020) = 0x0100;
    REG16(0x04000022) = 0;
    REG16(0x04000024) = 0;
    REG16(0x04000026) = 0x0100;
    REG32(0x04000028) = 0;
    REG32(0x0400002c) = 0;
    /* Cascaded timers 2/3 measure real emulated ARM cycles, including DMA
       stalls. Timers 0/1 are reserved: only they can clock DirectSound. */
    REG16(0x0400010A) = 0;
    REG16(0x0400010E) = 0;
    REG16(0x04000108) = 0;
    REG16(0x0400010C) = 0;
    REG16(0x0400010E) = 0x0084;
    REG16(0x0400010A) = 0x0080;
}

uint32_t platform_vblanks(void)
{
    return vblank_count;
}

unsigned platform_lines_to_vblank(void)
{
    enum { VISIBLE_LINES = 160, FRAME_LINES = 228 };

    unsigned line = REG16(0x04000006) & 0xFF;

    return line < VISIBLE_LINES ? VISIBLE_LINES - line : FRAME_LINES - line + VISIBLE_LINES;
}

unsigned platform_lines_left(void)
{
    /* The last commit went out at the VBlank that made vblank_count what it
       is; one more VBlank since then and this frame has missed its own. */
    return vblank_count == g_present_debug[1] ? platform_lines_to_vblank() : 0;
}

uint16_t platform_vblank_keys(uint32_t vblank)
{
    return vblank_keys[vblank & (PLATFORM_KEY_HISTORY - 1)];
}

void platform_video_blank(void)
{
    uint16_t ime = REG16(0x04000208);
    REG16(0x04000208) = 0;
    REG32(0x040000b8) = 0;
    wave_dma3_release();
    /* A pending VCount can rearm the old palette DMA, and a repeated VBlank
       restarts the latched wave even without a new presentation. */
    REG16(0x04000004) &= (uint16_t)~(DISPSTAT_HBLANK_IRQ | DISPSTAT_VCOUNT_IRQ);
    raster_vcount = shades_vcount = VCOUNT_NONE;
    platform_hblank_handler = platform_hblank;
    platform_hblank_palette = 0;
    hblank_wave = pending_wave = 0;
    active_wave_raster = pending_wave_raster = 0;
    active_window_lines = g_video.window_lines = 0;
    window_shades_clear();
    active_raster = active_raster_lines = 0;
    active_affine_window = 0;
    active_win0h = g_video.win0h = 0;
    g_video.raster = g_video.raster_lines = 0;
    g_video.raster_width = 0;
    g_video.affine_window = 0;
    active_palette_raster = g_video.palette_raster = 0;
    REG_DISPCNT = 0;
    REG16(0x05000000) = 0;
    /* The raster may have left BG2 mid-table: Mode4 pages need identity. */
    REG32(0x04000020) = 0x00000100;
    REG32(0x04000024) = 0x01000000;
    REG32(0x04000028) = 0;
    REG32(0x0400002c) = 0;
    REG16(0x04000208) = ime;
}

void platform_video_clear(void)
{
    enum { VRAM_WORDS = 0x18000 / 4, PALETTE_WORDS = 0x400 / 4, OAM_WORDS = 0x400 / 4 };
    enum { HIDDEN_SPRITE = 0x0200 };

    copy_count = 0;
    platform_video_blank();
    platform_fill32(0, (volatile void *)0x06000000, VRAM_WORDS);
    platform_fill32(0, (volatile void *)0x05000000, PALETTE_WORDS);
    platform_fill32(HIDDEN_SPRITE, (volatile void *)0x07000000, OAM_WORDS);
}

uint32_t platform_cycles(void)
{
    return platform_cycles_inline();
}

void platform_present_begin(void)
{
    g_debug[17] = platform_cycles() - g_debug[18];
    if (g_debug[17] > g_debug[19]) {
        g_debug[19] = g_debug[17];
    }
    if (vblank_irq_enabled) {
        video_ready = 1;
    }
}

enum { EXPORT_PERIOD = 4 };

static uint8_t exports_held;

int platform_exports_due(void)
{
    return !exports_held;
}

void platform_present_end(void)
{
    if (vblank_irq_enabled) {
        /* The frame's VBlank has passed when the work before this wait ran over it. */
        exports_held = video_ready ? 0 : (uint8_t)((exports_held + 1) % EXPORT_PERIOD);

        /* Halt until the VBlank interrupt has applied the frame (and mixed music), instead
           of spinning on the bus. BIOS IntrWait halts again after every HBlank interrupt, and
           a VBlank that comes just before it does so is slept through, for a whole refresh.
           So each halt is one BIOS Halt, begun only with lines to spare: the line is read
           before the test, and the last lines are spun. */
        enum { HALT_LINES = 2 };

        for (;;) {
            unsigned lines = platform_lines_to_vblank();
            if (!video_ready) {
                break;
            }
            if (lines >= HALT_LINES) {
                __asm__ volatile("swi 0x02" ::: "r0", "r1", "r2", "r3", "memory");
            }
        }
    } else {
        while (REG_VCOUNT >= 160) {}
        while (REG_VCOUNT < 160) {}
        apply_video();
        restart_window();
    }
}

void platform_present(void)
{
    platform_present_begin();
    platform_present_end();
}

__attribute__((noinline)) void debug_frame(void)
{
    __asm__ volatile("nop" ::: "memory");
}

/* Freestanding runtime: no host OS, heap, SDL or SNES emulator in the ROM.
   Word loops for aligned blocks (scene entry copies several KiB of maps),
   ARM code in IWRAM; never used on VRAM, which cannot take byte stores. */
#define FAST_RUNTIME                                           \
    __attribute__((section(".iwram"), target("arm"), noinline, \
                   optimize("no-tree-loop-distribute-patterns")))

FAST_RUNTIME void *memcpy(void *dest, const void *src, size_t count)
{
    unsigned char *d = dest;
    const unsigned char *s = src;
    if (!(((uintptr_t)d | (uintptr_t)s) & 3)) {
        __asm__ volatile("cmp %2, #16\n\t"
                         "blo 2f\n"
                         "1:\n\t"
                         "ldmia %0!, {r4, r5, r6, r7}\n\t"
                         "stmia %1!, {r4, r5, r6, r7}\n\t"
                         "sub %2, %2, #16\n\t"
                         "cmp %2, #16\n\t"
                         "bhs 1b\n"
                         "2:\n\t"
                         "cmp %2, #4\n\t"
                         "blo 4f\n"
                         "3:\n\t"
                         "ldr r4, [%0], #4\n\t"
                         "str r4, [%1], #4\n\t"
                         "sub %2, %2, #4\n\t"
                         "cmp %2, #4\n\t"
                         "bhs 3b\n"
                         "4:"
                         : "+&r"(s), "+&r"(d), "+&r"(count)
                         :
                         : "r4", "r5", "r6", "r7", "cc", "memory");
    }
    while (count--) {
        *d++ = *s++;
    }
    return dest;
}

FAST_RUNTIME void *memset(void *dest, int value, size_t count)
{
    unsigned char *d = dest;
    uint32_t fill = (uint8_t)value * 0x01010101u;
    while (((uintptr_t)d & 3) && count) {
        *d++ = (unsigned char)value;
        --count;
    }
    {
        uint32_t *dw = (uint32_t *)d;
        while (count >= 16) {
            dw[0] = dw[1] = dw[2] = dw[3] = fill;
            dw += 4;
            count -= 16;
        }
        while (count >= 4) {
            *dw++ = fill;
            count -= 4;
        }
        d = (unsigned char *)dw;
    }
    while (count--) {
        *d++ = (unsigned char)value;
    }
    return dest;
}

FAST_RUNTIME void *memmove(void *dest, const void *src, size_t count)
{
    unsigned char *d = dest;
    const unsigned char *s = src;
    if (d <= s || d >= s + count) {
        return memcpy(dest, src, count);
    }
    while (count--) {
        d[count] = s[count];
    }
    return dest;
}

void __aeabi_memcpy(void *d, const void *s, size_t n)
{
    (void)memcpy(d, s, n);
}

void __aeabi_memcpy4(void *d, const void *s, size_t n)
{
    (void)memcpy(d, s, n);
}

void __aeabi_memclr(void *d, size_t n)
{
    (void)memset(d, 0, n);
}

void __aeabi_memclr4(void *d, size_t n)
{
    (void)memset(d, 0, n);
}

size_t strlen(const char *s)
{
    const char *at = s;

    while ((uintptr_t)at & 3) {
        if (!*at) {
            return (size_t)(at - s);
        }
        ++at;
    }
    /* A word holds a zero byte when borrowing from it sets a bit it did not have. */
    for (const PlatformWord *word = (const PlatformWord *)(const void *)at;; ++word) {
        if ((*word - 0x01010101u) & ~*word & 0x80808080u) {
            at = (const char *)word;
            break;
        }
    }
    while (*at) {
        ++at;
    }
    return (size_t)(at - s);
}

int strcmp(const char *a, const char *b)
{
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return (unsigned char)*a - (unsigned char)*b;
}
