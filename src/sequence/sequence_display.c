/* Native GBA display for C3 race and entry7. Original tables and sprite
   arithmetic retain the source order; GBA tiles, OAM and HBlank DMA perform
   all drawing. No SNES PPU or CPU implementation is linked. */
#pragma GCC optimize("O2")
#include "sequence_display.h"
#include "byte_access.h"
#include "sequence_assets.h"
#include "race_projection.h"
#include "ending_sequence.h"
#include "lavos_fall_display.h"
#include "lavos_rise.h"
#include "lavos_rise_display.h"
#include "epoch_crash_display.h"
#include "ending_display.h"
#include "platform.h"
#include "render.h"
#include <string.h>

/* Every line streams DISPCNT through BLDY: the sky's layers, scrolls and blend
   above the horizon, the road's matrix and darkness below it, and the curtain
   of the attract's race (operand bit $40). */
enum {
    RACE_LINES = VIDEO_RASTER_LINES,
    ROAD_FIRST_LINE = 32,
    ATTRACT_RACE = 0x40,
    CROP_X = 8,
    /* A BG with VOFS 0 shows its row 1 on the first SNES line. */
    SKY_CROP_Y = ROAD_FIRST_LINE + 1,
    HAZE_LINES = 28,
    FULL_BRIGHTNESS = 15,
    UNSET = 255
};

typedef struct SequenceCanvas {
    uint16_t oam[512];
    uint16_t palette[256]; /* the shown colours, backgrounds then sprites */
    uint32_t scaled_rows[512];
    uint32_t bike_tiles[3][512], hud_tiles[16], hud_source[16];
} SequenceCanvas;

typedef char CanvasFits[(sizeof(SequenceCanvas) <= 240 * 160 + 256) ? 1 : -1];

static SequenceCanvas *canvas(void)
{
    return render_storage_scratch();
}

/* The two pages of line registers sit in VRAM the race's pictures leave free:
   after the 135 sky tiles, and below the HUD in the sprite tiles. DMA reads a
   word there in two cycles, against six from EWRAM, on every line. */
enum { SKY_TILE_LIMIT = 192, RACE_PAGE_BYTES = RACE_LINES * VIDEO_RASTER_WORDS * 4 };

#define RACE_PAGE_0 0x06009800u
#define RACE_PAGE_1 0x06013000u
typedef char RacePage0Fits[(RACE_PAGE_0 >= 0x06008000u + SKY_TILE_LIMIT * 32 &&
                            RACE_PAGE_0 + RACE_PAGE_BYTES <= 0x0600E000u)
                               ? 1
                               : -1];
typedef char RacePage1Fits[(RACE_PAGE_1 + RACE_PAGE_BYTES <= 0x06018000u) ? 1 : -1];

static uint32_t *race_page(unsigned page)
{
    return (uint32_t *)(page ? RACE_PAGE_1 : RACE_PAGE_0);
}

static int signed13(unsigned v)
{
    return (int)(v & 4095) - (int)(v & 4096);
}

/* Source tiles go 16 to a row of the GBA's 32-wide sheet; the second OBJ page
   (the HUD) follows the first's eight rows. */
static unsigned gba_tile(unsigned source)
{
    unsigned row = source >> 4;
    if (row >= 16) {
        row -= 8;
    }
    return row * 32 + (source & 15);
}

static void palette_capture(const uint8_t *w);

static void planar_tile(uint32_t *out, const uint8_t *in)
{
    for (unsigned y = 0; y < 8; y++) {
        unsigned row = 0;
        for (unsigned x = 0; x < 8; x++) {
            unsigned bit = 7 - x;
            unsigned p = ((in[y * 2] >> bit) & 1) | (((in[y * 2 + 1] >> bit) & 1) << 1) |
                         (((in[16 + y * 2] >> bit) & 1) << 2) |
                         (((in[17 + y * 2] >> bit) & 1) << 3);
            row |= p << (x * 4);
        }
        out[y] = row;
    }
}

