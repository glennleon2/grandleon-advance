/* The endings' last screens: the stars alone, the planet under the staff pages, the rolling staff
   list, and "The End" with the comet's glitter. The planet stays one affine layer throughout: the
   original's Mode 4 picture of it has the same pixels at the same place. */
#pragma GCC optimize("O2")
#include "byte_access.h"
#include "ending_assets.h"
#include "ending_canvas.h"
#include "ending_roll.h"
#include "epoch_crash.h"
#include "field_iris.h"
#include "storage_packet.h"
#include <string.h>

enum {
    CROP_TOP = 20, /* the first SNES line shown: "The End" stands on lines 144-175 */
    PLANET_TILES = 0x06000000,
    PLANET_SCREEN = 6,
    GLITTER_SCREEN = 7,
    GLITTER_BLOCK = 3, /* character blocks 1 and 2 are the staff list's */
    OBJ_TILES = 0x06010000,
    OBJ_ROW_BYTES = 32 * 32,
    SNES_ROW_BYTES = 16 * 32,
    STAR_ROW = 6,  /* $4600 */
    CARD_ROW = 16, /* $5000: "The End" and the comet */
    CALL_STARS = 0x8BAF,
    CALL_PLANET = 0x8C14,
    CALL_LIST = 0x8CD0,
    CALL_CARD = 0x8DF3
};

typedef enum SpaceScreen { SCREEN_STARS, SCREEN_PLANET, SCREEN_LIST, SCREEN_CARD } SpaceScreen;

typedef struct EndingSpace {
    EndingRoll roll;
    uint32_t window[VIDEO_RASTER_LINES]; /* WIN0H for each line of the glitter */
    uint16_t quad[FIELD_IRIS_LINES];
    uint8_t screen; /* a SpaceScreen */
    uint32_t packet[];
} EndingSpace;

typedef char SpaceFits[(sizeof(EndingSpace) + ENDING_PLANET_TILE_BYTES + ENDING_PLANET_MAP_BYTES +
                            ENDING_GLITTER_BYTES <=
                        ENDING_SCENE_BYTES)
                           ? 1
                           : -1];

static EndingSpace *space(void)
{
    return ending_scene_memory();
}

/* ------------------------------------------------------------- loading -- */
static const uint8_t *load_sprite_rows(const uint8_t *tiles, unsigned row, unsigned bytes)
{
    for (unsigned at = 0; at < bytes; at += SNES_ROW_BYTES, row++) {
        tiles = ending_load_part(tiles, OBJ_TILES + row * OBJ_ROW_BYTES, SNES_ROW_BYTES);
    }
    return tiles;
}

/* Every sprite of these screens; the world's art leaves video memory here. */
static int load_stars(EndingSpace *s)
{
    platform_video_clear();
    if (!ct_storage_unpack(s->packet,
                           ENDING_STAR_BYTES + ENDING_CARD_TILE_BYTES + ENDING_CARD_MAP_BYTES,
                           ct_ending_stars_packet)) {
        return 0;
    }
    const uint8_t *part = load_sprite_rows((const uint8_t *)s->packet, STAR_ROW, ENDING_STAR_BYTES);
    load_sprite_rows(part, CARD_ROW, ENDING_CARD_TILE_BYTES);
    ending_load_letters(s->packet);
    return 1;
}

/* $8D1A: rows of four tiles, repeated across, the next four on the next row. */
static void glitter_map(void)
{
    volatile uint16_t *map = (volatile uint16_t *)(uintptr_t)(PLANET_TILES + GLITTER_SCREEN * 0x800);
    for (unsigned cell = 0; cell < 32 * 32; cell++) {
        map[cell] = (uint16_t)((cell >> 5 & 3) << 2 | (cell & 3));
    }
}

/* The planet, and the list's and the glitter's layers, which the original loads later in small
   parts while the planet is shown. */
static int load_planet(EndingSpace *s)
{
    if (!ct_storage_unpack(s->packet,
                           ENDING_PLANET_TILE_BYTES + ENDING_PLANET_MAP_BYTES + ENDING_GLITTER_BYTES,
                           ct_ending_planet_packet)) {
        return 0;
    }
    const uint8_t *part =
        ending_load_part((const uint8_t *)s->packet, PLANET_TILES, ENDING_PLANET_TILE_BYTES);
    part = ending_load_part(part, PLANET_TILES + PLANET_SCREEN * 0x800, ENDING_PLANET_MAP_BYTES);
    ending_load_part(part, PLANET_TILES + GLITTER_BLOCK * 0x4000, ENDING_GLITTER_BYTES);
    glitter_map();
    ending_roll_map();
    return 1;
}

