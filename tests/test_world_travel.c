#include "world.h"
#include "world_refuge.h"
#include "world_ambient_assets.h"
#include "visit_rooms.h"
#include "world_labels.h"
#include "field_menu.h"
#include "dream_progress.h"
#include "sanctum.h"
#include "save.h"
#include <string.h>
#include <stddef.h>

extern EventVm *world_test_events(void);
uint32_t world_travel_test_count, world_travel_test_fail_line;
/* The line kept is the innermost, where a helper's own check failed. */
#define CHECK(c)                                        \
    do {                                                \
        ++world_travel_test_count;                      \
        if (!(c)) {                                     \
            if (!world_travel_test_fail_line) {         \
                world_travel_test_fail_line = __LINE__; \
            }                                           \
            return 1;                                   \
        }                                               \
    } while (0)

static void vehicle_word(WorldAmbient *a, unsigned address, unsigned value)
{
    world_ambient_write(a, address, (uint8_t)value);
    world_ambient_write(a, address + 1, (uint8_t)(value >> 8));
}

static unsigned vehicle_read_word(WorldAmbient *a, unsigned address)
{
    return world_ambient_read(a, address) | (unsigned)world_ambient_read(a, address + 1) << 8;
}

/* Prepared source object arena, not an earned story route. Reuses the large
   completed world fixture and adds no permanent scratch allocation. */
static WorldAmbient *vehicle_fixture(unsigned era, unsigned type)
{
    WorldState *w = (WorldState *)(void *)world_test_events();
    EventVm *v = &w->events;
    WorldAmbient *a = &w->ambient;
    unsigned slot;
    world_init(w);
    v->global[0] = 0xD5;
    v->system[0x2980] = 0;
    v->system[0x2981] = v->system[0x2982] = 0x80;
    v->system[0x27E] = v->system[0x28F] = 0;
    memset(v->system + 0x290, 0, 0x1E);
    world_ambient_begin(a, era, 0, 272, 288, v->global, v->system + 0x2980);
    world_ambient_vehicle_load(a, v->system, v->global);
    for (slot = 0xB30; slot < 0x1B30; slot += 0x40) {
        vehicle_word(a, slot, 0);
    }
    vehicle_word(a, 0xB30, type == 2 ? 0x42DD : 0x4CC5);
    vehicle_word(a, 0xB70, type == 2 ? 0x495E : 0x504B);
    vehicle_word(a, 0xBB0, 0x309E);
    vehicle_word(a, 0xBF0, 0x3404);
    vehicle_word(a, 0x283, 400);
    vehicle_word(a, 0x285, 400);
    vehicle_word(a, type == 2 ? 0x290 : 0x29A, 400);
    vehicle_word(a, type == 2 ? 0x292 : 0x29C, 400);
    vehicle_word(a, 0x29F, 0x1F0 + era);
    world_ambient_write(a, type == 2 ? 0x294 : 0x29E, type == 2 ? 0xA0 : 0x80);
    for (slot = 0; slot < 8; slot++) {
        world_ambient_write(a, 0x1B9B + slot, 0x11);
    }
    world_ambient_tick(a, 272, 288); /* Original parked/member initialization. */
    return a;
}

static void vehicle_frame(WorldAmbient *a, unsigned held, unsigned pressed)
{
    world_ambient_vehicle_input(a, (uint16_t)held, (uint16_t)pressed);
    world_ambient_tick(a, world_ambient_camera_x(a), world_ambient_camera_y(a));
    world_ambient_write(a, 0x281, world_ambient_read(a, 0x280));
}

/* The time gauge (C2:261D): Y fades the world out for $12 frames before
   the gauge shows; its needle then rests on the Epoch's era. */
static const uint8_t gauge_corners_1000[6] = {94, 100, 130, 115, 133, 108};
static const uint8_t gauge_corners_600[6] = {93, 124, 133, 115, 130, 108};

static int gauge_open_in(WorldAmbient *a)
{
    enum { WORLD_FADE_FRAMES = 0x12 };

    unsigned frame;
    vehicle_frame(a, 1, 1);
    CHECK(world_ambient_read(a, 0x27C) == 8);
    for (frame = 0; frame < WORLD_FADE_FRAMES && !world_ambient_gauge_shown(a); frame++) {
        CHECK(world_ambient_brightness(a) < 15 || frame < 2);
        vehicle_frame(a, 0, 0);
    }
    CHECK(world_ambient_gauge_shown(a) && frame == WORLD_FADE_FRAMES);
    vehicle_frame(a, 0, 0);
    return 0;
}

/* The needle's era ($1BB7) and C2:6CC1's corners, as the SNES draws them. */
static int gauge_check_era(WorldAmbient *a, unsigned era, const uint8_t corners[6])
{
    unsigned k;
    const uint8_t *needle = world_ambient_gauge_needle(a);
    CHECK(world_ambient_read(a, 0x1BB7) == era);
    for (k = 0; k < 6; k++) {
        CHECK(needle[k] == corners[k]);
    }
    return 0;
}

/* C2:7504 fades the plane's row 0 toward one $7E:C0x0 row after another,
   each over $180 frames. A fade that finds its row taken ends itself
   (C2:1E8B), so the next one always runs: colour 15 passes the SNES's
   values $0133 and then $0122. */
static int gauge_plane_cycles(WorldAmbient *a)
{
    enum { PLANE_COLOUR = 15, FIRST = 0x0133, SECOND = 0x0122, FRAMES = 900 };

    unsigned frame, reached = 0;
    for (frame = 0; frame < FRAMES && reached < 2; frame++) {
        unsigned colour = a->block.palette_staging[0][PLANE_COLOUR];
        if (colour == (reached ? SECOND : FIRST)) {
            ++reached;
        }
        vehicle_frame(a, 0, 0);
    }
    CHECK(reached == 2);
    return 0;
}

/* From the frame A or B leaves $027C at 7, the gauge fades out for $12
   frames, then the world fades in and $027C returns to 1 $11 frames later
   (C2:6AA6-26A2). */
static int gauge_close_out(WorldAmbient *a)
{
    enum { GAUGE_FADE_FRAMES = 0x12, RETURN_FRAMES = 0x11 };

    unsigned frame;
    CHECK(world_ambient_read(a, 0x27C) == 7);
    for (frame = 0; frame < GAUGE_FADE_FRAMES && world_ambient_gauge_shown(a); frame++) {
        vehicle_frame(a, 0, 0);
    }
    CHECK(!world_ambient_gauge_shown(a) && frame == GAUGE_FADE_FRAMES);
    for (frame = 0; frame < RETURN_FRAMES + 1 && world_ambient_read(a, 0x27C) == 7; frame++) {
        vehicle_frame(a, 0, 0);
    }
    CHECK(world_ambient_read(a, 0x27C) != 7);
    return 0;
}

