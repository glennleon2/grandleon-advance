/* FF26, the Epoch crash (C3 entry 6): GBA presentation of the native logic
   in epoch_crash.c. No SNES CPU or PPU is emulated.

   The original draws two Mode 7 planes over a Mode 1 cockpit band, all set
   per line by HDMA from tables in WRAM that the native logic maintains. Each
   frame this file walks those tables the way tools/snes_ppu.py does and
   converts every shown line with the rules tools/snes_frame_converter.py applies
   to captured lines (line_effects, the Mode 7 reference point, the palette
   fold and brightness), so the result matches the captured stream it
   replaces. Shown are source lines 51-210: the view and the cockpit.

   GBA layout: mode 1. BG2 (affine) is the Mode 7 plane; BG0 and BG1 are the
   cockpit's high- and low-priority tiles, which sprites of priority 2 sit
   between; WIN1 covers the cockpit band so only it shows there. */
#pragma GCC optimize("O2")
/* Thumb functions built with -mthumb-interwork return through `pop {r0}; bx r0`,
   which -fipa-ra does not see: callers then keep a pointer in r0 across the
   call (ppu_write in a loop lost every write after the first). */
#pragma GCC optimize("no-ipa-ra")
#include "epoch_crash_display.h"
#include "byte_access.h"
#include "epoch_crash.h"
#include "epoch_crash_assets.h"
#include "epoch_crash_samples.h"
#include "platform.h"
#include "render.h"
#include <string.h>

enum {
    CROP_TOP = 51,
    CROP_X = 8,
    SHOWN_LINES = 160,
    SOURCE_LINES = 224,
    RASTER_FIRST = 8,
    RASTER_WIDTH = 14, /* BG2 affine .. BLDY */
    HDMA_CHANNELS = 8,
    PPU_REGISTERS = 0x34,
    FIXED_SUMS = 3 * 31 + 1, /* COLDATA's three components */
    OAM_SHADOW_BYTES = 512 + 32,
    SHIP_TILES = 32,
    STATIC_FIRST = 64,
    STATIC_TILES = 288,
    COCKPIT_ROWS = 7,
    MAP_COLUMNS = 32,
    TEXT_HIGH_SCREEN = 22,
    TEXT_LOW_SCREEN = 23,
    AFFINE_CHAR = 2,
    AFFINE_SCREEN = 24,
    MODE7_TILES = 128,
    MODE7_QUADRANT = 64,
    SETUP_COLOUR0 = 0x6F69, /* 7966 STA $7E:2000 */
};

/* tools/snes_frame_converter.py: DISPSTAT, and the GBA register indices of a row. */
enum {
    DISPSTAT_VBLANK_IRQ = 0x0008,
    ROW_DISPCNT = 0,
    ROW_DISPSTAT = 1,
    ROW_BGCNT01 = 2,
    ROW_BGCNT23 = 3,
    ROW_BG0_SCROLL = 4,
    ROW_BG1_SCROLL = 5,
    ROW_BG2_PAPB = 8,
    ROW_BG2_PCPD = 9,
    ROW_BG2_X = 10,
    ROW_BG2_Y = 11,
    ROW_BG3_PAPB = 12,
    ROW_BG3_PCPD = 13,
    ROW_WINH = 16,
    ROW_WINV = 17,
    ROW_WINIO = 18,
    ROW_BLD = 20,
    ROW_BLDY = 21
};

enum { GBA_BG0 = 1, GBA_BG1 = 2, GBA_BG2 = 4, GBA_OBJ = 0x10, GBA_EFFECTS = 0x20 };

typedef struct EpochChannel {
    uint8_t mode, b, bank;
    uint16_t table;
} EpochChannel;

/* The PPU as left by writes outside HDMA: setup, hooks and scripts. */
typedef struct EpochPpu {
    uint8_t reg[PPU_REGISTERS];
    uint8_t fixed[3];
    int16_t m7[4], centre_x, centre_y, hofs, vofs;
    uint16_t text_h, text_v;
    uint8_t latch_m7, latch_bg, channels;
    EpochChannel channel[HDMA_CHANNELS];
} EpochPpu;

/* One source line's registers after its HDMA writes. */
/* One shown line as the raster reads it, in whole words: the matrix pairs
   are already the GBA PA|PB and PC|PD words. Kept in EWRAM, where each
   access costs a wait, so a line is five loads rather than sixteen. */
typedef struct EpochLine {
    uint32_t ab, cd; /* M7A | M7B << 16, M7C | M7D << 16 */
    uint32_t scroll; /* M7HOFS | M7VOFS << 16, 13-bit signed */
    uint32_t text;   /* BG1HOFS | BG1VOFS << 16, 10 bits */
    uint32_t math;   /* CGWSEL | CGADSUB << 8 | WH0 << 16 | WH1 << 24 */
    uint32_t colour; /* COLDATA red | green << 8 | blue << 16 | BGMODE << 24 */
} EpochLine;

/* The same registers unpacked: a channel's state while it is walked. */
typedef struct EpochState {
    int16_t m7[4], hofs, vofs;
    uint16_t text_h, text_v;
    uint8_t mode, cgwsel, cgadsub, wh0, wh1, fixed[3];
} EpochState;

/* What changes on one shown line. Written only where a channel's value
   changes; a record belongs to this frame when its `frame` matches. Channels
   own disjoint bytes, so the masks say which bytes this line sets. */
typedef struct EpochChange {
    uint8_t frame, kinds;
    uint16_t reserved;
    uint32_t math_mask, math, colour_mask, colour, scroll, text;
} EpochChange;

enum { CHANGE_SCROLL = 1, CHANGE_MATH = 2, CHANGE_COLOUR = 4 };

#define EPOCH_INLINE static inline __attribute__((always_inline))

EPOCH_INLINE unsigned line_cgwsel(const EpochLine *l)
{
    return l->math & 0xFF;
}

EPOCH_INLINE unsigned line_cgadsub(const EpochLine *l)
{
    return (l->math >> 8) & 0xFF;
}

EPOCH_INLINE unsigned line_wh0(const EpochLine *l)
{
    return (l->math >> 16) & 0xFF;
}

EPOCH_INLINE unsigned line_wh1(const EpochLine *l)
{
    return l->math >> 24;
}

EPOCH_INLINE unsigned line_fixed(const EpochLine *l, unsigned k)
{
    return (l->colour >> (8 * k)) & 0xFF;
}

EPOCH_INLINE unsigned line_fixed_sum(const EpochLine *l)
{
    return (l->colour & 0xFF) + ((l->colour >> 8) & 0xFF) + ((l->colour >> 16) & 0xFF);
}

EPOCH_INLINE unsigned line_mode(const EpochLine *l)
{
    return l->colour >> 24;
}

EPOCH_INLINE uint32_t pack16(int low, int high)
{
    return (uint16_t)low | (uint32_t)(uint16_t)high << 16;
}

typedef struct EpochEffects {
    uint32_t windowed, windows, regions, bld, bldy;
} EpochEffects;

/* BLDCNT/BLDALPHA and BLDY by COLDATA sum for one colour-math setting (with
   the fold and the sub-screen layers): a gradient revisits the same sums on
   every frame. */
typedef struct EpochBlendCache {
    uint32_t setting, extra;
    uint32_t bld[FIXED_SUMS];
    uint8_t bldy[FIXED_SUMS], known[FIXED_SUMS];
} EpochBlendCache;

typedef struct EpochCanvas {
    uint32_t raster[2][VIDEO_RASTER_WORDS + SHOWN_LINES * RASTER_WIDTH];
    uint32_t ship_tiles[SHIP_TILES * 8];
    CtEpochScaleRecipe ship_recipe; /* the image hook $824A took, until it is shown */
    uint16_t oam[512], palette[512], cgram[256];
    uint32_t line_ab[SHOWN_LINES], line_cd[SHOWN_LINES]; /* the Mode 7 pairs, on every line */
    EpochChange change[SHOWN_LINES];                     /* where the other registers change */
    EpochLine start, first; /* the registers before HDMA, and on line 0 */
    uint8_t change_frame, top, fold_broken;
    EpochPpu ppu;
    CtEpochScalePass pass;
    uint16_t passes, draws;
    uint8_t page, ship_pending, oam_dirty, assets, cgram_pending;
    /* The NMI's OAM shadow ($0700, high table $0900) and CGRAM ($2200), as
       hooks 380B and 388B find them. Ticks the frame catches up through are
       never shown, so the conversion waits for the frame that is. */
    uint8_t oam_shadow[OAM_SHADOW_BYTES] __attribute__((aligned(4)));
    uint16_t cgram_shadow[256] __attribute__((aligned(4))); /* read two colours a word */
    uint8_t cgram_dirty, palette_key[8], scale[32];
    uint32_t cgram_changed[4]; /* CGRAM words (two colours) changed since the palette */
    uint8_t matrix_dirty;      /* CT_EPOCH_MATRIX since the last walk */
    /* Per raster page: the cockpit band's top and the one set of window and
       blend words all its rows hold (WINH, WINIO, BLDCNT, BLDY), or none. */
    uint32_t band_top[2], band_words[2][4];
    uint8_t band_held[2];
    uint32_t matrix_key[2];                              /* the walked AB and CD channels, or 0 */
    uint8_t flash[2][FIXED_SUMS], amount[2][FIXED_SUMS]; /* line_effects' round_even, by halving */
    uint32_t region_key, region_value;
    EpochBlendCache blend[2]; /* above the cockpit band, and in it */
} EpochCanvas;

typedef char EpochCanvasFits[(sizeof(EpochCanvas) <= 240 * 160 + 256) ? 1 : -1];

/* Word access to byte buffers (WRAM is word aligned at its base). */
typedef uint32_t __attribute__((may_alias)) alias32;
typedef uint16_t __attribute__((may_alias)) alias16;

