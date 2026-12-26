/* The credits' night sky: the moon growing behind the balloons, then the moon over the clouds.
   The moon is one affine layer. The original switches from Mode 7 to Mode 1 at the line where the
   clouds begin; here the clouds are two text layers that are empty above it. Every sprite is
   semi-transparent, as over the world, and opaque inside the balloons' rectangle. */
#pragma GCC optimize("O2")
#include "byte_access.h"
#include "ending_assets.h"
#include "ending_canvas.h"
#include "storage_packet.h"
#include <string.h>

enum {
    CROP_TOP = 20,    /* the moon and the staff pages */
    CLOUDS_TOP = 51,  /* the clouds begin near line 160 and would lie below the picture */
    HANGING_TOP = 46, /* the balloons under the moon, with their passengers */
    SCREEN_BYTES = 0x800,
    MOON_TILES = 0x06000000,
    CLOUD_BLOCK = 1,
    CLOUD_TILES = 0x06004000,
    MOON_SCREEN = 12,
    FRONT_SCREEN = 13,
    BACK_SCREEN = 14,
    BALLOON_TILES = 0x06016000, /* $5800: the row where the other endings keep the Epoch */
    OBJ_ROW_BYTES = 32 * 32,
    SNES_ROW_BYTES = 16 * 32
};

typedef struct EndingSky {
    uint8_t clouds;
    uint32_t packet[];
} EndingSky;

typedef char SkyFits[(sizeof(EndingSky) + ENDING_SKY_BYTES <= ENDING_SCENE_BYTES) ? 1 : -1];

static EndingSky *sky(void)
{
    return ending_scene_memory();
}

/* ------------------------------------------------------------- loading -- */
static uint32_t screen_address(unsigned block)
{
    return MOON_TILES + block * SCREEN_BYTES;
}

/* A cloud map's rows, then empty ones to the map's end. */
static const uint8_t *load_clouds(const uint8_t *part, unsigned block, unsigned bytes)
{
    uint32_t address = screen_address(block);
    part = ending_load_part(part, address, bytes);
    platform_fill32(0, (volatile void *)(uintptr_t)(address + bytes), (SCREEN_BYTES - bytes) / 4);
    return part;
}

int ending_sky_reload(void)
{
    EndingSky *s = sky();
    if (!ct_storage_unpack(s->packet, ENDING_SKY_BYTES, ct_ending_sky_packet)) {
        return 0;
    }
    const uint8_t *part = (const uint8_t *)s->packet;
    part = ending_load_part(part, MOON_TILES, ENDING_MOON_TILE_BYTES);
    part = ending_load_part(part, screen_address(MOON_SCREEN), ENDING_MOON_MAP_BYTES);
    part = ending_load_part(part, CLOUD_TILES, ENDING_CLOUD_TILE_BYTES);
    part = load_clouds(part, FRONT_SCREEN, ENDING_FRONT_CLOUD_BYTES);
    load_clouds(part, BACK_SCREEN, ENDING_BACK_CLOUD_BYTES);
    return 1;
}

int ending_balloon_load(uint32_t *room, unsigned view)
{
    static const uint32_t *const packets[ENDING_BALLOON_VIEWS] = {
        ct_ending_balloon_far_packet, ct_ending_balloon_moon_packet, ct_ending_balloon_top_packet,
        ct_ending_balloon_cloud_packet};
    unsigned bytes = view ? ENDING_BALLOON_BYTES : ENDING_BALLOON_FAR_BYTES;
    if (!ct_storage_unpack(room, bytes, packets[view])) {
        return 0;
    }
    const uint8_t *tiles = (const uint8_t *)room;
    for (unsigned row = 0; row < bytes / SNES_ROW_BYTES; row++) {
        tiles = ending_load_part(tiles, BALLOON_TILES + row * OBJ_ROW_BYTES, SNES_ROW_BYTES);
    }
    return 1;
}

/* ------------------------------------------------------- the script's calls -- */
/* $7E:8A01. */
static int open_moon(EndingCanvas *c, uint8_t *w)
{
    enum { LOAD_REFRESHES = 7 };

    EndingSky *s = sky();
    memset(s, 0, sizeof *s);
    c->scene = ENDING_SKY;
    memcpy(w + 0x2000, ct_ending_sky_palette, ENDING_SKY_COLOUR_BYTES); /* 8AB3 */
    memcpy(w + 0x2200, w + 0x2000, ENDING_CGRAM_COLOURS * 2);           /* 8AC4 JSR $38AF */
    c->reload = LOAD_REFRESHES;
    c->load_due = 1;
    return 1;
}

int ending_sky_has_call(unsigned address)
{
    return address == 0x8A01 || address == 0x8AF5;
}

int ending_sky_call(EndingCanvas *c, uint8_t *w, unsigned address)
{
    if (address == 0x8A01) {
        return open_moon(c, w);
    }
    store16(w + 0x1406, 0xFF70); /* 8B3F */
    sky()->clouds = 1;
    return 1;
}