static int vehicle_tiles_match(const WorldAmbient *ambient, unsigned source, unsigned lower_source)
{
    /* C3:E030's animation ($18) writes four pairs, two per sheet row. */
    enum { UPPER_ROW = 0x180 * 8, LOWER_ROW = 0x190 * 8, PAIR_WORDS = 16 };

    CHECK(world_ambient_object_word(ambient, UPPER_ROW) == ct_world_obj_anim_tiles + source);
    CHECK(world_ambient_object_word(ambient, LOWER_ROW) == ct_world_obj_anim_tiles + lower_source);
    CHECK(world_ambient_object_word(ambient, UPPER_ROW + PAIR_WORDS * 2) ==
          ct_world_obj_anim_tiles + source + 0x400 / 4);
    CHECK(world_ambient_object_word(ambient, LOWER_ROW + PAIR_WORDS * 2) ==
          ct_world_obj_anim_tiles + lower_source + 0x400 / 4);
    return 0;
}

enum { BEDROOM_SONG = 0x12 }; /* scene 271 */

static int vehicle_tests(void)
{
    WorldAmbient *a;
    WorldState *w = (WorldState *)(void *)world_test_events();
    unsigned frame, type, at;
    for (type = 2; type <= 3; type++) {
        a = vehicle_fixture(type == 2 ? 0 : 3, type);
        at = type == 2 ? 0x290 : 0x29A;
        CHECK(world_ambient_vehicle_mode(a) == 0);
        if (type == 2 && vehicle_tiles_match(a, 0, 0x200 / 4)) {
            return 1;
        }
        vehicle_frame(a, 0x80, 0x80);
        CHECK(world_ambient_vehicle_mode(a) == 4);
        for (frame = 0; frame < 90; frame++) {
            vehicle_frame(a, 0, 0);
        }
        CHECK(world_ambient_vehicle_mode(a) == type);
        CHECK(world_ambient_read(a, at + 4) & 0x40);
        CHECK(world_ambient_read(a, 0xB32) == 3);
        CHECK(a->sprite_count >= 2); /* vehicle and source shadow are real sprites */
        for (frame = 0; frame < 16 && vehicle_read_word(a, at) == 400; frame++) {
            vehicle_frame(a, 0x100, frame ? 0 : 0x100);
        }
        CHECK(frame < 16);
        CHECK(vehicle_read_word(a, at) > 400);
        while (world_ambient_read(a, 0xB32) == 4) {
            vehicle_frame(a, 0, 0);
        }
        CHECK((vehicle_read_word(a, at) & 7) == 0);
        CHECK(vehicle_read_word(a, at + 2) == 400);
        world_ambient_vehicle_store(a, w->events.system);
        CHECK(w->events.system[0x27E] == type && w->events.system[0x28F] == type);
        /* The bedroom's song, which world_init left there; the Epoch's is $13. */
        CHECK(w->events.system[SAVED_WORLD_SONG] == BEDROOM_SONG);
        CHECK((w->events.system[at] | (unsigned)w->events.system[at + 1] << 8) ==
              vehicle_read_word(a, at));
        vehicle_frame(a, 0x80, 0x80);
        if (type == 2) {
            unsigned i, region_song = 0;
            for (i = 0; i < a->audio_count; i++) {
                if (a->audio[i][0] == 0x10 && a->audio[i][1] == 0x11) {
                    region_song = 1;
                }
            }
            CHECK(region_song); /* Source region table, not stale field song0. */
        }
        for (frame = 0; frame < 90 && world_ambient_vehicle_mode(a); frame++) {
            vehicle_frame(a, 0, 0);
        }
        CHECK(frame < 90);
        CHECK(!(world_ambient_read(a, at + 4) & 0x43));
        CHECK(world_ambient_read(a, 0x28F) == 0);
        CHECK(vehicle_read_word(a, 0x283) == vehicle_read_word(a, at));
    }
    a = vehicle_fixture(0, 2);
    vehicle_frame(a, 0x80, 0x80);
    for (frame = 0; frame < 90; frame++) {
        vehicle_frame(a, 0, 0);
    }
    if (gauge_open_in(a) || gauge_check_era(a, 3, gauge_corners_1000) || gauge_plane_cycles(a)) {
        return 1;
    }
    CHECK(world_ambient_vehicle_gauge_world(a, 5) == 0x1F6); /* story >=CC */
    CHECK(world_ambient_vehicle_gauge_world(a, 7) == 0);
    vehicle_frame(a, 8, 8);
    if (gauge_close_out(a)) {
        return 1;
    }
    for (frame = 0; frame < 3; frame++) {
        vehicle_frame(a, 0, 0);
    }
    CHECK(!(world_ambient_read(a, 0x294) & 0x10));
    CHECK(world_ambient_read(a, 0xB32) == 3);
    if (gauge_open_in(a)) {
        return 1;
    }
    vehicle_frame(a, 0x400, 0x400);
    for (frame = 0; frame < 100 && world_ambient_read(a, 0x1BB7) != 4; frame++) {
        vehicle_frame(a, 0, 0);
    }
    CHECK(frame < 100);
    if (gauge_check_era(a, 4, gauge_corners_600)) {
        return 1;
    }
    CHECK(world_ambient_vehicle_gauge_world(a, 4) == 0x1F1);
    vehicle_frame(a, 0x80, 0x80);
    if (gauge_close_out(a)) {
        return 1;
    }
    for (frame = 0; frame < 1600 && !a->exit_pending; frame++) {
        vehicle_frame(a, 0, 0);
    }
    CHECK(frame < 1600);
    CHECK(a->exit_scene == 0x1F1);
    CHECK(vehicle_read_word(a, 0x29F) == 0x1F1);
    CHECK(world_ambient_read(a, 0x27C) == 2);
    /* Original world's forbidden landing rectangle refuses A. */
    a = vehicle_fixture(0, 2);
    vehicle_word(a, 0x290, 0x48 * 8);
    vehicle_word(a, 0x292, 0x68 * 8);
    world_ambient_write(a, 0x294, 0xE1);
    world_ambient_write(a, 0x27E, 2);
    world_ambient_write(a, 0x28F, 2);
    world_ambient_write(a, 0xB32, 0);
    vehicle_frame(a, 0, 0);
    vehicle_frame(a, 0x80, 0x80);
    CHECK(world_ambient_read(a, 0xB32) == 3);
    CHECK(world_ambient_read(a, 0x294) & 0x40);
    /* An Epoch parked on Crono's house must consume A before the native
       entrance host, just as the source boarding manager does. */
    world_init(w);
    w->events.global[0] = 0xd5;
    w->events.system[0x290] = 0xb8;
    w->events.system[0x291] = 1;
    w->events.system[0x292] = 0x18;
    w->events.system[0x293] = 1;
    w->events.system[0x294] = 0xa0;
    w->events.system[0x29f] = 0xf0;
    w->events.system[0x2a0] = 1;
    CHECK(world_resume(w, 496, 440, 280, 1));
    for (frame = 0; frame < 40; frame++) {
        world_tick(w, 0);
    }
    CHECK(world_ambient_vehicle_can_board(&w->ambient));
    world_tick(w, GAME_KEY_A);
    CHECK(w->scene->id == 496 && world_ambient_vehicle_mode(&w->ambient) != 0);
    return 0;
}