static EpochCanvas *canvas(void)
{
    return render_storage_scratch();
}

static inline __attribute__((always_inline)) int signed13(unsigned v)
{
    return (int)(v & 0x1FFF) - (int)((v & 0x1000) << 1);
}

static unsigned gba_obj_tile(unsigned snes)
{
    return snes + 16 * (snes >> 4);
}

/* ---------------------------------------------------------- static art -- */
static void upload_obj_tiles(const uint32_t *tiles, unsigned first, unsigned count)
{
    while (count) {
        unsigned run = 16 - (first & 15);
        if (run > count) {
            run = count;
        }
        platform_copy32(tiles, (volatile void *)(0x06010000u + gba_obj_tile(first) * 32u), run * 8);
        first += run;
        tiles += run * 8;
        count -= run;
    }
}

/* The cockpit's seven map rows, split by tile priority into BG0 (high) and
   BG1 (low). GBA tile n+1 holds SNES tile n, so entry 0 stays blank. */
static void upload_cockpit_maps(void)
{
    volatile uint16_t *high = (volatile uint16_t *)(0x06000000u + TEXT_HIGH_SCREEN * 0x800u);
    volatile uint16_t *low = (volatile uint16_t *)(0x06000000u + TEXT_LOW_SCREEN * 0x800u);
    platform_fill32(0, high, 512);
    platform_fill32(0, low, 512);
    for (unsigned at = 0; at < COCKPIT_ROWS * MAP_COLUMNS; at++) {
        unsigned e = ct_epoch_backdrop_map[at];
        unsigned entry = ((e & 0x3FF) + 1) | ((e >> 14) & 1) << 10 | ((e >> 15) & 1) << 11 |
                         ((e >> 10) & 7) << 12;
        if (e & 0x2000) {
            high[at] = (uint16_t)entry;
        } else {
            low[at] = (uint16_t)entry;
        }
    }
}

/* The Mode 7 plane: 128 8bpp characters and the 64x64 quadrant the original
   repeats 2x2 across its 128x128 map. */
static void upload_mode7(void)
{
    platform_copy32(ct_epoch_mode7_tiles, (volatile void *)(0x06000000u + AFFINE_CHAR * 0x4000u),
                    MODE7_TILES * 64 / 4);
    for (unsigned row = 0; row < 2 * MODE7_QUADRANT; row++) {
        const uint8_t *source = ct_epoch_mode7_map + (row % MODE7_QUADRANT) * MODE7_QUADRANT;
        volatile uint8_t *dest =
            (volatile uint8_t *)(0x06000000u + AFFINE_SCREEN * 0x800u) + row * 128;
        platform_copy32(source, dest, MODE7_QUADRANT / 4);
        platform_copy32(source, dest + MODE7_QUADRANT, MODE7_QUADRANT / 4);
    }
}

static void upload_art(void)
{
    platform_fill32(0, (volatile void *)0x06000000u, 8);
    platform_copy32(ct_epoch_static_tiles,
                    (volatile void *)(0x06000000u + (STATIC_FIRST + 1) * 32u), STATIC_TILES * 8);
    upload_cockpit_maps();
    upload_mode7();
    upload_obj_tiles((const uint32_t *)(const void *)ct_epoch_static_tiles, STATIC_FIRST,
                     STATIC_TILES);
    canvas()->assets = 1;
}

/* 78DD..79A1: colour 0, the palette packet at colours 16-159, colours 48-79
   copied to 160-191 (the MVN at 7954) and the tail at 192-207, in the base
   and the live palette. The other colours are the caller's. */
static void setup_palette(uint8_t *w)
{
    enum {
        BASE = 0x2000,
        LIVE = 0x2200,
        PACKET = 0x20,
        COPY_FROM = 0xA0,
        COPY_TO = 0x140,
        TAIL = 0x180,
        END = 0x1A0
    };

    w[BASE] = (uint8_t)SETUP_COLOUR0;
    w[BASE + 1] = (uint8_t)(SETUP_COLOUR0 >> 8);
    memcpy(w + BASE + PACKET, ct_epoch_palette_packet, sizeof ct_epoch_palette_packet);
    memcpy(w + BASE + COPY_TO, w + BASE + COPY_FROM, 64);
    memcpy(w + BASE + TAIL, ct_epoch_palette_tail, sizeof ct_epoch_palette_tail);
    memcpy(w + LIVE, w + BASE, 2);
    memcpy(w + LIVE + PACKET, w + BASE + PACKET, END - PACKET);
}

/* ------------------------------------------------------------- the PPU -- */
static void ppu_write(EpochPpu *p, unsigned reg, unsigned value)
{
    value &= 255;
    if (reg == 0x32) { /* COLDATA */
        for (unsigned k = 0; k < 3; k++) {
            if (value & (0x20u << k)) {
                p->fixed[k] = (uint8_t)(value & 31);
            }
        }
    } else if (reg == 0x0D || reg == 0x0E) { /* BG1 scroll = M7HOFS/M7VOFS */
        int v = signed13(value << 8 | p->latch_m7);
        uint16_t text = (uint16_t)((value << 8 | p->latch_bg) & 0x3FF);
        if (reg == 0x0D) {
            p->hofs = (int16_t)v;
            p->text_h = text;
        } else {
            p->vofs = (int16_t)v;
            p->text_v = text;
        }
        p->latch_m7 = p->latch_bg = (uint8_t)value;
        return;
    } else if (reg >= 0x1B && reg <= 0x20) {
        unsigned word = value << 8 | p->latch_m7;
        p->latch_m7 = (uint8_t)value;
        if (reg <= 0x1E) {
            p->m7[reg - 0x1B] = (int16_t)word;
        } else if (reg == 0x1F) {
            p->centre_x = (int16_t)signed13(word);
        } else {
            p->centre_y = (int16_t)signed13(word);
        }
        return;
    }
    if (reg < PPU_REGISTERS) {
        p->reg[reg] = (uint8_t)value;
    }
}

void epoch_crash_ppu(void *ctx, uint8_t reg, uint8_t value)
{
    (void)ctx;
    ppu_write(&canvas()->ppu, reg, value);
}

/* 36CC: five-byte records (DMAP, BBAD, A1T, A1B) into channels 0.. until $FF. */
static void hdma_setup(EpochPpu *p, const uint8_t *w, unsigned table)
{
    unsigned n = 0;
    while (w[table & 65535] != 0xFF && n < HDMA_CHANNELS) {
        EpochChannel *c = &p->channel[n++];
        c->mode = w[table & 65535];
        c->b = w[(table + 1) & 65535];
        c->table = (uint16_t)bank_load16(w, table + 2);
        c->bank = w[(table + 4) & 65535];
        table += 5;
    }
    p->channels = (uint8_t)n;
}

/* 79D0..79F7: the setup's PPU writes after the first logic pass. */
static void setup_ppu(EpochPpu *p)
{
    static const uint8_t writes[][2] = {
        {0x2C, 0x13}, {0x2E, 0x13}, {0x2D, 0x13}, {0x32, 0xE0}, {0x33, 0x41},
        {0x23, 0x22}, {0x25, 0x22}, {0x07, 0x60}, {0x0B, 0x04},
    };
    for (unsigned i = 0; i < sizeof writes / sizeof writes[0]; i++) {
        ppu_write(p, writes[i][0], writes[i][1]);
    }
}

/* 81C4 (D = $0A00): page A's r1-r4 into M7HOFS, M7VOFS, M7X and M7Y. */
static void hook_81c4(EpochPpu *p, const uint8_t *w)
{
    static const uint8_t regs[4] = {0x0D, 0x0E, 0x1F, 0x20};
    for (unsigned i = 0; i < 4; i++) {
        ppu_write(p, regs[i], w[0x0A02 + i * 2]);
        ppu_write(p, regs[i], w[0x0A03 + i * 2]);
    }
}

/* 7A35 (flight) and 79F8 (dive): their PPU writes and HDMA tables. */
static void hook_phase(EpochPpu *p, const uint8_t *w, unsigned address)
{
    if (address == 0x7A35) {
        ppu_write(p, 0x32, 0xE0);
        ppu_write(p, 0x2D, 0x00);
        ppu_write(p, 0x2E, 0x00);
        ppu_write(p, 0x05, 0x01);
        ppu_write(p, 0x2C, 0x11);
        hdma_setup(p, w, 0x7BB6);
    } else {
        ppu_write(p, 0x05, 0x07);
        ppu_write(p, 0x32, 0xE0);
        hdma_setup(p, w, 0x7B9C);
    }
}

/* ------------------------------------------------------------ the ship -- */
/* $824A: the finished image goes to OBJ tiles 0-31 (1 KiB of its rows) and
   $21 clears. The pixels are built when the frame that shows it is. */
/* The 32 uploaded rows straight into tile order: the DMA takes row strips
   0-7, 16-23, 8-15 and 24-31 as tiles 0-7, 8-15, 16-23 and 24-31. */
static void build_ship(EpochCanvas *c)
{
    static const uint8_t strip_tiles[4] = {0, 2, 1, 3};
    uint16_t offset[SHIP_TILES];
    for (unsigned r = 0; r < SHIP_TILES; r++) {
        offset[r] = (uint16_t)(strip_tiles[r >> 3] * 64 + (r & 7));
    }
    epoch_crash_scale_image(&c->ship_recipe, c->ship_tiles, offset, 8, SHIP_TILES);
}

static void hook_824a(uint8_t *w)
{
    EpochCanvas *c = canvas();
    if (!w[0x21]) {
        return;
    }
    c->ship_recipe = c->pass.recipe;
    c->ship_pending = 1;
    w[0x21] = 0;
    w[0x22] = 0;
}