int ending_space_reload(void)
{
    EndingSpace *s = space();
    return s->screen == SCREEN_STARS ? load_stars(s) : load_planet(s);
}

/* ------------------------------------------------------- the script's calls -- */
static void hold(EndingCanvas *c, unsigned refreshes, int load)
{
    c->reload = (uint8_t)refreshes;
    c->load_due = (uint8_t)load;
}

static void show_base_palette(uint8_t *w)
{
    memcpy(w + 0x2200, w + 0x2000, ENDING_CGRAM_COLOURS * 2); /* $38AF */
}

static void open_stars(EndingCanvas *c, uint8_t *w)
{
    enum { LOAD_REFRESHES = 1 };

    memset(space(), 0, sizeof(EndingSpace));
    c->scene = ENDING_SPACE;
    memcpy(w + 0x2120, ct_ending_star_palette, ENDING_PALETTE_ROW_BYTES); /* 8BF1 */
    show_base_palette(w);
    hold(c, LOAD_REFRESHES, 1);
}

static const uint8_t *planet_palette(void)
{
    uint32_t *room = space()->packet;
    return ct_storage_unpack(room, ENDING_PLANET_PALETTE_BYTES, ct_ending_planet_palette_packet)
               ? (const uint8_t *)room
               : 0;
}

static int open_planet(EndingCanvas *c, uint8_t *w)
{
    enum { LOAD_REFRESHES = 22 };

    static const uint16_t text_colours[4] = {0x0000, 0x77BD, 0x4631, 0x1CE7}; /* 8CB2 */
    const uint8_t *colours = planet_palette();
    if (!colours) {
        return -1;
    }
    memcpy(w + 0x2020, colours, ENDING_PLANET_COLOUR_BYTES); /* 8C82 */
    for (unsigned i = 0; i < 4; i++) {
        store16(w + 0x2000 + i * 2, text_colours[i]);
    }
    show_base_palette(w);
    space()->screen = SCREEN_PLANET;
    hold(c, LOAD_REFRESHES, 1);
    return 1;
}

static int card_colours(uint8_t *w)
{
    const uint8_t *colours = planet_palette();
    if (!colours) {
        return -1;
    }
    colours += ENDING_PLANET_COLOUR_BYTES;
    memcpy(w + 0x21E0, colours, ENDING_PALETTE_ROW_BYTES); /* 8DFD */
    memcpy(w + 0x2000, colours + ENDING_PALETTE_ROW_BYTES, ENDING_PALETTE_ROW_BYTES); /* 8E0A */
    show_base_palette(w);
    return 1;
}

int ending_space_has_call(unsigned address)
{
    return address == CALL_STARS || address == CALL_PLANET || address == CALL_LIST ||
           address == CALL_CARD;
}

int ending_space_call(EndingCanvas *c, uint8_t *w, unsigned address)
{
    switch (address) {
    case CALL_STARS:
        open_stars(c, w);
        return 1;
    case CALL_PLANET:
        return open_planet(c, w);
    case CALL_LIST:
        hold(c, 1, 0); /* its art is loaded; the original's unpacking takes a refresh */
        return 1;
    default:
        return card_colours(w);
    }
}

/* ------------------------------------------------------------- the hooks -- */
/* $7E:9E2B: the planet without a turn. */
static void place_planet(EndingCanvas *c, const uint8_t *w)
{
    int scale = (int16_t)load16(w + 0x0A00);
    EndingPlane plane = {scale,
                         0,
                         0,
                         scale,
                         load16(w + 0x0A02),
                         load16(w + 0x0A04),
                         load16(w + 0x0A06),
                         load16(w + 0x0A08)};
    ending_show_plane(c, &plane, CROP_TOP);
}