static int handoff_tests(void)
{
    static const struct {
        uint16_t pc, scene;
        uint8_t trigger, da, ce, x, y;
    } routes[] = {
        {0x0AAB, 107, 0x08, 2, 0xA5, 8, 9},
        {0x0C7B, 467, 0x10, 4, 6, 7, 10},
        {0x0E9E, 467, 0x20, 6, 0xA5, 7, 10},
    };

    WorldState *w = (WorldState *)(void *)world_test_events();
    unsigned i;
    for (i = 0; i < sizeof(routes) / sizeof(*routes); i++) {
        world_init(w);
        w->events.global[0] = 0xD5;
        w->events.global[0x1F6] = (uint8_t)(0x80 | routes[i].trigger);
        w->events.global[0xDA] = w->events.global[0xCE] = 0xA5;
        CHECK(world_resume(w, 502, 0, 0, 0));
        /* Prepared entry at the final commands of each original world script. */
        vehicle_word(&w->ambient, 0x0C30, 0);
        CHECK(world_ambient_start_script(&w->ambient, routes[i].pc, 0x7F));
        world_tick(w, 0);
        CHECK(w->scene->id == routes[i].scene && !w->events.fault);
        CHECK(w->events.global[0xDA] == routes[i].da && w->events.global[0xCE] == routes[i].ce);
        CHECK(w->events.global[0x1F6] == 0x80);
        CHECK(w->events.system[0x102] == routes[i].x && w->events.system[0x103] == routes[i].y);
    }
    return 0;
}

static int drift_tests(void)
{
    static const struct {
        uint16_t scene, cls;
        uint16_t scroll[3][3];
    } eras[] = {
        {498, 0x7702, {{3, 6, 0x8931}, {0, 8, 0x1262}, {0xFFFC, 10, 0x9B93}}},
        {500,
         0x77F2,
         {{0xFFF5, 0xFFFA, 0xADF4}, {0xFFE4, 0xFFF0, 0x5BE8}, {0xFFD3, 0xFFE6, 0x09DC}}},
    };

    WorldState *w = (WorldState *)(void *)world_test_events();
    WorldAmbient *a = &w->ambient;
    unsigned era, slot, drift, frame;
    for (era = 0; era < sizeof(eras) / sizeof(*eras); era++) {
        world_init(w);
        CHECK(world_resume(w, eras[era].scene, 400, 400, 0));
        world_ambient_tick(a, world_ambient_camera_x(a), world_ambient_camera_y(a));
        drift = 0;
        for (slot = 0x0B30; slot < 0x1B30; slot += 0x40) {
            if (vehicle_read_word(a, slot) == eras[era].cls) {
                drift = slot;
            } else {
                vehicle_word(a, slot, 0);
            }
        }
        CHECK(drift); /* The ordinary world startup spawned this class. */
        world_ambient_write(a, drift + 2, 0);
        vehicle_word(a, drift + 0x12, 0);
        vehicle_word(a, drift + 0x16, 0);
        vehicle_word(a, 0x24, 2);
        vehicle_word(a, 0x2A, 7);
        vehicle_word(a, 0x1BF1, 5);
        vehicle_word(a, 0x1BF3, 0xFFFD);
        world_ambient_write(a, 0x294, 0x10);
        world_ambient_tick(a, world_ambient_camera_x(a), world_ambient_camera_y(a));
        CHECK(vehicle_read_word(a, 0x24) == 2 && vehicle_read_word(a, 0x2A) == 7);
        CHECK(vehicle_read_word(a, 0x1BF1) == 5 && vehicle_read_word(a, 0x1BF3) == 0xFFFD);
        CHECK(world_ambient_read(a, drift + 2) == 0);
        world_ambient_write(a, 0x294, 0);
        for (frame = 0; frame < 3; frame++) {
            world_ambient_tick(a, world_ambient_camera_x(a), world_ambient_camera_y(a));
            CHECK(vehicle_read_word(a, 0x24) == eras[era].scroll[frame][0]);
            CHECK(vehicle_read_word(a, 0x2A) == eras[era].scroll[frame][1]);
            CHECK(vehicle_read_word(a, drift + 0x12) == eras[era].scroll[frame][2]);
            CHECK(vehicle_read_word(a, 0x1BF1) == 0 && vehicle_read_word(a, 0x1BF3) == 0);
        }
    }
    return 0;
}

/* C2:2D91: the worlds that show the Black Omen load its OBJ tiles at tile
   $C0 (tile 0 on $1F6) and its palette into an OBJ row chosen per world. */
static int omen_resource_tests(void)
{
    enum { OMEN_STORY = 0xD4, OMEN_FIRST_TILE = 0xC0, OBJ_ROW = 8, TILE_WORDS = 8 };

    static const struct {
        uint8_t era, flags_1f1, story, tile, row;
    } cases[] = {
        {0, 0x00, OMEN_STORY, OMEN_FIRST_TILE + 1, 1}, /* 1000 A.D. */
        {2, 0x00, OMEN_STORY, OMEN_FIRST_TILE + 1, 1}, /* 2300 A.D. */
        {1, 0x80, OMEN_STORY, OMEN_FIRST_TILE + 1, 2}, /* 600 A.D., $7F:01F1 bit 7 */
        {1, 0x00, OMEN_STORY, OMEN_FIRST_TILE + 1, 3},
        {6, 0x00, OMEN_STORY, 1, 0},     /* $1F6: tiles only */
        {0, 0x00, OMEN_STORY - 1, 0, 0}, /* before the Omen rises */
        {3, 0x00, OMEN_STORY, 0, 0},     /* 65,000,000 B.C. */
    };

    WorldState *w = (WorldState *)(void *)world_test_events();
    WorldAmbient *a = &w->ambient;
    unsigned i;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        world_init(w);
        w->events.global[0] = cases[i].story;
        w->events.global[0x1F1] = cases[i].flags_1f1;
        world_ambient_begin(a, cases[i].era, 0, 272, 288, w->events.global,
                            w->events.system + 0x2980);
        if (!a->active) {
            continue;
        }
        CHECK(a->omen_tile == cases[i].tile);
        if (cases[i].tile) {
            unsigned first = (cases[i].tile - 1u) * TILE_WORDS;
            CHECK(world_ambient_object_word(a, first) == ct_world_omen_tiles);
        }
        if (cases[i].row) {
            unsigned colour;
            for (colour = 0; colour < 16; colour++) {
                CHECK(a->block.palette_staging[OBJ_ROW + cases[i].row][colour] ==
                      ct_world_omen_palette[colour]);
            }
        }
    }
    return 0;
}