static int thread_pass(uint8_t *w, const CtRaceIo *io)
{
    /* Entry 0 is the setup's own pass (79CD), which returns at once: $21 is set. */
    enum { SETUP_PASSES = 1 };

    EpochCanvas *c = canvas();
    if (c->passes + SETUP_PASSES >= CT_EPOCH_SCALE_PASSES) {
        CtSeqFault(io, 0x8278, CT_SEQ_FAULT_BUDGET);
        return -1;
    }
    unsigned progress = ct_epoch_scale_progress[SETUP_PASSES + c->passes++];
    return epoch_crash_scale_pass(&c->pass, w, io, progress) < 0 ? -1 : 1;
}

uint16_t epoch_crash_seed16(void *ctx, uint8_t *w, unsigned input, int *carry, unsigned x)
{
    EpochCanvas *c = canvas();
    (void)ctx;
    (void)w;
    (void)input;
    (void)x;
    if (c->draws + 3 > CT_EPOCH_BEAM_DRAW_BYTES) {
        *carry = 0;
        return 0;
    }
    const uint8_t *draw = ct_epoch_beam_draws + c->draws;
    c->draws = (uint16_t)(c->draws + 3);
    *carry = draw[2];
    return (uint16_t)(draw[0] | draw[1] << 8);
}

/* ------------------------------------------------------------- sprites -- */
/* $380B: the 128 entries of the OAM shadow (512 bytes, then the high table).
 */
EPOCH_HOT static void build_oam(EpochCanvas *c)
{
    static const uint8_t priority[4] = {3, 1, 1, 0};
    const uint8_t *oam = c->oam_shadow;
    uint16_t *out = c->oam;
    for (unsigned n = 0; n < 128; n++, out += 4) {
        const uint8_t *s = oam + n * 4;
        unsigned hi = (oam[512 + (n >> 2)] >> ((n & 3) * 2)) & 3, size = (hi & 2) ? 16 : 8;
        int y = s[1];
        if (y >= 224) {
            y -= 256;
        }
        y -= CROP_TOP;
        if (y >= SHOWN_LINES || y + (int)size <= 0) {
            ((alias32 *)out)[0] = 0x200; /* most of the shadow is off screen */
            ((alias32 *)out)[1] = 0;
            continue;
        }
        unsigned attr = s[3], tile = s[2] | ((attr & 1) << 8);
        int x = (int)(s[0] | ((hi & 1) << 8));
        if (x >= 256) {
            x -= 512;
        }
        x -= CROP_X;
        if (x >= 240 || x + (int)size <= 0) {
            ((alias32 *)out)[0] = 0x200;
            ((alias32 *)out)[1] = 0;
            continue;
        }
        out[0] = (uint16_t)(y & 255);
        out[1] = (uint16_t)((x & 511) | ((hi & 2) ? 0x4000 : 0) | ((attr & 0x40) ? 0x1000 : 0) |
                            ((attr & 0x80) ? 0x2000 : 0));
        out[2] = (uint16_t)(gba_obj_tile(tile) | priority[(attr >> 4) & 3] << 10 |
                            ((attr >> 1) & 7) << 12);
        out[3] = 0;
    }
}

/* ------------------------------------------------------------- HDMA -- */
/* How a channel's unit reaches the PPU: the Mode 7 matrix pairs written
   whole, or byte by byte through ppu_write for every other register. */
enum { HDMA_BYTES, HDMA_MATRIX_AB, HDMA_MATRIX_CD };

typedef struct HdmaWalk {
    const uint8_t *table;
    unsigned data, left;
    uint8_t repeat, first, done, writer;
} HdmaWalk;

/* Per transfer mode: the B-bus offsets of one unit (snes_ppu._UNITS). */
typedef struct HdmaUnit {
    uint8_t count, offset[4];
} HdmaUnit;

static const HdmaUnit hdma_units[8] = {
    {1, {0}},          {2, {0, 1}},       {2, {0, 0}}, {4, {0, 0, 1, 1}},
    {4, {0, 1, 2, 3}}, {4, {0, 1, 0, 1}}, {2, {0, 0}}, {4, {0, 0, 1, 1}},
};

/* Mode 3 into $1B or $1D: two write-twice words, so the latch ends on the
   fourth byte and each word is its own two bytes. */
static void hdma_matrix(EpochPpu *p, const uint8_t *w, unsigned data, unsigned first)
{
    const uint8_t *unit = w + (data & 65535);
    if ((data & 65535) > 65532) {
        for (unsigned i = 0; i < 4; i++) {
            ppu_write(p, first + (i >> 1), w[(data + i) & 65535]);
        }
        return;
    }
    p->m7[first - 0x1B] = (int16_t)(unit[0] | unit[1] << 8);
    p->m7[first - 0x1B + 1] = (int16_t)(unit[2] | unit[3] << 8);
    p->latch_m7 = unit[3];
}

static void hdma_line(EpochPpu *p, const uint8_t *w, const EpochChannel *c, HdmaWalk *h)
{
    if (h->done) {
        return;
    }
    if (!h->left) {
        unsigned count = *h->table++;
        if (!count) {
            h->done = 1;
            return;
        }
        h->repeat = (uint8_t)(count & 0x80);
        h->left = (count & 0x7F) ? count & 0x7F : 0x80;
        h->data = (unsigned)h->table[0] | (unsigned)h->table[1] << 8;
        h->table += 2;
        h->first = 1;
    }
    if ((h->first || h->repeat) && h->writer != HDMA_BYTES) {
        hdma_matrix(p, w, h->data, h->writer == HDMA_MATRIX_AB ? 0x1B : 0x1D);
        h->data += 4;
    } else if (h->first || h->repeat) {
        const HdmaUnit *unit = &hdma_units[c->mode & 7];
        for (unsigned i = 0; i < unit->count; i++) {
            ppu_write(p, (c->b + unit->offset[i]) & 0xFF, w[h->data & 65535]);
            h->data++;
        }
    }
    h->first = 0;
    --h->left;
}

/* The per-line fields a register feeds (EpochLine). */
enum {
    FIELD_M7AB = 1,
    FIELD_M7CD = 2,
    FIELD_SCROLL = 4,
    FIELD_MODE = 8,
    FIELD_CGWSEL = 16,
    FIELD_CGADSUB = 32,
    FIELD_WH0 = 64,
    FIELD_WH1 = 128,
    FIELD_FIXED = 256,
    FIELD_LATCHED = 512
};

static unsigned register_field(unsigned reg)
{
    switch (reg) {
    case 0x1B:
    case 0x1C:
        return FIELD_M7AB;
    case 0x1D:
    case 0x1E:
        return FIELD_M7CD;
    case 0x0D:
    case 0x0E:
        return FIELD_SCROLL;
    case 0x1F:
    case 0x20:
        return FIELD_LATCHED;
    case 0x05:
        return FIELD_MODE;
    case 0x30:
        return FIELD_CGWSEL;
    case 0x31:
        return FIELD_CGADSUB;
    case 0x26:
        return FIELD_WH0;
    case 0x27:
        return FIELD_WH1;
    case 0x32:
        return FIELD_FIXED;
    default:
        return 0;
    }
}

/* The fields one channel writes, or 0 when its unit relies on a write-twice
   latch that another channel's bytes could leave (only whole Mode 3 pairs
   into $1B, $1D or $0D are free of that). */
static unsigned channel_fields(const EpochChannel *ch)
{
    const HdmaUnit *unit = &hdma_units[ch->mode & 7];
    unsigned fields = 0;
    for (unsigned i = 0; i < unit->count; i++) {
        fields |= register_field((ch->b + unit->offset[i]) & 0xFF);
    }
    if ((fields & (FIELD_M7AB | FIELD_M7CD | FIELD_SCROLL | FIELD_LATCHED)) &&
        ((ch->mode & 7) != 3 || (ch->b != 0x1B && ch->b != 0x1D && ch->b != 0x0D))) {
        return 0;
    }
    return fields ? fields : FIELD_LATCHED;
}

/* The recorded fields as the PPU stands before HDMA. */
EPOCH_INLINE void line_from_ppu(EpochState *s, const EpochPpu *p)
{
    s->m7[0] = p->m7[0];
    s->m7[1] = p->m7[1];
    s->m7[2] = p->m7[2];
    s->m7[3] = p->m7[3];
    s->hofs = p->hofs;
    s->vofs = p->vofs;
    s->text_h = p->text_h;
    s->text_v = p->text_v;
    s->mode = p->reg[0x05];
    s->cgwsel = p->reg[0x30];
    s->cgadsub = p->reg[0x31];
    s->wh0 = p->reg[0x26];
    s->wh1 = p->reg[0x27];
    s->fixed[0] = p->fixed[0];
    s->fixed[1] = p->fixed[1];
    s->fixed[2] = p->fixed[2];
}

/* One HDMA byte into a channel's line state, as ppu_write would leave the
   recorded fields. channel_fields admits latched registers only as whole
   Mode 3 pairs, so one latch serves both the Mode 7 and the BG scroll pair. */
EPOCH_INLINE void unit_byte(EpochState *s, unsigned *latch, unsigned reg, unsigned value)
{
    unsigned word = value << 8 | *latch;
    switch (reg) {
    case 0x1B:
    case 0x1C:
    case 0x1D:
    case 0x1E:
        s->m7[reg - 0x1B] = (int16_t)word;
        break;
    case 0x0D:
        s->hofs = (int16_t)signed13(word);
        s->text_h = (uint16_t)(word & 0x3FF);
        break;
    case 0x0E:
        s->vofs = (int16_t)signed13(word);
        s->text_v = (uint16_t)(word & 0x3FF);
        break;
    case 0x05:
        s->mode = (uint8_t)value;
        break;
    case 0x30:
        s->cgwsel = (uint8_t)value;
        break;
    case 0x31:
        s->cgadsub = (uint8_t)value;
        break;
    case 0x26:
        s->wh0 = (uint8_t)value;
        break;
    case 0x27:
        s->wh1 = (uint8_t)value;
        break;
    case 0x32:
        for (unsigned k = 0; k < 3; k++) {
            if (value & (0x20u << k)) {
                s->fixed[k] = (uint8_t)(value & 31);
            }
        }
        break;
    default:
        break;
    }
    *latch = value;
}