static void upload_obj(const uint32_t *tiles, unsigned source, unsigned count)
{
    while (count) {
        unsigned n = 16 - (source & 15);
        if (n > count) {
            n = count;
        }
        platform_queue_copy(tiles, (volatile void *)(0x06010000u + gba_tile(source) * 32), n * 8);
        source += n;
        tiles += n * 8;
        count -= n;
    }
}

static SEQUENCE_HOT void build_oam(const uint8_t *w, int race, unsigned count)
{
    uint16_t *out = canvas()->oam;
    if (count > 128) {
        count = 128;
    }
    for (unsigned n = 0; n < count; n++) {
        unsigned a = 0x700 + n * 4, attr = w[a + 3],
                 hi = (w[0x900 + (n >> 2)] >> ((n & 3) * 2)) & 3;
        int x = (int)(w[a] | ((hi & 1) << 8));
        if (x >= 256) {
            x -= 512;
        }
        unsigned tile = w[a + 2] | ((attr & 1) << 8);
        int y = w[a + 1], size = (hi & 2) ? 16 : 8;
        x -= 8;
        /* The source HUD uses the second OBJ page. Pin its top and bottom
           panels to the viewport edges while the road keeps its center crop. */
        if (race && tile >= 256 && y < 224 && (y < 32 || y >= 192)) {
            if (y >= 192) {
                y -= 64;
            }
        } else {
            if (y >= 224) {
                y -= 256;
            }
            y -= 32;
        }
        if (x >= 240 || x + size <= 0 || y >= 160 || y + size <= 0) {
            out[n * 4] = 0x200;
            out[n * 4 + 1] = out[n * 4 + 2] = out[n * 4 + 3] = 0;
            continue;
        }
        out[n * 4] = (uint16_t)(y & 255);
        out[n * 4 + 1] = (uint16_t)((x & 511) | ((hi & 2) ? 0x4000 : 0) |
                                    ((attr & 0x40) ? 0x1000 : 0) | ((attr & 0x80) ? 0x2000 : 0));
        out[n * 4 + 2] = (uint16_t)(gba_tile(tile) | (((attr >> 1) & 7) << 12));
        out[n * 4 + 3] = 0;
    }
    for (unsigned n = count; n < 128; n++) {
        out[n * 4] = 0x0200;
    }
}

static void race_upload_assets(void)
{
    const CtRaceDisplayAssets *a = &ct_race_display;
    platform_queue_copy(a->road_tiles, (volatile void *)0x06000000, 2048);
    platform_queue_copy(a->road_map, (volatile void *)0x06004000, 4096);
    platform_queue_copy(a->sky_tiles, (volatile void *)0x06008000, a->sky_tile_count * 8);
    for (unsigned i = 0; i < 3; i++) {
        platform_queue_copy(a->sky_maps[i], (volatile void *)(0x0600E000u + i * 0x800), 512);
    }
    upload_obj(a->hud_obj_tiles, 256, a->hud_obj_tile_count);
}

static void entry7_upload_assets(void)
{
    const CtEntry7DisplayAssets *a = &ct_entry7_display;
    platform_queue_copy(a->planet_tiles, (volatile void *)0x06000000, a->planet_tile_count * 16);
    platform_queue_copy(a->planet_map, (volatile void *)0x06004000, 512);
    upload_obj(a->obj_tiles, 0, a->obj_tile_count);
}

void sequence_display_begin(CtSequenceDisplay *d, uint8_t operand)
{
    platform_frame_bank(operand == 0x24 || lavos_rise_has(operand) ? PLATFORM_BANK_LAVOS
                        : operand == 0x26                          ? PLATFORM_BANK_EPOCH
                        : ending_display_has(operand)              ? PLATFORM_BANK_ENDING
                                                                   : PLATFORM_BANK_SEQUENCE);
    memset(d, 0, sizeof(*d));
    d->operand = operand;
    d->sky_lines[0] = d->sky_lines[1] = UNSET;
    d->palette_brightness = UNSET;
    d->bike_upload[0] = d->bike_upload[1] = 255;
    if (operand == 0x26) {
        platform_work_bank(PLATFORM_WORK_EPOCH);
        epoch_crash_begin();
    } else if (ending_display_has(operand)) {
        ending_display_begin(operand);
    } else if (operand != 0x24) {
        memset(canvas(), 0, sizeof(SequenceCanvas));
    }
    memset(&g_video, 0, sizeof(g_video));
    g_video.dispcnt = 0;
    g_video.bldcnt = 0xC0 | 0x3F;
    g_video.bldy = 16;
}