/* C2:49CF: while the Epoch flies over the Omen, $0294 bit 3 arms the entry
   and the place sign ($1B58, shown by $0282 bit 1) names it. A time trip
   ($0294 bit 4) or any other vehicle mode leaves both alone. */
static int omen_entry_tests(void)
{
    enum {
        OMEN_CLASS = 0x49CF,
        OMEN_SLOT = 0x0B30,
        EPOCH_FLYING = 2,
        ENTRY = 0x08,
        TIME_TRIP = 0x10,
        SIGN_SHOWN = 0x02,
        SIGN_BLACK_OMEN = 0x4C,
        OMEN_X = 0x0400,
        OMEN_Y = 0x0300,
        FAR = 0x0200
    };

    WorldState *w = (WorldState *)(void *)world_test_events();
    WorldAmbient *a = &w->ambient;
    unsigned slot;
    world_init(w);
    w->events.global[0] = 0xD5;
    world_ambient_begin(a, 0, 0, 272, 288, w->events.global, w->events.system + 0x2980);
    CHECK(a->active);
    for (slot = 0x0B30; slot < 0x1B30; slot += 0x40) {
        vehicle_word(a, slot, 0);
    }
    vehicle_word(a, OMEN_SLOT, OMEN_CLASS);
    vehicle_word(a, 0x02A2, OMEN_X);
    vehicle_word(a, 0x02A4, OMEN_Y);
    world_ambient_write(a, 0x027E, EPOCH_FLYING);
    vehicle_word(a, 0x0290, OMEN_X);
    vehicle_word(a, 0x0292, OMEN_Y);
    world_ambient_tick(a, 272, 288);
    CHECK(world_ambient_read(a, 0x0294) & ENTRY);
    CHECK(world_ambient_place_sign(a) == SIGN_BLACK_OMEN);
    CHECK(world_ambient_read(a, 0x0282) & SIGN_SHOWN);

    vehicle_word(a, 0x0290, OMEN_X + FAR);
    world_ambient_tick(a, 272, 288);
    CHECK(!(world_ambient_read(a, 0x0294) & ENTRY));
    CHECK(world_ambient_place_sign(a) == 0);

    vehicle_word(a, 0x0290, OMEN_X);
    world_ambient_write(a, 0x0294, TIME_TRIP);
    world_ambient_tick(a, 272, 288);
    CHECK(!(world_ambient_read(a, 0x0294) & ENTRY));

    world_ambient_write(a, 0x0294, 0);
    world_ambient_write(a, 0x027E, 0);
    world_ambient_tick(a, 272, 288);
    CHECK(!(world_ambient_read(a, 0x0294) & ENTRY));
    CHECK(world_ambient_place_sign(a) == 0);
    return 0;
}

/* A file saved where a mountain is walled now, with the Epoch parked in it too. */
static int refuge_tests(void)
{
    enum { WORLD_1999 = 503, CELL = 8, MOUNTAIN_X = 82, MOUNTAIN_Y = 39 };

    enum { EPOCH_X = 0x290, EPOCH_Y = 0x292, EPOCH_FLAGS = 0x294, EPOCH_WORLD = 0x29F };

    WorldState *w = (WorldState *)(void *)world_test_events();
    uint8_t *system = w->events.system;
    int x, y;

    world_init(w);
    system[EPOCH_FLAGS] = 0x80;
    system[EPOCH_WORLD] = WORLD_1999 & 255;
    system[EPOCH_WORLD + 1] = WORLD_1999 >> 8;
    system[EPOCH_X] = (MOUNTAIN_X * CELL) & 255;
    system[EPOCH_X + 1] = (MOUNTAIN_X * CELL) >> 8;
    system[EPOCH_Y] = (MOUNTAIN_Y * CELL) & 255;
    system[EPOCH_Y + 1] = (MOUNTAIN_Y * CELL) >> 8;
    CHECK(world_resume(w, WORLD_1999, MOUNTAIN_X * CELL, MOUNTAIN_Y * CELL, 0));
    CHECK(world_probe(w, w->player.x, w->player.y, 0));
    CHECK(world_refuge_loaded(w));
    x = w->player.x;
    y = w->player.y;
    CHECK(!world_probe(w, x, y, 0) && (x != MOUNTAIN_X * CELL || y != MOUNTAIN_Y * CELL));
    CHECK((system[EPOCH_X] | system[EPOCH_X + 1] << 8) == x);
    CHECK((system[EPOCH_Y] | system[EPOCH_Y + 1] << 8) == y);
    CHECK(world_refuge_loaded(w) && w->player.x == x && w->player.y == y);
    return 0;
}

enum {
    VISIT_MUSEUM = 4,
    VISIT_RELAY = 10,
    VISIT_SEED_VAULT = 16,
    VISIT_SERVICE_BAY = 17,
    VISIT_POLLINATOR_GALLERY = 22,
    VISIT_REPAIR_ROOM = 21,
    VISIT_SEED_LIBRARY = 23,
    VISIT_LAST_GARDEN = 24,
    VISIT_WATERWORKS = 25,
    VISIT_BORE_MONITOR = 26,
    VISIT_CIVIC_STORE = 28,
    VISIT_MEDINA_WOODS = 29,
    VISIT_FALLEN_STONE = 30,
    VISIT_ENEMY_LEVEL = 25,
    VISIT_FIRST_OBJECT = 8,
    /* The monitor before it takes two objects, one for each tile it is read from. */
    VISIT_BREAKER = VISIT_FIRST_OBJECT + 2,
    VISIT_FIRST_ENEMY = 10,
    VISIT_TREE_STATE = 0,
    VISIT_RELAY_STATE = 1,
    VISIT_NAMES_STATE = 2,
    VISIT_REPAIR_STATE = 7,
    VISIT_SPEED_CAPSULE = 0xCF,
    VISIT_ELIXIR = 0xC3,
    VISIT_MAGIC_CAPSULE = 0xCE
};

/* The test cartridge links no C library beyond the compiler's own copies. */
static int same_bytes(const uint8_t *a, const uint8_t *b, unsigned count)
{
    while (count && *a == *b) {
        a++;
        b++;
        count--;
    }
    return !count;
}

static int contains(const char *s, const char *needle)
{
    unsigned i;

    for (; *s; s++) {
        for (i = 0; needle[i] && s[i] == needle[i]; i++) {
        }
        if (!needle[i]) {
            return 1;
        }
    }
    return 0;
}

