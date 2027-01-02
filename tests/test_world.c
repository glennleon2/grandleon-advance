#include "world.h"
#include "opening_animation.h"
#include "world_labels.h"
#include "battle_animation_assets.h"
#include "dream_field_assets.h"
#include "dream_progress.h"
#include "name_letters.h"
#include "storage_packet.h"
#include <string.h>

/* Integration tests execute the native field host with the actual extracted
   opening scenes/scripts. They do not replace story flags or actor positions.
   The movement route was first replayed on the original ROM in SNES9x; see
   data/opening-oracle-route.json and docs/opening-coverage.md. */
volatile uint32_t world_label_stops[5];
uint32_t world_test_count;
uint32_t world_test_fail_line;
uint32_t world_test_trace[32];
uint32_t world_stair_trace[20];
uint32_t world_fair_trace[64];
uint32_t world_telepod_trace[64];
uint16_t world_bedroom_tiles[3][4096];
uint32_t world_bedroom_hashes[9];
static WorldState fixture;
/* FNV-1a of each packed map's expanded bytes (tools/pack_scene_maps.py):
   three layers, then the collision properties; zero where stored raw. */
extern const uint32_t ct_scene_map_hashes[CT_OPENING_SCENE_COUNT][4];

static uint32_t map_bytes_hash(const uint8_t *bytes, unsigned count)
{
    uint32_t hash = 2166136261u;
    while (count--) {
        hash = (hash ^ *bytes++) * 16777619u;
    }
    return hash;
}

/* Later read-only menu tests reuse this completed suite's arena instead
   of reserving another full EventVm in the regression cartridge. */
EventVm *world_test_events(void)
{
    return &fixture.events;
}

#define CHECK(c)                             \
    do {                                     \
        ++world_test_count;                  \
        if (!(c)) {                          \
            world_test_fail_line = __LINE__; \
            return 1;                        \
        }                                    \
    } while (0)

typedef struct PadSegment {
    uint16_t keys, frames;
} PadSegment;

enum {
    A = GAME_KEY_A,
    B = GAME_KEY_B,
    U = GAME_KEY_UP,
    D = GAME_KEY_DOWN,
    L = GAME_KEY_LEFT,
    R = GAME_KEY_RIGHT,
    S = GAME_KEY_START
};

static void snapshot(unsigned at)
{
    const EventVm *v = &fixture.events;
    world_test_trace[at] = (uint32_t)fixture.scene->id | ((uint32_t)v->global[0] << 16);
    world_test_trace[at + 1] =
        (uint16_t)fixture.player.x | ((uint32_t)(uint16_t)fixture.player.y << 16);
    world_test_trace[at + 2] =
        v->fault ? 0x80000000u | ((uint32_t)v->fault_opcode << 16) | v->fault_pc
                 : (uint32_t)v->player_locked | ((uint32_t)v->dialogue_active << 8) |
                       ((uint32_t)v->dialogue_index << 16);
}

static void pad(uint16_t keys, unsigned frames)
{
    unsigned i;
    for (i = 0; i < frames && !fixture.events.fault; i++) {
        world_tick(&fixture, keys);
    }
}

/* A field exit dims the screen for 16 frames before the destination loads
   (C0:0C8A); run it out without input. */
static void finish_exit(void)
{
    unsigned i;
    for (i = 0; i < 24 && fixture.exit_fading && !fixture.events.fault; i++) {
        world_tick(&fixture, 0);
    }
}

static void segments(const PadSegment *steps, unsigned count)
{
    unsigned i;
    for (i = 0; i < count && !fixture.events.fault; i++) {
        pad(steps[i].keys, steps[i].frames);
    }
}

static void fair_snapshot(unsigned at)
{
    const EventVm *v = &fixture.events;
    world_fair_trace[at] = (uint32_t)fixture.scene->id | ((uint32_t)v->global[0] << 16);
    world_fair_trace[at + 1] =
        (uint16_t)fixture.player.x | ((uint32_t)(uint16_t)fixture.player.y << 16);
    world_fair_trace[at + 2] =
        v->global[0x54] | ((uint32_t)v->global[0x55] << 8) | ((uint32_t)v->global[0x56] << 16);
    world_fair_trace[at + 3] = v->system[0x2980] | ((uint32_t)v->system[0x2981] << 8) |
                               ((uint32_t)v->system[0x2982] << 16);
    world_fair_trace[at + 4] =
        v->fault ? 0x80000000u | ((uint32_t)v->fault_opcode << 16) | v->fault_pc
                 : (uint32_t)v->player_locked | ((uint32_t)v->dialogue_active << 8) |
                       ((uint32_t)v->dialogue_index << 16);
    world_fair_trace[at + 5] = v->player_actor | ((uint32_t)fixture.frontier_scene << 16);
    world_fair_trace[at + 6] =
        (uint16_t)v->actors[3].x | ((uint32_t)(uint16_t)v->actors[3].y << 16);
    world_fair_trace[at + 7] = v->threads[3].pc | ((uint32_t)v->actors[3].moving << 16);
}

static void fair_segments(const PadSegment *steps, unsigned count)
{
    unsigned i, j;
    for (i = 0; i < count && !fixture.events.fault; i++) {
        for (j = 0; j < steps[i].frames && !fixture.events.fault; j++) {
            world_tick(&fixture, steps[i].keys);
            /* Release keys at the room boundary before continuing the next
               part of the recorded walk; held A must not open a second box. */
            if (fixture.transitioned) {
                world_tick(&fixture, 0);
            }
        }
    }
}

static void telepod_snapshot(unsigned at)
{
    const EventVm *v = &fixture.events;
    world_telepod_trace[at] = (uint32_t)fixture.scene->id | ((uint32_t)v->global[0] << 16);
    world_telepod_trace[at + 1] =
        (uint16_t)fixture.player.x | ((uint32_t)(uint16_t)fixture.player.y << 16);
    world_telepod_trace[at + 2] =
        v->global[0x54] | ((uint32_t)v->global[0x55] << 8) | ((uint32_t)v->global[0x56] << 16);
    world_telepod_trace[at + 3] = v->system[0x2980] | ((uint32_t)v->system[0x2981] << 8) |
                                  ((uint32_t)v->system[0x2982] << 16);
    world_telepod_trace[at + 4] =
        v->fault ? 0x80000000u | ((uint32_t)v->fault_opcode << 16) | v->fault_pc
                 : (uint32_t)v->player_locked | ((uint32_t)v->dialogue_active << 8) |
                       ((uint32_t)v->dialogue_index << 16);
    world_telepod_trace[at + 5] = v->player_actor | ((uint32_t)fixture.frontier_scene << 16);
    world_telepod_trace[at + 6] =
        (uint16_t)v->actors[13].x | ((uint32_t)(uint16_t)v->actors[13].y << 16);
    world_telepod_trace[at + 7] =
        (uint16_t)v->actors[14].x | ((uint32_t)(uint16_t)v->actors[14].y << 16);
}

static void confirm_repeated(unsigned count, unsigned pause)
{
    unsigned i;
    for (i = 0; i < count && !fixture.events.fault; i++) {
        pad(A, 2);
        pad(0, pause);
    }
}

static int player_free(void)
{
    return !fixture.events.player_locked && !fixture.events.dialogue_active;
}

/* Walk along one axis (0 = x, 1 = y) in at most four-frame batches. NPCs
   are solid (C0/9923): if one stops the walk, step a tile aside (down for
   x, left for y) and go on. With alternate, the detours alternate sides
   (down then up, right then left) and grow, as the Telepod crowd needs. */
static void walk_to(int axis, int target, int alternate)
{
    unsigned i, stuck = 0, detours = 0;
    int last = -1;
    for (i = 0; i < 200 && !fixture.events.fault; i++) {
        int position = axis ? fixture.player.y : fixture.player.x;
        int distance = position > target ? position - target : target - position;
        if (!distance) {
            return;
        }
        stuck = position == last ? stuck + 1 : 0;
        last = position;
        if (stuck >= 3) {
            uint16_t side = axis ? (alternate && (detours & 1) ? L
                                    : alternate                ? R
                                                               : L)
                                 : (alternate && (detours & 1) ? U : D);
            pad(side, alternate ? 16 * (1 + detours) : 16);
            stuck = 0;
            last = -1;
            detours++;
            continue;
        }
        pad(axis ? (position > target ? U : D) : (position > target ? L : R),
            distance < 4 ? (unsigned)distance : 4);
    }
}

/* Advance dialogue (Start on the name-entry keyboard, which keeps the
   default name) until the story value, flags and player control return. */
static void pump_story(unsigned story, unsigned flags, unsigned limit)
{
    unsigned i;
    for (i = 0; i < limit / 8 && !fixture.events.fault; i++) {
        if (fixture.events.global[0] == story && (fixture.events.global[0x55] & flags) == flags &&
            player_free()) {
            return;
        }
        pad(fixture.events.special_active == 1 ? S : A, 1);
        pad(0, 7);
    }
}

/* Marle paces between two source waypoints while the pendant is held, and
   with original NPC collision the arrival time varies; face her from her
   live position instead of assuming a particular phase. */
static void talk_to_marle(void)
{
    unsigned i;
    for (i = 0; i < 240 && !fixture.events.fault; i++) {
        const EventActor *marle = fixture.events.actors + 3;
        int dx = marle->x - fixture.player.x, dy = marle->y - fixture.player.y;
        if (fixture.events.global[0] == 8 && player_free()) {
            return;
        }
        if (!player_free()) {
            pump_story(8, 0, 4000);
            return;
        }
        if (dy >= 10 || dy <= -10) {
            pad(dy > 0 ? D : U,
                (dy < 0 ? -dy : dy) - 8 < 4 ? (unsigned)((dy < 0 ? -dy : dy) - 8) : 4);
        } else if (dx >= 24 || dx <= -24) {
            pad(dx > 0 ? R : L,
                (dx < 0 ? -dx : dx) - 20 < 4 ? (unsigned)((dx < 0 ? -dx : dx) - 20) : 4);
        } else {
            /* A short step sets the facing even when her solid box stops
               the movement. Release before the A edge. */
            pad(dx >= 0 ? R : L, 1);
            pad(0, 1);
            pad(A, 1);
            pad(0, 3);
        }
    }
}

static int dialogue_contains(const char *needle)
{
    const char *text = fixture.events.dialogue_text;
    unsigned i, j;
    if (!fixture.events.dialogue_active) {
        return 0;
    }
    for (i = 0; text[i]; i++) {
        for (j = 0; needle[j] && text[i + j] == needle[j]; j++)
            ;
        if (!needle[j]) {
            return 1;
        }
    }
    return 0;
}

static void dismiss_current_dialogue(unsigned frames)
{
    unsigned i;
    for (i = 0; i < frames && !fixture.events.fault; i++) {
        world_tick(&fixture, (uint16_t)(fixture.events.dialogue_active && i % 16 == 0 ? A : 0));
    }
}

static uint32_t map_hash(const uint16_t *tiles)
{
    uint32_t value = 2166136261u;
    unsigned i;
    for (i = 0; i < 4096; i++) {
        value = (value ^ (tiles[i] & 255)) * 16777619u;
        value = (value ^ (tiles[i] >> 8)) * 16777619u;
    }
    return value;
}

/* 12000 B.C. with the party standing still: class 7849 moves the clouds (BG1)
   a pixel every fourth frame, and the land (BG2) stays under the party. */
static int test_zeal_clouds_drift_over_still_land(void)
{
    enum {
        ZEAL_ERA = 5,
        CAMERA_X = 792,
        CAMERA_Y = 552,
        STEP = 24,
        FRAMES = 240,
        NUDGE_FRAMES = 4
    };

    static const uint8_t party[3] = {0, 1, 2};
    WorldAmbient *ambient = &fixture.ambient;
    memset(fixture.events.global + STORY_WORLD_FLAGS, 0, STORY_WORLD_FLAG_COUNT);
    world_ambient_begin(ambient, ZEAL_ERA, 0, CAMERA_X, CAMERA_Y, fixture.events.global, party);
    world_ambient_write(ambient, OW_MEMBER_X, 64);
    world_ambient_write(ambient, OW_MEMBER_Y, 64);
    for (int frame = 0; frame < FRAMES; ++frame) {
        world_ambient_tick(ambient, CAMERA_X, CAMERA_Y);
        CHECK(world_ambient_camera_x(ambient) == CAMERA_X &&
              world_ambient_camera_y(ambient) == CAMERA_Y);
    }
    CHECK(world_ambient_has_party(ambient));
    int lead = (int)world_ambient_word(ambient, OW_BG1_SCROLL_X) - CAMERA_X;
    CHECK(lead >= FRAMES / NUDGE_FRAMES - 1 && lead <= FRAMES / NUDGE_FRAMES);
    CHECK(world_ambient_word(ambient, OW_BG1_SCROLL_Y) == CAMERA_Y);
    world_ambient_tick(ambient, CAMERA_X + STEP, CAMERA_Y);
    int moved = (int)world_ambient_word(ambient, OW_BG1_SCROLL_X) - CAMERA_X - lead;
    CHECK(world_ambient_camera_x(ambient) == CAMERA_X + STEP && moved >= STEP && moved <= STEP + 1);
    /* The two walkers use their own tile banks and trail the lead by two
       and four cells on a straight, unobstructed path. */
    for (unsigned x = 65; x <= 112; ++x) {
        world_ambient_write(ambient, OW_MEMBER_X, (uint8_t)x);
        world_ambient_tick(ambient, CAMERA_X + STEP, CAMERA_Y);
    }
    CHECK(world_ambient_word(ambient, OW_MEMBER_X + 4) == 96);
    CHECK(world_ambient_word(ambient, OW_MEMBER_X + 8) == 80);
    unsigned walkers = 0;
    for (unsigned i = 0; i < ambient->sprite_count; ++i) {
        const WorldAmbientSprite *sprite = ambient->sprites + i;
        if (sprite->tile_offset == 32 && sprite->x == 96) {
            walkers |= 1;
        }
        if (sprite->tile_offset == 64 && sprite->x == 80) {
            walkers |= 2;
        }
    }
    CHECK(walkers == 3);
    return 0;
}

/* Cursed Woods, walking and then running north over the ambush row. Keep the
   lead and both rising snakes in view, although the snakes stand below the last
   line the SNES draws; a running lead leaves them behind sooner. Without the
   trigger, follow the lead until the crop reaches that line. */
static int test_woods_ambush_view(void)
{
    enum {
        WOODS = 140,
        TRIGGER = 0x19,
        SNAKE = 0x17,
        ENTRY_X = 136,
        ENTRY_Y = 751,
        VIEW_H = 160,
        CENTRED_ROW = 100,
        HIGHEST_ROW = 38,
        LEAD_LIMIT_ROW = 40,
        SOURCE_LINES = 211,
        PASSES = 3
    };
    static const struct {
        uint16_t keys;
        uint8_t armed, fastest, shown_frames;
    } passes[PASSES] = {{U, 0, 3, 0}, {U | B, 1, 6, 24}, {U, 1, 3, 24}};

    const EventVm *v = &fixture.events;
    int old, risen = 0;

    for (unsigned pass = 0; pass < PASSES; pass++) {
        int armed = passes[pass].armed, fastest = passes[pass].fastest;
        risen = 0;
        world_init(&fixture);
        fixture.events.global[0] = 90;
        CHECK(world_resume(&fixture, WOODS, ENTRY_X, ENTRY_Y, 0));
        pad(0, 30);
        if (!armed) {
            fixture.events.actors[TRIGGER].dead = 1;
        }
        old = fixture.camera_y;
        for (unsigned i = 0; i < 280 && !v->fault && fixture.battle.phase == BATTLE_OFF; i++) {
            pad(passes[pass].keys, 1);
            int first = event_source_camera(v, 1);
            int bottom = first + SOURCE_LINES - VIEW_H;
            CHECK(fixture.camera_y >= first);
            CHECK(old - fixture.camera_y <= fastest && fixture.camera_y - old <= fastest);
            old = fixture.camera_y;
            int centred = fixture.player.y - CENTRED_ROW;
            if (!armed) {
                CHECK(fixture.camera_y == (centred < bottom ? centred : bottom));
                continue;
            }
            CHECK(fixture.player.y - fixture.camera_y >= HIGHEST_ROW);
            if (v->actors[SNAKE].visible && risen++ < passes[pass].shown_frames) {
                int seen = v->actors[SNAKE].y <= fixture.camera_y + VIEW_H &&
                           v->actors[SNAKE + 1].y <= fixture.camera_y + VIEW_H;
                CHECK(seen || (passes[pass].keys & B &&
                               fixture.player.y - fixture.camera_y <= LEAD_LIMIT_ROW));
            }
        }
        CHECK(!v->fault && (!armed || risen > passes[pass].shown_frames));
    }
    pad(0, 200);
    CHECK(fixture.scene->id == WOODS && fixture.camera_y == fixture.player.y - CENTRED_ROW);
    return 0;
}

/* Cursed Woods, walking and running south onto the ambush row. The view follows the
   lead as usual before that row, then eases down to show the snakes ahead by the time
   they leave their bushes. Several starting rows vary the phase of the polling script. */
static int test_woods_ambush_view_from_north(void)
{
    enum {
        WOODS = 140,
        SNAKE = 0x17,
        BUSH_Y = 720,
        ENTRY_X = 136,
        ENTRY_Y = 560,
        STARTS = 6,
        AMBUSH_Y = 0x27 * 16,
        RUNNING_STEPS = 4,
        VIEW_H = 160,
        CENTRED_ROW = 100,
        LEAST_ROW = 38,
        GLIDE_STEP = 2
    };
    static const struct {
        uint16_t keys;
        uint8_t fastest;
    } paces[] = {{D, 2}, {D | B, 4}};

    const EventVm *v = &fixture.events;

    for (unsigned pass = 0; pass < STARTS * 2; pass++) {
        int fastest = paces[pass & 1].fastest + GLIDE_STEP, leapt = 0;
        world_init(&fixture);
        fixture.events.global[0] = 90;
        CHECK(world_resume(&fixture, WOODS, ENTRY_X, (int16_t)(ENTRY_Y + pass / 2 * 3), 0));
        pad(0, 30);
        int old = fixture.camera_y;
        for (unsigned i = 0; i < 200 && !v->fault && fixture.battle.phase == BATTLE_OFF; i++) {
            pad(fixture.player.y < AMBUSH_Y + 8 ? paces[pass & 1].keys : 0, 1);
            CHECK(old - fixture.camera_y <= fastest && fixture.camera_y - old <= fastest);
            old = fixture.camera_y;
            CHECK(fixture.player.y - fixture.camera_y >= LEAST_ROW);
            if (fixture.player.y < AMBUSH_Y - RUNNING_STEPS) {
                CHECK(fixture.camera_y == fixture.player.y - CENTRED_ROW);
            }
            for (unsigned snake = SNAKE; snake <= SNAKE + 1; snake++) {
                if (v->actors[snake].visible && v->actors[snake].y < BUSH_Y && !leapt) {
                    leapt = 1;
                    CHECK(fixture.camera_y + VIEW_H >= BUSH_Y);
                }
            }
        }
        CHECK(!v->fault && leapt);
    }
    return 0;
}