static int race_thread(CtSequenceDisplay *d, uint8_t *w, const CtRaceIo *io)
{
    static const uint16_t flags[2] = {0x1402, 0x1410}, requests[2] = {0x1400, 0x140E};
    for (unsigned guard = 0; guard < 16; guard++) {
        unsigned did = 0;
        for (unsigned b = 0; b < 2; b++) {
            if (d->thread ? d->thread != b + 1 : bank_load16(w, flags[b]) != 1) {
                continue;
            }
            /* A request stays immutable while its flag is 1. If the
               upload latch is still owned by the other bike, scale this
               request when it can publish. It reaches the same next NMI. */
            if (bank_load16(w, 0x39)) {
                d->thread = (uint8_t)(b + 1);
                return 1;
            }
            d->thread = 0;
            ct_race_scale_frame(w, io, canvas()->scaled_rows, requests[b]);
            if (CtSeqFailed(io)) {
                return -1;
            }
            did = 1;
            bank_store16(w, 0x39, bank_load16(w, 0x39) + 1);
            d->bike_page = 0;
            while (d->bike_page == d->bike_upload[0] || d->bike_page == d->bike_upload[1]) {
                ++d->bike_page;
            }
            ct_race_scale_tiles(canvas()->bike_tiles[d->bike_page], canvas()->scaled_rows);
            bank_store16(w, flags[b], 2);
        }
        if (!did || bank_load16(w, 0)) {
            break;
        }
    }
    return 1;
}

int sequence_display_finish_thread(CtSequenceDisplay *d, uint8_t *w, const CtRaceIo *io)
{
    d->thread_pending = 0;
    return race_thread(d, w, io);
}

void sequence_display_presented(CtSequenceDisplay *d)
{
    d->bike_upload[0] = d->bike_upload[1] = 255;
}

static void hook43F2(CtSequenceDisplay *d, uint8_t *w)
{
    d->cx = bank_load16(w, 0x142C);
    d->cy = bank_load16(w, 0x142E);
    bank_store16(w, 0x1424, bank_load16(w, 0x141C));
    bank_store16(w, 0x1428, bank_load16(w, 0x1420));
    bank_store16(w, 0x1426, bank_load16(w, 0x141E));
    bank_store16(w, 0x142A, bank_load16(w, 0x1422));
    /* BG1 scrolls through HDMA from $1424/$1426, BG2 from $1430 with VOFS 0,
       BG3 from $1434/$1436. */
    d->sky_x[0] = bank_load16(w, 0x1424);
    d->sky_y[0] = bank_load16(w, 0x1426);
    d->sky_x[1] = bank_load16(w, 0x1430);
    d->sky_y[1] = 0;
    d->sky_x[2] = bank_load16(w, 0x1434);
    d->sky_y[2] = bank_load16(w, 0x1436);
    d->hofs = bank_load16(w, 0x1428);
    d->vofs = bank_load16(w, 0x142A);
}