/* One channel's table through all source lines. Each value holds from the
   line it is written until its next write, so only this channel's fields of
   the shown lines are stored. */

/* Mode 3 into $1B, $1D or $0D: two write-twice words, each its own two
   bytes (channel_fields admits latched registers only this way). */
EPOCH_INLINE void unit_pair(EpochState *s, unsigned b, unsigned first, unsigned second)
{
    if (b == 0x0D) {
        s->hofs = (int16_t)signed13(first);
        s->text_h = (uint16_t)(first & 0x3FF);
        s->vofs = (int16_t)signed13(second);
        s->text_v = (uint16_t)(second & 0x3FF);
    } else {
        s->m7[b - 0x1B] = (int16_t)first;
        s->m7[b - 0x1B + 1] = (int16_t)second;
    }
}

EPOCH_INLINE unsigned word_at(const uint8_t *w, unsigned address)
{
    return w[address & 65535] | (unsigned)w[(address + 1) & 65535] << 8;
}

/* A channel's registers as EpochLine words, only the bytes it owns. */
typedef struct ChannelValue {
    uint32_t scroll, text, math, colour;
} ChannelValue;

EPOCH_INLINE void channel_value(ChannelValue *v, const EpochState *s, uint32_t math_mask,
                                uint32_t colour_mask)
{
    v->scroll = pack16(s->hofs, s->vofs);
    v->text = pack16(s->text_h, s->text_v);
    v->math =
        (s->cgwsel | (uint32_t)s->cgadsub << 8 | (uint32_t)s->wh0 << 16 | (uint32_t)s->wh1 << 24) &
        math_mask;
    v->colour = (s->fixed[0] | (uint32_t)s->fixed[1] << 8 | (uint32_t)s->fixed[2] << 16 |
                 (uint32_t)s->mode << 24) &
                colour_mask;
}

EPOCH_INLINE uint32_t math_bytes(unsigned fields)
{
    return ((fields & FIELD_CGWSEL) ? 0xFFu : 0) | ((fields & FIELD_CGADSUB) ? 0xFF00u : 0) |
           ((fields & FIELD_WH0) ? 0xFF0000u : 0) | ((fields & FIELD_WH1) ? 0xFF000000u : 0);
}

EPOCH_INLINE uint32_t colour_bytes(unsigned fields)
{
    return ((fields & FIELD_FIXED) ? 0xFFFFFFu : 0) | ((fields & FIELD_MODE) ? 0xFF000000u : 0);
}

/* Record a channel's new value at shown line g, and what it means for the
   cockpit band's top (the first line out of Mode 7) and for folding the
   colour math into the palette (every line's math as line 0's). */
EPOCH_HOT static void change_line(EpochCanvas *c, unsigned g, const ChannelValue *v,
                                  const ChannelValue *line0, unsigned fields, uint32_t math_mask,
                                  uint32_t colour_mask)
{
    EpochChange *r = &c->change[g];
    if (r->frame != c->change_frame) {
        r->frame = c->change_frame;
        r->kinds = 0;
        r->math_mask = r->colour_mask = 0;
    }
    if (fields & FIELD_SCROLL) {
        r->kinds |= CHANGE_SCROLL;
        r->scroll = v->scroll;
        r->text = v->text;
    }
    if (math_mask) {
        r->kinds |= CHANGE_MATH;
        r->math_mask |= math_mask;
        r->math = (r->math & ~math_mask) | v->math;
    }
    if (colour_mask) {
        r->kinds |= CHANGE_COLOUR;
        r->colour_mask |= colour_mask;
        r->colour = (r->colour & ~colour_mask) | v->colour;
    }
    if ((colour_mask & 0xFF000000u) && c->top == SHOWN_LINES && ((v->colour >> 24) & 7) != 7) {
        c->top = (uint8_t)g;
    }
    if (g && ((v->math & math_mask & 2) || ((v->math ^ line0->math) & math_mask & 0xFF00u) ||
              ((v->colour ^ line0->colour) & colour_mask & 0xFFFFFFu))) {
        c->fold_broken = 1;
    }
}

/* One channel's table through source lines 0..211. A value holds from the
   line it is written until the channel's next write, so only the lines
   where it changes are recorded, the first shown line always. */
EPOCH_HOT static void walk_channel(EpochCanvas *c, const uint8_t *w, const EpochChannel *ch,
                                   unsigned fields, const EpochState *start)
{
    enum { WALK_LINES = CROP_TOP + SHOWN_LINES + 1, FIRST_SHOWN = CROP_TOP + 1 };

    const HdmaUnit *unit = &hdma_units[ch->mode & 7];
    unsigned bytes = unit->count, reg[4], latch = 0, at = ch->table, y = 0, recorded = 0;
    int pairs = (ch->mode & 7) == 3 && ch->b == 0x0D;
    uint32_t math_mask = math_bytes(fields), colour_mask = colour_bytes(fields);
    EpochState s = *start;
    ChannelValue value, last = {0, 0, 0, 0}, line0 = {0, 0, 0, 0};
    for (unsigned i = 0; i < bytes; i++) {
        reg[i] = (ch->b + unit->offset[i]) & 0xFF;
    }
    while (y < WALK_LINES) {
        unsigned count = w[at & 65535];
        if (!count) {
            break;
        }
        unsigned repeat = count & 0x80, lines = (count & 0x7F) ? count & 0x7F : 0x80;
        unsigned data = w[(at + 1) & 65535] | (unsigned)w[(at + 2) & 65535] << 8;
        at += 3;
        if (lines > WALK_LINES - y) {
            lines = WALK_LINES - y;
        }
        if (repeat && fields == FIELD_FIXED && bytes == 1) {
            /* One COLDATA byte a line, the sky's gradient: only the colour moves. */
            uint32_t colour = s.fixed[0] | (uint32_t)s.fixed[1] << 8 | (uint32_t)s.fixed[2] << 16;
            for (unsigned line = y; line < y + lines; line++) {
                unsigned v = w[data++ & 65535], part = v & 31;
                if (v & 0x20) {
                    colour = (colour & ~0xFFu) | part;
                }
                if (v & 0x40) {
                    colour = (colour & ~0xFF00u) | part << 8;
                }
                if (v & 0x80) {
                    colour = (colour & ~0xFF0000u) | part << 16;
                }
                if (line < FIRST_SHOWN || (recorded && colour == last.colour)) {
                    continue;
                }
                EpochChange *r = &c->change[line - FIRST_SHOWN];
                if (r->frame != c->change_frame) {
                    r->frame = c->change_frame;
                    r->kinds = 0;
                    r->math_mask = r->colour_mask = 0;
                }
                r->kinds |= CHANGE_COLOUR;
                r->colour_mask |= 0xFFFFFFu;
                r->colour = (r->colour & 0xFF000000u) | colour;
                if (!recorded) {
                    line0.colour = colour;
                } else if (colour != line0.colour) {
                    c->fold_broken = 1;
                }
                last.colour = colour;
                recorded = 1;
            }
            s.fixed[0] = (uint8_t)colour;
            s.fixed[1] = (uint8_t)(colour >> 8);
            s.fixed[2] = (uint8_t)(colour >> 16);
            y += lines;
            continue;
        }
        for (unsigned k = 0; k < lines; k += repeat ? 1 : lines) {
            if (pairs) {
                unit_pair(&s, ch->b, word_at(w, data), word_at(w, data + 2));
            } else {
                for (unsigned i = 0; i < bytes; i++) {
                    unit_byte(&s, &latch, reg[i], w[(data + i) & 65535]);
                }
            }
            data += bytes;
            unsigned last_line = y + k + (repeat ? 1 : lines);
            if (last_line <= FIRST_SHOWN) {
                continue;
            }
            unsigned g = y + k > FIRST_SHOWN ? y + k - FIRST_SHOWN : 0;
            channel_value(&value, &s, math_mask, colour_mask);
            if (recorded && value.scroll == last.scroll && value.text == last.text &&
                value.math == last.math && value.colour == last.colour) {
                continue;
            }
            if (!recorded) {
                line0 = value;
            }
            change_line(c, g, &value, &line0, fields, math_mask, colour_mask);
            last = value;
            recorded = 1;
        }
        y += lines;
    }
    if (!recorded) {
        channel_value(&value, &s, math_mask, colour_mask);
        change_line(c, 0, &value, &value, fields, math_mask, colour_mask);
    }
}

/* One Mode 7 pair unit at `address`: two write-twice words, as a matrix word. */
EPOCH_INLINE uint32_t matrix_unit(const uint8_t *w, unsigned address)
{
    return word_at(w, address) | (uint32_t)word_at(w, address + 2) << 16;
}

/* A Mode 7 pair channel ($1B or $1D, Mode 3) into the matrix words of every
   shown line. */
