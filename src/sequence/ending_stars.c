/* FF2D on the GBA's own layers: "The End" and the rolling staff list among the stars. */
#pragma GCC optimize("O2")
#include "byte_access.h"
#include "ending_assets.h"
#include "ending_canvas.h"
#include "ending_roll.h"
#include "storage_packet.h"
#include <string.h>

enum {
    CROP_TOP = 48, /* the SNES line at the top: "The End" stands on lines 171-206 */
    CARD_TILES = 0x06000000,
    CARD_SCREEN = 28,
    STAR_TILES = 0x06010000,
    STAR_FIRST_TILE = 0x60,
    STAR_TILE_COUNT = 16,
    CARD_SCROLL_X = 0x90, /* $210D-$210E, 8FA6 */
    CARD_SCROLL_Y = 0x48
};

/* The scene's memory; its packet expands behind it. */
typedef struct EndingStars {
    EndingRoll roll;
    uint32_t packet[];
} EndingStars;

static EndingStars *stars_state(void)
{
    return ending_scene_memory();
}

static uint32_t screen_address(unsigned block)
{
    return 0x06000000u + block * 0x800u;
}

static void stars_registers(EndingCanvas *c)
{
    enum {
        CARD_CONTROL = CARD_SCREEN << 8,
        ROLL_CONTROL = ENDING_ROLL_CONTROL | 1,
        ALL_LAYERS = 0x3F,
        DARKEN_ROLL = 0x02 | 3 << 6
    };

    uint32_t *r = c->registers;
    r[1] = 8;
    r[2] = CARD_CONTROL | (uint32_t)ROLL_CONTROL << 16;
    r[4] = (CARD_SCROLL_X + ENDING_CROP_X) | (uint32_t)(CARD_SCROLL_Y + CROP_TOP + 1) << 16;
    r[18] = ALL_LAYERS;
    r[20] = DARKEN_ROLL;
    r[21] = stars_state()->roll.fade[0];
}

int ending_stars_load(void)
{
    uint8_t *scene = (uint8_t *)stars_state()->packet;
    memset(stars_state(), 0, sizeof(EndingStars));
    if (!ct_storage_unpack(scene, ENDING_STAR_BYTES + ENDING_CARD_TILE_BYTES + ENDING_CARD_MAP_BYTES,
                           ct_ending_stars_packet)) {
        return 0;
    }
    const uint8_t *part = ending_load_part(scene, STAR_TILES, ENDING_STAR_BYTES);
    part = ending_load_part(part, CARD_TILES, ENDING_CARD_TILE_BYTES);
    ending_load_part(part, screen_address(CARD_SCREEN), ENDING_CARD_MAP_BYTES);
    ending_roll_map();
    return 1;
}

int ending_stars_setup(EndingCanvas *c, uint8_t *w)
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
    memcpy(w + SHADOW, w + BACKDROP, ENDING_CGRAM_COLOURS * 2); /* 8F48 JSR $38AF */
    ending_roll_fades(&stars_state()->roll, w);
    stars_registers(c);
    c->layers = 0x14; /* 8FCA */
    c->scene = ENDING_STARS;
    return 1;
}

ENDING_FAST static void
stars_oam(EndingCanvas *c, const uint8_t *w)
{
    enum { PRIORITY = 2 << 10 };

    uint16_t *out = c->oam;
    const uint8_t *sprite = w + 0x700;
    for (unsigned n = 0; n < ENDING_SPRITES; n++, sprite += 4, out += 4) {
        int x = sprite[0] - ENDING_CROP_X, y = sprite[1] - CROP_TOP;
        unsigned tile = (unsigned)sprite[2] - STAR_FIRST_TILE;
        if (x <= -8 || x >= CTA_SCREEN_W || y <= -8 || y >= ENDING_SHOWN_LINES ||
            tile >= STAR_TILE_COUNT) {
            out[0] = ENDING_HIDDEN_SPRITE;
            continue;
        }
        out[0] = (uint16_t)(y & 0xFF);
        out[1] = (uint16_t)(x & 0x1FF);
        out[2] = (uint16_t)(tile | PRIORITY | (sprite[3] >> 1 & 7) << 12);
    }
}

int ending_stars_hook(EndingCanvas *c, uint8_t *w, unsigned address)
{
    switch (address) {
    case 0x380B:
        stars_oam(c, w);
        c->oam_dirty = 1;
        return 1;
    case 0x8C05:
        return 1;
    case 0x9EFC:
        ending_roll_upload(&stars_state()->roll, stars_state()->packet, w);
        return 1;
    default:
        return -1;
    }
}

void ending_stars_render(EndingCanvas *c, const uint8_t *w)
{
    enum { OBJ_LINEAR_TILES = 0x1040, CARD_LAYER = 0x100, ROLL_LAYER = 0x200 };

    EndingStars *s = stars_state();
    uint32_t *r = c->registers;
    r[0] = OBJ_LINEAR_TILES | ((c->layers & 1) ? CARD_LAYER : 0) | ((c->layers & 4) ? ROLL_LAYER : 0);
    r[5] = ending_roll_scroll(w, CROP_TOP);
    g_video.raster = r;
    ending_roll_lines(&s->roll);
}