int sequence_display_visual(CtSequenceDisplay *d, uint8_t *w, const CtRaceIo *io, unsigned kind,
                            unsigned address, unsigned slot)
{
    unsigned entry = d->operand & 31;
    if (kind == CT_SEQ_VISUAL_COMMIT) {
        if (address != 0x08FD && address != 0x0927) {
            return -1;
        }
        d->brightness = (uint8_t)(address == 0x0927 ? (w[0x38D] & 15) >> 1 : w[0x38D] & 15);
        return 1;
    }
    if (kind == CT_SEQ_VISUAL_SETUP && address == 0x3102) {
        return 1;
    }
    if (d->operand == 0x24) {
        return lavos_fall_visual(d, w, kind, address);
    }
    if (lavos_rise_has(d->operand)) {
        return lavos_rise_visual(d, w, kind, address);
    }
    if (d->operand == 0x26) {
        return epoch_crash_visual(d, w, io, kind, address, slot);
    }
    if (ending_display_has(d->operand)) {
        return ending_display_visual(d, w, io, kind, address, slot);
    }
    if (entry == 7) {
        if (kind == CT_END_VISUAL_ENTRY7_SETUP_A) {
            const CtSequencePacket *p = ct_sequence_packet(0x57), *q = ct_sequence_packet(0x5A);
            if (!p || !q || p->size > 0x200 || q->size > 0x200) {
                return -1;
            }
            memcpy(w + 0x2000, ct_entry7_display.palette, 512);
            memcpy(w + 0x2200, w + 0x2000, 512);
            memcpy(w + 0xB574, p->bytes, p->size);
            memcpy(w + 0xB774, q->bytes, q->size);
            entry7_upload_assets();
            d->ready = 1;
            return 1;
        }
        if (kind == CT_END_VISUAL_ENTRY7_SETUP_B) {
            return 1;
        }
    }
    if (kind == CT_SEQ_VISUAL_CGRAM && address == 0x388B) {
        if (entry == 7) {
            palette_capture(w);
        }
        return 1;
    }
    if (kind == CT_SEQ_VISUAL_HOOK && address == 0x380B) {
        if (entry != 7) {
            CtSeqOamHigh3870(w);
        }
        build_oam(w, entry != 7, entry == 7 ? 128 : bank_load16(w, 0x11) / 4);
        d->oam_dirty = 1;
        bank_store16(w, 0x11, 0);
        bank_store16(w, 0x13, 0x900);
        return 1;
    }
    if (kind == CT_SEQ_VISUAL_HOOK && address == 0x3843) {
        memset(w + 0x700, 0xE0, 0x200);
        return 1;
    }
    if (entry != 0 && entry != 9) {
        return -1;
    }
    if (kind == CT_SEQ_VISUAL_SETUP) {
        if (address == 0x3B5D) {
            memcpy(w + 0x2000, ct_race_display.bg_palette, 512);
            memcpy(w + 0x2200, w + 0x2000, 512);
            memset(w + 0xE100, 0, 64);
            memset(w + 0xF000, 0, 4096);
            memset(w + 0xC00, 0, 0x1200);
            bank_store16(w, 0x37, 0xA00);
            bank_store16(w, 0x202, 0);
            race_upload_assets();
            return 1;
        }
        /* 3C9B: window 1 on every layer from WH0 to WH1 = $FF, masking main
           BG1-3 and OBJ and sub BG3; race_raster draws it as WIN0. */
        if (address == 0x3C9B) {
            return 1;
        }
        if (address == 0x3CEA) {
            for (unsigned i = 0; i < 20; i++) {
                w[0xC995 + i] = ct_race_display.road_map[0xB00 + i * 128];
            }
            /* Native tile formatting replaces generated65816 code. */
            bank_store16(w, 0xF0, 0x700);
            bank_store16(w, 0xF2, 0x20);
            bank_store16(w, 0xF4, 4);
            bank_store16(w, 0xF6, 0);
            bank_store16(w, 0xF8, 0x200);
            bank_store16(w, 0xFA, 0x1400);
            d->ready = 1;
            return 1;
        }
        return -1;
    }
    if (kind == CT_SEQ_VISUAL_TASK) {
        /* 3D72: C3/01E4 has written the curtain's edges; the HDMA table
           choice by $0351's parity is read when the raster is built. */
        if (address == 0x428B || address == 0x4447 || address == 0x3D72) {
            return 1;
        }
        return ct_race_projection_task(w, io, d->joy, slot, address) ? 1 : -1;
    }
    if (kind == CT_SEQ_VISUAL_THREAD && address == 0x51D1) {
        if (!d->defer_thread) {
            return race_thread(d, w, io);
        }
        d->thread_pending = 1;
        return 1;
    }
    if (kind != CT_SEQ_VISUAL_HOOK) {
        return -1;
    }
    switch (address) {
    case 0x449C:
        return 1; /* Arithmetic was applied by the native core. */
    case 0x43F2:
        hook43F2(d, w);
        return 1;
    case 0x5221: {
        unsigned bike;
        if (w[0xAA]) {
            w[0xAA] = 0;
            bike = 0;
        } else if (w[0xAC]) {
            w[0xAC] = 0;
            bike = 1;
        } else {
            return 1;
        }
        d->bike_upload[bike] = d->bike_page;
        w[0x39] = 0;
        return 1;
    }
    case 0x44FE: {
        unsigned a = w[0xA0C] >> 1, c = w[0xA0C] & 1;
        w[0x451F] = w[0x452B] = w[0x45A6] = (uint8_t)a;
        w[0x4522] = w[0x452E] = w[0x45A9] = (uint8_t)(a + c);
        typedef uint32_t HudWord __attribute__((may_alias));
        const HudWord *source = (const HudWord *)(const void *)(w + 0xE100);
        unsigned i = 0;
        if (d->hud_loaded) {
            while (i < 16 && canvas()->hud_source[i] == source[i]) {
                ++i;
            }
        }
        if (i < 16) {
            d->hud_loaded = 1;
            memcpy(canvas()->hud_source, source, 64);
            planar_tile(canvas()->hud_tiles, w + 0xE100);
            planar_tile(canvas()->hud_tiles + 8, w + 0xE120);
            d->hud_dirty = 1;
        }
        return 1;
    }
    case 0x4643:
    case 0x464D:
        for (unsigned i = 0; i < 19; i++) {
            volatile uint16_t *p = (volatile uint16_t *)(0x06004000u + 0xB00 + i * 128);
            unsigned value = address == 0x4643 ? CtSeqRomByte(io, 0x120000 + i) : w[0xC995 + i];
            *p = (uint16_t)((*p & 0xFF00) | value);
        }
        return 1;
    default:
        return -1;
    }
}