EPOCH_HOT static void walk_matrix(EpochCanvas *c, const uint8_t *w, const EpochChannel *ch,
                                  uint32_t *out)
{
    enum { WALK_LINES = CROP_TOP + SHOWN_LINES + 1, FIRST_SHOWN = CROP_TOP + 1 };

    unsigned at = ch->table, y = 0;
    uint32_t word = ch->b == 0x1B ? c->start.ab : c->start.cd;
    while (y < WALK_LINES) {
        unsigned count = w[at & 65535];
        if (!count) {
            break;
        }
        unsigned repeat = count & 0x80, lines = (count & 0x7F) ? count & 0x7F : 0x80;
        unsigned data = w[(at + 1) & 65535] | (unsigned)w[(at + 2) & 65535] << 8;
        at += 3;
        if (lines > WALK_LINES - y) {
            lines = WALK_LINES - y;
        }
        unsigned g = y, end = y + lines;
        if (!repeat) {
            word = matrix_unit(w, data);
        } else if (g < FIRST_SHOWN) {
            /* Lines above the view: only the last one's unit stays. */
            unsigned above = (end < FIRST_SHOWN ? end : FIRST_SHOWN) - g;
            data += 4 * (above - 1);
            word = matrix_unit(w, data);
            data += 4;
            g += above;
        }
        if (repeat && g < end && !(data & 1) && (data & 65535) + 4 * (end - g) <= 65536) {
            /* A unit per line, halfword aligned: the tables $357B writes. */
            const alias16 *unit = (const alias16 *)(w + (data & 65535));
            for (; g < end; g++, unit += 2) {
                word = unit[0] | (uint32_t)unit[1] << 16;
                out[g - FIRST_SHOWN] = word;
            }
        }
        for (; g < end; g++) {
            if (repeat) {
                word = matrix_unit(w, data);
                data += 4;
            }
            if (g >= FIRST_SHOWN) {
                out[g - FIRST_SHOWN] = word;
            }
        }
        y = end;
    }
    for (y = y > FIRST_SHOWN ? y : FIRST_SHOWN; y < WALK_LINES; y++) {
        out[y - FIRST_SHOWN] = word;
    }
}

/* Every source line 0..211 in order, all channels at once, when they share a
   register; record where the shown lines' registers change. Writes go to a
   copy of the PPU state. */
static void walk_by_line(EpochCanvas *c, const uint8_t *w)
{
    enum {
        ALL_FIELDS = FIELD_SCROLL | FIELD_MODE | FIELD_CGWSEL | FIELD_CGADSUB | FIELD_WH0 |
        FIELD_WH1 | FIELD_FIXED
    };

    EpochPpu p = c->ppu;
    HdmaWalk walk[HDMA_CHANNELS];
    ChannelValue value, last = {0, 0, 0, 0}, line0 = {0, 0, 0, 0};
    unsigned enabled = w[0x38C];
    for (unsigned n = 0; n < p.channels; n++) {
        memset(&walk[n], 0, sizeof walk[n]);
        walk[n].table = w + p.channel[n].table;
        walk[n].done =
            !((enabled >> n) & 1) || p.channel[n].bank != 0x7E || !(p.channel[n].mode & 0x40);
        if ((p.channel[n].mode & 7) == 3 && (p.channel[n].b == 0x1B || p.channel[n].b == 0x1D)) {
            walk[n].writer = p.channel[n].b == 0x1B ? HDMA_MATRIX_AB : HDMA_MATRIX_CD;
        }
    }
    for (unsigned y = 0; y <= CROP_TOP + SHOWN_LINES; y++) {
        for (unsigned n = 0; n < p.channels; n++) {
            hdma_line(&p, w, &p.channel[n], &walk[n]);
        }
        if (y < CROP_TOP + 1) {
            continue;
        }
        unsigned g = y - CROP_TOP - 1;
        EpochState s;
        line_from_ppu(&s, &p);
        c->line_ab[g] = pack16(s.m7[0], s.m7[1]);
        c->line_cd[g] = pack16(s.m7[2], s.m7[3]);
        channel_value(&value, &s, 0xFFFFFFFFu, 0xFFFFFFFFu);
        if (!g) {
            line0 = value;
        }
        if (!g || value.scroll != last.scroll || value.text != last.text ||
            value.math != last.math || value.colour != last.colour) {
            change_line(c, g, &value, &line0, ALL_FIELDS, 0xFFFFFFFFu, 0xFFFFFFFFu);
            last = value;
        }
    }
}

/* Every source line 0..211; record those shown (source+1, as the converter
   reads them). Channels that write disjoint fields are walked one at a time;
   otherwise all of them line by line, in channel order. */
static void walk_lines(const uint8_t *w)
{
    EpochCanvas *c = canvas();
    const EpochPpu *p = &c->ppu;
    unsigned enabled = w[0x38C], used = 0, fields[HDMA_CHANNELS];
    EpochState start;
    line_from_ppu(&start, p);
    c->start.ab = pack16(start.m7[0], start.m7[1]);
    c->start.cd = pack16(start.m7[2], start.m7[3]);
    c->start.scroll = pack16(start.hofs, start.vofs);
    c->start.text = pack16(start.text_h, start.text_v);
    c->start.math = start.cgwsel | (uint32_t)start.cgadsub << 8 | (uint32_t)start.wh0 << 16 |
                    (uint32_t)start.wh1 << 24;
    c->start.colour = start.fixed[0] | (uint32_t)start.fixed[1] << 8 |
                      (uint32_t)start.fixed[2] << 16 | (uint32_t)start.mode << 24;
    if (!++c->change_frame) {
        for (unsigned g = 0; g < SHOWN_LINES; g++) {
            c->change[g].frame = 0;
        }
        c->change_frame = 1;
    }
    c->fold_broken = 0;
    int by_line = 0;
    for (unsigned n = 0; n < p->channels; n++) {
        const EpochChannel *ch = &p->channel[n];
        fields[n] = 0;
        if (!((enabled >> n) & 1) || ch->bank != 0x7E || !(ch->mode & 0x40)) {
            continue;
        }
        fields[n] = channel_fields(ch);
        by_line |= !fields[n] || (fields[n] & used & ~FIELD_LATCHED);
        used |= fields[n];
    }
    if (by_line) {
        c->top = SHOWN_LINES;
        walk_by_line(c, w);
        c->matrix_key[0] = c->matrix_key[1] = 0;
    } else {
        c->top = (used & FIELD_MODE) || (start.mode & 7) == 7 ? SHOWN_LINES : 0;
        uint32_t matrix_key[2] = {0, 0};
        for (unsigned n = 0; n < p->channels; n++) {
            const EpochChannel *ch = &p->channel[n];
            if (fields[n] == FIELD_M7AB || fields[n] == FIELD_M7CD) {
                /* Only the matrix routine writes these tables; it reports each run. */
                unsigned pair = fields[n] == FIELD_M7CD;
                matrix_key[pair] = 0x80000000u | (uint32_t)ch->table << 8 | ch->mode;
                if (c->matrix_dirty || c->matrix_key[pair] != matrix_key[pair]) {
                    walk_matrix(c, w, ch, pair ? c->line_cd : c->line_ab);
                }
            } else if (fields[n] & ~FIELD_LATCHED) {
                walk_channel(c, w, ch, fields[n], &start);
            }
        }
        for (unsigned pair = 0; pair < 2; pair++) {
            if (!matrix_key[pair]) {
                uint32_t *out = pair ? c->line_cd : c->line_ab,
                         word = pair ? c->start.cd : c->start.ab;
                for (unsigned g = 0; g < SHOWN_LINES; g++) {
                    out[g] = word;
                }
            }
        }
        c->matrix_key[0] = matrix_key[0];
        c->matrix_key[1] = matrix_key[1];
    }
    c->matrix_dirty = 0;
    /* Line 0's registers: the palette folds its colour math. */
    c->first = c->start;
    const EpochChange *r = &c->change[0];
    if (r->frame == c->change_frame) {
        if (r->kinds & CHANGE_SCROLL) {
            c->first.scroll = r->scroll;
            c->first.text = r->text;
        }
        c->first.math = (c->first.math & ~r->math_mask) | (r->math & r->math_mask);
        c->first.colour = (c->first.colour & ~r->colour_mask) | (r->colour & r->colour_mask);
    }
}

/* ------------------------------------------------- line conversion -- */
/* The rules of the converter that made the replaced stream
   (tools/snes_frame_converter.py: span, window_masked, line_effects). */

/* Python's round(n / d): halves go to the even neighbour. */
static unsigned round_even(unsigned n, unsigned d)
{
    unsigned q = n / d, r = n % d;
    if (2 * r > d || (2 * r == d && (q & 1))) {
        ++q;
    }
    return q;
}

/* window_masked: BG1-4 (0-3), OBJ (4) or the colour window (5). */
EPOCH_INLINE int window_masked(const uint8_t *reg, unsigned layer, int in1, int in2)
{
    unsigned sel = (reg[0x23 + layer / 2] >> ((layer & 1) * 4)) & 15;
    unsigned logic =
        layer < 4 ? (reg[0x2A] >> (layer * 2)) & 3 : (reg[0x2B] >> ((layer - 4) * 2)) & 3;
    int a = in1 != !!(sel & 1), b = in2 != !!(sel & 4);
    if (!(sel & 2)) {
        return (sel & 8) && b;
    }
    if (!(sel & 8)) {
        return a;
    }
    return logic == 0 ? (a || b) : logic == 1 ? (a && b) : logic == 2 ? (a != b) : (a == b);
}

/* span: a GBA WINxH for an inclusive SNES window cropped to the screen. */
EPOCH_INLINE unsigned window_span(int left, int right)
{
    left -= CROP_X;
    right -= CROP_X;
    if (left > right || right < 0 || left >= 240) {
        return 0;
    }
    return (unsigned)(left < 0 ? 0 : left) << 8 | (unsigned)((right > 239 ? 239 : right) + 1);
}

EPOCH_INLINE int window_inside(const int *a, const int *b)
{
    return a[0] > a[1] || (b[0] <= b[1] && b[0] <= a[0] && a[1] <= b[1]);
}

EPOCH_INLINE int larger(int a, int b)
{
    return a > b ? a : b;
}