/* C2:7759: 2300 A.D.'s haze keeps its scroll on even lines and adds a sine to
   the odd ones, whose angle moves four units a frame. */
static int test_future_haze_ripples(void)
{
    enum { FUTURE_ERA = 2, CAMERA_X = 784, CAMERA_Y = 456, SETTLE = 20, ANGLE_STEP = 4, LINE = 41 };

    static const uint8_t party[3] = {0, 1, 2};
    WorldAmbient *ambient = &fixture.ambient;
    memset(fixture.events.global + STORY_WORLD_FLAGS, 0, STORY_WORLD_FLAG_COUNT);
    world_ambient_begin(ambient, FUTURE_ERA, 0, CAMERA_X, CAMERA_Y, fixture.events.global, party);
    for (unsigned frame = 0; frame < SETTLE; frame++) {
        world_ambient_tick(ambient, CAMERA_X, CAMERA_Y);
    }
    CHECK(ambient->wave_active == WORLD_WAVE_RIPPLE && !ambient->skipped);
    unsigned angle = ambient->ripple_angle;
    CHECK(world_ambient_ripple(ambient, LINE - 1) == 0);
    CHECK(world_ambient_ripple(ambient, LINE) == world_ambient_sine(angle + LINE / 2));
    world_ambient_tick(ambient, CAMERA_X, CAMERA_Y);
    CHECK(ambient->ripple_angle == angle + ANGLE_STEP);
    return 0;
}

/* C0/1B53: while 7F:01ED is set, a load repeats the held song and leaves the
   location's own alone. */
static int test_held_song_survives_a_load(void)
{
    enum { BEDROOM = 2, HELD_SONG = 0x18, DRIVER_COMMAND = 0xEC, PLAY_SONG = 0x10 };

    world_init(&fixture);
    fixture.events.global[STORY_SONG_HELD] = 1;
    fixture.events.system[SAVED_WORLD_SONG] = HELD_SONG;
    fixture.audio_count = 0;
    CHECK(world_resume(&fixture, BEDROOM, 136, 144, 0));
    CHECK(fixture.audio_queue[0][0] == DRIVER_COMMAND);
    CHECK(fixture.audio_queue[0][1] == PLAY_SONG && fixture.audio_queue[0][2] == HELD_SONG);
    for (unsigned i = 1; i < fixture.audio_count; i++) {
        CHECK(fixture.audio_queue[i][0] != WORLD_AUDIO_SCENE);
    }
    return 0;
}

/* The last song that the 2300 A.D. overworld asks for in its first second, or zero. */
static unsigned future_world_song(unsigned recording)
{
    enum { FUTURE = 0x1F2, DRIVER_COMMAND = 0xEC, PLAY_SONG = 0x10, SECOND = 60 };

    unsigned song = 0;
    world_init(&fixture);
    fixture.events.global[STORY_WORLD_FLAGS] = (uint8_t)recording;
    fixture.audio_count = 0;
    if (!world_resume(&fixture, FUTURE, 520, 440, 0)) {
        return ~0u;
    }
    for (unsigned frame = 0; frame < SECOND; frame++) {
        for (unsigned i = 0; i < fixture.audio_count; i++) {
            const uint8_t *request = fixture.audio_queue[i];
            if (request[0] == WORLD_AUDIO_SCENE) {
                return ~0u;
            }
            if (request[0] == DRIVER_COMMAND && request[1] == PLAY_SONG) {
                song = request[2];
            }
        }
        fixture.audio_count = 0;
        world_tick(&fixture, 0);
    }
    return song;
}

/* The era's own script plays the song, and the first recording of Arris Dome plays none. */
static int test_overworld_script_plays_its_song(void)
{
    enum { FUTURE_SONG = 5, RECORDING = 0x10 };

    CHECK(future_world_song(0) == FUTURE_SONG);
    CHECK(future_world_song(RECORDING) == 0);
    return 0;
}

#include "field_camera_tests.inc"

/* Keeper's Dome object 8 is hidden by 91. Walking over its coordinate
   must still start the message and show all five recordings on first entry. */
static int test_dome_recordings(void)
{
    enum { CORRIDOR = 242, FIRST = 9, LAST = 13 };
    world_init(&fixture);
    CHECK(world_resume(&fixture, CORRIDOR, 376, 201, GAME_FACE_UP));
    for (unsigned tick = 0; tick < 48 && !fixture.events.dialogue_active; ++tick) {
        world_tick(&fixture, GAME_KEY_UP);
    }
    CHECK(fixture.events.dialogue_active);
    for (unsigned i = FIRST; i <= LAST; ++i) {
        CHECK(fixture.events.actors[i].visible);
    }
    return 0;
}

static int test_heckran_waterfall(void)
{
    enum { HECKRAN_CAVE = 49, WATER = 2, WIDTH = 48 };
    world_init(&fixture);
    CHECK(world_resume(&fixture, HECKRAN_CAVE, 490, 828, 0));
    CHECK(fixture.tile_map[WATER][46 * WIDTH + 30] == 0);
    CHECK(fixture.tile_map[WATER][50 * WIDTH + 25] == 255);
    return 0;
}

static int test_prison_strike(void)
{
    enum { PRISON = 72, CRONO = 7, STRIKE = 3 };
    world_init(&fixture);
    CHECK(world_resume(&fixture, PRISON, 136, 144, 0));
    CHECK(event_invoke(&fixture.events, CRONO, STRIKE));
    unsigned held = 0;
    for (unsigned tick = 0; tick < 160; ++tick) {
        world_tick(&fixture, 0);
        EventActor *lead = fixture.events.actors + CRONO;
        if (lead->animation_mode == 3) {
            ++held;
        }
    }
    CHECK(held >= 84);
    CHECK(fixture.events.actors[CRONO].animation_mode != 3);
    return 0;
}

static int test_summit_framing(void)
{
    enum { NEST = 295, LAIR = 301, FLIGHT = 1, SUMMIT = 21, AZALA = 10 };
    EventVm *v = &fixture.events;
    world_init(&fixture);
    CHECK(world_resume(&fixture, NEST, 104, 112, 0));
    v->system[0x11f] = 0;
    /* 0C 02 wakes the flight controller after the party boards. */
    v->system[0x1000 + FLIGHT * 2] &= 0x7F;
    v->threads[FLIGHT] = (EventThread){.active = 1, .priority = 1, .pc = 0x10A};
    for (unsigned tick = 0; tick < 100; ++tick) {
        world_tick(&fixture, 0);
    }
    CHECK(event_source_camera(v, 1) == 32 && fixture.camera_y == 32);

    world_init(&fixture);
    CHECK(world_resume(&fixture, LAIR, 104, 224, 0));
    v->system[0x11f] = 0;
    v->actors[AZALA].visible = 1;
    v->threads[SUMMIT] = (EventThread){.active = 1, .priority = 1, .pc = 0x3C2};
    for (unsigned tick = 0; tick < 700 && v->threads[SUMMIT].pc != 0x3FA; ++tick) {
        world_tick(&fixture, 0);
    }
    CHECK(v->threads[SUMMIT].pc == 0x3FA);
    CHECK(fixture.camera_y >= event_source_camera(v, 1));
    CHECK(fixture.camera_y <= 160);
    return 0;
}