static void palette_capture(const uint8_t *w)
{
    uint16_t *palette = canvas()->palette;
    for (unsigned i = 0; i < 256; i++) {
        palette[i] = (uint16_t)bank_load16(w, 0x2200 + i * 2);
    }
}

/* The race's colours never change after its setup. INIDISP's brightness goes
   into the palette, leaving the blend unit to the clouds and the haze. */
static void race_palette(CtSequenceDisplay *d)
{
    if (d->palette_brightness == d->brightness) {
        return;
    }
    d->palette_brightness = d->brightness;
    uint8_t level[32];
    for (unsigned i = 0; i < 32; i++) {
        level[i] = (uint8_t)((i * d->brightness + FULL_BRIGHTNESS / 2) / FULL_BRIGHTNESS);
    }
    uint16_t *palette = canvas()->palette;
    for (unsigned i = 0; i < 256; i++) {
        unsigned colour = ct_race_display.bg_palette[i];
        palette[i] = (uint16_t)(level[colour & 31] | level[colour >> 5 & 31] << 5 |
                                level[colour >> 10 & 31] << 10);
    }
}

static SEQUENCE_HOT void road_lines(uint32_t *r, const uint32_t *ab, const uint32_t *cd,
                                    unsigned count, int x, int y, int cx, int cy)
{
    do {
        uint32_t a_b = *ab++, c_d = *cd++;
        r[8] = a_b;
        r[9] = c_d;
        r[10] = (unsigned)((int16_t)a_b * x + (int16_t)(a_b >> 16) * y + cx) & 0xFFFFFFF;
        r[11] = (unsigned)((int16_t)c_d * x + (int16_t)(c_d >> 16) * y + cy) & 0xFFFFFFF;
        r += VIDEO_RASTER_WORDS;
        ++y;
    } while (--count);
}

/* C3/3D72 points HDMA channel 0 at 7E:3D64 (indirect, 7E:E000) on odd
   $0351 and 7E:3D6B (7E:E0E0) on even: one WH0 byte per SNES line. Window 1
   then masks x from WH0 to 255; WIN0 shows the layers left of it, after the
   GBA's 8-pixel crop. */