int ending_space_hook(EndingCanvas *c, uint8_t *w, unsigned address)
{
    EndingSpace *s = space();
    switch (address) {
    case 0x380B: {
        EndingView view = {CROP_TOP, CROP_TOP, ENDING_CROP_X};
        c->clock++;
        ending_place_sprites(c, w, &view, s->screen == SCREEN_STARS ? 0 : ENDING_SEMI_TRANSPARENT);
        return 1;
    }
    case 0x9E2B:
        place_planet(c, w);
        return 1;
    case 0x8D56:
        ending_roll_fades(&s->roll, w);
        s->screen = SCREEN_LIST;
        return 1;
    case 0x9EFC:
        ending_roll_upload(&s->roll, s->packet, w);
        return 1;
    case 0x8E44:
        s->screen = SCREEN_CARD;
        return 1;
    case 0x8E88: /* $210F-$2110: the glitter's scroll */
        c->registers[5] = ENDING_CROP_X | (load16(w + 0x0A04) + CROP_TOP + 1) << 16;
        return 1;
    case 0x3176: /* an RTS */
    case 0x8C05: /* the logic's own */
    case 0x9F2B: /* art that came with the planet */
    case 0x9F39:
    case 0x9F47:
    case 0x9F73:
        return 1;
    default:
        return -1;
    }
}

/* $7E:99FA: "The End". */
int ending_space_task(uint8_t *w, unsigned address)
{
    enum { CARD_TASK = 0x99FA, CARD_LIST = 0xA1A1, CARD_X = 0x3C, CARD_Y = 0x90 };

    if (address != CARD_TASK) {
        return -1;
    }
    store16(w + 0x15, CARD_X);
    store16(w + 0x17, CARD_Y);
    epoch_crash_oam_list(w, CARD_LIST);
    return 1;
}

void ending_space_window(const uint8_t *w)
{
    enum { CORNERS = 0x0360 };

    EndingSpace *s = space();
    field_quad_build(s->quad, w + CORNERS);
    for (unsigned y = 0; y < ENDING_SHOWN_LINES; y++) {
        unsigned span = s->quad[y + CROP_TOP];
        int left = (int)(span & 255) - ENDING_CROP_X, right = (int)(span >> 8) + 1 - ENDING_CROP_X;
        left = left < 0 ? 0 : left;
        right = right > CTA_SCREEN_W ? CTA_SCREEN_W : right;
        s->window[y] = left < right ? (uint32_t)(left << 8 | right) : 0;
    }
}

/* ----------------------------------------------------------- the picture -- */
enum { LIST_LAYER = 0x100, GLITTER_LAYER = 0x200, PLANET_LAYER = 0x400, SPRITES = 0x1000 };

enum { PLANET_AND_BACKDROP = 0x2400, FULL_WEIGHTS = 0x1010 };

static void show_list(const EndingSpace *s, uint32_t *r, const uint8_t *w)
{
    enum { DARKEN_LIST = 0x01 | 3 << 6 };

    r[0] |= LIST_LAYER;
    r[4] = ending_roll_scroll(w, CROP_TOP);
    r[20] = DARKEN_LIST;
    r[21] = s->roll.fade[0];
    ending_roll_lines(&s->roll);
}

/* The glitter, only inside the window that sweeps over it. */
static void show_glitter(const EndingSpace *s, uint32_t *r)
{
    enum { WINDOW_0 = 0x2000, EVERYTHING = 0x3F, NO_GLITTER = 0x3D, ADD_GLITTER = 0x02 | 1 << 6 };

    r[0] |= GLITTER_LAYER | WINDOW_0;
    r[16] = s->window[0];
    r[17] = ENDING_SHOWN_LINES;
    r[18] = EVERYTHING | (uint32_t)NO_GLITTER << 16;
    r[20] |= ADD_GLITTER;
    g_video.raster_lines = s->window + 1;
    g_video.raster_first = 16;
    g_video.raster_width = 1;
}

void ending_space_render(EndingCanvas *c, const uint8_t *w)
{
    enum { MODE_1 = 1, PLANET_CONTROL = PLANET_SCREEN << 8 | 1 << 14 | 3 };

    enum { GLITTER_CONTROL = GLITTER_SCREEN << 8 | GLITTER_BLOCK << 2 | 2 };

    const EndingSpace *s = space();
    uint32_t *r = c->registers;
    r[0] = MODE_1 | SPRITES | (s->screen == SCREEN_STARS ? 0 : PLANET_LAYER);
    r[1] = 8;
    r[2] = (ENDING_ROLL_CONTROL | 1) | (uint32_t)GLITTER_CONTROL << 16;
    r[3] = PLANET_CONTROL;
    r[20] = PLANET_AND_BACKDROP | (uint32_t)FULL_WEIGHTS << 16;
    r[21] = 0;
    g_video.raster = r;
    g_video.raster_width = 0;
    if (s->screen == SCREEN_LIST) {
        show_list(s, r, w);
    } else if (s->screen == SCREEN_CARD) {
        show_glitter(s, r);
    }
}