static int visit_test_enter(WorldState *w, unsigned room_id)
{
    enum { TILE = 16, FOOT_X = 8, FOOT_Y = 15, SETTLE = 40 };

    const CtVisitRoom *room = ct_visit_rooms + room_id - 1;
    unsigned frame;

    CHECK(world_resume(w, (uint16_t)(CT_VISIT_ROOM_FIRST + room_id - 1),
                       (int16_t)(room->arrival_x * TILE + FOOT_X),
                       (int16_t)(room->arrival_y * TILE + FOOT_Y), 0));
    /* An object can be spoken to once its setup has run. */
    for (frame = 0; frame < SETTLE; frame++) {
        world_tick(w, 0);
    }
    CHECK(!w->events.fault && w->visit_room == room_id);
    return 0;
}

/* Execute the actual field interaction and close its ordinary dialogue pages. The object's
   thread parks when it has spoken, so the conversation is given a fixed time. */
static int visit_test_talk(WorldState *w, unsigned object, const char *expected)
{
    enum { CONVERSATION = 240 };

    EventVm *vm = &w->events;
    unsigned frame, found = !expected;

    CHECK(event_activate(vm, (uint8_t)object));
    for (frame = 0; frame < CONVERSATION; frame++) {
        event_tick(vm, 0);
        if (vm->dialogue_active) {
            if (expected && contains(vm->dialogue_source, expected)) {
                found = 1;
            }
            event_dialogue_advance(vm);
        }
    }
    CHECK(!vm->fault && !vm->dialogue_active);
    CHECK(found);
    return 0;
}

/* Persist the live quest bytes through the normal world-map save and Continue path. */
static int visit_test_save(WorldState *w)
{
    enum { WORLD_1999 = 503, WORLD_CELL = 8, FACING_DOWN = 1, SLOT = 2, SETTLE = 40 };

    const CtVisitRoom *room = ct_visit_rooms + w->visit_room - 1;
    uint8_t expected[CT_VISIT_STATE_BYTES];
    unsigned frame;

    memcpy(expected, w->events.system + CT_VISIT_STATE_OFFSET, sizeof(expected));
    CHECK(world_resume(w, WORLD_1999, (int16_t)(room->world_x * WORLD_CELL),
                       (int16_t)(room->world_y * WORLD_CELL), FACING_DOWN));
    for (frame = 0; frame < SETTLE; frame++) {
        world_tick(w, 0);
    }
    CHECK(save_world(w, SLOT));
    CHECK(save_continue(w, SLOT));
    CHECK(same_bytes(expected, w->events.system + CT_VISIT_STATE_OFFSET, sizeof(expected)));
    return 0;
}

static int visit_tree_quest_tests(WorldState *w)
{
    EventVm *vm = &w->events;

    world_init(w);
    CHECK(!visit_test_enter(w, VISIT_LAST_GARDEN));
    CHECK(!visit_test_talk(w, VISIT_FIRST_OBJECT + 1, 0));
    CHECK(!vm->system[CT_VISIT_STATE_OFFSET + VISIT_TREE_STATE]);
    CHECK(!event_item_count(vm, VISIT_SPEED_CAPSULE));
    CHECK(!visit_test_talk(w, VISIT_FIRST_OBJECT, 0));
    CHECK(vm->system[CT_VISIT_STATE_OFFSET + VISIT_TREE_STATE] == 1);
    CHECK(!visit_test_talk(w, VISIT_FIRST_OBJECT, 0));
    CHECK(vm->system[CT_VISIT_STATE_OFFSET + VISIT_TREE_STATE] == 1);
    CHECK(!visit_test_talk(w, VISIT_FIRST_OBJECT + 1, 0));
    CHECK(vm->system[CT_VISIT_STATE_OFFSET + VISIT_TREE_STATE] == 2);
    CHECK(event_item_count(vm, VISIT_SPEED_CAPSULE) == 1);
    CHECK(!visit_test_save(w));
    CHECK(event_item_count(vm, VISIT_SPEED_CAPSULE) == 1);
    CHECK(!visit_test_enter(w, VISIT_SEED_LIBRARY));
    CHECK(!visit_test_enter(w, VISIT_LAST_GARDEN));
    CHECK(!visit_test_talk(w, VISIT_FIRST_OBJECT + 1, "new seedling"));
    CHECK(vm->system[CT_VISIT_STATE_OFFSET + VISIT_TREE_STATE] == 2);
    CHECK(event_item_count(vm, VISIT_SPEED_CAPSULE) == 1);
    return 0;
}

static int visit_relay_quest_tests(WorldState *w)
{
    EventVm *vm = &w->events;

    world_init(w);
    CHECK(!visit_test_enter(w, VISIT_RELAY));
    CHECK(!visit_test_talk(w, VISIT_FIRST_OBJECT, 0));
    CHECK(!event_item_count(vm, VISIT_ELIXIR));
    CHECK(!visit_test_enter(w, VISIT_BORE_MONITOR));
    CHECK(!visit_test_talk(w, VISIT_BREAKER, 0));
    CHECK(!vm->system[CT_VISIT_STATE_OFFSET + VISIT_RELAY_STATE]);
    CHECK(!visit_test_talk(w, VISIT_FIRST_OBJECT, 0));
    CHECK(vm->system[CT_VISIT_STATE_OFFSET + VISIT_RELAY_STATE] == 1);
    CHECK(!visit_test_talk(w, VISIT_BREAKER, 0));
    CHECK(vm->system[CT_VISIT_STATE_OFFSET + VISIT_RELAY_STATE] == 2);
    CHECK(!visit_test_enter(w, VISIT_RELAY));
    CHECK(!visit_test_talk(w, VISIT_FIRST_OBJECT, 0));
    CHECK(vm->system[CT_VISIT_STATE_OFFSET + VISIT_RELAY_STATE] == 3);
    CHECK(event_item_count(vm, VISIT_ELIXIR) == 1);
    CHECK(!visit_test_save(w));
    CHECK(!visit_test_enter(w, VISIT_RELAY));
    CHECK(!visit_test_talk(w, VISIT_FIRST_OBJECT, "All domes have acknowledged"));
    CHECK(event_item_count(vm, VISIT_ELIXIR) == 1);
    CHECK(!visit_test_enter(w, VISIT_BORE_MONITOR));
    CHECK(!visit_test_talk(w, VISIT_FIRST_OBJECT, 0));
    CHECK(!visit_test_talk(w, VISIT_BREAKER, 0));
    CHECK(vm->system[CT_VISIT_STATE_OFFSET + VISIT_RELAY_STATE] == 3);
    return 0;
}