static void race_curtain(uint32_t *rows, const uint8_t *w)
{
    enum { CURTAIN_EDGES = 0xE000, CURTAIN_PAGE = 0xE0, WIDTH = 240 };

    const uint8_t *edge = w + CURTAIN_EDGES + ((w[0x351] & 1) ? 0 : CURTAIN_PAGE) + ROAD_FIRST_LINE;
    for (unsigned y = 0; y < RACE_LINES; y++) {
        int right = (int)edge[y] - CROP_X;
        if (right < 0) {
            right = 0;
        }
        if (right > WIDTH) {
            right = WIDTH;
        }
        rows[y * VIDEO_RASTER_WORDS + 16] = (uint32_t)right;
    }
}

/* The registers of lines `first` to `end` that depend only on the horizon.
   The sky is Mode 1's three layers; HDMA channel 4 sets CGADSUB $42 there, so
   BG2 is averaged with the subscreen's BG3. Below, 7E:4588 holds CGADSUB $91
   and a fixed colour of 14 falling to 0, one step every two lines, subtracted
   from the road. The GBA cannot subtract a constant: haze[] is the BLDY that
   comes nearest over the road's colours for each of those steps. */
static void race_bands(uint32_t *rows, unsigned first, unsigned end, unsigned sky, uint32_t window)
{
    enum {
        SKY_BLEND = 0x0002 | 0x0040 | 0x0400, /* BG1 over BG2, averaged */
        SKY_WEIGHTS = 8 | 8 << 8,
        ROAD_DARKEN = 0x0004 | 0x00C0 /* BG2 towards black */
    };

    static const uint8_t haze[HAZE_LINES / 2] = {16, 15, 15, 14, 14, 14, 12, 12, 10, 8, 7, 5, 4, 2};
    for (unsigned y = first; y < end && y < RACE_LINES; y++) {
        uint32_t *r = rows + y * VIDEO_RASTER_WORDS;
        if (y < sky) {
            r[0] = 0x1700 | window;
            r[3] = (2 << 2) | (30 << 8) | 2;
            r[20] = SKY_BLEND | (uint32_t)SKY_WEIGHTS << 16;
            r[21] = 0;
        } else {
            unsigned below = y - sky;
            r[0] = 0x1401 | window;
            r[3] = (8 << 8) | 0xE000;
            r[20] = ROAD_DARKEN;
            r[21] = below < HAZE_LINES ? haze[below / 2] : 0;
        }
    }
}

/* Clear a page and set the registers no line or frame changes. */
static void race_fixed_registers(uint32_t *rows)
{
    for (unsigned i = 0; i < RACE_LINES * VIDEO_RASTER_WORDS; i++) {
        rows[i] = 0;
    }
    for (unsigned y = 0; y < RACE_LINES; y++) {
        uint32_t *r = rows + y * VIDEO_RASTER_WORDS;
        r[1] = 8;
        r[2] = (2 << 2) | (28 << 8) | ((uint32_t)((2 << 2) | (29 << 8) | 1) << 16);
        r[17] = 0x00A000A0;
        r[18] = 0x3F;
    }
}

static uint32_t sky_scroll(const CtSequenceDisplay *d, unsigned layer)
{
    return (uint16_t)(d->sky_x[layer] + CROP_X) | (uint32_t)(uint16_t)(d->sky_y[layer] + SKY_CROP_Y)
                                                      << 16;
}

