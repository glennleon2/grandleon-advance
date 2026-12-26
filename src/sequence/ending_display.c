/* The endings' pictures on the GBA's own layers. The original logic runs in the borrowed 64 KiB
   arena; this file loads the art its setups name and turns its registers, OAM and colours into
   GBA ones. Working memory is the render scratch. */
#pragma GCC optimize("O2")
#include "ending_display.h"
#include "byte_access.h"
#include "ending_assets.h"
#include "ending_sequence.h"
#include "ending_text.h"
#include "platform.h"
#include "render.h"
#include "storage_packet.h"
#include <string.h>

enum {
    CROP_X = 8,
    CROP_TOP = 48, /* the SNES line at the top: "The End" stands on lines 171-206 */
    SHOWN_LINES = 160,
    CGRAM_COLOURS = 256,
    OBJ_COLOURS = 128, /* CGRAM's first sprite colour */
    FULL_BRIGHTNESS = 15,
    SNES_SPRITES = 128,
    HIDDEN_SPRITE = 0x200
};

enum { SCRATCH_BYTES = 240 * 160 + 256, SCENE_BYTES = 34 * 1024 };

typedef struct EndingCanvas {
    uint16_t oam[SNES_SPRITES * 4];
    uint16_t cgram[CGRAM_COLOURS]; /* as last sent by $388B */
    uint16_t palette[CGRAM_COLOURS];
    uint32_t registers[VIDEO_RASTER_WORDS];
    uint32_t fade[VIDEO_RASTER_LINES]; /* BLDY for each line */
    uint32_t roll_row;                 /* the rolling list's map row last set */
    uint8_t loaded; /* the first scene's art is in VRAM */
    uint8_t ready;  /* a setup has run: there is a picture to show */
    uint8_t layers, oam_dirty, palette_dirty, shown_brightness;
} EndingCanvas;

typedef char CanvasFits[(sizeof(EndingCanvas) + SCENE_BYTES <= SCRATCH_BYTES) ? 1 : -1];

/* Per-frame loops: ARM code in the endings' IWRAM frame bank. */
#define ENDING_FAST __attribute__((section(".fast_ending"), target("arm"), noinline))

static EndingCanvas *canvas(void)
{
    return render_storage_scratch();
}

/* The rest of the scratch, for a scene's expanded packet. */
static uint8_t *scene_buffer(void)
{
    return (uint8_t *)canvas() + sizeof(EndingCanvas);
}

/* The next part of an expanded scene straight into VRAM: the screen is black while a setup runs. */
static const uint8_t *load_part(const uint8_t *part, uint32_t address, unsigned bytes)
{
    platform_copy32(part, (volatile void *)(uintptr_t)address, bytes / 4);
    return part + bytes;
}

/* FF2D: "The End" on BG0, the rolling list on BG1 and the stars. */
enum {
    CARD_TILES = 0x06000000,
    ROLL_TILES = 0x06004000,
    CARD_SCREEN = 28,
    ROLL_SCREEN = 29,
    STAR_TILES = 0x06010000,
    STAR_FIRST_TILE = 0x60,
    STAR_TILE_COUNT = 16,
    CARD_SCROLL_X = 0x90, /* $210D-$210E, 8FA6 */
    CARD_SCROLL_Y = 0x48,
    ROLL_SCREEN_BASE = 0x4800, /* BG3SC, VRAM words */
    FADE_LINES = 16,
    FADE_IN_TABLE = 0xA02C, /* COLDATA for the list's top lines, and its last ones */
    FADE_OUT_TABLE = 0xA01C,
    LETTER_LEVEL = 29 /* the letters' face, of 31 */
};

static uint32_t screen_address(unsigned block)
{
    return 0x06000000u + block * 0x800u;
}

/* HDMA channel 0 ($9023) subtracts a fixed grey from the rolling list, more towards the picture's
   edges. The GBA darkens the layer by BLDY instead; the fades stand at its own edges. */
static void stars_fades(EndingCanvas *c, const uint8_t *w)
{
    for (unsigned i = 0; i < FADE_LINES; i++) {
        unsigned in = w[FADE_IN_TABLE + i] & 31, out = w[FADE_OUT_TABLE + i] & 31;
        unsigned top = (in * 16 + LETTER_LEVEL / 2) / LETTER_LEVEL;
        unsigned bottom = (out * 16 + LETTER_LEVEL / 2) / LETTER_LEVEL;
        c->fade[i] = top > 16 ? 16 : top;
        c->fade[SHOWN_LINES - FADE_LINES + i] = bottom > 16 ? 16 : bottom;
    }
}