EPOCH_INLINE int smaller(int a, int b)
{
    return a < b ? a : b;
}

/* Which SNES windows each GBA region stands for, as line_effects picks them. */
EPOCH_INLINE void window_cases(const int *w1, const int *w2, int spans[2][2], int cases[3][2])
{
    memset(cases, 0, 3 * sizeof cases[0]);
    cases[0][0] = cases[0][1] = 1;
    if (window_inside(w1, w2)) {
        spans[0][0] = w1[0];
        spans[0][1] = w1[1];
        spans[1][0] = w2[0];
        spans[1][1] = w2[1];
        cases[1][1] = 1;
    } else if (window_inside(w2, w1)) {
        spans[0][0] = w2[0];
        spans[0][1] = w2[1];
        spans[1][0] = w1[0];
        spans[1][1] = w1[1];
        cases[1][0] = 1;
    } else if (larger(w1[0], w2[0]) <= smaller(w1[1], w2[1])) {
        int inter[2] = {larger(w1[0], w2[0]), smaller(w1[1], w2[1])};
        int unite[2] = {smaller(w1[0], w2[0]), larger(w1[1], w2[1])};
        int use_left = inter[0] - unite[0] >= unite[1] - inter[1];
        int first = use_left ? w1[0] < w2[0] : w1[1] > w2[1];
        spans[0][0] = inter[0];
        spans[0][1] = inter[1];
        spans[1][0] = unite[0];
        spans[1][1] = unite[1];
        cases[1][0] = first;
        cases[1][1] = !first;
    } else {
        spans[0][0] = w1[0];
        spans[0][1] = w1[1];
        spans[1][0] = w2[0];
        spans[1][1] = w2[1];
        cases[0][1] = 0;
        cases[1][1] = 1;
    }
}

/* The windows part of line_effects. This sequence has no sub-screen-only layers. */
static uint32_t window_regions(const EpochPpu *p, unsigned layer_bits, unsigned colour_window,
                               int cases[3][2]);

static void line_windows(EpochCanvas *c, const EpochPpu *p, const EpochLine *line,
                         unsigned layer_bits, EpochEffects *e)
{
    unsigned tmw = p->reg[0x2E], colour_window = (line_cgwsel(line) >> 4) & 3;
    int w1[2] = {(int)line_wh0(line), (int)line_wh1(line)}, w2[2] = {p->reg[0x28], p->reg[0x29]};
    int spans[2][2], cases[3][2];
    if (!((tmw & 0x1F) || colour_window)) {
        return;
    }
    window_cases(w1, w2, spans, cases);
    e->windowed = 0x6000;
    e->windows = window_span(spans[0][0], spans[0][1]) | window_span(spans[1][0], spans[1][1])
                                                             << 16;
    uint32_t key = 0x80000000u | layer_bits << 16 | colour_window << 8 | (uint32_t)cases[0][0] |
                   (uint32_t)cases[0][1] << 1 | (uint32_t)cases[1][0] << 2 |
                   (uint32_t)cases[1][1] << 3 | (uint32_t)cases[2][0] << 4 |
                   (uint32_t)cases[2][1] << 5;
    if (key != c->region_key) {
        c->region_key = key;
        c->region_value = window_regions(p, layer_bits, colour_window, cases);
    }
    e->regions = c->region_value;
}

/* Which layers and the colour math each of the three window regions shows.
   Called only when the regions' cases change, so it stays in the cartridge. */
static uint32_t window_regions(const EpochPpu *p, unsigned layer_bits, unsigned colour_window,
                               int cases[3][2])
{
    unsigned tmw = p->reg[0x2E];
    uint32_t regions = 0;
    for (unsigned k = 0; k < 3; k++) {
        int in1 = cases[k][0], in2 = cases[k][1], inside = window_masked(p->reg, 5, in1, in2);
        int math_off = colour_window == 0   ? 0
                       : colour_window == 1 ? !inside
                       : colour_window == 2 ? inside
                                            : 1;
        unsigned bits = 0;
        if (!((tmw & 1) && window_masked(p->reg, 0, in1, in2))) {
            bits |= layer_bits;
        }
        if (!((tmw & 0x10) && window_masked(p->reg, 4, in1, in2))) {
            bits |= GBA_OBJ;
        }
        if (!math_off) {
            bits |= GBA_EFFECTS;
        }
        regions |= bits << (8 * k);
    }
    return regions;
}

/* line_effects for SNES BG1 shown on the GBA layers `layer_bits`, and OBJ. */
/* The blend part of line_effects: BLDCNT/BLDALPHA and BLDY. */
EPOCH_HOT static void line_blend(EpochCanvas *c, const EpochPpu *p, const EpochLine *line,
                                 unsigned layer_bits, int fold, EpochEffects *e)
{
    unsigned cgwsel = line_cgwsel(line), cgadsub = line_cgadsub(line), ts = p->reg[0x2D];
    unsigned half = (cgadsub & 0x40) ? 2 : 1, sum = line_fixed_sum(line);
    unsigned behind = ((ts & 0x10) && !(cgadsub & 0x10)) ? GBA_OBJ : 0;
    e->bld = e->bldy = 0;
    if ((ts & 1) && !(cgadsub & 1)) {
        behind |= layer_bits;
    }
    if ((cgwsel & 2) && !(cgadsub & 0x80) && behind) {
        unsigned first = (cgadsub & 0x30) | ((cgadsub & 1) ? layer_bits : 0);
        unsigned flash = c->flash[half - 1][sum];
        if (first && flash) {
            e->bld = first | 0x80;
            e->bldy = flash > 16 ? 16 : flash;
        } else if (first) {
            e->bld = first | 0x40 | behind << 8 | (half == 2 ? 0x0808u : 0x1010u) << 16;
        }
    } else if ((!(cgwsel & 2) || !behind) && (cgadsub & 0x3F) && sum && !fold) {
        unsigned first = ((cgadsub & 1) ? layer_bits : 0) | (cgadsub & 0x30);
        unsigned amount = c->amount[half - 1][sum];
        e->bldy = amount > 16 ? 16 : amount;
        if (first && e->bldy) {
            e->bld = first | ((cgadsub & 0x80) ? 0xC0 : 0x80);
        }
    }
}

static void line_effects(EpochCanvas *c, const EpochPpu *p, const EpochLine *line,
                         unsigned layer_bits, int fold, EpochEffects *e)
{
    memset(e, 0, sizeof *e);
    line_blend(c, p, line, layer_bits, fold, e);
    line_windows(c, p, line, layer_bits, e);
}

/* ------------------------------------------------------------ palette -- */
static int differ8(const uint8_t *a, const uint8_t *b)
{
    for (unsigned i = 0; i < 8; i++) {
        if (a[i] != b[i]) {
            return 1;
        }
    }
    return 0;
}

static unsigned colour_math(unsigned colour, const uint8_t *fixed, unsigned cgadsub)
{
    unsigned out = 0;
    for (unsigned k = 0; k < 3; k++) {
        int part = (colour >> (5 * k)) & 31;
        part = (cgadsub & 0x80) ? part - fixed[k] : part + fixed[k];
        part = part < 0 ? 0 : part > 31 ? 31 : part;
        if (cgadsub & 0x40) {
            part >>= 1;
        }
        out |= (unsigned)part << (5 * k);
    }
    return out;
}

static unsigned brightness_scale(unsigned colour, const uint8_t *scale)
{
    return scale[colour & 31] | (unsigned)scale[(colour >> 5) & 31] << 5 |
           (unsigned)scale[(colour >> 10) & 31] << 10;
}

/* palettes(): a uniform fixed-colour math folds into the colours, then the
   INIDISP brightness scales them. GBA OBJ banks 0-7 are SNES colours 128-255. */
/* One CGRAM colour into the BG palette and, from colour 128, the OBJ one. */
static void palette_colour(EpochCanvas *c, unsigned i, int math, const uint8_t *fixed,
                           unsigned cgadsub)
{
    unsigned source = c->cgram[i] & 0x7FFF, colour = source;
    if (math && ((i == 0 && (cgadsub & 0x20)) || (i && (cgadsub & 0x0F)))) {
        colour = colour_math(source, fixed, cgadsub);
    }
    c->palette[i] = (uint16_t)brightness_scale(colour, c->scale);
    if (i >= 128) {
        unsigned obj = source;
        if (math && i >= 192 && (cgadsub & 0x10)) {
            obj = colour_math(source, fixed, cgadsub);
        }
        c->palette[256 + i - 128] = (uint16_t)brightness_scale(obj, c->scale);
    }
}

/* palette_colour for all 256 colours with no math folded in: each colour only
   scaled, and OBJ colours 128-255 the same words as the BG ones. The opening's
   fade changes the brightness every update. */
static void scale_palette(EpochCanvas *c)
{
    const uint8_t *scale = c->scale;
    for (unsigned i = 0; i < 256; i++) {
        unsigned colour = c->cgram[i];
        c->palette[i] = (uint16_t)(scale[colour & 31] | (unsigned)scale[(colour >> 5) & 31] << 5 |
                                   (unsigned)scale[(colour >> 10) & 31] << 10);
    }
    memcpy(&c->palette[256], &c->palette[128], 128 * sizeof c->palette[0]);
}

/* Every colour when the math or brightness changed; otherwise only the
   CGRAM words the capture saw change. */