static SEQUENCE_HOT void race_raster(CtSequenceDisplay *d, const uint8_t *w)
{
    const uint32_t window = (d->operand & ATTRACT_RACE) ? 0x2000 : 0;
    d->page ^= 1;
    uint32_t *rows = race_page(d->page);
    unsigned horizon = bank_load16(w, 0xA0C);
    unsigned sky = horizon > ROAD_FIRST_LINE ? horizon - ROAD_FIRST_LINE : 0;
    if (sky > RACE_LINES) {
        sky = RACE_LINES;
    }
    unsigned previous = d->sky_lines[d->page];
    if (previous == UNSET) {
        race_fixed_registers(rows);
        race_bands(rows, 0, RACE_LINES, sky, window);
    } else if (previous != sky) {
        /* Moving the horizon changes only the lines it passed and the haze. */
        unsigned first = previous < sky ? previous : sky;
        unsigned last = previous < sky ? sky : previous;
        race_bands(rows, first, last + HAZE_LINES, sky, window);
    }
    d->sky_lines[d->page] = (uint8_t)sky;
    uint32_t scroll[3];
    for (unsigned i = 0; i < 3; i++) {
        scroll[i] = sky_scroll(d, i);
    }
    for (unsigned y = 0; y < sky; y++) {
        uint32_t *r = rows + y * VIDEO_RASTER_WORDS;
        r[4] = scroll[0];
        r[5] = scroll[1];
        r[6] = scroll[2];
    }
    typedef uint32_t MatrixWord __attribute__((may_alias));
    const MatrixWord *ab = (const MatrixWord *)(const void *)(w + 0xF100);
    const MatrixWord *cd = (const MatrixWord *)(const void *)(w + 0xF488);
    int cx = signed13(d->cx), cy = signed13(d->cy);
    int x = CROP_X + signed13(d->hofs) - cx;
    int y = (int)(ROAD_FIRST_LINE + sky) + 1 + signed13(d->vofs) - cy;
    if (sky < RACE_LINES) {
        road_lines(rows + sky * VIDEO_RASTER_WORDS, ab + ROAD_FIRST_LINE + sky,
                   cd + ROAD_FIRST_LINE + sky, RACE_LINES - sky, x, y, cx * 256, cy * 256);
    }
    if (window) {
        race_curtain(rows, w);
    }
    g_video.raster = rows;
    g_video.raster_lines = rows + VIDEO_RASTER_WORDS;
    g_video.raster_first = 0;
    g_video.raster_width = VIDEO_RASTER_WORDS;
}

void sequence_display_frame(CtSequenceDisplay *d, const uint8_t *w)
{
    if (d->operand == 0x24) {
        lavos_fall_render(d, w);
        return;
    }
    if (lavos_rise_has(d->operand)) {
        lavos_rise_render(d, w);
        return;
    }
    if (d->operand == 0x26) {
        epoch_crash_render(d, w);
        return;
    }
    if (ending_display_has(d->operand)) {
        ending_display_render(d, w);
        return;
    }
    if (!d->ready) {
        return;
    }
    if (d->oam_dirty) {
        platform_queue_copy(canvas()->oam, (volatile void *)0x07000000, 256);
        d->oam_dirty = 0;
    }
    if ((d->operand & 31) != 7) {
        race_palette(d);
    }
    platform_queue_copy(canvas()->palette, (volatile void *)0x05000000, 128);
    platform_queue_copy(canvas()->palette + 128, (volatile void *)0x05000200, 64);
    if ((d->operand & 31) == 7) {
        g_video.bldcnt = 0xFF;
        g_video.bldy = (uint16_t)((FULL_BRIGHTNESS - d->brightness) * 16 / FULL_BRIGHTNESS);
        g_video.raster = 0;
        g_video.dispcnt = 0x1100;
        g_video.bgcnt[0] = 0x80 | (8 << 8);
        g_video.scroll[0][0] = (uint16_t)-64;
        g_video.scroll[0][1] = (uint16_t)-20;
        return;
    }
    /* Back-to-back simulation ticks keep the latest graphics per bike.
       A third page keeps scaling clear of the two pending DMA sources. */
    for (unsigned bike = 0; bike < 2; bike++) {
        if (d->bike_upload[bike] != 255) {
            upload_obj(canvas()->bike_tiles[d->bike_upload[bike]], bike * 64, 64);
        }
    }
    if (!d->defer_thread) {
        sequence_display_presented(d);
    }
    if (d->hud_dirty) {
        upload_obj(canvas()->hud_tiles, 280, 2);
        d->hud_dirty = 0;
    }
    race_raster(d, w);
}