static void stars_registers(EndingCanvas *c)
{
    enum {
        CARD_CONTROL = CARD_SCREEN << 8,
        ROLL_CONTROL = ROLL_SCREEN << 8 | 1 << 2 | 1,
        ALL_LAYERS = 0x3F,
        DARKEN_ROLL = 0x02 | 3 << 6
    };

    uint32_t *r = c->registers;
    r[1] = 8;
    r[2] = CARD_CONTROL | (uint32_t)ROLL_CONTROL << 16;
    r[4] = (CARD_SCROLL_X + CROP_X) | (uint32_t)(CARD_SCROLL_Y + CROP_TOP + 1) << 16;
    r[18] = ALL_LAYERS;
    r[20] = DARKEN_ROLL;
    r[21] = c->fade[0];
}

static int stars_load(void)
{
    uint8_t *scene = scene_buffer();
    if (!ct_storage_unpack(scene, ENDING_STAR_BYTES + ENDING_CARD_TILE_BYTES + ENDING_CARD_MAP_BYTES,
                           ct_ending_stars_packet)) {
        return 0;
    }
    const uint8_t *part = load_part(scene, STAR_TILES, ENDING_STAR_BYTES);
    part = load_part(part, CARD_TILES, ENDING_CARD_TILE_BYTES);
    load_part(part, screen_address(CARD_SCREEN), ENDING_CARD_MAP_BYTES);
    ending_text_roll_map((volatile uint16_t *)(uintptr_t)screen_address(ROLL_SCREEN));
    return 1;
}

static int stars_setup(EndingCanvas *c, uint8_t *w)
{
    enum { BACKDROP = 0x2000, CARD_ROW = 0x2020, STAR_ROW = 0x2120, SHADOW = 0x2200 };

    static const uint16_t text_colours[4] = {0x0000, 0x77BD, 0x4631, 0x1CE7}; /* 8CB2 */
    if (!c->loaded) {
        return -1;
    }
    memcpy(w + CARD_ROW, ct_ending_card_palette, ENDING_PALETTE_ROW_BYTES);
    memcpy(w + STAR_ROW, ct_ending_star_palette, ENDING_PALETTE_ROW_BYTES);
    for (unsigned i = 0; i < 4; i++) {
        store16(w + BACKDROP + i * 2, text_colours[i]);
    }
    memcpy(w + SHADOW, w + BACKDROP, CGRAM_COLOURS * 2); /* 8F48 JSR $38AF */
    stars_fades(c, w);
    stars_registers(c);
    c->layers = 0x14; /* 8FCA */
    c->ready = 1;
    return 1;
}

/* $9EFC sends the line buffer to the map row at $48; the list only shows rows sent earlier. */
static void roll_upload(EndingCanvas *c, const uint8_t *w)
{
    enum { LINE_BUFFER = 0x1414, MAP_ADDRESS = 0x48 };

    enum { LINE_WORDS = ENDING_ROLL_COLUMNS * ENDING_TEXT_TILE_WORDS };

    uint32_t *tiles = (uint32_t *)scene_buffer();
    unsigned address = load16(w + MAP_ADDRESS);
    unsigned row = (address - ROLL_SCREEN_BASE) / 32;
    if (address == c->roll_row || row >= ENDING_ROLL_ROWS) {
        return;
    }
    c->roll_row = address;
    ending_text_roll_line(tiles, w + LINE_BUFFER);
    platform_copy32(tiles, (volatile void *)(ROLL_TILES + row * LINE_WORDS * 4), LINE_WORDS);
}

ENDING_FAST static void
stars_oam(EndingCanvas *c, const uint8_t *w)
{
    enum { PRIORITY = 2 << 10 };

    uint16_t *out = c->oam;
    const uint8_t *sprite = w + 0x700;
    for (unsigned n = 0; n < SNES_SPRITES; n++, sprite += 4, out += 4) {
        int x = sprite[0] - CROP_X, y = sprite[1] - CROP_TOP;
        unsigned tile = (unsigned)sprite[2] - STAR_FIRST_TILE;
        if (x <= -8 || x >= CTA_SCREEN_W || y <= -8 || y >= SHOWN_LINES ||
            tile >= STAR_TILE_COUNT) {
            out[0] = HIDDEN_SPRITE;
            continue;
        }
        out[0] = (uint16_t)(y & 0xFF);
        out[1] = (uint16_t)(x & 0x1FF);
        out[2] = (uint16_t)(tile | PRIORITY | (sprite[3] >> 1 & 7) << 12);
    }
}

static void stars_render(EndingCanvas *c, const uint8_t *w)
{
    enum { OBJ_LINEAR_TILES = 0x1040, CARD_LAYER = 0x100, ROLL_LAYER = 0x200, ROLL_SCROLL = 0x46 };

    uint32_t *r = c->registers;
    r[0] = OBJ_LINEAR_TILES | ((c->layers & 1) ? CARD_LAYER : 0) | ((c->layers & 4) ? ROLL_LAYER : 0);
    r[5] = CROP_X | (uint32_t)((load16(w + ROLL_SCROLL) + CROP_TOP + 1) & 0x1FF) << 16;
    g_video.raster = r;
    g_video.raster_lines = c->fade + 1;
    g_video.raster_first = 21;
    g_video.raster_width = 1;
}