static int build_palette(EpochCanvas *c, const EpochLine *line, int fold, unsigned brightness)
{
    const uint8_t fixed[3] = {(uint8_t)line_fixed(line, 0), (uint8_t)line_fixed(line, 1),
                              (uint8_t)line_fixed(line, 2)};
    const uint8_t key[8] = {(uint8_t)line_cgadsub(line),
                            (uint8_t)(line_cgwsel(line) & 2),
                            fixed[0],
                            fixed[1],
                            fixed[2],
                            (uint8_t)fold,
                            (uint8_t)brightness,
                            1};
    unsigned cgadsub = line_cgadsub(line);
    int math =
        fold && !(line_cgwsel(line) & 2) && (cgadsub & 0x3F) && (fixed[0] | fixed[1] | fixed[2]);
    if (differ8(key, c->palette_key)) {
        memcpy(c->palette_key, key, sizeof key);
        for (unsigned v = 0; v < 32; v++) {
            c->scale[v] = (uint8_t)((v * brightness + 7) / 15);
        }
        if (math) {
            for (unsigned i = 0; i < 256; i++) {
                palette_colour(c, i, math, fixed, cgadsub);
            }
        } else {
            scale_palette(c);
        }
    } else if (c->cgram_dirty) {
        for (unsigned group = 0; group < 4; group++) {
            for (uint32_t bits = c->cgram_changed[group]; bits; bits &= bits - 1) {
                unsigned word = group * 32 + (unsigned)__builtin_ctz(bits);
                palette_colour(c, word * 2, math, fixed, cgadsub);
                palette_colour(c, word * 2 + 1, math, fixed, cgadsub);
            }
        }
    } else {
        return 0;
    }
    c->cgram_dirty = 0;
    c->cgram_changed[0] = c->cgram_changed[1] = c->cgram_changed[2] = c->cgram_changed[3] = 0;
    return 1;
}

/* ------------------------------------------------------------- raster -- */
static void black_raster(uint32_t *row0)
{
    memset(row0, 0, VIDEO_RASTER_WORDS * sizeof(*row0));
    row0[ROW_DISPSTAT] = DISPSTAT_VBLANK_IRQ;
    row0[ROW_BG2_PAPB] = row0[ROW_BG3_PAPB] = 0x0100;
    row0[ROW_BG2_PCPD] = row0[ROW_BG3_PCPD] = 0x01000000;
    row0[ROW_WINV] = 0x00A000A0;
    row0[ROW_BLD] = 0x00E0;
    row0[ROW_BLDY] = 16;
    g_video.raster = row0;
    g_video.raster_lines = row0 + VIDEO_RASTER_WORDS;
    g_video.raster_first = g_video.raster_width = 0;
}

/* The Mode 7 reference point of one line, as the converter computes it. */
/* What line_effects reads of a line: the blend depends on the fixed colour
   only through its sum. */
EPOCH_INLINE uint32_t effects_key(const EpochLine *l, unsigned cockpit)
{
    return 0x80000000u | (uint32_t)cockpit << 24 | (uint32_t)line_fixed_sum(l) << 16 |
           (l->math & 0xFFFF);
}

/* Row 0 holds every register; rows 1-159 the words RASTER_FIRST.. that HBlank DMA writes. */
EPOCH_INLINE uint32_t *line_row(uint32_t *row0, unsigned g)
{
    return g ? row0 + VIDEO_RASTER_WORDS + (g - 1) * RASTER_WIDTH - RASTER_FIRST : row0;
}

static void frame_registers(uint32_t *row0, const EpochPpu *p)
{
    unsigned tm = p->reg[0x2C];
    memset(row0, 0, VIDEO_RASTER_WORDS * sizeof(*row0));
    row0[ROW_DISPCNT] = 1 | ((tm & 1) ? 0x400 : 0) | ((tm & 0x10) ? 0x1000 : 0);
    row0[ROW_DISPSTAT] = DISPSTAT_VBLANK_IRQ;
    row0[ROW_BGCNT01] = (TEXT_HIGH_SCREEN << 8) | (uint32_t)(2 | TEXT_LOW_SCREEN << 8) << 16;
    row0[ROW_BGCNT23] =
        2 | AFFINE_CHAR << 2 | AFFINE_SCREEN << 8 | 3u << 14 | ((p->reg[0x1A] & 0x80) ? 0 : 0x2000);
}

/* The window and blend words of one run of rows: WINH, WINV, WININ/OUT,
   BLDCNT/BLDALPHA, BLDY. */
enum { RUN_WINH, RUN_WINV, RUN_WINIO, RUN_BLD, RUN_BLDY, RUN_WORDS };

/* Rows g0..g1-1 above the cockpit band: BG2's reference point moves one
   source line a row, the run's window and blend words stay. */
EPOCH_HOT static void raster_sky(uint32_t *row0, const uint32_t *ab, const uint32_t *cd,
                                 unsigned g0, unsigned g1, int dx, int dy, int centre_x,
                                 int centre_y, const uint32_t *words)
{
    for (unsigned g = g0; g < g1; g++, dy++) {
        uint32_t *row = line_row(row0, g);
        uint32_t m = ab[g], n = cd[g];
        int a = (int16_t)m, b = (int16_t)(m >> 16), c = (int16_t)n, d = (int16_t)(n >> 16);
        row[ROW_BG2_PAPB] = m;
        row[ROW_BG2_PCPD] = n;
        row[ROW_BG2_X] = (uint32_t)(a * dx + b * dy + centre_x * 256) & 0x0FFFFFFF;
        row[ROW_BG2_Y] = (uint32_t)(c * dx + d * dy + centre_y * 256) & 0x0FFFFFFF;
        row[ROW_WINH] = words[RUN_WINH];
        row[ROW_WINV] = words[RUN_WINV];
        row[ROW_WINIO] = words[RUN_WINIO];
        row[ROW_BLD] = words[RUN_BLD];
        row[ROW_BLDY] = words[RUN_BLDY];
    }
}

/* Cockpit band rows: WIN1 hides BG2 there, so only the window and blend words. */
EPOCH_HOT static void raster_band(uint32_t *row0, unsigned g0, unsigned g1, const uint32_t *words)
{
    for (unsigned g = g0; g < g1; g++) {
        uint32_t *row = line_row(row0, g);
        row[ROW_WINH] = words[RUN_WINH];
        row[ROW_WINV] = words[RUN_WINV];
        row[ROW_WINIO] = words[RUN_WINIO];
        row[ROW_BLD] = words[RUN_BLD];
        row[ROW_BLDY] = words[RUN_BLDY];
    }
}

/* One run of rows that share their window and blend words and their scroll:
   above the band with BG2's reference points, in the band without, where
   rows that already hold the band's words are left alone. */
typedef struct EpochRun {
    unsigned first;
    uint32_t words[RUN_WORDS], scroll;
} EpochRun;

typedef struct EpochBand {
    const uint32_t *held;
    uint32_t words[4];
    int held_valid, same, seen;
} EpochBand;

EPOCH_HOT static void raster_run(EpochCanvas *c, uint32_t *row0, const EpochRun *run, unsigned end,
                                 unsigned top, EpochBand *band)
{
    const EpochPpu *p = &c->ppu;
    const uint32_t *w = run->words;
    if (run->first >= end) {
        return;
    }
    if (run->first < top) {
        int dx = CROP_X + (int16_t)run->scroll - p->centre_x;
        int dy = (int)(CROP_TOP + 1 + run->first) + (int16_t)(run->scroll >> 16) - p->centre_y;
        raster_sky(row0, c->line_ab, c->line_cd, run->first, end, dx, dy, p->centre_x, p->centre_y,
                   w);
        return;
    }
    if (!band->seen) {
        band->seen = 1;
        band->words[0] = w[RUN_WINH];
        band->words[1] = w[RUN_WINIO];
        band->words[2] = w[RUN_BLD];
        band->words[3] = w[RUN_BLDY];
    } else if (w[RUN_WINH] != band->words[0] || w[RUN_WINIO] != band->words[1] ||
               w[RUN_BLD] != band->words[2] || w[RUN_BLDY] != band->words[3]) {
        band->same = 0;
    }
    if (!(band->held_valid && w[RUN_WINH] == band->held[0] && w[RUN_WINIO] == band->held[1] &&
          w[RUN_BLD] == band->held[2] && w[RUN_BLDY] == band->held[3])) {
        raster_band(row0, run->first, end, w);
    }
}

/* Lines change only where a change record or the band's top is; a run of
   rows goes on across change lines that leave its words and scroll alone. */