/* ------------------------------------------------------------- the hooks -- */
/* The SNES line at the top for the balloons. Over the clouds they rise from the clouds' part of
   the picture into the moon's, 31 lines apart. */
static int balloon_top(const uint8_t *w)
{
    enum { LOWEST = 183, HIGHEST = 110, APART = CLOUDS_TOP - CROP_TOP };

    int y = w[0x9070] + w[0x9073];
    if (!sky()->clouds) {
        return HANGING_TOP;
    }
    y = y > LOWEST ? LOWEST : y < HIGHEST ? HIGHEST : y;
    return CROP_TOP + (y - HIGHEST) * APART / (LOWEST - HIGHEST);
}

/* $7E:9E2B under the moon alone; over the clouds the scroll comes from the list at $9043. */
static void place_moon(EndingCanvas *c, const uint8_t *w, unsigned scroll)
{
    int scale = (int16_t)load16(w + 0x0A00);
    EndingPlane plane = {scale,
                         0,
                         0,
                         scale,
                         load16(w + scroll),
                         load16(w + scroll + 2),
                         load16(w + 0x0A06),
                         load16(w + 0x0A08)};
    ending_show_plane(c, &plane, CROP_TOP);
}

/* $7E:8B52: page A's r5 is the line where the clouds begin; the moon sinks with them. */
static void place_clouds(EndingCanvas *c, uint8_t *w)
{
    enum { FRONT_BELOW = 0x31, BACK_ABOVE = 0x20 };

    unsigned line = load16(w + 0x0A0A);
    unsigned front = 0u - (line + FRONT_BELOW);
    store16(w + 0x1406, front);
    store16(w + 0x140E, 0x80 - line);
    store16(w + 0x140C, 0xFF50);
    c->registers[4] = (c->registers[4] & 0xFFFF) | (front + CLOUDS_TOP + 1) << 16;
    c->registers[5] = (c->registers[5] & 0xFFFF) | (front + BACK_ABOVE + CLOUDS_TOP + 1) << 16;
}

/* $7E:9E19: the two cloud layers' own drift. */
static void drift(EndingCanvas *c, uint8_t *w)
{
    store16(w + 0x1404, load16(w + 0x0A02));
    c->registers[4] =
        (c->registers[4] & 0xFFFF0000) | ((load16(w + 0x0A02) + ENDING_CROP_X) & 0xFFFF);
    c->registers[5] =
        (c->registers[5] & 0xFFFF0000) | ((load16(w + 0x0A0E) + ENDING_CROP_X) & 0xFFFF);
    place_moon(c, w, 0x140C);
}

int ending_sky_hook(EndingCanvas *c, uint8_t *w, unsigned address)
{
    switch (address) {
    case 0x380B: {
        EndingView view = {balloon_top(w), CROP_TOP, ENDING_CROP_X};
        c->clock++;
        ending_place_sprites(c, w, &view, ENDING_SEMI_TRANSPARENT);
        return 1;
    }
    case 0x9E2B:
        place_moon(c, w, 0x0A02);
        return 1;
    case 0x9E19:
        drift(c, w);
        return 1;
    case 0x8B52:
        place_clouds(c, w);
        return 1;
    case 0x9CE2:
        return ending_balloon_load(sky()->packet, w[0xA3] & 3) ? 1 : -1;
    case 0x3176: /* an RTS */
        return 1;
    default:
        return -1;
    }
}

/* ----------------------------------------------------------- the picture -- */
void ending_sky_render(EndingCanvas *c, const uint8_t *w)
{
    enum { MODE_1 = 1, CLOUDS = 0x300, MOON = 0x400, SPRITES = 0x1000, WINDOW_0 = 0x2000 };

    enum {
        FRONT_CONTROL = FRONT_SCREEN << 8 | CLOUD_BLOCK << 2,
        BACK_CONTROL = BACK_SCREEN << 8 | CLOUD_BLOCK << 2 | 2,
        MOON_CONTROL = MOON_SCREEN << 8 | 3,
        OPAQUE = 0x1F,
        EVERYTHING = 0x3F,
        ADD_TO_MOON = 0x2400,
        FULL_WEIGHTS = 0x1010,
        BACK_CLOUDS_BELOW = 0x11
    };

    uint32_t *r = c->registers;
    /* The maps repeat after 256 lines, but the clouds do not return once they have sunk. */
    int clouds = sky()->clouds &&
                 load16(w + 0x0A0A) + BACK_CLOUDS_BELOW < CLOUDS_TOP + ENDING_SHOWN_LINES;
    r[0] = MODE_1 | MOON | SPRITES | WINDOW_0 | (clouds ? CLOUDS : 0);
    r[1] = 8;
    r[2] = FRONT_CONTROL | (uint32_t)BACK_CONTROL << 16;
    r[3] = MOON_CONTROL;
    ending_opaque_window(r, w, balloon_top(w));
    r[18] = OPAQUE | (uint32_t)EVERYTHING << 16;
    r[20] = ADD_TO_MOON | (uint32_t)FULL_WEIGHTS << 16;
    r[21] = 0;
    g_video.raster = r;
    g_video.raster_width = 0;
}