/* CGRAM under INIDISP's brightness. */
ENDING_FAST static void
dim_colours(uint16_t *out, const uint16_t *in, unsigned count, unsigned brightness)
{
    uint32_t level[32];
    for (unsigned i = 0; i < 32; i++) {
        level[i] = (i * brightness * 0x1112 + 0x7FFF) >> 16; /* (i * brightness + 7) / 15 */
    }
    for (unsigned i = 0; i < count; i++) {
        unsigned colour = in[i];
        out[i] = (uint16_t)(level[colour & 31] | level[colour >> 5 & 31] << 5 |
                            level[colour >> 10 & 31] << 10);
    }
}

/* GBA sprite banks 0-7 are SNES colours 128-255. */
static void send_palette(EndingCanvas *c, unsigned brightness)
{
    if (!c->palette_dirty && c->shown_brightness == brightness) {
        return;
    }
    c->palette_dirty = 0;
    c->shown_brightness = (uint8_t)brightness;
    dim_colours(c->palette, c->cgram, CGRAM_COLOURS, brightness);
    platform_queue_copy(c->palette, (volatile void *)0x05000000, OBJ_COLOURS / 2);
    platform_queue_copy(c->palette + OBJ_COLOURS, (volatile void *)0x05000200, OBJ_COLOURS / 2);
}

/* Keep $7E:2200's colours; returns whether any changed. */
ENDING_FAST static unsigned update_colours(PlatformWord *kept, const PlatformWord *shadow)
{
    unsigned changed = 0;
    for (unsigned i = 0; i < CGRAM_COLOURS / 2; i++) {
        uint32_t pair = shadow[i];
        changed |= kept[i] ^ pair;
        kept[i] = pair;
    }
    return changed != 0;
}

static void capture_cgram(EndingCanvas *c, const uint8_t *w)
{
    c->palette_dirty |=
        (uint8_t)update_colours((PlatformWord *)c->cgram, (const PlatformWord *)(w + 0x2200));
}

static int hook_visual(EndingCanvas *c, uint8_t *w, unsigned address)
{
    switch (address) {
    case 0x380B:
        stars_oam(c, w);
        c->oam_dirty = 1;
        return 1;
    case 0x8C05:
        return 1;
    case 0x9EFC:
        roll_upload(c, w);
        return 1;
    default:
        return -1;
    }
}

int ending_display_has(uint8_t operand)
{
    return operand == 0x2D;
}

void ending_display_begin(uint8_t operand)
{
    EndingCanvas *c = canvas();
    (void)operand;
    memset(c, 0, sizeof *c);
    c->palette_dirty = 1;
}

void ending_display_load(uint8_t operand, unsigned left)
{
    enum { LOAD_AT = 4 };

    (void)operand;
    if (left == LOAD_AT) {
        /* After the last owner's final queued copies, right before the first tiles. */
        platform_video_clear();
        canvas()->loaded = (uint8_t)stars_load();
    }
}

int ending_display_visual(CtSequenceDisplay *d, uint8_t *w, const CtRaceIo *io, unsigned kind,
                          unsigned address, unsigned slot)
{
    EndingCanvas *c = canvas();
    (void)d;
    (void)io;
    (void)slot;
    switch (kind) {
    case CT_END_VISUAL_STARS_SETUP:
        return stars_setup(c, w);
    case CT_SEQ_VISUAL_CGRAM:
        capture_cgram(c, w);
        return 1;
    case CT_END_VISUAL_THREAD:
        return 1; /* $3024 holds an RTS here */
    case CT_SEQ_VISUAL_HOOK:
    case CT_END_VISUAL_HOOK:
        return hook_visual(c, w, address);
    default:
        return -1;
    }
}

void ending_display_render(CtSequenceDisplay *d, const uint8_t *w)
{
    EndingCanvas *c = canvas();
    if (!c->ready) {
        return;
    }
    if (c->oam_dirty) {
        platform_queue_copy(c->oam, (volatile void *)0x07000000, sizeof c->oam / 4);
        c->oam_dirty = 0;
    }
    send_palette(c, d->brightness);
    stars_render(c, w);
}

void ending_display_ppu(void *ctx, uint8_t reg, uint8_t value)
{
    enum { MAIN_LAYERS = 0x2C };

    (void)ctx;
    if (reg == MAIN_LAYERS) {
        canvas()->layers = value;
    }
}