static int visit_names_quest_tests(WorldState *w)
{
    EventVm *vm = &w->events;
    unsigned order;

    for (order = 0; order < 2; order++) {
        world_init(w);
        if (!order) {
            CHECK(!visit_test_enter(w, VISIT_CIVIC_STORE));
            CHECK(!visit_test_talk(w, VISIT_FIRST_OBJECT, 0));
            CHECK(vm->system[CT_VISIT_STATE_OFFSET + VISIT_NAMES_STATE] == 1);
        }
        CHECK(!visit_test_enter(w, VISIT_FALLEN_STONE));
        CHECK(!visit_test_talk(w, VISIT_FIRST_OBJECT, 0));
        CHECK(vm->system[CT_VISIT_STATE_OFFSET + VISIT_NAMES_STATE] == 2);
        CHECK(!event_item_count(vm, VISIT_MAGIC_CAPSULE));
        CHECK(!visit_test_talk(w, VISIT_FIRST_OBJECT, "old stone stays"));
        CHECK(!visit_test_enter(w, VISIT_CIVIC_STORE));
        CHECK(!visit_test_talk(w, VISIT_FIRST_OBJECT, 0));
        CHECK(vm->system[CT_VISIT_STATE_OFFSET + VISIT_NAMES_STATE] == 3);
        CHECK(event_item_count(vm, VISIT_MAGIC_CAPSULE) == 1);
        CHECK(!visit_test_save(w));
        CHECK(!visit_test_enter(w, VISIT_CIVIC_STORE));
        CHECK(!visit_test_talk(w, VISIT_FIRST_OBJECT, "new label"));
        CHECK(event_item_count(vm, VISIT_MAGIC_CAPSULE) == 1);
        CHECK(!visit_test_enter(w, VISIT_FALLEN_STONE));
        CHECK(!visit_test_talk(w, VISIT_FIRST_OBJECT, 0));
        CHECK(vm->system[CT_VISIT_STATE_OFFSET + VISIT_NAMES_STATE] == 3);
    }
    return 0;
}

static int visit_repair_tests(WorldState *w)
{
    EventVm *vm = &w->events;

    world_init(w);
    CHECK(!visit_test_enter(w, VISIT_MUSEUM));
    CHECK(!visit_test_talk(w, VISIT_FIRST_OBJECT + 1, "go clunk"));
    CHECK(!vm->system[CT_VISIT_STATE_OFFSET + VISIT_REPAIR_STATE]);
    CHECK(!visit_test_enter(w, VISIT_REPAIR_ROOM));
    CHECK(!visit_test_talk(w, VISIT_FIRST_OBJECT, 0));
    CHECK(vm->system[CT_VISIT_STATE_OFFSET + VISIT_REPAIR_STATE] == 1);
    CHECK(!visit_test_talk(w, VISIT_FIRST_OBJECT, "firmly seated"));
    CHECK(!visit_test_save(w));
    CHECK(!visit_test_enter(w, VISIT_MUSEUM));
    CHECK(!visit_test_talk(w, VISIT_FIRST_OBJECT + 1, "It works!"));
    CHECK(vm->system[CT_VISIT_STATE_OFFSET + VISIT_REPAIR_STATE] == 1);
    return 0;
}

/* Prepared outcomes exercise real formations and the field's battle acknowledgment. */
static int visit_encounter_tests(WorldState *w)
{
    static const struct {
        uint8_t room, state, enemies[3];
    } encounters[] = {
        {VISIT_SERVICE_BAY, 3, {105, 106, 106}},
        {VISIT_WATERWORKS, 4, {105, 106, 106}},
        {VISIT_MEDINA_WOODS, 5, {77, 77, 81}},
        {VISIT_FALLEN_STONE, 6, {29, 29, 76}},
    };

    enum { ENEMIES = 3, VICTORY_MASK = 7, LIMIT = 80, TILE = 16, ARENA_LEFT = 32, ARENA_TOP = 64 };

    EventVm *vm = &w->events;
    unsigned index, outcome, enemy, frame;

    for (index = 0; index < sizeof(encounters) / sizeof(encounters[0]); index++) {
        world_init(w);
        for (outcome = 0; outcome < 2; outcome++) {
            CHECK(!visit_test_enter(w, encounters[index].room));
            for (enemy = 0; enemy < ENEMIES; enemy++) {
                unsigned object = VISIT_FIRST_ENEMY + enemy;
                CHECK(vm->actors[object].defined && vm->actors[object].visible);
                CHECK(vm->actors[object].sprite == 256 + encounters[index].enemies[enemy]);
                CHECK(vm->system[0x1100 + object * 2] == 5);
                CHECK(vm->system[0x0B8C + enemy] == object * 2);
            }
            CHECK(event_touch(vm, VISIT_FIRST_ENEMY));
            for (frame = 0; frame < LIMIT && !(vm->system[0x117] & 1); frame++) {
                event_tick(vm, 0);
            }
            CHECK(frame < LIMIT && !vm->fault);
            CHECK(!vm->system[CT_VISIT_STATE_OFFSET + encounters[index].state]);
            battle_begin_at(&w->battle, vm, vm->actors[VISIT_FIRST_ENEMY].x - ARENA_LEFT,
                            (vm->actors[VISIT_FIRST_ENEMY].y / TILE) * TILE - ARENA_TOP);
            CHECK(w->battle.phase != BATTLE_OFF && w->battle.phase != BATTLE_UNSUPPORTED);
            CHECK((w->battle.present & 0x38) == 0x38);
            for (enemy = 0; enemy < ENEMIES; enemy++) {
                CHECK(w->battle.units[3 + enemy].id == encounters[index].enemies[enemy]);
                CHECK(w->battle.units[3 + enemy].stats.level >= VISIT_ENEMY_LEVEL);
            }
            w->battle.phase = BATTLE_VICTORY;
            w->battle.escaped = (uint8_t)!outcome;
            w->battle.defeated = outcome ? VICTORY_MASK : 0;
            battle_finish(&w->battle, vm);
            for (frame = 0; frame < LIMIT; frame++) {
                event_tick(vm, 0);
            }
            CHECK(!vm->fault);
            CHECK(vm->system[CT_VISIT_STATE_OFFSET + encounters[index].state] == outcome);
        }
        CHECK(!visit_test_save(w));
        CHECK(!visit_test_enter(w, encounters[index].room));
        for (enemy = 0; enemy < ENEMIES; enemy++) {
            CHECK(!vm->actors[VISIT_FIRST_ENEMY + enemy].defined);
            CHECK(!vm->actors[VISIT_FIRST_ENEMY + enemy].positioned);
        }
        CHECK(!(vm->system[0x117] & 1));
    }
    return 0;
}

/* Stand below a chest, press A and close the message. */
static int visit_test_chest(WorldState *w, unsigned location, const CtOpeningTreasure *chest)
{
    enum { TILE = 16, FOOT_X = 8, FOOT_Y = 15, FACING_UP = 0, SETTLE = 40, PRESSES = 4 };

    CHECK(world_resume(w, (uint16_t)location, (int16_t)(chest->x * TILE + FOOT_X),
                       (int16_t)((chest->y + 1) * TILE + FOOT_Y), FACING_UP));
    for (unsigned press = 0; press < PRESSES; press++) {
        for (unsigned frame = 0; frame < SETTLE; frame++) {
            world_tick(w, 0);
        }
        world_tick(w, GAME_KEY_A);
    }
    CHECK(!w->events.fault);
    return 0;
}