uint32_t world_run_tests(void)
{
    unsigned i, j;
    int wake_x, wake_y, window_x, window_y, camera_x, camera_y, scroll_x, scroll_y;
    uint8_t window_flag;
    int32_t window_fixed_x, window_fixed_y;
    static const uint32_t open_hashes[3] = {1151229647u, 1482347478u, 210140261u};
    static const uint32_t closed_hashes[3] = {3132395433u, 3627686916u, 2749461413u};
    static const PadSegment stairs[] = {
        {GAME_KEY_DOWN | GAME_KEY_B, 16},  {GAME_KEY_LEFT | GAME_KEY_B, 16},
        {GAME_KEY_DOWN | GAME_KEY_B, 16},  {GAME_KEY_RIGHT | GAME_KEY_B, 16},
        {GAME_KEY_LEFT | GAME_KEY_B, 16},  {GAME_KEY_RIGHT | GAME_KEY_B, 16},
        {GAME_KEY_UP | GAME_KEY_B, 16},    {GAME_KEY_LEFT | GAME_KEY_B, 16},
        {GAME_KEY_RIGHT | GAME_KEY_B, 32}, {GAME_KEY_DOWN | GAME_KEY_B, 16},
        {GAME_KEY_LEFT | GAME_KEY_B, 32},  {GAME_KEY_DOWN | GAME_KEY_B, 16},
        {GAME_KEY_RIGHT | GAME_KEY_B, 16}, {GAME_KEY_DOWN | GAME_KEY_B, 16},
        {GAME_KEY_RIGHT | GAME_KEY_B, 16}, {GAME_KEY_DOWN | GAME_KEY_B, 16},
        {GAME_KEY_UP | GAME_KEY_B, 16},    {GAME_KEY_RIGHT | GAME_KEY_B, 48},
        {GAME_KEY_UP | GAME_KEY_B, 16},    {0, 120}};
    static const PadSegment leave_house[] = {{GAME_KEY_DOWN | GAME_KEY_B, 48},
                                             {GAME_KEY_LEFT | GAME_KEY_B, 16},
                                             {GAME_KEY_DOWN | GAME_KEY_B, 16},
                                             {GAME_KEY_RIGHT | GAME_KEY_B, 16},
                                             {0, 200}};
    static const PadSegment world_route[] = {
        {GAME_KEY_UP, 16}, {GAME_KEY_LEFT, 16},  {GAME_KEY_UP, 16}, {GAME_KEY_LEFT, 16},
        {GAME_KEY_UP, 32}, {GAME_KEY_RIGHT, 16}, {GAME_KEY_UP, 16}};
    /* Recorded ordinary-input route from the original ROM, translated from
       libretro SNES masks to native GBA keys. These are navigation guides;
       the assertions below check story behavior rather than elapsed time. */
    static const PadSegment fair_to_plaza[] = {{U | B, 40}, {0, 2},      {U | B, 48}, {L | B, 16},
                                               {U | B, 48}, {R | B, 16}, {U | B, 48}, {R | B, 16},
                                               {D | B, 32}, {U | B, 16}, {U | B, 80}};
    static const PadSegment pendant_walk[] = {
        {R, 100},
        {0, 2},
        {U, 50},
        {R, 50},
        {U, 20},
        /* Approach from below after the bump's direction-dependent recoil. */
        {D, 20},
        {L, 19},
        {U, 1}};
    static const PadSegment return_pendant[] = {{D, 20}, {L, 46}, {0, 2}, {D, 50}, {L, 27},
                                                {0, 2},  {L, 2},  {0, 4}, {R, 1}};
    static const PadSegment fountain_girl[] = {{D | B, 70}, {0, 2}, {R, 30}, {D, 36},
                                               {0, 2},      {L, 2}, {0, 4}};
    world_test_count = world_test_fail_line = 0;
    CHECK(!test_ds_centered_view());
    /* The victory and scripted defeat both finish on a black frame. */
    for (unsigned loss = 0; loss < 2; ++loss) {
        memset(&fixture, 0, sizeof(fixture));
        CHECK(world_resume(&fixture, BATTLE_STAGE_SCENE, 128, 160, 0));
        fixture.events.system[0x117] = 1;
        fixture.events.system[SAVED_BATTLE_ROOM_FLAGS] = 0x20;
        fixture.battle.phase = loss ? BATTLE_DEFEAT : BATTLE_VICTORY;
        for (unsigned step = 1; step <= 2 * MAGUS_FADE_STEPS; ++step) {
            world_tick(&fixture, 0);
            CHECK(fixture.magus_fade == step);
            CHECK((fixture.battle.phase != BATTLE_OFF) == (step <= MAGUS_FADE_STEPS));
        }
        world_tick(&fixture, 0);
        CHECK(!fixture.magus_fade);
    }
    memset(&fixture, 0, sizeof(fixture));
    for (i = 0; i < CT_DREAM_FIELD_SCENE_COUNT; i++) {
        const CtOpeningScene *s = ct_dream_field_scenes + i;
        CHECK(world_find_scene(s->id) == s);
        CHECK(s->map_w * s->map_h <= WORLD_MAX_TILES && s->properties);
        CHECK(dream_field_graphics(s->id) == ct_dream_field_graphics + i);
    }
    CHECK(!world_find_scene(669));
    /* DS EventTable entrances and the matching 1FB bit for each era. */
    {
        enum { WORLD_BASE = 496, WORLD_TILE_PIXELS = 16, WORLD_TILE_CENTER = 8 };

        static const struct {
            uint16_t entrance;
            uint8_t era, tile_x, tile_y, flag;
        } portals[] = {
            {595, 0, 30, 16, CT_DREAM_PORTAL_PRESENT},
            {661, 2, 70, 41, CT_DREAM_PORTAL_FUTURE},
            {662, 6, 75, 23, CT_DREAM_PORTAL_ANTIQUITY},
        };

        for (i = 0; i < sizeof(portals) / sizeof(portals[0]); i++) {
            int x = portals[i].tile_x * WORLD_TILE_PIXELS + WORLD_TILE_CENTER;
            int y = portals[i].tile_y * WORLD_TILE_PIXELS + WORLD_TILE_CENTER;
            uint16_t overworld = WORLD_BASE + portals[i].era;
            world_init(&fixture);
            fixture.events.global[CT_DREAM_PORTAL_OFFSET] = CT_DREAM_PORTAL_ALL ^ portals[i].flag;
            CHECK(world_resume(&fixture, overworld, x, y, 0));
            fixture.exit_cooldown = 0;
            world_tick(&fixture, A);
            CHECK(fixture.scene->id == overworld);
            world_init(&fixture);
            fixture.events.global[CT_DREAM_PORTAL_OFFSET] = portals[i].flag;
            CHECK(world_resume(&fixture, overworld, x, y, 0));
            fixture.exit_cooldown = 0;
            world_tick(&fixture, A);
            CHECK(fixture.scene->id == portals[i].entrance && !fixture.events.fault);
        }
    }
    /* Names take six letters, the DS limit: a seventh A is ignored, B
       erases and A types again. */
    fixture.events.special_arg = 0xC0;
    memcpy(fixture.events.names[0], "Crono", 6);
    /* A page asked for late in a tick stays hidden until the field has dimmed. */
    fixture.special_seen = 0;
    fixture.map_opening = 0;
    fixture.events.special_active = EVENT_SPECIAL_NAMING;
    CHECK(!world_name_page_shown(&fixture));
    fixture.special_seen = EVENT_SPECIAL_NAMING;
    fixture.map_opening = 1;
    CHECK(!world_name_page_shown(&fixture));
    /* Battle Mode dims, stays dark, then the first naming page brightens. */
    fixture.special_seen = fixture.events.special_active = 0;
    world_first_name_open(&fixture);
    CHECK(fixture.map_light == 15);
    {
        unsigned frames = 1;

        while (!world_first_name_opened(&fixture)) {
            ++frames;
        }
        CHECK(frames == 18 && !fixture.map_light && world_name_page_shown(&fixture));
        for (frames = 0; fixture.map_light < 15; ++frames) {
            CHECK(!world_first_name_tick(&fixture, GAME_KEY_START));
        }
        CHECK(frames == 8);
    }
    world_name_begin(&fixture);
    CHECK(!world_name_input(&fixture, GAME_KEY_A) && !strcmp(fixture.events.names[0], "Crono"));
    for (i = 0; i < 7; i++) {
        CHECK(!world_name_input(&fixture, GAME_KEY_A));
    }
    CHECK(strlen(fixture.events.names[0]) == EVENT_NAME_MAX);
    CHECK(!world_name_input(&fixture, GAME_KEY_B) &&
          strlen(fixture.events.names[0]) == EVENT_NAME_MAX - 1);
    CHECK(!world_name_input(&fixture, GAME_KEY_A) &&
          strlen(fixture.events.names[0]) == EVENT_NAME_MAX);
    CHECK(world_name_input(&fixture, GAME_KEY_START));
    CHECK(world_original_facing(GAME_FACE_UP) == 0);
    CHECK(world_original_facing(GAME_FACE_DOWN) == 1);
    CHECK(world_original_facing(GAME_FACE_LEFT) == 2);
    CHECK(world_original_facing(GAME_FACE_RIGHT) == 3);
    CHECK(world_game_facing(0) == GAME_FACE_UP);
    CHECK(world_game_facing(1) == GAME_FACE_DOWN);
    CHECK(world_game_facing(2) == GAME_FACE_LEFT);
    CHECK(world_game_facing(3) == GAME_FACE_RIGHT);
    CHECK(!strcmp(world_era_name(0), "A.D. 1000"));
    CHECK(!strcmp(world_era_name(1), "A.D. 600"));
    CHECK(!strcmp(world_entrance_name(496, 440, 280), "\023's House"));
    CHECK(!strcmp(world_entrance_name(496, 432, 272), "\023's House"));
    CHECK(!strcmp(world_entrance_name(496, 447, 287), "\023's House"));
    {
        static const char names[NAME_LETTER_COUNT][NAME_LETTER_BYTES] = {"Zed", "Nadia1"};
        static const char plain[] = "Truce Canyon";
        char line[NAME_LETTER_LINE_BYTES], cut[6];
        CHECK(!strcmp(name_letters_text(names, world_entrance_name(496, 440, 280), line),
                      "Zed's House"));
        CHECK(name_letters_text(names, plain, line) == plain);
        CHECK(name_letters_expand(names, "\024, \023\nnext", line, sizeof line) == 11 &&
              !strcmp(line, "Nadia1, Zed"));
        CHECK(name_letters_expand(names, "\024\023", cut, sizeof cut) == 5 &&
              !strcmp(cut, "Nadia"));
        /* The time machine of an older file has its new-game name. */
        CHECK(!strcmp(name_letters_text(names, "The \032", line), "The Epoch"));
    }
    CHECK(!world_entrance_name(496, 448, 280)[0]);
    CHECK(!world_entrance_name(496, 440, 288)[0]);
    CHECK(!strcmp(world_entrance_name(497, 440, 216), "Truce Canyon"));
    CHECK(!strcmp(world_entrance_name(497, 432, 208), "Truce Canyon"));
    CHECK(!strcmp(world_entrance_name(497, 447, 223), "Truce Canyon"));
    CHECK(!world_entrance_name(497, 448, 216)[0]);
    CHECK(!world_entrance_name(497, 440, 224)[0]);

    /* C2:5628's banner follows the player in world space, centered by
       measured text width. It is clipped, never clamped to a screen edge. */
    CHECK(world_label_x(280, 160, 84) == 78);
    CHECK(world_label_y(280, 200) == 32);
    CHECK(world_label_x(8, 0, 84) == -34);
    CHECK(world_label_y(16, 0) == -32);
    CHECK(!strcmp(world_date_text(0, 3, 0), "1000 A.D."));
    CHECK(!strcmp(world_date_text(1, 12, 0), "?"));
    CHECK(!strcmp(world_date_text(1, 12, 2), "?"));
    CHECK(!strcmp(world_date_text(1, 12, 1), "600 A.D."));
    CHECK(!strcmp(world_date_text(2, 0x35, 0), "?"));
    CHECK(!strcmp(world_date_text(2, 0x36, 0), "2300 A.D."));
    {
        uint8_t idle = 0;
        for (i = 0; i < 119; i++) {
            CHECK(!world_date_tick(&idle, 0));
        }
        CHECK(idle == 119 && !world_date_tick(&idle, 0) && idle == 120);
        CHECK(world_date_tick(&idle, 0) && idle == 120);
        CHECK(!world_date_tick(&idle, 1) && idle == 0);
    }

    {
        /* E6 takes the view from a seek another object armed; the E7 still
           completes when the source view arrives. */
        enum { SEEK_PC = 1, SCROLL_PC = 5, SEEK_DONE_PC = 4, LIMIT = 400 };

        static const uint16_t no_functions[32] = {0};
        static const uint8_t body[] = {0, 0xE7, 0, 2, 0xB2, 0xE6, 1, 0, 1, 0, 0xB2};
        EventProgram pair = {0xffff, 0xffff, sizeof(body), 2, no_functions, body};

        world_init(&fixture);
        CHECK(world_resume(&fixture, 6, 128, 180, 0));
        fixture.events.program = &pair;
        fixture.events.actor_count = 2;
        fixture.events.player_actor = 0;
        fixture.events.party_actors[0] = 0;
        fixture.events.party_actors[1] = fixture.events.party_actors[2] = 0xff;
        memset(fixture.events.threads, 0, sizeof(fixture.events.threads));
        fixture.events.threads[0].active = fixture.events.threads[1].active = 1;
        fixture.events.threads[0].pc = SEEK_PC;
        fixture.events.threads[1].pc = SCROLL_PC;
        fixture.events.actors[0].cadence = fixture.events.actors[1].cadence = 1;
        event_set_player(&fixture.events, 128, 180, 0);
        world_tick(&fixture, 0);
        CHECK(!fixture.camera_seeking && fixture.events.system[0x1d00] == 1);
        for (i = 0; i < LIMIT && fixture.events.system[0x1d00]; i++) {
            world_tick(&fixture, 0);
        }
        CHECK(i < LIMIT && !fixture.events.fault);
        CHECK(fixture.events.threads[0].pc == SEEK_DONE_PC);
    }
    {
        /* E7 must pan while its PC waits, then hold that framing until
           control returns. C0/91AC moves the source view a pixel a frame
           and E7 completes once it arrives; the crop closes in without
           overshooting, finishing after E7 where the source view had
           nowhere to go. Arrival must not snap back before Gato's D8. */
        static const uint16_t functions[16] = {0};
        int source_frames, left_x, left_y;
        static const uint8_t code[] = {0, 0xe7, 0, 2, 0xb2};
        EventProgram micro = {0xffff, 0xffff, sizeof(code), 1, functions, code};
        world_init(&fixture);
        CHECK(world_resume(&fixture, 6, 128, 180, 0));
        fixture.events.program = &micro;
        fixture.events.actor_count = 1;
        fixture.events.player_actor = 0;
        fixture.events.party_actors[0] = 0;
        fixture.events.party_actors[1] = fixture.events.party_actors[2] = 0xff;
        memset(fixture.events.threads, 0, sizeof(fixture.events.threads));
        fixture.events.threads[0].active = 1;
        fixture.events.threads[0].pc = 1;
        fixture.events.actors[0].cadence = 1;
        event_set_player(&fixture.events, 128, 180, 0);
        fixture.events.system[0x11f] = 1;
        fixture.events.player_locked = 0;
        world_tick(&fixture, 0);
        CHECK(fixture.camera_seeking && fixture.events.system[0x1d00] == 1);
        left_x = fixture.events.system[0x1d02] * 8 - event_source_camera(&fixture.events, 0);
        left_y = fixture.events.system[0x1d03] * 8 - event_source_camera(&fixture.events, 1);
        if (left_x < 0) {
            left_x = -left_x;
        }
        if (left_y < 0) {
            left_y = -left_y;
        }
        source_frames = left_x > left_y ? left_x : left_y;
        for (i = 0; i < 96 && fixture.events.system[0x1d00]; i++) {
            world_tick(&fixture, 0);
        }
        CHECK(i >= 1 && i <= (unsigned)source_frames + 1);
        CHECK(!fixture.events.fault && fixture.events.threads[0].pc == 4);
        for (i = 0; i < 96 && (fixture.camera_x != 8 || fixture.camera_y != 62); i++) {
            int x = fixture.camera_x, y = fixture.camera_y;
            world_tick(&fixture, 0);
            CHECK(fixture.camera_x >= (x < 8 ? x : 8) && fixture.camera_x <= (x > 8 ? x : 8));
            CHECK(fixture.camera_y >= (y < 62 ? y : 62) && fixture.camera_y <= (y > 62 ? y : 62));
        }
        CHECK(fixture.camera_seeking && fixture.camera_x == 8 && fixture.camera_y == 62);
        CHECK(fixture.camera_x == 8 && fixture.camera_y == 62);
        pad(0, 8);
        CHECK(fixture.camera_y == 62);
        fixture.events.system[0x11f] = 1;
        world_tick(&fixture, 0);
        CHECK(!fixture.camera_seeking && fixture.camera_y >= 62 &&
              fixture.camera_y <= 64); /* pans, no cut */
        pad(0, 60);
        CHECK(fixture.camera_y == 62 && !fixture.camera_returning && fixture.camera_held);
        /* Manual control keeps the seek's crop instead of adding a second pan. */
        pad(R, 4);
        CHECK(fixture.camera_y == 62);
    }
    {
        /* A vertical E6 takes the view on both axes, and the lead's scripted steps then
           leave it alone. A reveal of scenery keeps the crop it begins with; with an enemy
           in view the camera glides to the source framing. */
        enum { CROP_X = 8, CROP_Y = 36, SETTLE_FRAMES = 90, WALK = 24, STEP_LIMIT = 6,
               FIRST_ENEMY = 256 };

        static const uint16_t functions[16] = {0};
        static const uint8_t code[] = {0, 0xe6, 0, 0x10, 1, 0, 0xb2};
        EventProgram micro = {0xffff, 0xffff, sizeof(code), 1, functions, code};
        for (int enemy = 0; enemy < 2; ++enemy) {
            world_init(&fixture);
            CHECK(world_resume(&fixture, 6, 128, 180, 0));
            fixture.events.program = &micro;
            fixture.events.actor_count = 2;
            memset(fixture.events.actors + 1, 0, sizeof(fixture.events.actors[1]));
            fixture.events.actors[1].sprite = FIRST_ENEMY;
            fixture.events.actors[1].x = 128;
            fixture.events.actors[1].y = 180;
            fixture.events.actors[1].visible = fixture.events.actors[1].positioned = (uint8_t)enemy;
            fixture.events.player_actor = 0;
            fixture.events.party_actors[0] = 0;
            fixture.events.party_actors[1] = fixture.events.party_actors[2] = 0xff;
            memset(fixture.events.threads, 0, sizeof(fixture.events.threads));
            fixture.events.threads[0].active = 1;
            fixture.events.threads[0].pc = 1;
            fixture.events.system[0x11f] = 0;
            fixture.events.system[0x119] = 15;
            fixture.events.player_locked = 1;
            int crop = enemy ? CROP_Y : fixture.camera_y - event_source_camera(&fixture.events, 1);
            for (i = 0; i < SETTLE_FRAMES; i++) {
                int x = fixture.camera_x, y = fixture.camera_y;
                world_tick(&fixture, 0);
                CHECK(fixture.camera_x - x <= STEP_LIMIT + 1 &&
                      x - fixture.camera_x <= STEP_LIMIT + 1);
                CHECK(fixture.camera_y - y <= STEP_LIMIT + 1 &&
                      y - fixture.camera_y <= STEP_LIMIT + 1);
            }
            CHECK(!fixture.events.fault && (fixture.camera_scripted & 3) == 3 &&
                  !fixture.camera_returning);
            event_set_player(&fixture.events, 128 + WALK, 180, 0);
            world_tick(&fixture, 0);
            CHECK(fixture.camera_x == event_source_camera(&fixture.events, 0) + CROP_X);
            CHECK(fixture.camera_y == event_source_camera(&fixture.events, 1) + crop);
        }
    }
    {
        /* C0/91F8: F4's shake follows the field-frame counter's low bits. It moves BG1
           and every layer that follows it, but not one the map header detaches. */
        enum {
            COUNTER = 0x400,
            SHAKE = 0x1bc,
            SHAKE_Y = 0x1d4f,
            DETACHED = 0x1d36,
            BG3 = 4,
            CYCLE = 8
        };

        static const uint8_t speeds[CYCLE] = {0, 0, 0x10, 0xf0, 0, 0, 0x10, 0xf0};
        world_init(&fixture);
        CHECK(world_resume(&fixture, 88, 136, 144, 0));
        CHECK(!fixture.events.system[SHAKE]);
        fixture.events.system[0x1d0e] = 2;
        fixture.events.system[COUNTER] = 0xff;
        fixture.events.system[COUNTER + 1] = 0;
        fixture.events.system[SHAKE] = 1;
        fixture.events.system[DETACHED] = BG3;
        memset(fixture.events.system + 0x1d24, 0, 6);
        memset(fixture.events.system + 0x1d37, 0, 10);
        int first[3];
        unsigned layer;
        for (layer = 0; layer < 3; layer++) {
            first[layer] = fixture.background_scroll[layer][1];
        }
        for (i = 0; i < CYCLE; i++) {
            int offset = speeds[i] == 0x10;
            world_tick(&fixture, 0);
            CHECK(fixture.events.system[COUNTER] == i && fixture.events.system[COUNTER + 1] == 1);
            CHECK(fixture.events.system[SHAKE_Y] == speeds[i]);
            CHECK(fixture.background_scroll[0][1] - first[0] == offset);
            CHECK(fixture.background_scroll[1][1] - first[1] == offset);
            CHECK(fixture.background_scroll[2][1] == first[2]);
        }
    }
    {
        /* The party's field rows carry the equipped weapon's colours. They load once per
           weapon, so a script's own colours stay until another weapon is equipped. */
        enum { WEAPON_FIRST = 13, RECORD_WEAPON = 0x2600 + 0x29, SCRIPT_COLOUR = 0x1234 };

        world_init(&fixture);
        CHECK(world_resume(&fixture, 6, 128, 180, 0));
        unsigned row = fixture.events.actors[fixture.events.party_actors[0]].palette;
        CHECK(row < fixture.events.palette_count);
        EventPalette *palette = fixture.events.palettes + row;
        for (unsigned weapon = 1; weapon <= 2; weapon++) {
            fixture.events.system[RECORD_WEAPON + fixture.events.system[0x2980] * 80] =
                (uint8_t)weapon;
            battle_field_weapons(&fixture.events);
            for (i = 0; i < EVENT_WEAPON_COLOURS; i++) {
                CHECK(palette->colors[WEAPON_FIRST + i] == ct_battle_weapon_palettes[weapon][i]);
            }
            palette->colors[WEAPON_FIRST] = SCRIPT_COLOUR;
            battle_field_weapons(&fixture.events);
            CHECK(palette->colors[WEAPON_FIRST] == SCRIPT_COLOUR);
        }
    }
    {
        /* E7, then an E6 that scrolls BG1 while control stays off: the later
           scroll owns the view, so the camera follows the source view (Good
           Night, scene 240, pans its sleepers off before "THE END"). */
        enum { END_PC = 9, CROP_X = 8 }; /* E6 at 4, B2 at 9 */

        static const uint16_t functions[16] = {0};
        static const uint8_t code[] = {0, 0xe7, 0, 2, 0xe6, 0x10, 0, 1, 0, 0xb2};
        EventProgram micro = {0xffff, 0xffff, sizeof(code), 1, functions, code};
        int before;
        world_init(&fixture);
        CHECK(world_resume(&fixture, 6, 128, 180, 0));
        fixture.events.program = &micro;
        fixture.events.actor_count = 1;
        fixture.events.player_actor = 0;
        fixture.events.party_actors[0] = 0;
        fixture.events.party_actors[1] = fixture.events.party_actors[2] = 0xff;
        memset(fixture.events.threads, 0, sizeof(fixture.events.threads));
        fixture.events.threads[0].active = 1;
        fixture.events.threads[0].pc = 1;
        fixture.events.actors[0].cadence = 1;
        event_set_player(&fixture.events, 128, 180, 0);
        fixture.events.system[0x11f] = 0;
        fixture.events.player_locked = 1;
        world_tick(&fixture, 0);
        CHECK(fixture.camera_seeking);
        for (i = 0; i < 200 && fixture.events.threads[0].pc < END_PC; i++) {
            world_tick(&fixture, 0);
        }
        CHECK(fixture.events.threads[0].pc >= END_PC && !fixture.events.fault);
        world_tick(&fixture, 0);
        CHECK(!fixture.camera_seeking && (fixture.camera_scripted & 3) == 3);
        before = event_source_camera(&fixture.events, 0);
        world_tick(&fixture, 0);
        CHECK(event_source_camera(&fixture.events, 0) == before + 1);
        CHECK(fixture.camera_x == event_source_camera(&fixture.events, 0) + CROP_X);
    }
    {
        /* Sprite $D1 spells "THE END". Reunion (scene 88) stands it at
           y 208. Its fourth row below the feet lies on the first line
           blanked by the SNES. Stop with the last visible row in view. */
        enum { THE_END_SPRITE = 0xD1, FEET_Y = 208, SOURCE_LINES = 211, VIEW_H = 160 };

        static const uint16_t functions[16] = {0};
        static const uint8_t code[] = {0, 0xb2};
        EventProgram micro = {0xffff, 0xffff, sizeof(code), 1, functions, code};
        world_init(&fixture);
        CHECK(world_resume(&fixture, 88, 136, 144, 0));
        fixture.events.program = &micro;
        fixture.events.actor_count = 2;
        fixture.events.player_actor = 0;
        memset(fixture.events.threads, 0, sizeof(fixture.events.threads));
        fixture.events.actors[1].sprite = THE_END_SPRITE;
        fixture.events.actors[1].visible = 1;
        fixture.events.actors[1].x = 136;
        fixture.events.actors[1].y = FEET_Y;
        world_tick(&fixture, 0);
        CHECK(fixture.camera_y == SOURCE_LINES - VIEW_H);
        fixture.events.actors[1].visible = 0;
        world_tick(&fixture, 0);
        CHECK(fixture.camera_y < SOURCE_LINES - VIEW_H);
    }
    /* Room 603's fall: the touch object above it ends control, and the belt
       under the lead still carries it down the column (C0:8838). */
    {
        enum {
            FALLS = 603,
            LANDING = 604,
            RIM_X = 376,
            RIM_Y = 150,
            BELOW_FALL_TOP = 300,
            WALK_LIMIT = 120,
            FALL_LIMIT = 240
        };

        unsigned frames;

        world_init(&fixture);
        CHECK(world_resume(&fixture, FALLS, RIM_X, RIM_Y, GAME_FACE_DOWN));
        for (frames = 0; frames < WALK_LIMIT && (frames < 2 || fixture.events.system[0x11F]);
             frames++) {
            world_tick(&fixture, GAME_KEY_DOWN);
        }
        CHECK(frames < WALK_LIMIT && fixture.player.y < BELOW_FALL_TOP);
        for (frames = 0; frames < FALL_LIMIT && fixture.player.y < BELOW_FALL_TOP; frames++) {
            world_tick(&fixture, 0);
        }
        CHECK(!fixture.events.fault && fixture.scene->id == FALLS &&
              fixture.player.y >= BELOW_FALL_TOP);
        /* C0:9CA1 does not test $11F, so the belt also takes it through the exit. */
        for (frames = 0; frames < FALL_LIMIT && fixture.scene->id == FALLS; frames++) {
            world_tick(&fixture, 0);
        }
        CHECK(!fixture.events.fault && fixture.scene->id == LANDING);
    }
    /* Header seeds survive the location clear; FF dispatch comes from the registry. */
    world_init(&fixture);
    CHECK(world_resume(&fixture, 2, 384, 128, 1));
    CHECK(fixture.events.system[0x1d1a] == 0x10 && fixture.events.system[0x1d1b] == 0x1f);
    CHECK(fixture.events.system[0x1d1c] == 1 && fixture.events.system[0x1d1d] == 0x0e);
    CHECK(fixture.events.system[0xbd7] == 0x13 && fixture.events.system[0xbd8] == 4);
    /* Lab 32 ruins use the BG1 size sentinel instead of explicit bounds. */
    world_init(&fixture);
    CHECK(world_resume(&fixture, 224, 40, 128, 0));
    CHECK(fixture.events.system[0x1d1a] == 0 && fixture.events.system[0x1d1b] == 63);
    CHECK(fixture.events.system[0x1d1c] == 0 && fixture.events.system[0x1d1d] == 15);
    CHECK(event_ff_actions[0x9f] == EVENT_FF_COMPLETE &&
          event_ff_actions[0x80] == EVENT_FF_TUNNEL && event_ff_actions[0x9b] == EVENT_FF_SEQUENCE);
    /* Scene 57's source camera is at columns 48–63 over a 16-column grid. */
    world_init(&fixture);
    fixture.events.global[0] = 0x92;
    CHECK(world_resume(&fixture, 57, 55 * 16 + 8, 30 * 16 - 1, 1));
    CHECK(fixture.scene->x == 768 && fixture.scene->map_w == 16);
    /* C0/0BA2, C0:2826: a location loads dark and brightens a step a frame. */
    CHECK(!fixture.events.system[0x119] && fixture.entry_fade == 15 && !fixture.entry_waits);
    world_tick(&fixture, 0);
    CHECK(fixture.events.system[0x119] == 1);
    for (unsigned step = 1; step < 15; ++step) {
        world_tick(&fixture, 0);
    }
    CHECK(fixture.events.system[0x119] == 15 && !fixture.entry_fade);
    fixture.events.player_locked = 0;
    fixture.events.dialogue_active = 0;
    fixture.exit_cooldown = 0;
    /* C0:9CF5 tests the lead's foot tile. At y=480 the foot is one
       sixteenth of a pixel above the exit at row 30. */
    world_tick(&fixture, D);
    CHECK(!fixture.events.fault && !fixture.exit_fading && fixture.player.y == 480);
    /* C0:0C8A: the exit dims the screen a step a frame, then loads. */
    world_tick(&fixture, D);
    CHECK(!fixture.events.fault && fixture.exit_fading && fixture.scene->id == 57);
    {
        unsigned n;
        for (n = 0; n < 20 && fixture.scene->id != 496; n++) {
            world_tick(&fixture, D);
        }
        CHECK(!fixture.events.fault && fixture.scene->id == 496 && n >= 15);
    }
    {
        /* C0:0C8A: a battle requested while the exit dims never opens, and
           C0:0B96 drops the request with the rest of $0117 on the load. */
        enum { BATTLE_REQUEST = 0x21, FADE_LIMIT = 20 };

        unsigned n;

        world_init(&fixture);
        fixture.events.global[0] = 0x92;
        CHECK(world_resume(&fixture, 57, 55 * 16 + 8, 30 * 16, 1));
        fixture.events.player_locked = 0;
        fixture.events.dialogue_active = 0;
        fixture.exit_cooldown = 0;
        world_tick(&fixture, D);
        world_tick(&fixture, D);
        CHECK(fixture.exit_fading && fixture.scene->id == 57);
        fixture.events.system[0x117] |= BATTLE_REQUEST;
        for (n = 0; n < FADE_LIMIT && fixture.scene->id != 496; n++) {
            world_tick(&fixture, 0);
            CHECK(fixture.battle.phase == BATTLE_OFF);
        }
        CHECK(!fixture.events.fault && fixture.scene->id == 496);
        CHECK(!fixture.events.system[0x117]);
    }
    {
        /* C0:9CA1 has no test of $29: a lead who walks on while a chest's
           message is open leaves the room under it. */
        enum { POTION = 0xBD };

        world_init(&fixture);
        fixture.events.global[0] = 0x92;
        CHECK(world_resume(&fixture, 57, 55 * 16 + 8, 30 * 16, 1));
        fixture.events.player_locked = 0;
        fixture.events.system[0x11f] = 1;
        fixture.exit_cooldown = 0;
        event_treasure_award(&fixture.events, POTION, 0);
        CHECK(fixture.events.dialogue_active && !fixture.exit_fading);
        world_tick(&fixture, D);
        world_tick(&fixture, D);
        CHECK(!fixture.events.fault && fixture.exit_fading && fixture.events.dialogue_active);
    }
    /* C0:9CDD: the Ocean Palace stairs (409, a 64-row map) scroll to
       y=1952, where the exit to 410 sits on row 122. Its wrapped cell, row
       58, names the exit, but the record's row must match the lead's. */
    {
        static const int16_t start_y[2] = {58 * 16 - 1, 122 * 16 - 1};
        unsigned copy;
        for (copy = 0; copy < 2; copy++) {
            world_init(&fixture);
            fixture.events.global[0] = 0xC3;
            CHECK(world_resume(&fixture, 409, 18 * 16 + 8, start_y[copy], 1));
            fixture.events.player_locked = 0;
            fixture.events.dialogue_active = 0;
            fixture.exit_cooldown = 0;
            world_tick(&fixture, D);
            world_tick(&fixture, D);
            CHECK(!fixture.events.fault && !!fixture.exit_fading == (copy == 1));
        }
    }
    {
        /* Original event-only headers share an empty BG stage but keep
           their own geometry and script. Scene 88 also loads a sprite. */
        static const uint16_t stage_ids[] = {0,  37,  82,  88,  91,  92,  93,  94,
                                             95, 108, 239, 240, 306, 400, 433, 460};
        for (unsigned n = 0; n < sizeof(stage_ids) / sizeof(stage_ids[0]); n++) {
            unsigned id = stage_ids[n];
            const CtOpeningScene *scene = world_find_scene((uint16_t)id);
            const uint8_t *box = event_scene_movement_boxes[id];
            CHECK(scene && event_find_program((uint16_t)id) && !scene->layers[0].tiles &&
                  !scene->world_map);
            CHECK(scene->x == box[0] * 16 && scene->y == box[2] * 16);
            CHECK(scene->width == (box[1] - box[0] + 1) * 16 &&
                  scene->height == (box[3] - box[2] + 1) * 16);
        }
        world_init(&fixture);
        fixture.events.global[0] = 0x92;
        CHECK(world_resume(&fixture, 88, 136, 144, 0));
        CHECK(!fixture.frontier_scene && !fixture.events.fault && fixture.events.actor_count == 2);
        CHECK(fixture.events.actors[1].sprite == 0xd1 && fixture.events.actors[1].positioned);
        pad(0, 40);
        CHECK(!fixture.events.fault && fixture.scene->id == 88);
    }
    world_init(&fixture);
    CHECK(fixture.scene->id == 271);
    for (i = 0; i < 4000 && !fixture.events.fault; i++) {
        /* A types on the name-entry keyboard; Start keeps the default name. */
        world_tick(&fixture,
                   (uint16_t)(i % 8 == 0 ? (fixture.events.special_active == 1 ? GAME_KEY_START
                                                                               : GAME_KEY_A)
                                         : 0));
        if (fixture.scene->id == 2 && fixture.events.global[0] == 3 &&
            !fixture.events.player_locked && !fixture.events.dialogue_active) {
            break;
        }
    }
    snapshot(0);
    CHECK(!fixture.events.fault);
    CHECK(fixture.scene->id == 2 && fixture.events.global[0] == 3);
    CHECK(!fixture.events.player_locked);
    CHECK(fixture.player.x > 350 && fixture.player.x < 430);
    CHECK(fixture.plane == 1);
    CHECK(fixture.changed_tiles); /* Original curtain/tile event reached host. */
    for (i = 0; i < 3; i++) {
        memcpy(world_bedroom_tiles[i], fixture.tile_map[i], sizeof(world_bedroom_tiles[i]));
    }
    /* Compare all offscreen save buffers as well as visible scenery with
       untouched original-ROM WRAM, not with the extractor's own output. */
    for (i = 0; i < 3; i++) {
        world_bedroom_hashes[i] = map_hash(fixture.tile_map[i]);
        CHECK(world_bedroom_hashes[i] == open_hashes[i]);
    }

    /* Reproduce the player's window interaction with ordinary controls. In the
       original, UP+B28 reaches the window, A toggles it, and Crono's arm
       animation briefly locks input without moving Crono or the camera. */
    wake_x = fixture.player.x;
    wake_y = fixture.player.y;
    pad(GAME_KEY_UP | GAME_KEY_B, 28);
    pad(0, 1);
    window_x = fixture.player.x;
    window_y = fixture.player.y;
    camera_x = fixture.camera_x;
    camera_y = fixture.camera_y;
    window_flag = fixture.events.global[0x142] & 64;
    window_fixed_x = fixture.events.actors[1].fixed_x;
    window_fixed_y = fixture.events.actors[1].fixed_y;
    world_test_trace[18] = (uint16_t)window_x | ((uint32_t)(uint16_t)window_y << 16);
    world_test_trace[19] = (uint16_t)camera_x | ((uint32_t)(uint16_t)camera_y << 16);
    for (j = 0; j < 2; j++) {
        unsigned seen_lock = 0, seen_arm = 0;

        enum { WINDOW_OBJECT = 10, IDLE_PRIORITY = 7, CADENCE_TICKS = 16 };

        uint32_t before_tiles = fixture.tile_revision;

        /* The last curtain copy ends its visit, and the function returns on the
           next one. A press before that is refused, as the object is busy. */
        for (i = 0;
             i < CADENCE_TICKS && fixture.events.threads[WINDOW_OBJECT].priority != IDLE_PRIORITY;
             i++) {
            world_tick(&fixture, 0);
        }
        pad(GAME_KEY_A, 1);
        for (i = 0; i < 300 && !fixture.events.fault; i++) {
            /* Check the A tick too: a temporary wrong player actor can jump
               the camera before the function appears to settle normally. */
            world_test_trace[20] =
                (uint16_t)fixture.player.x | ((uint32_t)(uint16_t)fixture.player.y << 16);
            world_test_trace[21] =
                (uint16_t)fixture.camera_x | ((uint32_t)(uint16_t)fixture.camera_y << 16);
            world_test_trace[22] = fixture.events.global[0x142];
            world_test_trace[23] = fixture.events.player_locked |
                                   ((uint32_t)fixture.events.player_actor << 8) |
                                   ((uint32_t)fixture.events.threads[10].pc << 16);
            CHECK(fixture.scene->id == 2 && !fixture.events.pending_transition);
            CHECK(fixture.events.player_actor == 1);
            CHECK(fixture.player.x == window_x && fixture.player.y == window_y);
            CHECK(fixture.camera_x == camera_x && fixture.camera_y == camera_y);
            CHECK(fixture.events.actors[1].fixed_x == window_fixed_x &&
                  fixture.events.actors[1].fixed_y == window_fixed_y);
            seen_lock |= fixture.events.player_locked;
            seen_arm |= fixture.events.actors[1].animation_mode == 1 &&
                        fixture.events.actors[1].animation == 0x20;
            /* The script sets the flag, then copies the curtains with two E5s, each a visit. */
            if (!fixture.events.player_locked && !fixture.events.dialogue_active &&
                (fixture.events.global[0x142] & 64) == (j ? window_flag : (window_flag ^ 64)) &&
                fixture.tile_revision >= before_tiles + 2) {
                break;
            }
            world_tick(&fixture, 0);
        }
        world_test_trace[20] =
            (uint16_t)fixture.player.x | ((uint32_t)(uint16_t)fixture.player.y << 16);
        world_test_trace[21] =
            (uint16_t)fixture.camera_x | ((uint32_t)(uint16_t)fixture.camera_y << 16);
        world_test_trace[22] = fixture.events.global[0x142];
        world_test_trace[23] = fixture.events.player_locked |
                               ((uint32_t)fixture.events.dialogue_active << 8) |
                               ((uint32_t)fixture.events.threads[10].pc << 16);
        CHECK(!fixture.events.fault);
        CHECK(i < 300); /* Finite arm animation must release controls. */
        CHECK(seen_lock && seen_arm);
        CHECK(!fixture.events.player_locked && !fixture.events.dialogue_active);
        CHECK((fixture.events.global[0x142] & 64) == (j ? window_flag : (window_flag ^ 64)));
        CHECK(fixture.player.x == window_x && fixture.player.y == window_y);
        CHECK(fixture.camera_x == camera_x && fixture.camera_y == camera_y);
        CHECK(fixture.tile_revision >= before_tiles + 2);
        CHECK(fixture.events.global[0] == 3 && event_gold(&fixture.events) == 400);
        for (i = 0; i < 3; i++) {
            world_bedroom_hashes[3 + j * 3 + i] = map_hash(fixture.tile_map[i]);
            CHECK(world_bedroom_hashes[3 + j * 3 + i] == (j ? open_hashes[i] : closed_hashes[i]));
        }
    }
    for (i = 0; i < 100 && fixture.player.y < wake_y && !fixture.events.fault; i++) {
        world_tick(&fixture,
                   (uint16_t)(GAME_KEY_DOWN | ((wake_y - fixture.player.y) > 1 ? GAME_KEY_B : 0)));
    }
    CHECK(fixture.player.x == wake_x && fixture.player.y == wake_y);
    pad(0, 20);
    for (i = 0; i < sizeof(stairs) / sizeof(stairs[0]) && fixture.scene->id == 2; i++) {
        for (j = 0; j < stairs[i].frames && fixture.scene->id == 2 && !fixture.events.fault; j++) {
            int old_x = fixture.player.x, old_y = fixture.player.y;
            /* After the genuine route reaches the left stair mouth, the
               fifth DOWN+B tick hits the half-tile's blocked right feeler.
               Source C0:8D11 keeps a lateral-only nudge when forward+slide
               remains blocked. It must not discard both axes. */
            if (i == 11 && j == 4) {
                world_test_trace[24] = (uint16_t)old_x | ((uint32_t)(uint16_t)old_y << 16);
            }
            world_tick(&fixture, stairs[i].keys);
            if (i == 11 && j == 4) {
                world_test_trace[25] =
                    (uint16_t)fixture.player.x | ((uint32_t)(uint16_t)fixture.player.y << 16);
                CHECK(fixture.player.x < old_x);
                CHECK(fixture.player.y == old_y);
            }
        }
        world_stair_trace[i] =
            (uint16_t)fixture.player.x | ((uint32_t)(uint16_t)fixture.player.y << 16);
    }
    /* Release navigation on the room transition, as a player would. Later
       movement segments belong to the bedroom and must not drive downstairs. */
    pad(0, 120);
    snapshot(3);
    CHECK(!fixture.events.fault);
    CHECK(fixture.scene->id == 1); /* Real staircase and exit, no teleport. */
    CHECK(fixture.events.global[0] == 3);
    pad(GAME_KEY_DOWN | GAME_KEY_B, 40);
    for (i = 0; i < 3000 && !fixture.events.fault; i++) {
        /* A types on the name-entry keyboard; Start keeps the default name. */
        world_tick(&fixture,
                   (uint16_t)(i % 8 == 0 ? (fixture.events.special_active == 1 ? GAME_KEY_START
                                                                               : GAME_KEY_A)
                                         : 0));
        if ((fixture.events.global[0x140] & 1) && !fixture.events.player_locked &&
            !fixture.events.dialogue_active) {
            break;
        }
    }
    snapshot(6);
    CHECK(!fixture.events.fault);
    CHECK(fixture.events.global[0x140] & 1);
    CHECK(!fixture.events.player_locked);
    CHECK(fixture.events.system[0x2C53] == 0x90 && fixture.events.system[0x2C54] == 1);

    for (i = 0; i < sizeof(leave_house) / sizeof(leave_house[0]) && fixture.scene->id == 1; i++) {
        for (j = 0; j < leave_house[i].frames && fixture.scene->id == 1 && !fixture.events.fault;
             j++) {
            world_tick(&fixture, leave_house[i].keys);
        }
    }
    /* With original NPC collision (C0/9923), an actor in the hall can cost
       Crono a few steps; finish the walk into the doorway by position. */
    for (i = 0; i < 160 && fixture.scene->id == 1 && !fixture.events.fault; i++) {
        world_tick(&fixture, GAME_KEY_DOWN);
    }
    pad(0, 200);
    snapshot(9);
    CHECK(!fixture.events.fault);
    CHECK(fixture.scene->id == 496);
    CHECK(fixture.player.x == 440 && fixture.player.y == 280);
    /* These terrain samples were compared directly with original runtime
       WRAM: trigger-property 4 is passable, water-property 2 is blocked. */
    CHECK(!world_probe(&fixture, 440, 280, 0));
    CHECK(!world_probe(&fixture, 440, 272, 0));
    CHECK(world_probe(&fixture, 456, 280, 0));
    CHECK(world_probe(&fixture, 480, 280, 0));

    segments(world_route, sizeof(world_route) / sizeof(world_route[0]));
    snapshot(12);
    pad(GAME_KEY_A, 2);
    pad(0, 150);
    snapshot(15);
    CHECK(!fixture.events.fault);
    CHECK(fixture.scene->id == 5); /* Original Truce path and fair entry. */
    CHECK(fixture.events.global[0] == 3);
    CHECK(fixture.player.x == 392 && fixture.player.y >= 730 && fixture.player.y <= 736);

    for (i = 0; i < sizeof(fair_to_plaza) / sizeof(fair_to_plaza[0]) && fixture.scene->id == 5;
         i++) {
        for (j = 0; j < fair_to_plaza[i].frames && fixture.scene->id == 5 && !fixture.events.fault;
             j++) {
            world_tick(&fixture, fair_to_plaza[i].keys);
        }
    }
    pad(0, 100);
    fair_snapshot(0);
    CHECK(!fixture.events.fault);
    CHECK(fixture.scene->id == 439);
    pad(U | B, 60);
    pad(0, 60);
    fair_snapshot(0);
    CHECK(fixture.events.global[0] == 3);
    CHECK(!fixture.events.player_locked);
    /* Walk into Marle, advance the original bump dialogue, then approach
       and examine the pendant. No direct event invocation or relocation. */
    pad(L, 20);
    pad(0, 60);
    confirm_repeated(10, 40);
    pad(0, 30);
    confirm_repeated(4, 40);
    pad(0, 40);
    fair_snapshot(48);
    CHECK(!fixture.events.fault);
    CHECK(fixture.events.global[0] == 6);
    CHECK(event_gold(&fixture.events) == 400); /* The source collision drops the pendant. */
    fair_segments(pendant_walk, sizeof(pendant_walk) / sizeof(pendant_walk[0]));
    confirm_repeated(6, 30);
    fair_snapshot(8);
    CHECK(!fixture.events.fault);
    CHECK(fixture.scene->id == 439 && fixture.events.global[0] == 6);
    CHECK(event_item_count(&fixture.events, 0xD6) == 1);
    CHECK((fixture.events.global[0x54] & 0x20) != 0);

    fair_segments(return_pendant, sizeof(return_pendant) / sizeof(return_pendant[0]));
    talk_to_marle();
    /* Story 8 can precede the last joining flag by an event visit. */
    pump_story(8, 0x1A, 4000);
    fair_snapshot(16);
    CHECK(!fixture.events.fault);
    CHECK(fixture.scene->id == 439 && fixture.events.global[0] == 8);
    CHECK(fixture.events.system[0x2980] == 0 && fixture.events.system[0x2981] == 1 &&
          fixture.events.system[0x2982] == 0x80);
    CHECK((fixture.events.global[0x55] & 0x1A) == 0x1A);

    pad(L | B, 16);
    for (i = 0; i < 160 && fixture.scene->id == 439 && !fixture.events.fault; i++) {
        world_tick(&fixture, D | B);
    }
    /* The source recipe's following UP16 happens during its loading fade
       and moves nobody. Release at the native transition instead. */
    pad(0, 80);
    CHECK(!fixture.events.fault && fixture.scene->id == 5);
    fair_segments(fountain_girl, sizeof(fountain_girl) / sizeof(fountain_girl[0]));
    pad(A, 2);
    pad(0, 60);
    confirm_repeated(9, 40);
    fair_snapshot(24);
    CHECK(!fixture.events.fault);
    CHECK(fixture.scene->id == 5 && fixture.events.global[0] == 8);
    CHECK((fixture.events.global[0x55] & 0x80) != 0);

    pad(U | B, 32);
    pad(L | B, 16);
    for (i = 0; i < 200 && fixture.scene->id == 5 && !fixture.events.fault; i++) {
        world_tick(&fixture, U | B);
    }
    pad(0, 60);
    CHECK(!fixture.events.fault && fixture.scene->id == 439);
    /* The center stairs pass underneath the decorative bell arch. Walk to
       the original candy autorun rectangle, then wait for Marle instead of
       dragging her away. The untouched source produces55=92 on this path;
       B2 in the exploration recipe includes optional drag flag20. */
    for (i = 0; i < 200 && fixture.player.y >= 64 && !fixture.events.fault &&
                !fixture.events.player_locked;
         i++) {
        world_tick(&fixture, U | B);
    }
    pad(0, 1);
    for (i = 0; i < 2400 && !fixture.events.fault; i++) {
        world_tick(&fixture, (uint16_t)(i % 8 == 0 ? A : 0));
        if (!(fixture.events.global[0x55] & 8) && !fixture.events.player_locked &&
            !fixture.events.dialogue_active) {
            break;
        }
    }
    fair_snapshot(32);
    CHECK(!fixture.events.fault);
    CHECK(fixture.scene->id == 439 && fixture.events.global[0] == 8);
    CHECK(i < 2400);
    CHECK(fixture.events.global[0x55] == 0x92);
    CHECK(!fixture.events.player_locked);

    /* Rejoin the center path using the live position left by the original
       candy event, then release the pad as soon as the next map loads. */
    walk_to(0, 392, 0);
    CHECK(fixture.player.x == 392);
    for (i = 0; i < 160 && fixture.scene->id == 439 && !fixture.events.fault; i++) {
        world_tick(&fixture, U | B);
    }
    pad(0, 1);
    for (i = 0; i < 600 && !fixture.events.fault && !fixture.events.dialogue_active; i++) {
        world_tick(&fixture, 0);
    }
    fair_snapshot(40);
    CHECK(!fixture.events.fault);
    CHECK(fixture.scene->id == 8 && fixture.events.global[0] == 8);
    CHECK(fixture.events.dialogue_active && fixture.events.dialogue_index == 0x4F);
    CHECK(fixture.events.system[0x2981] == 1);

    /* Untouched SNES oracle: while E6=08,0A, the map's base08,04 yields
       BG3(+16,+14) over16 idle frames. Wait for the beginning of that
       original script phase; do not seed its speed or fractional state. */
    for (i = 0; i < 600 && !fixture.events.fault; i++) {
        if (fixture.events.system[0x1d28] == 8 && fixture.events.system[0x1d29] == 10 &&
            fixture.events.threads[2].wait < 8) {
            break;
        }
        world_tick(&fixture, 0);
    }
    CHECK(i < 600 && !fixture.events.fault);
    CHECK(fixture.events.system[0x1d39] == 8 && fixture.events.system[0x1d3a] == 4);
    scroll_x = fixture.background_scroll[2][0];
    scroll_y = fixture.background_scroll[2][1];
    pad(0, 16);
    CHECK(fixture.background_scroll[2][0] - scroll_x == 16);
    CHECK(fixture.background_scroll[2][1] - scroll_y == 14);

    /* Continue the source-verified ordinary-input Telepod route. The native
       walking step is an integer pixel, so approach the same map landmarks
       with live directional input instead of assuming SNES subpixel timing.
       Source captures and the untouched-ROM recipe are recorded in
       data/telepod-oracle-route.json. */
    confirm_repeated(9, 60);
    pad(0, 60);
    telepod_snapshot(0);
    CHECK(!fixture.events.fault);
    CHECK(fixture.scene->id == 8 && fixture.events.global[0] == 8);
    CHECK(!fixture.events.player_locked && !fixture.events.dialogue_active);
    walk_to(0, 64, 1);
    walk_to(1, 117, 1);
    pad(0, 2);
    pad(A, 2);
    pad(0, 80);
    telepod_snapshot(8);
    CHECK(!fixture.events.fault);
    CHECK(fixture.events.global[0] == 10);
    CHECK(fixture.events.player_locked && fixture.events.dialogue_active);
    for (i = 0; i < 3000 && !fixture.events.fault; i++) {
        world_tick(&fixture, (uint16_t)(i % 64 == 0 ? A : 0));
        if ((fixture.events.global[0x56] & 1) && fixture.events.system[0x2981] == 0x80 &&
            !fixture.events.player_locked && !fixture.events.dialogue_active) {
            break;
        }
    }
    telepod_snapshot(16);
    CHECK(!fixture.events.fault && i < 3000);
    CHECK(fixture.scene->id == 8 && fixture.events.global[0] == 10);
    CHECK(fixture.events.system[0x2980] == 0 && fixture.events.system[0x2981] == 0x80 &&
          fixture.events.system[0x2982] == 0x80);
    CHECK(fixture.events.system[0x2983] == 1);

    /* Walking onto the left pad touches original object12. No interaction
       call is injected: the field host must detect the contact itself. */
    walk_to(0, 72, 1);
    CHECK(fixture.player.x == 72);
    for (i = 0; i < 160 && !fixture.events.player_locked && !fixture.events.fault; i++) {
        world_tick(&fixture, U);
    }
    pad(0, 100);
    telepod_snapshot(24);
    CHECK(!fixture.events.fault && i < 160);
    CHECK(fixture.events.player_locked);
    for (i = 0; i < 4000 && !fixture.events.fault; i++) {
        world_tick(&fixture, (uint16_t)(i % 64 == 0 ? A : 0));
        if ((fixture.events.global[0x56] & 2) && !fixture.events.player_locked &&
            !fixture.events.dialogue_active) {
            break;
        }
    }
    telepod_snapshot(32);
    CHECK(!fixture.events.fault && i < 4000);
    CHECK(fixture.events.global[0] == 10 && fixture.events.global[0x56] == 3);
    CHECK(fixture.player.x == 184 && fixture.player.y == 96);
    CHECK(fixture.events.system[0x2981] == 0x80 && fixture.events.system[0x2983] == 1);

    /* Leave the demonstration pad, walk around the spectator, and face
       Marle from the north. The original requires A here, unlike the pad. */
    pad(D, 80);
    walk_to(0, 120, 1);
    walk_to(1, 177, 1);
    pad(0, 2);
    pad(A, 2);
    pad(0, 120);
    telepod_snapshot(40);
    CHECK(!fixture.events.fault);
    CHECK(fixture.events.player_locked && fixture.events.dialogue_active);
    for (i = 0; i < 8000 && !fixture.events.fault; i++) {
        world_tick(&fixture, (uint16_t)(i % 64 == 0 ? A : 0));
        if (fixture.events.global[0] == 12 && !fixture.events.player_locked &&
            !fixture.events.dialogue_active) {
            break;
        }
    }
    telepod_snapshot(48);
    CHECK(!fixture.events.fault && i < 8000);
    CHECK(fixture.scene->id == 8 && fixture.events.global[0] == 12);
    CHECK(fixture.events.global[0x56] == 2);
    CHECK(!fixture.events.actors[14].visible);
    CHECK(fixture.events.system[0x2981] == 0x80);

    /* The dropped pendant is another source touch event. Its follow-through
       stages original scene113, then runs the standalone FF80 tunnel. */
    walk_to(0, 64, 1);
    for (i = 0; i < 180 && !fixture.events.player_locked && !fixture.events.fault; i++) {
        world_tick(&fixture, U);
    }
    pad(0, 120);
    CHECK(!fixture.events.fault && i < 180);
    CHECK(fixture.events.player_locked);
    for (i = 0; i < 6500 && !fixture.events.fault && !fixture.warp_active; i++) {
        world_tick(&fixture, (uint16_t)(i % 64 == 0 ? A : 0));
    }
    CHECK(!fixture.events.fault && i < 6500);
    CHECK(fixture.warp_active && fixture.scene->id == 8 && !fixture.frontier_scene);
    CHECK(fixture.events.pending_transition && fixture.events.transition_scene == 113);
    {
        uint32_t instructions = fixture.events.instructions;
        CHECK(fixture.gate.frames == 0);
        pad(0, 112);
        CHECK(fixture.gate.blank && fixture.events.instructions == instructions);
        CHECK(fixture.events.global[0] == 12 && fixture.events.global[0x140] == 1);
        for (i = 112; i < 1000 && fixture.warp_active; i++) {
            world_tick(&fixture, 0);
        }
        CHECK(i == 880 && !fixture.warp_active);
        CHECK(fixture.scene->id == 113 && !fixture.frontier_scene && !fixture.events.fault);
    }
    for (i = 0; i < 1200 && !fixture.events.fault; i++) {
        world_tick(&fixture, 0);
        if (!fixture.events.player_locked && !fixture.events.dialogue_active &&
            fixture.player.x == 136 && fixture.player.y == 176) {
            break;
        }
    }
    telepod_snapshot(56);
    CHECK(i < 1200 && !fixture.events.fault);
    CHECK(fixture.events.global[0] == 12 && fixture.events.global[0x140] == 1);
    CHECK(fixture.events.global[0x55] == 0x92);
    CHECK(fixture.player.x == 136 && fixture.player.y == 176);
    CHECK(!fixture.events.pending_transition && !fixture.events.player_locked);
    CHECK(fixture.events.local[8 * 2] < 0xff); /* Original ambush timer is still counting. */
    pad(0, 32);
    CHECK(!fixture.events.player_locked && !(fixture.events.system[0x117] & 1));
    /* The mandatory Blue Imp encounter must request a real battle, without
       skipping to a victory or setting its completion flag. */
    for (i = 0; i < 2400 && !(fixture.events.system[0x117] & 1) && !fixture.events.fault; i++) {
        world_tick(&fixture, L);
    }
    CHECK(i < 2400 && !fixture.events.fault);
    CHECK(fixture.events.system[0x117] & 1);
    CHECK(fixture.events.system[0x2989] == 0x88 && fixture.events.system[0x2a1f] == 0x10);
    CHECK(!(fixture.events.global[0x146] & 1) && event_gold(&fixture.events) == 400);
    {
        uint32_t instructions = fixture.events.instructions;
        pad(A, 120);
        CHECK(fixture.events.instructions == instructions);
        CHECK(!(fixture.events.global[0x146] & 1) && fixture.scene->id == 113);
    }
    {
        /* Resume reconstructs maps from cartridge data and keeps the saved
           sub-tile position. Then walk the real lower-canyon world exit. */
        world_init(&fixture);
        fixture.events.global[0] = 12;
        CHECK(world_resume(&fixture, 112, 328, 495, 1));
        CHECK(fixture.player.x == 328 && fixture.player.y == 495 && fixture.scene->id == 112);
        CHECK(fixture.events.global[0] == 12 && !fixture.events.fault);
        pad(0, 12);
        pad(D, 2);
        finish_exit();
        CHECK(fixture.scene->id == 497 && !fixture.frontier_scene && !fixture.events.fault);
        CHECK(fixture.player.x == 440 && fixture.player.y == 216);
        CHECK(fixture.events.global[0] == 12);
        {
            static const uint16_t directions[4] = {U, D, L, R};
            static const int8_t dx[4] = {0, 0, -1, 1}, dy[4] = {-1, 1, 0, 0};
            const CtOpeningSprite *mini = 0;
            EventActor *lead = fixture.events.actors;
            unsigned d, t;
            for (i = 0; i < ct_opening_sprite_count; i++) {
                if (ct_opening_sprites[i].id == 0x8000) {
                    mini = ct_opening_sprites + i;
                }
            }
            CHECK(mini != 0);
            const CtOpeningAnim *idle = ct_opening_animation(mini, 0);
            const CtOpeningAnim *movement = ct_opening_animation(mini, 1);
            CHECK(idle->count == 1 && movement->count == 4);
            for (t = 0; t < movement->count; ++t) {
                CHECK(movement->durations[t] == 8);
            }
            for (d = 0; d < 4; d++) {
                /* The 600 A.D. property grid has a clear 32 px cross at
                   408,288. Moving there must play the walk, not the
                   one-frame idle. */
                CHECK(world_resume(&fixture, 497, 408, 288, 1));
                fixture.previous_keys = 0;
                CHECK(lead->animation == 0 && lead->animation_tick == 0);
                CHECK(movement->frames[d] != movement->frames[8 + d]);
                for (t = 1; t <= 32; t++) {
                    pad(directions[d], 1);
                    CHECK(fixture.player.x == 408 + (int)t * dx[d] &&
                          fixture.player.y == 288 + (int)t * dy[d]);
                    CHECK(lead->animation == 1 && lead->animation_mode == 0 &&
                          lead->animation_tick == t);
                    CHECK(lead->facing == d);
                }
                pad(0, 1);
                CHECK(!fixture.world_stepping && lead->animation == 0 &&
                      lead->animation_tick == 0 && lead->facing == d);
                /* A tap finishes its8px tile after release, then stands.
                   The next tap starts the opposite leg, as source+26's
                   increment/reset byte directs C2:3953. */
                CHECK(world_resume(&fixture, 497, 408, 288, (uint8_t)d));
                fixture.previous_keys = 0;
                pad(directions[d ^ 1], 1);
                CHECK(lead->animation == 1 && lead->animation_tick == 1 && lead->facing == (d ^ 1));
                pad(0, 7);
                CHECK(!fixture.world_stepping && lead->animation == 1 && lead->animation_tick == 8);
                pad(0, 1);
                CHECK(lead->animation == 0 && lead->animation_tick == 0 && lead->frame == 1);
                pad(directions[d ^ 1], 1);
                CHECK(lead->animation == 1 && lead->animation_tick == 17 && lead->frame == 0);
                pad(0, 7);
                pad(0, 1);
                CHECK(lead->animation == 0 && !fixture.world_stepping && lead->facing == (d ^ 1));
            }
            CHECK(world_resume(&fixture, 497, 336, 160, 1));
            fixture.previous_keys = 0;
            CHECK(!world_probe(&fixture, 336, 160, 0) && world_probe(&fixture, 344, 160, 0));
            pad(R, 40);
            CHECK(fixture.player.x == 336 && fixture.player.y == 160 && !fixture.world_stepping);
            CHECK(lead->animation == 0 && lead->animation_tick == 0 && lead->facing == 3);
        }
        /* Every extracted 600AD entrance selects its actual source scene.
           This includes Forest's64 objects and Castle's33, beyond the old
           object limit. No story dispatch is replaced by the test host. */
        const CtOpeningScene *overworld = world_find_scene(497);
        for (j = 0; j < overworld->exit_count; j++) {
            const CtOpeningExit *e = overworld->exits + j;
            if (!world_find_scene(e->destination) || e->world) {
                continue;
            }
            /* C2:3757's latch names the stops an entrance works from: at least
               one of the record's four, and A does nothing from the others. */
            {
                unsigned stop, stops = 0, chosen = 4;
                for (stop = 0; stop < 4; stop++) {
                    CHECK(world_resume(&fixture, 497, (int16_t)(e->x + (stop & 1) * 8),
                                       (int16_t)(e->y + (stop >> 1) * 8), 1));
                    fixture.exit_cooldown = 0;
                    pad(0, 1);
                    if (fixture.world_entrance_gate) {
                        ++stops;
                        if (chosen == 4) {
                            chosen = stop;
                        }
                    }
                }
                ++world_label_stops[stops];
                /* Some ROM records have no flagged stop and never open. */
                if (chosen == 4) {
                    continue;
                }
                CHECK(world_resume(&fixture, 497, (int16_t)(e->x + (chosen & 1) * 8),
                                   (int16_t)(e->y + (chosen >> 1) * 8), 1));
            }
            fixture.exit_cooldown = 0;
            pad(0, 1);
            pad(A, 1);
            CHECK(fixture.scene->id == e->destination && !fixture.frontier_scene &&
                  !fixture.events.fault);
            CHECK(fixture.events.actor_count <= EVENT_MAX_ACTORS);
        }
        /* Representative original interactions, starting from documented
           stable scene-entry fixtures rather than replacing script flow. */
        /* A walk that dialogue interrupts stands; it does not loop for the scene. */
        CHECK(world_resume(&fixture, 114, 104, 176, 0));
        pad(0, 2);
        {
            EventActor *walker = fixture.events.actors + fixture.events.player_actor;
            pad(GAME_KEY_LEFT, 6);
            CHECK(fixture.manual_walk && walker->animation == 1);
            fixture.events.dialogue_active = 1;
            pad(0, 1);
            CHECK(!fixture.manual_walk && walker->animation == 0);
            fixture.events.dialogue_active = 0;
        }
        CHECK(world_resume(&fixture, 114, 104, 176, 0));
        pad(0, 2);
        CHECK(event_activate(&fixture.events, 8));
        for (i = 0; i < 400 && !fixture.events.fault && !dialogue_contains("600"); i++) {
            world_tick(&fixture, 0);
        }
        CHECK(i < 400 && dialogue_contains("600"));
        dismiss_current_dialogue(128);
        CHECK(!fixture.events.fault && !fixture.events.dialogue_active);
        CHECK(fixture.events.global[0x1F6] & 1);
        CHECK(world_resume(&fixture, 118, 896, 192, 0));
        pad(0, 2);
        CHECK(event_activate(&fixture.events, 8));
        for (i = 0; i < 500 && !fixture.events.fault && fixture.events.special_active != 2; i++) {
            world_tick(&fixture, (uint16_t)(i % 32 == 0 ? A : 0));
        }
        CHECK(i < 500 && !fixture.events.fault && fixture.events.special_active == 2 &&
              fixture.events.special_arg == 0x81);
        /* The field fades out and the shop page fades in; input waits. */
        for (i = 0; i < 64 && (fixture.map_opening || fixture.map_light < 15); i++) {
            world_tick(&fixture, 0);
        }
        CHECK(!fixture.map_opening && fixture.map_light == 15 && world_shop_page_shown(&fixture));
        {
            uint16_t items[256];
            unsigned count = world_shop_items(&fixture, items), item = 0, price = 0, before;
            uint32_t gold = event_gold(&fixture.events);
            for (i = 0; i < count; i++) {
                if (event_buy_price(&fixture.events, items[i]) <= gold) {
                    item = items[i];
                    break;
                }
            }
            CHECK(item != 0);
            price = event_buy_price(&fixture.events, item);
            before = event_item_count(&fixture.events, item);
            CHECK(event_shop_buy(&fixture.events, item, 1));
            CHECK(event_gold(&fixture.events) == gold - price &&
                  event_item_count(&fixture.events, item) == before + 1);
            pad(0, 1);
            pad(D, 1);
            CHECK(fixture.events.special_result == EVENT_SHOP_NONE);
        }
        pad(0, 1);
        pad(B, 1);
        pad(0, 64);
        CHECK(!fixture.events.special_active && !fixture.events.fault &&
              dialogue_contains("Do come again!"));
        dismiss_current_dialogue(128);
        CHECK(world_resume(&fixture, 116, 176, 448, 0));
        pad(0, 2);
        {
            uint32_t gold = event_gold(&fixture.events);
            unsigned saw_rest = 0;
            fixture.events.system[0x2603] = 1;
            fixture.events.system[0x2604] = 0;
            fixture.events.system[0x2607] = 0;
            fixture.events.system[0x2608] = 0;
            CHECK(event_activate(&fixture.events, 10));
            for (i = 0; i < 6000 && !fixture.events.fault; i++) {
                world_tick(&fixture, (uint16_t)(i % 32 == 0 ? A : 0));
                if (fixture.scene->id == 271) {
                    saw_rest = 1;
                }
                /* Scene117's startup locks control (E3 00) one visit after
                   entry, clears the inn's rest flag152 bit1 and only then
                   returns control (E3 01): wait for that, not entry. */
                if (saw_rest && fixture.scene->id == 117 && !(fixture.events.global[0x152] & 2) &&
                    !fixture.events.player_locked && !fixture.events.dialogue_active) {
                    break;
                }
            }
            CHECK(i < 6000 && saw_rest && fixture.scene->id == 117 && !fixture.frontier_scene &&
                  !fixture.events.fault);
            CHECK(event_gold(&fixture.events) == gold - 10 && !(fixture.events.global[0x152] & 2));
            CHECK(fixture.events.system[0x2603] == fixture.events.system[0x2605] &&
                  fixture.events.system[0x2604] == fixture.events.system[0x2606]);
            CHECK(fixture.events.system[0x2607] == fixture.events.system[0x2609] &&
                  fixture.events.system[0x2608] == fixture.events.system[0x260A]);
        }
        CHECK(world_resume(&fixture, 120, 504, 879, 0));
        {
            unsigned saw_halt = 0, saw_queen = 0;
            for (i = 0; i < 8000 && !fixture.events.fault; i++) {
                saw_halt |= (unsigned)dialogue_contains("Halt");
                saw_queen |= (unsigned)dialogue_contains("That man is my friend");
                world_tick(&fixture, (uint16_t)(i % 32 == 0 ? A : 0));
                if (fixture.events.global[0] == 15 && !fixture.events.player_locked &&
                    !fixture.events.dialogue_active) {
                    break;
                }
            }
            CHECK(i < 8000 && saw_halt && saw_queen && !fixture.events.fault &&
                  !fixture.frontier_scene);
            CHECK(fixture.events.actor_count == 33 && fixture.events.global[0] == 15);
            CHECK(event_activate(&fixture.events, 32));
            for (i = 0;
                 i < 400 && !fixture.events.fault && !dialogue_contains("Master of Kitchens");
                 i++) {
                world_tick(&fixture, 0);
            }
            CHECK(i < 400 && dialogue_contains("Master of Kitchens"));
            dismiss_current_dialogue(128);
        }
    }
    {
        EventVm *vm;
        EventActor *lead;
        unsigned actor, cell;
        world_init(&fixture);
        fixture.events.global[0] = 7;
        CHECK(world_resume(&fixture, 2, 328, 205, 2));
        vm = &fixture.events;
        actor = vm->player_actor;
        lead = vm->actors + actor;
        CHECK(vm->priority_commit && vm->priority_context == &fixture);
        cell = 12u * fixture.scene->map_w + 20u;
        CHECK((fixture.collision_tiles[cell].zflags & 0x30) == 0x20);
        /* The actual bedroom stair-mouth tile is top-front/bottom-behind.
           Arrival and player steps write0C00/01 in that order. Placement
           and8E AUTO deliberately cross those same source property planes. */
        CHECK(fixture.actor_priority[actor] == 0x23);
        lead->priority = 0x80;
        vm->priority_commit(vm->priority_context, actor, EVENT_PRIORITY_PLACE);
        CHECK(fixture.actor_priority[actor] == 0x32);
        CHECK(vm->system[0x0C00 + actor * 2] == 0x20 && vm->system[0x0C01 + actor * 2] == 0x30);
        vm->priority_commit(vm->priority_context, actor, EVENT_PRIORITY_MOVE);
        CHECK(fixture.actor_priority[actor] == 0x23);
        /* C0:4CB7 low nibble feeds0C00, high nibble feeds0C01. The source
           seated-soldier byte12 therefore keeps its lower body behind BGs. */
        lead->priority = 0x12;
        vm->priority_commit(vm->priority_context, actor, EVENT_PRIORITY_SET);
        CHECK(fixture.actor_priority[actor] == 0x12);
        vm->priority_commit(vm->priority_context, actor, EVENT_PRIORITY_PLACE);
        CHECK(fixture.actor_priority[actor] == 0x12);
        lead->priority = 0x80;
        vm->priority_commit(vm->priority_context, actor, EVENT_PRIORITY_MOVE);
        /* Changing a tile underneath an idle actor cannot change an already
           committed pair. Only a successful ordinary step updates it. */
        world_edit_properties(&fixture)[cell].zflags = 0;
        for (i = 0; i < vm->actor_count; i++) {
            vm->threads[i].active = 0;
        }
        vm->player_locked = vm->dialogue_active = vm->special_active = 0;
        vm->system[0x11F] = 1;
        fixture.exit_cooldown = 30;
        pad(0, 1);
        CHECK(fixture.actor_priority[actor] == 0x23);
        pad(R, 1);
        CHECK(fixture.player.x == 329 && fixture.actor_priority[actor] == 0x22);
        world_edit_properties(&fixture)[cell].zflags = 0x20;
        vm->priority_commit(vm->priority_context, actor, EVENT_PRIORITY_MOVE);
        CHECK(fixture.actor_priority[actor] == 0x23);
        world_edit_properties(&fixture)[cell].zflags = 1; /* Source neutral/ignore-plane tail. */
        pad(R, 1);
        CHECK(fixture.player.x == 330 && fixture.actor_priority[actor] == 0x23);
        {
            static const uint8_t burst_code[] = {0x92, 0x00, 0x04, 0x00};
            EventProgram burst = {0xFFFF, 0xFFFF, sizeof(burst_code), 0, 0, burst_code};
            int32_t start_x, start_y;
            /* C0:AD85..AD99 samples fixed position PLUS the new vector,
               and ADC7/ADD2 commits normal plane order at velocity setup.
               A burst can therefore replace placement's crossed pair even
               when its first tentative foot remains in the same tile. */
            burst.actor_count = vm->actor_count;
            vm->program = &burst;
            memset(vm->threads, 0, sizeof(vm->threads));
            for (i = 0; i < vm->actor_count; i++) {
                vm->actors[i].moving = 0;
            }
            vm->system[0x1000 + actor * 2] = 0;
            world_edit_properties(&fixture)[cell].zflags = 0x20;
            event_set_player(vm, 328, 205, 0);
            lead->priority = 0x80;
            lead->move_speed = 64;
            vm->priority_commit(vm->priority_context, actor, EVENT_PRIORITY_PLACE);
            CHECK(fixture.actor_priority[actor] == 0x32);
            start_x = lead->fixed_x;
            start_y = lead->fixed_y;
            vm->threads[actor].active = 1;
            event_tick(vm, 0);
            CHECK(!vm->fault && lead->moving == 2 && lead->velocity_x > 0 && !lead->velocity_y);
            CHECK(lead->fixed_x == start_x + lead->velocity_x && lead->fixed_y == start_y);
            CHECK((start_x >> 8) == ((start_x + lead->velocity_x) >> 8));
            CHECK(fixture.actor_priority[actor] == 0x23);
            /* A running vector never resamples, even if its tile's
               property data changes before the burst finishes. */
            world_edit_properties(&fixture)[cell].zflags = 0;
            for (i = 0; i < 4; i++) {
                event_tick(vm, 0);
            }
            CHECK(!vm->fault && !lead->moving && fixture.actor_priority[actor] == 0x23);
            CHECK((lead->fixed_x >> 8) == (start_x >> 8));

            /* The next initialization points over a tile edge. The
               destination's pair must commit BEFORE any position change,
               then remain committed when integration crosses that edge. */
            world_edit_properties(&fixture)[cell].zflags = 0x20;
            world_edit_properties(&fixture)[cell + 1].zflags = 0x10;
            event_set_player(vm, 335, 205, 0);
            vm->priority_commit(vm->priority_context, actor, EVENT_PRIORITY_MOVE);
            CHECK(fixture.actor_priority[actor] == 0x23);
            memset(vm->threads + actor, 0, sizeof(vm->threads[actor]));
            vm->threads[actor].active = 1;
            start_x = lead->fixed_x;
            event_tick(vm, 0);
            CHECK(!vm->fault && lead->fixed_x == start_x + lead->velocity_x);
            CHECK(((start_x + lead->velocity_x) >> 8) == (start_x >> 8) + 1);
            CHECK(fixture.actor_priority[actor] == 0x32);
            CHECK(vm->system[0x0C00 + actor * 2] == 0x20 && vm->system[0x0C01 + actor * 2] == 0x30);
            world_edit_properties(&fixture)[cell + 1].zflags = 0;
            event_tick(vm, 0);
            CHECK((lead->fixed_x >> 8) == (start_x >> 8) + 1);
            CHECK(fixture.actor_priority[actor] == 0x32);

            /* AD61/AD73 bypass both priority writes for a zero vector. */
            lead->moving = 0;
            lead->move_speed = 0;
            event_set_player(vm, 328, 205, 0);
            vm->priority_commit(vm->priority_context, actor, EVENT_PRIORITY_PLACE);
            CHECK(fixture.actor_priority[actor] == 0x32);
            memset(vm->threads + actor, 0, sizeof(vm->threads[actor]));
            vm->threads[actor].active = 1;
            event_tick(vm, 0);
            CHECK(!vm->fault && !lead->velocity_x && !lead->velocity_y);
            CHECK(fixture.actor_priority[actor] == 0x32);
        }
        /* The sleeping dark cover retains explicit OBJ0/0; it must still
           stencil Crono while the opaque bedsheet BG hides the cover. */
        /* Enter the bedroom the original way: scene271's location change
           arrives at tile(8,8) and C0:9DC3 commits that arrival tile after
           the startup scripts, so the bed's own property planes never reach
           Crono. The untouched SNES shows 0C00/0C01=20/20 from his first
           frame in bed (a resume AT the bed would commit the bed tile). */
        world_init(&fixture);
        for (i = 0; i < 4000 && fixture.scene->id != 2 && !fixture.events.fault; i++) {
            world_tick(&fixture,
                       (uint16_t)(i % 8 == 0 ? (fixture.events.special_active == 1 ? S : A) : 0));
        }
        CHECK(fixture.scene->id == 2 && fixture.player.x == 424 && fixture.player.y == 144);
        CHECK(fixture.events.actors[11].sprite == 157);
        CHECK(fixture.actor_priority[11] == 0);
        CHECK(fixture.actor_priority[fixture.events.player_actor] == 0x22);
    }
    {
        /* Isolate the source player feelers on a flat floor. C0/8AB5,
           8BC4,8BF9,8D11 feed9923: horizontal/up include7px, down does
           not. These are anchor distances, not a14px centre radius. */
        static const uint16_t functions[3 * 16] = {0};
        static const uint8_t code[] = {0xb2}, shape[] = {0};
        static const uint16_t keys[4] = {R, L, D, U};
        static const int16_t start_x[4] = {72, 184, 128, 128}, start_y[4] = {128, 128, 72, 184};
        /* The accepted Y comparison clears carry before the source X SBC:
           Right rejects the exact14px feeler distance one subpixel early,
           so its anchor gap is22px; Left/Up keep21px and Down keeps15px. */
        static const int16_t stop_x[4] = {106, 149, 128, 128}, stop_y[4] = {128, 128, 113, 149};
        static const EventProgram micro = {1, 0xffff, sizeof(code), 3, functions, code};
        CtOpeningScene scene = {.id = 1,
                                .x = 0,
                                .y = 0,
                                .width = 256,
                                .height = 256,
                                .map_w = 16,
                                .map_h = 16,
                                .shape = shape};
        unsigned d;
        for (d = 0; d < 4; d++) {
            EventVm *vm = &fixture.events;
            EventActor *npc;
            world_init(&fixture);
            CHECK(world_resume(&fixture, 1, start_x[d], start_y[d], 0));
            fixture.scene = &scene;
            fixture.frontier_scene = fixture.warp_active = fixture.menu = 0;
            fixture.plane = 1;
            memset(world_edit_properties(&fixture), 0, sizeof(fixture.properties));
            for (i = 0; i < 256; i++) {
                world_edit_properties(&fixture)[i].zplane = 1;
            }
            memset(vm->actors, 0, sizeof(vm->actors));
            memset(vm->threads, 0, sizeof(vm->threads));
            vm->program = &micro;
            vm->actor_count = 3;
            vm->player_actor = 1;
            vm->party_actors[0] = 1;
            vm->party_actors[1] = vm->party_actors[2] = 0x80;
            vm->player_locked = vm->dialogue_active = vm->special_active = vm->pending_transition =
                0;
            vm->system[0x11f] = 1;
            npc = vm->actors + 2;
            npc->defined = npc->positioned = npc->visible = npc->solid = 1;
            npc->x = npc->y = 128;
            npc->fixed_x = 128 * 16;
            npc->fixed_y = 128 * 16 - 1;
            vm->actors[1].defined = vm->actors[1].visible = 1;
            event_set_player(vm, start_x[d], start_y[d], 0);
            fixture.player.x = start_x[d];
            fixture.player.y = start_y[d];
            pad(keys[d], 128);
            CHECK(!vm->fault && fixture.player.x == stop_x[d] && fixture.player.y == stop_y[d]);
            CHECK(vm->system[0x1eb] == 4); /* Touch keeps the selected object. */
            /* Reversing at contact must move away; the opposite feeler
               no longer reaches the candidate. */
            pad(keys[d ^ 1], 8);
            CHECK(d<2 ? (fixture.player.x < 128 ? 128 - fixture.player.x : fixture.player.x - 128) >
                            (stop_x[d] < 128 ? 128 - stop_x[d] : stop_x[d] - 128)
                      : (fixture.player.y < 128 ? 128 - fixture.player.y : fixture.player.y - 128)>(
                stop_y[d] < 128 ? 128 - stop_y[d] : stop_y[d] - 128));
        }
        /* Host terrain uses the mover plane at the exact tentative foot;
           player-passable slopes may deliberately be mover-solid. */
        CHECK(fixture.events.mover_blocked != 0);
        world_edit_properties(&fixture)[7 * 16 + 8].mover = 1;
        CHECK(fixture.events.mover_blocked(fixture.events.mover_context, 128 * 16, 128 * 16 - 1));
        CHECK(!fixture.events.mover_blocked(fixture.events.mover_context, 128 * 16, 128 * 16));
        CHECK(!world_probe(&fixture, 128, 128, 0));
        world_edit_properties(&fixture)[7 * 16 + 8].mover = 0;
        world_edit_properties(&fixture)[7 * 16 + 8].shape = 1;
        world_edit_properties(&fixture)[7 * 16 + 8].zplane = 0;
        CHECK(!fixture.events.mover_blocked(fixture.events.mover_context, 128 * 16, 128 * 16 - 1));
        {
            static const uint16_t diagonal[4] = {R | D, L | D, R | U, L | U};
            static const int8_t vx[4] = {1, -1, 1, -1}, vy[4] = {1, 1, -1, -1};
            static const uint8_t facing[4] = {1, 1, 3, 2}; /* Original D,D,R,L. */
            EventVm *vm = &fixture.events;
            EventActor *lead = vm->actors + 1;
            unsigned run, t;
            vm->actors[2].visible = 0;
            memset(world_edit_properties(&fixture), 0, sizeof(fixture.properties));
            for (i = 0; i < 256; i++) {
                world_edit_properties(&fixture)[i].zplane = 1;
            }
            /* A continuous diagonal must move and retain its fractional
               source foot every tick, including the first walk frame. */
            for (d = 0; d < 4; d++) {
                for (run = 0; run < 2; run++) {
                    int speed = (int)run + 1;
                    event_set_player(vm, 128, 128, 1);
                    fixture.player.x = fixture.player.y = 128;
                    fixture.player.facing = GAME_FACE_DOWN;
                    fixture.previous_keys = 0;
                    lead->fixed_x += 5;
                    lead->fixed_y += 7;
                    for (t = 1; t <= (run ? 16u : 32u); t++) {
                        pad((uint16_t)(diagonal[d] | (run ? B : 0)), 1);
                        CHECK(fixture.player.x == 128 + (int)t * vx[d] * speed &&
                              fixture.player.y == 128 + (int)t * vy[d] * speed);
                        CHECK(fixture.player.last_action == GAME_ACTION_MOVE);
                        CHECK(lead->fixed_x == 128 * 16 + 5 + (int)t * vx[d] * speed * 16);
                        CHECK(lead->fixed_y == 128 * 16 - 1 + 7 + (int)t * vy[d] * speed * 16);
                        CHECK(lead->facing == facing[d]);
                    }
                }
            }
            /* Along a vertical wall the diagonal arm falls back to Down;
               it keeps the full1px/2px axis speed on every frame. */
            for (i = 0; i < 16; i++) {
                world_edit_properties(&fixture)[i * 16 + 8].zplane = 0;
            }
            for (run = 0; run < 2; run++) {
                event_set_player(vm, 120, 64, 1);
                fixture.player.x = 120;
                fixture.player.y = 64;
                fixture.player.facing = GAME_FACE_DOWN;
                fixture.previous_keys = 0;
                for (t = 1; t <= 16; t++) {
                    pad((uint16_t)(R | D | (run ? B : 0)), 1);
                    CHECK(fixture.player.x == 120 &&
                          fixture.player.y == 64 + (int)t * ((int)run + 1));
                    CHECK(fixture.player.last_action == GAME_ACTION_MOVE && lead->facing == 1);
                }
            }
            /* A horizontal wall has the mirrored Right fallback. */
            for (i = 0; i < 256; i++) {
                world_edit_properties(&fixture)[i].zplane = 1;
            }
            for (i = 0; i < 16; i++) {
                world_edit_properties(&fixture)[8 * 16 + i].zplane = 0;
            }
            event_set_player(vm, 64, 128, 3);
            fixture.player.x = 64;
            fixture.player.y = 128;
            fixture.player.facing = GAME_FACE_RIGHT;
            fixture.previous_keys = 0;
            for (t = 1; t <= 16; t++) {
                pad(R | D | B, 1);
                CHECK(fixture.player.x == 64 + (int)t * 2 && fixture.player.y == 128 &&
                      lead->facing == 3);
            }
            /* The upper-left quarter of the forward tile blocks only
               the outer corner. The SNES stops both axes, never cuts it. */
            for (i = 0; i < 256; i++) {
                world_edit_properties(&fixture)[i].zplane = 1;
            }
            world_edit_properties(&fixture)[7 * 16 + 8].shape = 29;
            event_set_player(vm, 120, 128, 0);
            fixture.player.x = 120;
            fixture.player.y = 128;
            fixture.player.facing = GAME_FACE_UP;
            fixture.previous_keys = 0;
            pad(R | U, 1);
            CHECK(fixture.player.x == 120 && fixture.player.y == 128 &&
                  fixture.player.last_action == GAME_ACTION_NONE);
            CHECK(lead->animation == 1 && lead->animation_mode == 0 && lead->animation_tick == 1);
            pad(R | U, 1);
            CHECK(lead->animation == 1 && lead->animation_tick == 2);
            pad(R | U | B, 1);
            CHECK(fixture.player.x == 120 && fixture.player.y == 128);
            CHECK(lead->animation == 0x17 && lead->animation_tick == 1);
            pad(R | U | B, 1);
            CHECK(lead->animation == 0x17 && lead->animation_tick == 2);
            pad(0, 1);
            CHECK(lead->animation == 0 && lead->animation_tick == 1);
            pad(R | L | U, 1);
            CHECK(lead->animation == 0 && lead->animation_tick == 2);
            /* Diagonal person contact is one corner feeler that cancels
               BOTH components; serial cardinal probes missed this hit. */
            world_edit_properties(&fixture)[7 * 16 + 8].shape = 0;
            vm->actors[2].visible = 1;
            event_set_player(vm, 107, 149, 0);
            fixture.player.x = 107;
            fixture.player.y = 149;
            fixture.player.facing = GAME_FACE_UP;
            fixture.previous_keys = 0;
            /* Publish the newly visible NPC's source $0F00 activation;
               the prior hidden-actor scenarios intentionally cleared it. */
            pad(0, 1);
            pad(R | U, 1);
            CHECK(fixture.player.x == 107 && fixture.player.y == 149 && vm->system[0x1eb] == 4);
            CHECK(lead->animation == 1);
        }
    }
    {
        /* Source coordinate triggers use the directional feeler even when
           terrain refuses the step. The centre is16px from this object;
           the attempted Right feeler is8px from it. A centre-only fallback
           cannot open the source gate beyond the blocked tile. */
        static const uint8_t code[] = {0xb2, 0x75, 0x01, 0x00}, shape[] = {0};
        static const uint16_t functions[3 * 16] = {[2 * 16 + 2] = 1};
        static const EventProgram micro = {1, 0xffff, sizeof(code), 3, functions, code};
        CtOpeningScene scene = {.id = 1,
                                .x = 0,
                                .y = 0,
                                .width = 256,
                                .height = 256,
                                .map_w = 16,
                                .map_h = 16,
                                .shape = shape};
        unsigned variant;
        for (variant = 0; variant < 5; variant++) {
            EventVm *vm = &fixture.events;
            EventActor *trigger;
            world_init(&fixture);
            CHECK(world_resume(&fixture, 1, 120, 128, 3));
            fixture.scene = &scene;
            fixture.frontier_scene = fixture.warp_active = fixture.menu = 0;
            fixture.plane = 1;
            memset(world_edit_properties(&fixture), 0, sizeof(fixture.properties));
            for (i = 0; i < 256; i++) {
                world_edit_properties(&fixture)[i].zplane = (uint8_t)(i % 16 == 8 ? 0 : 1);
            }
            memset(vm->actors, 0, sizeof(vm->actors));
            memset(vm->threads, 0, sizeof(vm->threads));
            memset(vm->local, 0, sizeof(vm->local));
            vm->program = &micro;
            vm->actor_count = 3;
            vm->player_actor = 1;
            vm->party_actors[0] = 1;
            vm->party_actors[1] = vm->party_actors[2] = 0x80;
            vm->system[0x197] = 2;
            vm->system[0x199] = vm->system[0x19b] = 0x80;
            vm->player_locked = vm->dialogue_active = vm->special_active = vm->pending_transition =
                0;
            vm->system[0x11f] = 1;
            trigger = vm->actors + 2;
            trigger->positioned = 1;
            /* 7E disables the object. 91 hides only the picture, which a
               coordinate trigger does not have (C0:A86B, C0:A947). */
            trigger->visible = (uint8_t)(variant != 1 && variant != 4);
            vm->system[0x1a85] = variant == 1 ? 0x80 : trigger->visible;
            trigger->dead = (uint8_t)(variant == 2);
            trigger->x = (int16_t)(variant == 3 ? 400 : 136);
            trigger->y = 128;
            trigger->fixed_x = trigger->x * 16;
            trigger->fixed_y = 128 * 16 - 1;
            vm->system[0x1104] = 7;
            vm->threads[2].priority = 7;
            vm->threads[2].wait_object = 0xff;
            vm->actors[1].defined = vm->actors[1].visible = 1;
            event_set_player(vm, 120, 128, 3);
            fixture.player.x = 120;
            fixture.player.y = 128;
            fixture.previous_keys = 0;
            pad(0, 1);
            pad(R, 2);
            CHECK(!vm->fault && !trigger->defined && fixture.player.x == 120 &&
                  fixture.player.y == 128);
            CHECK(vm->local[2] == (variant == 0 || variant == 4));
            CHECK((vm->system[0x1eb] == 4) == (variant == 0 || variant == 4));
        }
    }
    {
        /* Actual Fair object 20, not a substitute bytecode program. Its
           patrol in scene 5's script 27 (PCs 530/533) uses 96 with default
           0D03. These 88 X words were read from the unmodified SNES while
           Crono stood at (91,480), reached through ordinary inputs. Y stays
           1CFF. A 600-frame GBA replay matched the source after phase
           alignment. This case pins terrain/cadence; Crono is outside the
           16px person box. */
        static const uint16_t source_x[88] = {
            1769, 1776, 1783, 1790, 1790, 1797, 1804, 1811, 1818, 1825, 1832, 1839, 1846,
            1853, 1860, 1867, 1874, 1881, 1888, 1895, 1902, 1909, 1916, 1923, 1930, 1937,
            1944, 1951, 1958, 1965, 1972, 1979, 1986, 1993, 2000, 2007, 2014, 2021, 2028,
            2035, 2042, 2049, 2056, 2063, 2070, 2063, 2056, 2049, 2049, 2042, 2035, 2028,
            2021, 2014, 2007, 2000, 1993, 1986, 1979, 1972, 1965, 1958, 1951, 1944, 1937,
            1930, 1923, 1916, 1909, 1902, 1895, 1888, 1881, 1874, 1867, 1860, 1853, 1846,
            1839, 1832, 1825, 1818, 1811, 1804, 1797, 1790, 1783, 1776};
        EventActor *npc;
        world_init(&fixture);
        fixture.events.global[0] = 3;
        CHECK(world_resume(&fixture, 5, 91, 480, 3));
        npc = fixture.events.actors + 20;
        CHECK(npc->sprite == 90 && fixture.events.system[0x1c80 + 40] == 3);
        /* The four racers explicitly clear person deflection in the ROM;
           keep their scenery-only collision instead of globally blocking
           every scripted actor against every other character. */
        CHECK(fixture.events.system[0x1c80 + 16] == 1 && fixture.events.system[0x1c80 + 18] == 1 &&
              fixture.events.system[0x1c80 + 20] == 1 && fixture.events.system[0x1c80 + 22] == 1);
        pad(0, 200);
        for (i = 0; i < 100 && npc->fixed_x != source_x[0]; i++) {
            pad(0, 1);
        }
        CHECK(i < 100 && !fixture.events.fault);
        for (i = 0; i < 176; i++) {
            CHECK(npc->fixed_x == source_x[i % 88] && npc->fixed_y == 7423);
            CHECK(fixture.player.x == 91 && fixture.player.y == 480);
            pad(0, 1);
        }
        CHECK(!fixture.events.fault);
        /* Move Crono six pixels into this same real patrol's person probe.
           Source 5B95 deflects the NPC up by 14 subpixels; the target-move
           tile test then keeps that Y. With terrain/person gates missing,
           the old straight path would retain Y=7423. The original and GBA
           video traces match all 600 settled positions (96-frame cycle). */
        world_init(&fixture);
        fixture.events.global[0] = 3;
        CHECK(world_resume(&fixture, 5, 97, 480, 3));
        npc = fixture.events.actors + 20;
        pad(0, 200);
        CHECK(npc->fixed_y == 7409 && fixture.events.system[0x1c80 + 40] == 3);
        for (i = 0; i < 192; i++) {
            CHECK(npc->fixed_y == 7409 && npc->fixed_x >= 1766 && npc->fixed_x <= 2074);
            CHECK(fixture.player.x == 97 && fixture.player.y == 480);
            pad(0, 1);
        }
        CHECK(!fixture.events.fault);
    }
    {
        /* The original dance program disables the menu, and uses four
           independent buttons. Exercise the actual handheld host so L
           cannot open a menu and A/B reach the missing SNES X/Y actions. */
        static const uint16_t buttons[] = {B, GAME_KEY_R, GAME_KEY_L, A};
        static const uint8_t actions[] = {0x15, 9, 0x1a, 0x1b};
        unsigned b;
        for (b = 0; b < 4; b++) {
            unsigned seen = 0;
            world_init(&fixture);
            fixture.events.global[0] = 8;
            fixture.events.system[0x2981] = 1;
            CHECK(world_resume(&fixture, 7, 192, 176, 0));
            pad(0, 30);
            CHECK(fixture.events.system[0x110] == 1);
            pad(buttons[b], 1);
            for (i = 0; i < 400 && !fixture.events.fault; i++) {
                const EventVm *v = &fixture.events;
                if (v->actors[v->party_actors[0]].animation == actions[b] &&
                    v->actors[v->party_actors[1]].animation == actions[b]) {
                    seen = 1;
                }
                CHECK(!fixture.menu);
                pad(0, 1);
            }
            CHECK(!fixture.events.fault && seen && !fixture.events.player_locked);
        }
        /* Directions+B remains run, and Start/Select respect the same
           source menu guard even between individual dance routines. */
        world_init(&fixture);
        fixture.events.global[0] = 8;
        CHECK(world_resume(&fixture, 7, 192, 176, 0));
        pad(0, 30);
        pad(B | R, 1);
        CHECK(!(fixture.events.system[0x151] & 4));
        pad(B, 1);
        CHECK(!(fixture.events.keys & EVENT_KEY_Y));
        CHECK(!(fixture.events.system[0x151] & 4));
        pad(B, 3);
        CHECK(!(fixture.events.keys & EVENT_KEY_Y));
        pad(0, 2);
        pad(S, 1);
        CHECK(!fixture.menu);
        pad(0, 2);
        pad(GAME_KEY_SELECT, 1);
        CHECK(!fixture.menu);
        CHECK(world_resume(&fixture, 434, 136, 176, 0));
        pad(0, 30);
        pad(B, 1);
        CHECK(!(fixture.events.keys & EVENT_KEY_Y));
        fixture.events.player_locked = 1;
        pad(GAME_KEY_SELECT, 1);
        CHECK(!fixture.menu && (fixture.events.keys & EVENT_KEY_Y));
        CHECK(!(fixture.events.keys & GAME_KEY_SELECT));
        CHECK(world_resume(&fixture, 5, 392, 736, 0));
        pad(0, 30);
        pad(S, 1);
        CHECK(fixture.menu == 1);
    }
    {
        /* Packed maps load into the writable buffers. Raw maps stay in ROM
           until a script edits them. Either way a reload restores them. */
        const CtOpeningScene *scene;
        const CollisionTile *loaded;
        CollisionTile *writable;
        CollisionTile original;
        world_init(&fixture);
        fixture.events.global[0] = 8;
        CHECK(world_resume(&fixture, 439, 216, 224, 0));
        scene = fixture.scene;
        loaded = (scene->packed_maps & CT_SCENE_PACKED_PROPERTIES)
                     ? fixture.properties
                     : (const CollisionTile *)scene->properties;
        CHECK(loaded && fixture.collision_tiles == loaded);
        for (i = 0; i < 3; i++) {
            CHECK(fixture.tile_map[i] == ((scene->packed_maps & (CT_SCENE_PACKED_LAYER0 << i))
                                              ? fixture.tiles[i]
                                              : scene->layers[i].tiles));
        }
        original = loaded[0];
        writable = world_edit_properties(&fixture);
        CHECK(writable == fixture.properties && fixture.collision_tiles == writable);
        CHECK(writable[0].shape == original.shape && writable[0].zplane == original.zplane &&
              writable[0].zflags == original.zflags && writable[0].mover == original.mover);
        writable[0].mover ^= 1;
        CHECK(world_edit_properties(&fixture) == writable);
        CHECK(world_resume(&fixture, 439, 216, 224, 0));
        CHECK(fixture.collision_tiles == loaded &&
              fixture.collision_tiles[0].mover == original.mover);
    }
    /* Every packed map expands to the bytes the extractor produced. */
    for (i = 0; i < CT_OPENING_SCENE_COUNT; i++) {
        const CtOpeningScene *scene = ct_opening_scenes + i;
        unsigned map;
        for (map = 0; map < 4; map++) {
            const CtOpeningLayer *layer = scene->layers + (map < 3 ? map : 0);
            unsigned bytes = map < 3 ? (unsigned)layer->width * layer->height * 2u
                                     : (unsigned)scene->map_w * scene->map_h * 4u;
            const void *packet =
                map < 3 ? (const void *)layer->tiles : (const void *)scene->properties;
            if (!(scene->packed_maps & (1u << map))) {
                CHECK(!ct_scene_map_hashes[i][map]);
                continue;
            }
            CHECK(bytes <= sizeof(fixture.properties));
            CHECK(ct_storage_unpack(fixture.properties, bytes, packet));
            CHECK(map_bytes_hash((const uint8_t *)fixture.properties, bytes) ==
                  ct_scene_map_hashes[i][map]);
        }
    }
    {
        enum { PANNED_EFFECT = 0x19, CHEST_SOUND = 0x65 };

        const CtOpeningTreasure *chest;
        unsigned bag, opened;
        world_init(&fixture);
        fixture.events.global[0] = 20;
        fixture.events.system[0x2981] = 2;
        fixture.events.system[0x2982] = 4;
        CHECK(world_resume(&fixture, 130, 552, 160, 0));
        pad(0, 60);
        chest = fixture.scene->treasures;
        CHECK(chest && fixture.scene->treasure_count == 3);
        bag = event_item_count(&fixture.events, chest->payload);
        CHECK(!world_probe(&fixture, 552, 160, 0));
        CHECK(world_probe(&fixture, chest->x * 16 + 8, chest->y * 16 + 8, 0));
        fixture.audio_count = 0;
        pad(A, 1);
        CHECK(fixture.audio_count == 1 && fixture.audio_queue[0][1] == PANNED_EFFECT &&
              fixture.audio_queue[0][2] == CHEST_SOUND);
        pad(0, 1);
        CHECK(fixture.events.dialogue_active &&
              event_item_count(&fixture.events, chest->payload) == bag + 1);
        opened =
            fixture.events.global[1 + (chest->flag_index >> 3)] & (1u << (chest->flag_index & 7));
        CHECK(opened && !fixture.events.fault);
        event_dialogue_advance(&fixture.events);
        pad(0, 8);
        fixture.audio_count = 0;
        pad(A, 1);
        CHECK(event_item_count(&fixture.events, chest->payload) == bag + 1 &&
              fixture.events.system[0x12a] == 2 && !fixture.audio_count);
        event_dialogue_advance(&fixture.events);
        CHECK(world_resume(&fixture, 130, 552, 160, 0));
        CHECK((fixture.tile_map[0][chest->y * fixture.scene->layers[0].width + chest->x] & 255) ==
                  0xff ||
              (fixture.tile_map[0][chest->y * fixture.scene->layers[0].width + chest->x] & 255) ==
                  0xe1);
    }
    {
        /* Scene 179: Vynega's blade (objects 10 and 11) hangs over a chest,
           which opens although the blade takes the same press. */
        enum { FORT = 179, HI_ETHER_CHEST = 84, STORY = 213, BLADE = 10 };

        const CtOpeningTreasure *chest;
        unsigned bag;

        world_init(&fixture);
        fixture.events.global[0] = STORY;
        fixture.events.system[0x2981] = 2;
        fixture.events.system[0x2982] = 4;
        CHECK(world_resume(&fixture, FORT, 40, 571, 0));
        pad(0, 60);
        chest = fixture.scene->treasures;
        CHECK(chest->flag_index == HI_ETHER_CHEST);
        CHECK(fixture.events.actors[BLADE].x / 16 == chest->x);
        bag = event_item_count(&fixture.events, chest->payload);
        pad(U, 4);
        pad(A, 1);
        CHECK(world_treasure_opened(&fixture, chest));
        CHECK(event_item_count(&fixture.events, chest->payload) == bag + 1);
        event_dialogue_advance(&fixture.events);
        pad(0, 8);

        /* The object walked against, Vynega, answers before the blades in reach. */
        enum { VYNEGA = 9, CONTACT = 0x1EB };

        EventVm *vm = &fixture.events;
        for (unsigned object = VYNEGA; object <= BLADE + 1; ++object) {
            vm->actors[object].x = fixture.player.x;
            vm->actors[object].y = (int16_t)(fixture.player.y - 8);
        }
        CHECK(vm->threads[VYNEGA].priority > 1);
        vm->system[CONTACT] = VYNEGA * 2;
        world_tick(&fixture, A);
        CHECK(vm->threads[VYNEGA].priority == 1);
    }
    {
        /* Original USA ROM, scene130 at the D8 02 00 request from the
           Cathedral entrance ambush. The source camera is at 42,26 even
           though D9 has placed Crono at 734,545. All three seats must load. */
        static const uint16_t xy[3][2] = {{0x2c35, 0x2192}, {0x33b9, 0x224d}, {0x36a6, 0x2250}};
        EventVm *vm = &fixture.events;
        world_init(&fixture);
        vm->global[0] = 21;
        CHECK(world_resume(&fixture, 130, 734, 545, 0));
        for (i = 0; i < vm->actor_count; i++) {
            if (vm->system[0x1100 + i * 2] == 5) {
                vm->actors[i].visible = 0;
            }
        }
        for (i = 0; i < 3; i++) {
            EventActor *a = vm->actors + 25 + i;
            a->visible = a->positioned = 1;
            a->fixed_x = xy[i][0];
            a->fixed_y = xy[i][1];
            a->x = (int16_t)(a->fixed_x >> 4);
            a->y = (int16_t)((a->fixed_y >> 4) + 1);
        }
        vm->system[0x1d0a] = 84;
        vm->system[0x1d0e] = 52;
        vm->system[0x117] = 0x21;
        vm->system[0x2989] = 2;
        vm->system[0x11f] = 0;
        pad(0, 1);
        CHECK(fixture.battle.phase == BATTLE_INTRO && fixture.battle.arena_x == 672 &&
              fixture.battle.arena_y == 416);
        CHECK((fixture.battle.present & 0x7f8) == 0x38);
        CHECK(vm->system[0x1a3] == 50 && vm->system[0x1a4] == 52 && vm->system[0x1a5] == 54);
    }
    {
        /* Original Cathedral131's left staircase joins plane1 via plane3
           to plane2. C0:9D5A stores3 as well as1/2; dropping it leaves the
           next stair tile permanently blocked. The feet lie exactly at a
           tile boundary: entry probes row27 (447/16), not row28. */
        unsigned seen3 = 0;
        world_init(&fixture);
        fixture.events.global[0] = 27;
        CHECK(world_resume(&fixture, 131, 112, 448, 1));
        CHECK(fixture.plane == 3 && fixture.events.system[0x155] == 3);
        pad(D, 16);
        CHECK(!fixture.events.fault && fixture.player.y > 448 && fixture.plane == 2);
        CHECK(fixture.events.system[0x155] == 2);
        for (i = 0; i < 64 && fixture.player.y > 416; i++) {
            pad(U, 1);
            if (fixture.plane == 3) {
                seen3 = 1;
            }
        }
        CHECK(seen3 && !fixture.events.fault && fixture.player.y <= 416 && fixture.plane == 1);
    }
    {
        /* Terminal button adaptation is scoped to the original menu lock.
           Arris's simultaneous L+R+A remains three original buttons. The
           winged Epoch's controls (377) take the same L = X, R = Y. */
        enum { VARIANTS = 6 };

        static const uint16_t functions[16] = {0};
        static const uint16_t scenes[VARIANTS] = {231, 235, 216, 231, 377, 377};
        static const uint16_t keys[VARIANTS] = {
            GAME_KEY_L, GAME_KEY_R, GAME_KEY_L | GAME_KEY_R | GAME_KEY_A,
            GAME_KEY_L, GAME_KEY_L, GAME_KEY_R};
        static const uint8_t source_keys[VARIANTS] = {0x40, 4, 0xb0, 0x20, 0x40, 4};
        uint8_t code[] = {0, 0x36, 4, 0x4f, 1, 1, 0xb2};
        EventProgram micro = {0xffff, 0xffff, sizeof(code), 1, functions, code};
        unsigned variant;
        for (variant = 0; variant < VARIANTS; variant++) {
            world_init(&fixture);
            event_init(&fixture.events);
            fixture.scene = world_find_scene(scenes[variant]);
            CHECK(fixture.scene);
            fixture.world_intro = 0;
            fixture.events.program = &micro;
            fixture.events.actor_count = 1;
            fixture.events.player_actor = 0;
            fixture.events.party_actors[0] = 0;
            fixture.events.party_actors[1] = fixture.events.party_actors[2] = 0x80;
            fixture.events.system[0x110] = (uint8_t)(variant != 3);
            fixture.events.system[0x11f] = 0;
            fixture.events.player_locked = 1;
            fixture.events.actors[0].cadence = 1;
            fixture.events.threads[0].pc = 1;
            fixture.events.threads[0].active = 1;
            code[1] = (uint8_t)(variant == 1 || variant == 5 ? 0x37 : variant == 2 ? 0x34 : 0x36);
            world_tick(&fixture, keys[variant]);
            CHECK(!fixture.events.fault && fixture.events.threads[0].pc == 6);
            CHECK(fixture.events.system[0xf2] == source_keys[variant]);
            CHECK(fixture.events.local[2] == (variant != 3));
        }
    }
    {
        /* Run all four ROM-verified wipe handshakes through the field host. */
        static const uint16_t functions[16] = {0};
        uint8_t code[] = {0, 0xff, 0x92, 0xb2};
        EventProgram micro = {0xffff, 0xffff, sizeof(code), 1, functions, code};
        for (unsigned selector = 0x92; selector <= 0x95; selector++) {
            EventVm *v = &fixture.events;
            world_init(&fixture);
            event_init(v);
            fixture.scene = world_find_scene(1);
            CHECK(fixture.scene);
            v->program = &micro;
            v->actor_count = 1;
            v->player_locked = 1;
            v->actors[0].cadence = 1;
            v->threads[0].pc = 1;
            v->threads[0].active = 1;
            code[2] = (uint8_t)selector;
            world_tick(&fixture, 0);
            CHECK(!v->fault && v->threads[0].pc == 1 && v->system[0x139] == 3);
            CHECK(v->system[0x350] == 1 + (selector & 1) && !v->system[0x351]);
            for (unsigned visit = 1; visit < 32; visit++) {
                world_tick(&fixture, 0);
                CHECK(!v->fault && v->threads[0].pc == 1 && v->system[0x351] == visit);
                CHECK(v->system[0x119] == 15 && (v->system[0x128] & 0x80));
            }
            world_tick(&fixture, 0);
            CHECK(!v->fault && v->threads[0].pc == 3 && !v->system[0x139] && !v->system[0x350] &&
                  !v->system[0x351]);
            CHECK(v->system[0x119] == (selector >= 0x94 ? 0 : 15));
            CHECK(!!(v->system[0x128] & 0x80) == (selector >= 0x94));
            CHECK(v->system[EVENT_FIELD_TMW] == (selector >= 0x94 ? 0x17 : 0));
            CHECK(v->system[EVENT_FIELD_TSW] == v->system[EVENT_FIELD_TMW]);
        }
    }
    {
        /* The recording host owns camera/input on arrival80, then rebuilds
           the original218 program after its world05 return. Scratch exit
           setup isolates this handoff from the full recording route. */
        world_init(&fixture);
        fixture.events.system[0x2981] = 1;
        fixture.events.system[0x2982] = 2;
        fixture.events.global[0xa4] = 4;
        fixture.events.global[0x1f0] = 0x10;
        CHECK(world_resume(&fixture, 498, 0, 0, 0x81));
        CHECK(fixture.world_intro && fixture.ambient.intro && fixture.events.system[0x104] == 0x81);
        CHECK(!fixture.events.actors[0].visible && fixture.events.player_locked &&
              !fixture.events.system[0x119]);
        fixture.ambient.block.globals[OW_STORY_FLAGS - OW_GLOBALS] &= (uint8_t)~0x10;
        fixture.ambient.exit_pending = 1;
        fixture.ambient.exit_scene = 218;
        fixture.ambient.exit_x = 55;
        fixture.ambient.exit_y = 40;
        fixture.ambient.exit_flags = 0;
        world_tick(&fixture, 0);
        CHECK(!fixture.events.fault && fixture.scene->id == 218 && !fixture.world_intro);
        CHECK(fixture.events.global[0xa4] == 4 && !(fixture.events.global[0x1f0] & 0x10));
    }
    {
        /* Execute both original recording scripts through their actual05
           returns. These are isolated source-entry fixtures, not earned
           Arris navigation. Persistent record flags select the source path. */
        unsigned movie;
        for (movie = 0; movie < 2; movie++) {
            unsigned frame, saw_tint = 0, saw_shake = 0;
            uint8_t party[3] = {0, 1, 2};
            memset(fixture.events.global, 0, sizeof(fixture.events.global));
            fixture.events.global[0] = 0x35;
            fixture.events.global[0x1f0] = (uint8_t)(movie ? 0x20 : 0x10);
            world_ambient_begin(&fixture.ambient, movie ? 7 : 2, 0x81, 0, 0, fixture.events.global,
                                party);
            CHECK(fixture.ambient.active && fixture.ambient.intro);
            for (frame = 0; frame < 5000 && !fixture.ambient.exit_pending; frame++) {
                world_ambient_tick(&fixture.ambient, 0, 0);
                if (world_ambient_fixed_color(&fixture.ambient) == (15u << 5)) {
                    saw_tint = 1;
                }
                if (fixture.ambient.shake_mode == 2) {
                    saw_shake = 1;
                }
            }
            CHECK(frame < 5000 && fixture.ambient.exit_pending);
            CHECK(fixture.ambient.exit_scene == 218 && fixture.ambient.exit_x == 55 &&
                  fixture.ambient.exit_y == 40);
            CHECK(!(fixture.ambient.block.globals[OW_STORY_FLAGS - OW_GLOBALS] &
                    (movie ? 0x20 : 0x10)));
            if (!movie) {
                CHECK(saw_tint && fixture.ambient.cloud_mode == 1 && fixture.ambient.obj_mode == 1);
                CHECK(fixture.ambient.cloud_serial && fixture.ambient.obj_serial);
            } else {
                CHECK(saw_shake);
            }
        }
        {
            /* The era scripts' story scenes, each by its flag in $1F0-$1F6:
               every routine they call runs, and each leaves for its room. */
            enum { WORLD_SCENE = 496 };

            static const struct {
                uint8_t era, flag, value, story;
                uint16_t exit;
            } scenes[] = {
                {1, 1, 0x01, 0x7B, 163}, {3, 1, 0x20, 0x99, 261}, {4, 1, 0x40, 0xBD, 404},
                {4, 5, 0x04, 0xA5, 353}, {4, 5, 0x08, 0xA5, 337}, {4, 3, 0x40, 0xCC, 386},
                {5, 3, 0x20, 0xC8, 494}, {5, 4, 0x04, 0xCC, 357}, {6, 1, 0x08, 0xD4, 107},
                {6, 6, 0x08, 0xCF, 107}, {6, 6, 0x10, 0xD4, 467}, {7, 1, 0x04, 0xD5, 476}};

            unsigned scene;

            for (scene = 0; scene < sizeof(scenes) / sizeof(scenes[0]); scene++) {
                unsigned frame;

                world_init(&fixture);
                fixture.events.global[0] = scenes[scene].story;
                fixture.events.global[0x1F0 + scenes[scene].flag] = scenes[scene].value;
                CHECK(world_resume(&fixture, WORLD_SCENE + scenes[scene].era, 512, 512, 0));
                for (frame = 0; frame < 1500 && !fixture.ambient.exit_pending; frame++) {
                    world_ambient_tick(&fixture.ambient, 0, 0);
                }
                CHECK(fixture.ambient.exit_pending &&
                      fixture.ambient.exit_scene == scenes[scene].exit);
                CHECK(!fixture.ambient.skipped);
            }
        }
        world_ambient_begin(&fixture.ambient, CT_WORLD_AMBIENT_ERAS, 0, 0, 0, fixture.events.global,
                            fixture.events.system + 0x2980);
        CHECK(!fixture.ambient.active); /* Out-of-range eras never execute script data. */
    }
    {
        /* Original world0sub0511: source18x14 BG2 rectangle and the
           source07 tile patches. Prepared engine state, not earned travel. */
        WorldAmbient *ambient = &fixture.ambient;
        unsigned row, col;
        world_init(&fixture);
        CHECK(world_resume(&fixture, 496, 512, 512, 0));
        CHECK(ambient->maps && fixture.tile_map[0] == ambient->maps &&
              fixture.tile_map[1] == ambient->maps + 6144);
        CHECK(world_ambient_main_layers(ambient) == 0x17 &&
              world_ambient_sub_layers(ambient) == 0x13);
        for (row = 0; row < 14; row++) {
            for (col = 0; col < 18; col++) {
                world_bedroom_tiles[0][row * 18 + col] =
                    ambient->maps[6144 + (50 + row) * 96 + 39 + col];
            }
        }
        memset(ambient->block.objects, 0, sizeof(ambient->block.objects));
        CHECK(world_ambient_start_script(ambient, 0x511, 0x7F));
        world_ambient_tick(ambient, 0, 0);
        for (row = 0; row < 14; row++) {
            for (col = 0; col < 18; col++) {
                CHECK(ambient->maps[6144 + (34 + row) * 96 + 13 + col] ==
                      world_bedroom_tiles[0][row * 18 + col]);
            }
        }
        CHECK(ambient->maps[34 * 96 + 13] == 0x10 && ambient->maps[34 * 96 + 14] == 0x12);
        CHECK(ambient->maps[34 * 96 + 18] == 0x51 && ambient->maps[34 * 96 + 19] == 0x52);
        CHECK(ambient->map_revision && ambient->map_dirty == 3);
        {
            /* A changed BG2 cell reads its new metatile's property block,
               two packed rows, from the cartridge. */
            const uint8_t *block = ct_world_ambient[0].property_blocks + 7 * 2;
            world_ambient_write(ambient, 0x5800, 7);
            CHECK(world_ambient_property(ambient, 0, 0) == (unsigned)(block[0] >> 4) &&
                  world_ambient_property(ambient, 1, 0) == (unsigned)(block[0] & 15));
            CHECK(world_ambient_property(ambient, 0, 1) == (unsigned)(block[1] >> 4) &&
                  world_ambient_property(ambient, 1, 1) == (unsigned)(block[1] & 15));
            CHECK(world_ambient_property(ambient, 192, 128) == (unsigned)(block[0] >> 4));
        }
    }
    {
        /* Source C2:2EC1 is28 01 52: fade then release its VM object.
           Its inherited C2 operands must remain readable in the child. */
        WorldAmbient *ambient = &fixture.ambient;
        unsigned frame;
        uint8_t party[3] = {0, 1, 2};
        world_ambient_begin(ambient, 0, 0, 0, 0, fixture.events.global, party);
        memset(ambient->block.objects, 0, sizeof(ambient->block.objects));
        CHECK(world_ambient_start_script(ambient, 0x2EC1, 0xC2));
        for (frame = 0; frame < 32; frame++) {
            world_ambient_tick(ambient, 0, 0);
        }
        CHECK(!world_ambient_brightness(ambient) && !(world_ambient_read(ambient, 0x1BF6) & 2));
        CHECK(!world_ambient_read(ambient, 0xC30) && !world_ambient_read(ambient, 0xC31));
        CHECK(!world_ambient_read(ambient, 0xC70) && !world_ambient_read(ambient, 0xC71));
        CHECK(!ambient->skipped);
    }
    {
        /* Source mosaic class after its first visit; no large screen RAM.
           The original counter's low byte controls the three-frame rate. */
        WorldAmbient *ambient = &fixture.ambient;
        unsigned frame, up;
        uint8_t party[3] = {0, 1, 2};
        for (up = 0; up < 2; up++) {
            world_ambient_begin(ambient, 0, 0, 0, 0, fixture.events.global, party);
            memset(ambient->block.objects, 0, sizeof(ambient->block.objects));
            world_ambient_write(ambient, 0xC30, (uint8_t)(up ? 0xF8 : 0x94));
            world_ambient_write(ambient, 0xC31, 0x21);
            world_ambient_write(ambient, 0xC32, 1);
            world_ambient_write(ambient, 0xC3A, 3);
            world_ambient_write(ambient, 0x1F, (uint8_t)(up ? 7 : 0xF7));
            for (frame = 0; frame < 49; frame++) {
                world_ambient_tick(ambient, 0, 0);
            }
            CHECK(world_ambient_read(ambient, 0x1F) == (up ? 0xF7 : 7));
            CHECK(!world_ambient_read(ambient, 0xC30) && !world_ambient_read(ambient, 0xC31));
            CHECK(!ambient->skipped);
        }
    }
    {
        /* World5's actual51sequence pans BG2 independently. The next
           native-camera sync retains its prior relative offset. */
        WorldAmbient *ambient = &fixture.ambient;
        uint8_t party[3] = {0, 1, 2};
        world_ambient_begin(ambient, 5, 0, 0, 0, fixture.events.global, party);
        memset(ambient->block.objects, 0, sizeof(ambient->block.objects));
        CHECK(world_ambient_start_script(ambient, 0x721, 0x7F));
        world_ambient_write(ambient, 0xC4C, 1); /* +1C: integer X velocity */
        world_ambient_write(ambient, 0xC50, 2); /* +20: integer Y velocity */
        world_ambient_tick(ambient, 0, 0);
        CHECK(world_ambient_read(ambient, 0x20) == 0 && world_ambient_read(ambient, 0x22) == 1 &&
              world_ambient_read(ambient, 0x28) == 2);
        world_ambient_tick(ambient, 0, 0);
        CHECK(world_ambient_read(ambient, 0x20) == 0 && world_ambient_read(ambient, 0x22) == 2);
        CHECK((world_ambient_read(ambient, 0x28) | (world_ambient_read(ambient, 0x29) << 8)) ==
              1023);
        CHECK(!ambient->skipped);
    }
    {
        /* Keeper's Dome 242, entry from the sealed door. Object 8 has
           coordinates but no sprite. Its touch function reveals the notes. */
        world_init(&fixture);
        fixture.events.global[STORY_CHAPTER] = 171;
        CHECK(world_resume(&fixture, 242, 320, 191, 0));
        for (unsigned frame = 0; frame < 90; ++frame) {
            world_tick(&fixture, GAME_KEY_RIGHT);
        }
        CHECK(!fixture.events.fault && fixture.events.dialogue_active);
        for (unsigned note = 9; note <= 13; ++note) {
            CHECK(fixture.events.actors[note].visible);
        }
    }
    {
        /* Skyway arrival beam and platform share the centre of the view. */
        world_init(&fixture);
        fixture.events.global[0x64] |= 0x80;
        CHECK(world_resume(&fixture, 354, 136, 112, 0));
        CHECK(fixture.player.x == 128 && fixture.camera_x == 8);
        unsigned lead = fixture.events.player_actor;
        CHECK(lead < fixture.events.actor_count);
        unsigned row = fixture.events.actors[lead].palette;
        CHECK(row < fixture.events.palette_count);
        EventPalette *palette = fixture.events.palettes + row;
        uint16_t base[16];
        memcpy(base, palette->colors, sizeof(base));
        unsigned flashed = 0;
        for (unsigned frame = 0; frame < 180; ++frame) {
            world_tick(&fixture, 0);
            for (unsigned colour = 1; colour < 16; ++colour) {
                flashed |= base[colour] != palette->colors[colour];
            }
        }
        CHECK(flashed && !fixture.events.fault);
        for (unsigned colour = 1; colour < 16; ++colour) {
            CHECK(base[colour] == palette->colors[colour]);
        }
    }
    if (test_zeal_clouds_drift_over_still_land() || test_woods_ambush_view() ||
        test_woods_ambush_view_from_north() ||
        test_dome_recordings() || test_heckran_waterfall() ||
        test_prison_strike() || test_summit_framing() ||
        test_held_song_survives_a_load() || test_overworld_script_plays_its_song() ||
        test_future_haze_ripples()) {
        return 1;
    }
    return 0;
}