EPOCH_HOT static void build_raster(EpochCanvas *c, int fold)
{
    const EpochPpu *p = &c->ppu;
    const unsigned top = c->top, frame = c->change_frame;
    uint32_t *row0 = c->raster[c->page ^= 1];
    EpochEffects e;
    EpochLine registers = c->start;
    frame_registers(row0, p);
    const int centre_x = p->centre_x, centre_y = p->centre_y;
    const unsigned page = c->page;
    EpochBand band = {
        c->band_words[page], {0, 0, 0, 0}, c->band_held[page] && c->band_top[page] == top, 1, 0};
    EpochRun run = {0, {0, 0, 0, 0, 0}, 0};
    uint32_t words[RUN_WORDS];
    int run_open = 0;
    uint32_t last_effects = 0, last_setting = 0;
    const uint32_t extra = p->reg[0x2D] | (uint32_t)fold << 8;
    EpochBlendCache *cache = &c->blend[0];
    words[RUN_WINV] = top < SHOWN_LINES ? 0x00A0u | (top << 8 | SHOWN_LINES) << 16 : 0x00A000A0u;
    c->region_key = 0;
    for (unsigned g = 0, next; g < SHOWN_LINES; g = next) {
        const EpochLine *l = &registers;
        unsigned cockpit = g >= top;
        unsigned layer_bits = cockpit ? GBA_BG0 | GBA_BG1 : GBA_BG2;
        uint32_t previous_math = registers.math;
        const EpochChange *r = &c->change[g];
        unsigned kinds = r->frame == frame ? r->kinds : 0;
        if (kinds & CHANGE_SCROLL) {
            registers.scroll = r->scroll;
            registers.text = r->text;
        }
        if (kinds & CHANGE_MATH) {
            registers.math = (registers.math & ~r->math_mask) | (r->math & r->math_mask);
        }
        if (kinds & CHANGE_COLOUR) {
            registers.colour = (registers.colour & ~r->colour_mask) | (r->colour & r->colour_mask);
        }
        if (g == top) {
            /* The band keeps one BG1 scroll; text scroll as the converter sets it. */
            unsigned tm = p->reg[0x2C];
            row0[ROW_DISPCNT] |= ((tm & 1) ? 0x300 : 0) | 0x4000;
            row0[ROW_BG0_SCROLL] = row0[ROW_BG1_SCROLL] =
                ((CROP_X + (registers.text & 0xFFFF)) & 0x1FF) |
                (uint32_t)((CROP_TOP + 1 + (registers.text >> 16)) & 0x1FF) << 16;
        }
        /* A COLDATA gradient moves only the blend; the windows wait for
           their own registers or a new colour-math setting. */
        uint32_t key = effects_key(l, cockpit), setting = key & 0xFF00FFFFu;
        int windows = 0;
        if (setting != last_setting) {
            line_effects(c, p, l, layer_bits, fold, &e);
            cache = &c->blend[cockpit];
            if (cache->setting != setting || cache->extra != extra) {
                cache->setting = setting;
                cache->extra = extra;
                memset(cache->known, 0, sizeof cache->known);
            }
            last_setting = setting;
            last_effects = key;
            windows = 1;
        } else {
            if (key != last_effects) {
                unsigned sum = (key >> 16) & 0xFF;
                if (cache->known[sum]) {
                    e.bld = cache->bld[sum];
                    e.bldy = cache->bldy[sum];
                } else {
                    line_blend(c, p, l, layer_bits, fold, &e);
                    cache->bld[sum] = e.bld;
                    cache->bldy[sum] = (uint8_t)e.bldy;
                    cache->known[sum] = 1;
                }
                last_effects = key;
            }
            if ((registers.math ^ previous_math) >> 16) {
                line_windows(c, p, l, layer_bits, &e);
                windows = 1;
            }
        }
        if (windows && top < SHOWN_LINES) {
            /* WIN1 holds the cockpit band, where only the cockpit shows. */
            e.windows = 0x00F0u << 16;
            e.regions = (GBA_BG2 | GBA_OBJ | GBA_EFFECTS) << 0 |
                        (GBA_BG0 | GBA_BG1 | GBA_OBJ) << 8 |
                        (uint32_t)(GBA_BG2 | GBA_OBJ | GBA_EFFECTS) << 16;
        }
        if (!g) {
            row0[ROW_DISPCNT] |= e.windowed;
        }
        words[RUN_WINH] = e.windows;
        words[RUN_WINIO] = e.regions;
        words[RUN_BLD] = e.bld;
        words[RUN_BLDY] = e.bldy;
        for (next = g + 1; next < SHOWN_LINES && next != top && c->change[next].frame != frame;
             next++) {}
        if (!g) {
            /* Row 0 is the frame's register row, cleared each frame. */
            run.first = 0;
            memcpy(run.words, words, sizeof words);
            run.scroll = registers.scroll;
            raster_sky(row0, c->line_ab, c->line_cd, 0, 1,
                       CROP_X + (int16_t)registers.scroll - centre_x,
                       CROP_TOP + 1 + (int16_t)(registers.scroll >> 16) - centre_y, centre_x,
                       centre_y, words);
        }
        if (run_open && g != top && registers.scroll == run.scroll &&
            words[RUN_WINH] == run.words[RUN_WINH] && words[RUN_WINIO] == run.words[RUN_WINIO] &&
            words[RUN_BLD] == run.words[RUN_BLD] && words[RUN_BLDY] == run.words[RUN_BLDY]) {
            continue;
        }
        if (run_open) {
            raster_run(c, row0, &run, g, top, &band);
        }
        run.first = g ? g : 1;
        memcpy(run.words, words, sizeof words);
        run.scroll = registers.scroll;
        run_open = 1;
    }
    if (run_open) {
        raster_run(c, row0, &run, SHOWN_LINES, top, &band);
    }
    c->band_held[page] = top > 0 && top < SHOWN_LINES && band.same;
    c->band_top[page] = top;
    memcpy(c->band_words[page], band.words, sizeof band.words);
    row0[ROW_BG3_PAPB] = 0x0100;
    row0[ROW_BG3_PCPD] = 0x01000000;
    /* HBlank DMA also reads a row after the last shown line. */
    memcpy(line_row(row0, SHOWN_LINES) + RASTER_FIRST,
           line_row(row0, SHOWN_LINES - 1) + RASTER_FIRST, RASTER_WIDTH * sizeof(*row0));
    g_video.raster = row0;
    g_video.raster_lines = row0 + VIDEO_RASTER_WORDS;
    g_video.raster_first = RASTER_FIRST;
    g_video.raster_width = RASTER_WIDTH;
}

/* --------------------------------------------------------- entry points -- */
/* The shown frame's CGRAM against the last one, two colours a word. */
static void capture_cgram(EpochCanvas *c)
{
    const alias32 *source = (const alias32 *)c->cgram_shadow;
    alias32 *cgram = (alias32 *)c->cgram;
    for (unsigned i = 0; i < 128; i++) {
        uint32_t colours = source[i];
        if (colours != cgram[i]) {
            cgram[i] = colours;
            c->cgram_changed[i >> 5] |= 1u << (i & 31);
            c->cgram_dirty = 1;
        }
    }
}

static int hook_visual(EpochCanvas *c, uint8_t *w, unsigned address)
{
    switch (address) {
    case 0x380B:
        memcpy(c->oam_shadow, w + 0x700, sizeof c->oam_shadow);
        c->oam_dirty = 1;
        return 1;
    case 0x81C4:
        hook_81c4(&c->ppu, w);
        return 1;
    case 0x824A:
        hook_824a(w);
        return 1;
    case 0x7A35:
    case 0x79F8:
        hook_phase(&c->ppu, w, address);
        return 1;
    case 0x3843:
    case 0x7F58:
        return 1;
    default:
        return -1;
    }
}

void epoch_crash_begin(void)
{
    EpochCanvas *c = canvas();
    memset(c, 0, sizeof(EpochCanvas));
    for (unsigned page = 0; page < 2; page++) {
        for (unsigned g = 1; g <= SHOWN_LINES; g++) {
            uint32_t *row = line_row(c->raster[page], g);
            row[ROW_BG3_PAPB] = 0x0100;
            row[ROW_BG3_PCPD] = 0x01000000;
        }
    }
    for (unsigned half = 1; half <= 2; half++) {
        for (unsigned sum = 0; sum < FIXED_SUMS; sum++) {
            c->flash[half - 1][sum] = (uint8_t)round_even(sum * 16, 3 * half * 31);
            c->amount[half - 1][sum] = (uint8_t)round_even(sum, 3 * half);
        }
    }
}

int epoch_crash_visual(CtSequenceDisplay *d, uint8_t *w, const CtRaceIo *io, unsigned kind,
                       unsigned address, unsigned slot)
{
    EpochCanvas *c = canvas();
    (void)d;
    (void)slot;
    switch (kind) {
    case CT_EPOCH_SETUP_A:
        setup_palette(w);
        upload_art();
        return 1;
    case CT_EPOCH_SETUP_B:
        setup_ppu(&c->ppu);
        return 1;
    case CT_EPOCH_THREAD:
        return thread_pass(w, io);
    case CT_EPOCH_MATRIX:
        c->matrix_dirty = 1; /* the tables at $F100.. were rewritten */
        return 1;
    case CT_EPOCH_WINDOW:
        c->ppu.channel[0].table = (uint16_t)address; /* 7C28 STA $004302 */
        return 1;
    case CT_SEQ_VISUAL_CGRAM:
        if (d->catching_up) {
            return 1; /* a later tick's NMI is the one shown */
        }
        memcpy(c->cgram_shadow, w + 0x2200, sizeof c->cgram_shadow);
        c->cgram_pending = 1;
        return 1;
    case CT_EPOCH_HOOK:
        if (address == 0x380B && d->catching_up) {
            return 1; /* a later tick's OAM is the one shown */
        }
        return hook_visual(c, w, address);
    default:
        return -1;
    }
}

static void queue_obj_tiles(const uint32_t *tiles, unsigned first, unsigned count)
{
    while (count) {
        unsigned run = 16 - (first & 15);
        if (run > count) {
            run = count;
        }
        platform_queue_copy(tiles, (volatile void *)(0x06010000u + gba_obj_tile(first) * 32u),
                            run * 8);
        first += run;
        tiles += run * 8;
        count -= run;
    }
}

void epoch_crash_render(CtSequenceDisplay *d, const uint8_t *w)
{
    EpochCanvas *c = canvas();
    if (!c->assets) {
        return;
    }
    if (c->oam_dirty) {
        build_oam(c);
        platform_queue_copy(c->oam, (volatile void *)0x07000000, 256);
        c->oam_dirty = 0;
    }
    if (c->cgram_pending) {
        capture_cgram(c);
        c->cgram_pending = 0;
    }
    if (c->ship_pending) {
        build_ship(c);
        queue_obj_tiles(c->ship_tiles, 0, SHIP_TILES);
        c->ship_pending = 0;
    }
    if (!d->brightness) {
        black_raster(c->raster[c->page ^= 1]);
        return;
    }
    walk_lines(w);
    int fold = !c->fold_broken && !(line_cgwsel(&c->first) & 2);
    if (build_palette(c, &c->first, fold, d->brightness)) {
        platform_queue_copy(c->palette, (volatile void *)0x05000000, 128);
        platform_queue_copy(c->palette + 256, (volatile void *)0x05000200, 64);
    }
    build_raster(c, fold);
}