/* Every chest has a bit of its own: neither the scene whose map a room
   borrows nor another room on that map is touched by it, whichever is opened. */
static int visit_chest_tests(WorldState *w)
{
    static const uint8_t rooms[] = {VISIT_SEED_VAULT, VISIT_SERVICE_BAY, VISIT_POLLINATOR_GALLERY,
                                    VISIT_MEDINA_WOODS, VISIT_FALLEN_STONE};
    enum { STORY_CHESTS = 0x40 };

    EventVm *vm = &w->events;
    uint8_t *state = vm->system + CT_VISIT_STATE_OFFSET + CT_VISIT_CHEST_STATE;
    uint8_t story[STORY_CHESTS];
    unsigned index, opened = 0;

    world_init(w);
    memcpy(story, vm->global + 1, sizeof(story));
    for (index = 0; index < sizeof(rooms); index++) {
        const CtVisitRoom *room = ct_visit_rooms + rooms[index] - 1;
        CHECK(room->treasure_count);
        for (unsigned i = 0; i < room->treasure_count; i++) {
            const CtOpeningTreasure *chest = room->treasures + i;
            unsigned bit = 1u << (chest->flag_index - CT_VISIT_FIRST_CHEST);
            unsigned held = event_item_count(vm, chest->payload);
            CHECK(!(opened & bit) && *state == opened);
            CHECK(!visit_test_chest(w, CT_VISIT_ROOM_FIRST + rooms[index] - 1, chest));
            opened |= bit;
            CHECK(*state == opened && world_treasure_opened(w, chest));
            CHECK(event_item_count(vm, chest->payload) == held + 1);
            CHECK(!visit_test_chest(w, CT_VISIT_ROOM_FIRST + rooms[index] - 1, chest));
            CHECK(event_item_count(vm, chest->payload) == held + 1);
        }
    }
    CHECK(same_bytes(story, vm->global + 1, sizeof(story)));
    CHECK(!visit_test_save(w));
    /* The other way: the borrowed scenes' own chests leave the rooms' closed. */
    *state = 0;
    for (index = 0; index < sizeof(rooms); index++) {
        const CtOpeningScene *scene = world_find_scene(ct_visit_rooms[rooms[index] - 1].scene);
        CHECK(scene && scene->treasure_count);
        for (unsigned i = 0; i < scene->treasure_count; i++) {
            vm->global[1 + (scene->treasures[i].flag_index >> 3)] |=
                (uint8_t)(1u << (scene->treasures[i].flag_index & 7));
            CHECK(world_treasure_opened(w, scene->treasures + i));
        }
        CHECK(!*state);
    }
    memcpy(vm->global + 1, story, sizeof(story));
    return 0;
}

static int visit_content_tests(void)
{
    WorldState *w = (WorldState *)(void *)world_test_events();

    return visit_tree_quest_tests(w) || visit_relay_quest_tests(w) || visit_names_quest_tests(w) ||
           visit_repair_tests(w) || visit_encounter_tests(w) || visit_chest_tests(w);
}

/* Prepared door positions cover both directions without relying on a map's route. */
static int visit_room_transition_tests(void)
{
    /* SCRIPTED covers the party gathering and a lift going down. */
    enum { TILE = 16, FOOT_X = 8, FOOT_Y = 15, SETTLE = 40, SCRIPTED = 480, WORLD_1999 = 503 };

    WorldState *w = (WorldState *)(void *)world_test_events();
    unsigned index, way, frame;

    _Static_assert(CT_VISIT_STATE_OFFSET >= CT_SANCTUM_CHEST_OFFSET + CT_SANCTUM_SAVED_BYTES,
                   "visit state follows the Sanctum save bytes");
    _Static_assert(CT_VISIT_STATE_OFFSET + CT_VISIT_STATE_BYTES <= CT_DREAM_PROGRESS_OFFSET,
                   "visit state precedes Dream progress");
    for (index = 0; index < ct_visit_room_count; index++) {
        const CtVisitRoom *room = ct_visit_rooms + index;
        world_init(w);
        CHECK(world_resume(w, (uint16_t)(CT_VISIT_ROOM_FIRST + index),
                           (int16_t)(room->arrival_x * TILE + FOOT_X),
                           (int16_t)(room->arrival_y * TILE + FOOT_Y), 0));
        CHECK(w->visit_room == index + 1 && !w->events.fault);
        CHECK(w->scene->id == room->scene && w->events.program == &room->program);
        CHECK(world_place_name(w) == ct_location_names[CT_VISIT_ROOM_FIRST_NAME + index]);
        CHECK(!field_menu_can_save(w));
        for (way = 0; way < room->exit_count; way++) {
            const CtVisitExit *exit = room->exits + way;
            unsigned limit = exit->way == CT_VISIT_WALK_OUT ? SETTLE : SCRIPTED;
            unsigned story;
            world_init(w);
            w->events.system[CT_VISIT_STATE_OFFSET + CT_VISIT_STATE_BYTES - 1] = 0xA5;
            CHECK(world_resume(w, (uint16_t)(CT_VISIT_ROOM_FIRST + index),
                               (int16_t)(exit->x * TILE + FOOT_X),
                               (int16_t)(exit->y * TILE + FOOT_Y), exit->facing));
            for (frame = 0; frame < SETTLE; frame++) {
                world_tick(w, 0);
            }
            world_tick(w, GAME_KEY_RIGHT);
            for (frame = 0; frame < limit && w->visit_room == index + 1; frame++) {
                world_tick(w, 0);
            }
            CHECK(!w->events.fault && !w->exit_fading);
            CHECK(w->visit_room == exit->destination);
            CHECK(w->scene->id ==
                  (exit->destination ? ct_visit_rooms[exit->destination - 1].scene : WORLD_1999));
            CHECK(w->events.system[CT_VISIT_STATE_OFFSET + CT_VISIT_STATE_BYTES - 1] == 0xA5);
            for (story = 1; story < 0x20; story++) {
                CHECK(!w->events.global[story]);
            }
        }
    }
    return 0;
}

/* Every 1999 A.D. door leads to its room, and the room's exit back to it. */
static int visit_room_tests(void)
{
    enum { WORLD_1999 = 503, CELL = 8, SETTLE = 20, LEAVE = 60, WORLD_ENTRANCES = 15 };

    WorldState *w = (WorldState *)(void *)world_test_events();
    unsigned index, frame;

    CHECK(CT_VISIT_ROOM_FIRST_NAME + ct_visit_room_count == CT_LOCATION_NAMES);
    for (index = 0; index < WORLD_ENTRANCES; index++) {
        const CtVisitRoom *room = ct_visit_rooms + index;
        world_init(w);
        CHECK(world_resume(w, WORLD_1999, (int16_t)(room->world_x * CELL),
                           (int16_t)(room->world_y * CELL), 0));
        for (frame = 0; frame < SETTLE; frame++) {
            world_tick(w, 0);
        }
        world_tick(w, GAME_KEY_A);
        CHECK(!w->events.fault && w->visit_room == index + 1 && w->scene->id == room->scene);
        CHECK(world_place_name(w) == ct_location_names[CT_VISIT_ROOM_FIRST_NAME + index]);
        CHECK(w->events.program == &room->program && !field_menu_can_save(w));
        for (frame = 0; frame < SETTLE; frame++) {
            world_tick(w, 0);
        }
        for (frame = 0; frame < LEAVE && w->visit_room; frame++) {
            world_tick(w, GAME_KEY_DOWN);
        }
        CHECK(!w->events.fault && !w->visit_room && w->scene->id == WORLD_1999);
    }
    return 0;
}

uint32_t world_travel_run_tests(void)
{
    CtWorldTravel t;
    CtWorldTravelHit hit;
    unsigned era, table, index, j;
    uint8_t value;
    static const unsigned base[] = {0x7E00, 0x8300, 0x8180}, stride[] = {7, 3, 3};
    static const uint32_t hashes[] = {0xD4A96216, 0x046881C8, 0xD1BCC0FD, 0x6BEB7D85,
                                      0xC240FD0C, 0xDAF59762, 0xC240FD0C, 0x9BF92C9C};
    _Static_assert(offsetof(WorldState, events) == 0, "reuse completed world fixture");
    for (era = 0; era < 8; era++) {
        uint32_t hash = 2166136261u;
        world_travel_begin(&t, era);
        CHECK(t.assets == ct_world_travel_eras + era);
        for (table = 0; table < 3; table++) {
            for (index = 0; index < t.assets->count[table]; index++) {
                const uint8_t *r = t.assets->records[table] + index * stride[table];
                world_travel_scan(&t, (r[0] & 127) * 16, (r[1] & 63) * 16, &hit);
                for (j = 0; j < 3; j++) {
                    hash = (hash ^ (hit.offset[j] & 255)) * 16777619u;
                    hash = (hash ^ (hit.offset[j] >> 8)) * 16777619u;
                }
                for (j = 0; j < stride[table]; j++) {
                    CHECK(world_travel_read(&t, base[table] + index * stride[table] + j, &value));
                    CHECK(value == r[j]);
                }
                CHECK(world_travel_write(&t, base[table] + index * stride[table],
                                         (uint8_t)(r[0] ^ 0x80)));
                CHECK(world_travel_read(&t, base[table] + index * stride[table], &value) &&
                      value == (uint8_t)(r[0] ^ 0x80));
                CHECK(world_travel_write(&t, base[table] + index * stride[table], r[0]));
                CHECK(!world_travel_write(&t, base[table] + index * stride[table],
                                          (uint8_t)(r[0] ^ 1)));
                if (table == 0 && (r[0] & 0x80)) {
                    unsigned x = (r[0] & 127) * 16, y = (r[1] & 63) * 16;
                    world_travel_scan(&t, x, y, &hit);
                    CHECK(hit.found & 1);
                    CHECK(hit.offset[0] <= index * 7); /* First armed duplicate wins. */
                    CHECK(hit.name == t.assets->records[0][hit.offset[0] + 2]);
                }
            }
        }
        for (index = 0; index < t.assets->script_count; index++) {
            CHECK(world_travel_read(&t, 0x8480 + index * 2, &value));
            CHECK(value == (uint8_t)t.assets->scripts[index]);
            CHECK(world_travel_read(&t, 0x8481 + index * 2, &value));
            CHECK(value == (uint8_t)(t.assets->scripts[index] >> 8));
        }
        CHECK(!world_travel_read(&t, 0x7000, &value));
        CHECK(!world_travel_write(&t, 0x7000, 0));
        CHECK(hash == hashes[era]); /* Executed original C2:32CD, all records. */
    }
    {
        /* Real world host: flags changed by44/45 control the same original
           entrance consumed by A, including its original arrival bits. */
        WorldState *w = (WorldState *)(void *)world_test_events();
        unsigned offset;
        world_init(w);
        CHECK(world_resume(w, 496, 440, 272, 1));
        for (index = 0; index < 20; index++) {
            world_tick(w, 0);
        }
        world_travel_scan(&w->travel, 440, 272, &hit);
        CHECK((hit.found & 1) && hit.name);
        offset = hit.offset[0];
        value = w->travel.assets->records[0][offset];
        world_ambient_write(&w->ambient, 0x7E00 + offset, (uint8_t)(value & 127));
        world_tick(w, GAME_KEY_A);
        CHECK(w->scene->id == 496 && !w->events.fault);
        world_tick(w, 0);
        world_ambient_write(&w->ambient, 0x7E00 + offset, value);
        world_tick(w, GAME_KEY_A);
        CHECK(w->scene->id == 1 && !w->events.fault);
        CHECK(!w->travel.busy);
    }
    {
        /* Actual world0 event1 (113F) assigns Crono's original1177
           subscript, pans the world, increments1B43 and releases control.
           Prepared engine entry: the trigger is explicitly armed here. */
        WorldState *w = (WorldState *)(void *)world_test_events();
        unsigned frame, saw_busy = 0, lead = 0, slot;
        world_init(w);
        CHECK(world_resume(w, 496, 440, 400, 1));
        for (frame = 0; frame < 40; frame++) {
            world_tick(w, 0);
        }
        for (slot = 0x0B30; slot < 0x1B30; slot += 0x40) {
            if ((world_ambient_read(&w->ambient, slot) |
                 (unsigned)world_ambient_read(&w->ambient, slot + 1) << 8) == 0x3404) {
                lead = slot;
            }
        }
        CHECK(lead);
        CHECK(w->travel.assets->scripts[1] == 0x113F);
        world_ambient_write(&w->ambient, 0x8300, 0x9B);
        for (frame = 0; frame < 1000; frame++) {
            world_tick(w, 0);
            CHECK(!w->events.fault);
            if (w->travel.busy) {
                saw_busy = 1;
            }
            if (frame == 40) {
                unsigned pc = world_ambient_read(&w->ambient, lead + 7) |
                              (unsigned)world_ambient_read(&w->ambient, lead + 8) << 8;
                CHECK(pc != 0x117E); /* First24-frame wait must not restart. */
            }
            if (saw_busy && !w->travel.busy) {
                break;
            }
        }
        CHECK(saw_busy && frame < 1000);
        CHECK(world_ambient_read(&w->ambient, 0x1B43));
        CHECK(!world_ambient_read(&w->ambient, 0x280) && w->events.actors[0].visible);
    }
    world_travel_begin(&t, 8);
    CHECK(!t.assets);
    if (visit_room_tests() || visit_room_transition_tests() || visit_content_tests() ||
        refuge_tests() || vehicle_tests() || handoff_tests() || drift_tests()) {
        return 1;
    }
    if (omen_resource_tests() || omen_entry_tests()) {
        return 1;
    }
    return 0;
}
