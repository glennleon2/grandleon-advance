#include "event_vm.h"
#include "field_animation.h"
#include "actor_collision.h"
#include "world.h"
#include "save.h"
#include "settings.h"
#include "source_divergence.h"
#include "dream_routes.h"
#include "dream_progress.h"
#include "dream_vm.h"
#include "dream_text.h"
#include "dialogue_control.h"
#include "arena.h"
#include "dream_sprite_assets.h"
#include "event_palette_fixtures.inc"
#include <string.h>
uint32_t event_test_count, event_test_fail_line;
uint32_t event_test_trace[32];
uint32_t event_test_failures[32];
static EventVm fixture;
static unsigned mover_checks, mover_rule;

static int test_mover_blocked(void *context, int32_t fx, int32_t fy)
{
    (void)context;
    (void)fy;
    ++mover_checks;
    /* First attempt only, or both attempts, to pin the ROM's single retry. */
    return mover_rule == 2 || (mover_rule == 1 && mover_checks == 1) || fx < 0;
}

#define CHECK(c)                                        \
    do {                                                \
        event_test_count++;                             \
        if (!(c)) {                                     \
            if (!event_test_fail_line)                  \
                event_test_fail_line = __LINE__;        \
            if (failed < 32)                            \
                event_test_failures[failed] = __LINE__; \
            failed++;                                   \
        }                                               \
    } while (0)

static int contains(const char *s, const char *needle)
{
    unsigned i, j;
    for (i = 0; s[i]; i++) {
        for (j = 0; needle[j] && s[i + j] == needle[j]; j++)
            ;
        if (!needle[j]) {
            return 1;
        }
    }
    return 0;
}

static void snapshot(unsigned index)
{
    event_test_trace[index] =
        fixture.fault ? 0x80000000u | ((uint32_t)fixture.fault_opcode << 16) | fixture.fault_pc
                      : ((uint32_t)fixture.scene << 16) | fixture.global[0];
}

static void settle(unsigned frames, int press)
{
    unsigned i;
    for (i = 0; i < frames && !fixture.fault; i++) {
        event_tick(&fixture, (uint16_t)(press && !(i % 8) ? 1 : 0));
        if (fixture.pending_transition) {
            uint16_t scene = fixture.transition_scene;
            int16_t x = fixture.transition_x, y = fixture.transition_y;
            uint8_t f = fixture.transition_facing;
            if (!event_enter(&fixture, scene, x, y, f)) {
                break;
            }
        }
    }
}

static int tent_choose(unsigned choice)
{
    unsigned i, chosen = 0;
    settle(60, 0);
    if (!event_activate(&fixture, 11)) {
        return 0;
    }
    for (i = 0; i < 2200 && !fixture.fault && !fixture.pending_transition; i++) {
        if (event_dialogue_choice_page(&fixture) && fixture.dialogue_index == 0x40) {
            fixture.choice_line = (uint8_t)choice;
            chosen = 1;
        }
        event_tick(&fixture, (uint16_t)(i % 8 == 0 ? 1 : 0));
        if (chosen && !fixture.dialogue_active) {
            return 1;
        }
    }
    return 0;
}

static int race_choose(unsigned guess)
{
    unsigned i, invoked = 0, chosen = 0;
    for (i = 0; i < 14000 && !fixture.fault && !fixture.pending_transition; i++) {
        if (!invoked && !fixture.local[0x1C] && !fixture.player_locked) {
            invoked = (unsigned)event_activate(&fixture, 12);
        }
        if (event_dialogue_choice_page(&fixture)) {
            if (fixture.dialogue_index == 0x0A) {
                fixture.choice_line = 1;
            } else if (fixture.dialogue_index == 0x10) {
                fixture.choice_line = (uint8_t)guess;
                chosen = 1;
            }
        }
        event_tick(&fixture, (uint16_t)(i % 8 == 0 ? 1 : 0));
        if (chosen && !fixture.dialogue_active && fixture.local[0x2C] == guess + 1) {
            return 1;
        }
    }
    return 0;
}

static void open_text(uint32_t table, unsigned index)
{
    static const uint16_t functions[16] = {1};
    uint8_t body[] = {0, 0xBB, (uint8_t)index, 0xB2};
    EventProgram program = {UINT16_MAX, UINT16_MAX, sizeof body, 1, functions, body};
    fixture.program = &program;
    fixture.actor_count = 1;
    fixture.text_table = table;
    fixture.threads[0].pc = 1;
    fixture.threads[0].active = 1;
    event_tick(&fixture, 0);
    fixture.program = 0;
    fixture.threads[0].active = 0;
}

static void open_ds_text(unsigned bank, unsigned index)
{
    open_text(0x80000000u | bank, index);
}

static int test_story_presentation(void)
{
    unsigned failed = 0;

    event_init(&fixture);
    memcpy(fixture.names[4], "Glenn", 6);
    open_text(0x384650, 0x35);
    CHECK(!fixture.fault && contains(fixture.dialogue_text, "damned Glenn"));
    CHECK(!contains(fixture.dialogue_text, "Frog"));
    event_init(&fixture);
    memcpy(fixture.names[1], "Nadia", 6);
    memcpy(fixture.names[5], "Zara", 5);
    open_text(0x3CBB96, 0x32);
    CHECK(!fixture.fault && contains(fixture.dialogue_text, "Zara: Nadia"));
    CHECK(contains(fixture.dialogue_text, "breasts"));
    event_init(&fixture);
    settings_set(fixture.system, CT_SETTING_SCRIPT, 1);
    memcpy(fixture.names[5], "Zara", 5);
    open_text(0x3CBB96, 0x32);
    CHECK(!fixture.fault && contains(fixture.dialogue_text, "Zara: Sure you ready leave nest?"));
    event_init(&fixture);
    settings_set(fixture.system, CT_SETTING_SCRIPT, 1);
    open_text(0x384A50, 0x1F);
    CHECK(contains(fixture.dialogue_text, "MUNE:"));
    event_dialogue_advance(&fixture);
    CHECK(contains(fixture.dialogue_text, "MASA:"));
    event_init(&fixture);
    settings_set(fixture.system, CT_SETTING_SCRIPT, 1);
    fixture.local[0] = 0xE3;
    open_text(0x1EE300, 0);
    CHECK(contains(fixture.dialogue_text, "Toma's Pop"));
    event_init(&fixture);
    fixture.local[0] = 0xE3;
    open_text(0x1EE300, 0);
    CHECK(contains(fixture.dialogue_text, "Toma's Sak\351"));
    return (int)failed;
}

static int test_ds_dynamic_text(void)
{
    unsigned failed = 0;
    event_init(&fixture);
    memcpy(fixture.names[0], "FUTURE", 7);
    open_ds_text(3, 0);
    CHECK(!fixture.fault && fixture.dialogue_active);
    CHECK(!strcmp(fixture.dialogue_text, "Ayla: FUTURE!"));
    event_init(&fixture);
    memcpy(fixture.names[7], "SKYWAY", 7);
    open_ds_text(3, 58);
    CHECK(!fixture.fault && contains(fixture.dialogue_text, "SKYWAY"));
    event_init(&fixture);
    fixture.system[0x200] = 0x56;
    fixture.system[0x201] = 0x34;
    fixture.system[0x202] = 0x12;
    open_ds_text(10, 33);
    CHECK(!fixture.fault && contains(fixture.dialogue_text, "1193046?"));
    event_init(&fixture);
    fixture.dream_text_item = 0x201C;
    open_ds_text(32, 19);
    CHECK(!fixture.fault && contains(fixture.dialogue_text, "Angel's Tiara"));
    CHECK(event_dialogue_is_notice(&fixture));
    CHECK(!strcmp(dream_text_item_name(0x4001), "Potion"));
    CHECK(!strcmp(dream_text_item_name(0x4014), "Slops"));
    CHECK(!dream_text_item_name(0xFFFF) && !dream_text_item_name(0x10000));
    CHECK(!dream_text_item_name(0x502D));
    return (int)failed;
}

static int test_ds_item_name_selection(void)
{
    unsigned failed = 0;
    event_init(&fixture);
    fixture.program = event_find_program(CT_ARENA_SCENE);
    fixture.scene = CT_ARENA_SCENE;
    fixture.actor_count = 1;
    fixture.threads[0].active = 1;
    /* Atel667's eight starter-item awards use genuine DS CA operands. */
    fixture.threads[0].pc = 0x059A;
    memset(fixture.system + CT_ARENA_SUPPLIES, CT_ARENA_SUPPLY_LIMIT, CT_ARENA_SUPPLY_COUNT);
    event_tick(&fixture, 0);
    CHECK(!fixture.fault);
    CHECK(fixture.dream_text_item >= CT_ARENA_FIRST_SUPPLY);
    CHECK(fixture.dream_text_item < CT_ARENA_FIRST_SUPPLY + CT_ARENA_SUPPLY_COUNT);
    CHECK(dream_text_item_name(fixture.dream_text_item));
    for (unsigned supply = 0; supply < CT_ARENA_SUPPLY_COUNT; ++supply) {
        CHECK(fixture.system[CT_ARENA_SUPPLIES + supply] == CT_ARENA_SUPPLY_LIMIT);
    }
    return (int)failed;
}

/* Scene 633, object 28, function 1 opens with BF for objects 10 to 13. */
static int test_ds_abandon_function(void)
{
    enum {
        SCENE = 633,
        CALLER = 28,
        CALLER_PC = 2683,
        FIRST = 10,
        LAST = 13,
        BASE_PC = 1705,
        IDLE_PRIORITY = 7,
        CALL_PRIORITY = 3
    };

    unsigned failed = 0;

    event_init(&fixture);
    fixture.program = event_find_program(SCENE);
    fixture.scene = SCENE;
    fixture.actor_count = CALLER + 1;
    fixture.threads[CALLER].active = 1;
    fixture.threads[CALLER].priority = CALL_PRIORITY;
    fixture.threads[CALLER].pc = CALLER_PC;
    for (unsigned object = FIRST; object <= LAST; object++) {
        EventThread *thread = fixture.threads + object;

        thread->active = object != LAST;
        thread->priority = object == LAST ? IDLE_PRIORITY : CALL_PRIORITY;
        thread->pc = BASE_PC;
        thread->returns[CALL_PRIORITY + 1] = object == FIRST ? BASE_PC : 0;
        fixture.actors[object].moving = 1;
        fixture.actors[object].animation = 1;
    }
    event_tick(&fixture, 0);
    CHECK(!fixture.fault);
    CHECK(fixture.threads[FIRST].active && fixture.threads[FIRST].priority == CALL_PRIORITY + 1);
    CHECK(fixture.threads[FIRST].pc == BASE_PC &&
          !fixture.threads[FIRST].returns[CALL_PRIORITY + 1]);
    CHECK(!fixture.threads[FIRST + 1].active &&
          fixture.threads[FIRST + 1].priority == IDLE_PRIORITY);
    for (unsigned object = FIRST; object <= LAST; object++) {
        CHECK(!fixture.actors[object].moving && !fixture.actors[object].animation);
    }
    return (int)failed;
}

static void start_ds_script(unsigned scene, unsigned actor_count, unsigned pc)
{
    event_init(&fixture);
    fixture.program = event_find_program((uint16_t)scene);
    fixture.scene = (uint16_t)scene;
    fixture.actor_count = (uint8_t)actor_count;
    fixture.threads[0].active = 1;
    fixture.threads[0].wait_object = 0xFF;
    fixture.threads[0].pc = (uint16_t)pc;
    fixture.actors[0].cadence = 1;
}

/* C0:0330: after a battle, object 0's function 1 sets the room's song again. Heckran's cave
   (scene 49) plays $43 there, and its fights start their own song. */
static int test_room_function_restores_song(void)
{
    enum { CAVE = 49, RESUME_SONG = 0x11, CAVE_SONG = 0x43 };

    unsigned failed = 0;

    CHECK(event_enter(&fixture, CAVE, 360, 607, 0));
    EventThread before = fixture.threads[0];
    fixture.audio_command = 0;
    fixture.audio_args[0] = fixture.audio_args[1] = 0;
    event_run_room_function(&fixture);
    CHECK(!fixture.fault);
    CHECK(fixture.audio_command == 0xEC);
    CHECK(fixture.audio_args[0] == RESUME_SONG && fixture.audio_args[1] == CAVE_SONG);
    CHECK(fixture.threads[0].pc == before.pc && fixture.threads[0].active == before.active);
    return failed;
}

/* C0:0206: the End of Time (scene 464) shows the figure of everyone who waits there, so an
   exchange hides the member who joins and shows the one who stays. */
static int test_exchange_updates_waiting_members(void)
{
    enum { FIRST_FIGURE = 29, PARTY = 0x2980, MARLE = 1, LUCCA = 2, ROBO = 3 };

    enum { ROBO_FLAGS = 0xA8, ROBO_WAITS_HERE = 0x40 };

    unsigned failed = 0;

    event_init(&fixture);
    for (unsigned member = 0; member < 4; ++member) {
        fixture.system[PARTY + member] = (uint8_t)member;
    }
    fixture.global[ROBO_FLAGS] |= ROBO_WAITS_HERE;
    CHECK(event_enter(&fixture, CT_END_OF_TIME_SCENE, 216, 191, 0));
    event_menu_return(&fixture);
    CHECK(fixture.actors[FIRST_FIGURE + ROBO].visible);
    CHECK(!fixture.actors[FIRST_FIGURE + LUCCA].visible);
    fixture.system[PARTY + 2] = ROBO;
    fixture.system[PARTY + 3] = LUCCA;
    event_menu_return(&fixture);
    CHECK(!fixture.fault);
    CHECK(!fixture.actors[FIRST_FIGURE + ROBO].visible);
    CHECK(fixture.actors[FIRST_FIGURE + LUCCA].visible);
    CHECK(!fixture.actors[FIRST_FIGURE + MARLE].visible);
    return failed;
}

/* C0:7170: activation uploads a palette nobody else holds (Marle's shadow in
   scene 438 gets her colours back when 7C shows her again). */
static int test_activation_reloads_palette(void)
{
    enum {
        COURTROOM = 438,
        FIRST = 2,
        SECOND = 3,
        COLOUR = 5,
        UNTOUCHED = 13,
        ACTIVE = 0x0F00,
        FLAGS = 0x154,
        OFF = 0x80
    };

    static uint16_t source[16];
    unsigned failed = 0;
    EventPalette *palette = fixture.palettes;

    CHECK(event_enter(&fixture, COURTROOM, 0, 0, 0));
    source[COLOUR] = 0x1234;
    source[UNTOUCHED] = 0x4321;
    palette->source = source;
    palette->colors[COLOUR] = palette->colors[UNTOUCHED] = 0;
    for (unsigned i = 0; i < fixture.actor_count; ++i) {
        fixture.system[ACTIVE + i * 2] = 0;
        fixture.actors[i].palette = 0xFF;
    }
    fixture.actors[FIRST].palette = fixture.actors[SECOND].palette = 0;

    fixture.system[ACTIVE + SECOND * 2] = OFF;
    event_object_activated(&fixture, FIRST);
    CHECK(!palette->colors[COLOUR]);

    fixture.system[ACTIVE + SECOND * 2] = 0;
    fixture.system[FLAGS] |= OFF;
    event_object_activated(&fixture, FIRST);
    CHECK(!palette->colors[COLOUR]);

    fixture.system[FLAGS] &= (uint8_t)~OFF;
    event_object_activated(&fixture, FIRST);
    CHECK(palette->colors[COLOUR] == source[COLOUR]);
    CHECK(!palette->colors[UNTOUCHED]);
    return (int)failed;
}

/* DS rooms run the palette program of their scene header with the DS colours. */
static int test_ds_palette_programs(void)
{
    enum {
        MIST_SCENE = 626,
        MIST_COLOUR = 17,
        FIRST_MIST = 4261,
        SECOND_MIST = 3237,
        MIST_DELAY = 8,
        ECLIPSE_SCENE = 592,
        ROTATED_ROW = 49,
        ROTATED_COLOURS = 14,
        ROTATION_DELAY = 2,
        LIVE = 0x2200
    };

    unsigned failed = 0;
    uint16_t before[ROTATED_COLOURS], after[ROTATED_COLOURS], colour;

    CHECK(event_enter(&fixture, MIST_SCENE, 0, 0, 0));
    memcpy(&colour, fixture.system + LIVE + MIST_COLOUR * 2, sizeof(colour));
    CHECK(colour == FIRST_MIST);
    for (unsigned tick = 0; tick < MIST_DELAY; tick++) {
        event_palette_tick(&fixture);
    }
    memcpy(&colour, fixture.system + LIVE + MIST_COLOUR * 2, sizeof(colour));
    CHECK(colour == SECOND_MIST);

    CHECK(event_enter(&fixture, ECLIPSE_SCENE, 0, 0, 0));
    memcpy(before, fixture.system + LIVE + ROTATED_ROW * 2, sizeof(before));
    for (unsigned tick = 0; tick < ROTATION_DELAY; tick++) {
        event_palette_tick(&fixture);
    }
    memcpy(after, fixture.system + LIVE + ROTATED_ROW * 2, sizeof(after));
    for (unsigned i = 0; i < ROTATED_COLOURS; i++) {
        CHECK(after[i] == before[(i + 1) % ROTATED_COLOURS]);
    }
    return failed != 0;
}

/* Scene 645 runs the DS version of tile program 4, whose first slot reads
   frames past the original bank. Scene 601 shares program 12 and scene 592
   names no program. */
static int test_ds_tile_programs(void)
{
    enum {
        CHANGED_SCENE = 645,
        CHANGED_TRACKS = 7,
        SHARED_SCENE = 601,
        SHARED_PROGRAM = 12,
        EMPTY_SCENE = 592,
        FIRST_SOURCE = 0x8000,
        FIRST_DESTINATION = 0x4E40,
        RECORDS = 0x5B0,
        RECORD_SIZE = 5,
        SOURCES = 16,
        TICKS = 16
    };

    unsigned failed = 0;
    uint16_t source, destination;

    CHECK(event_enter(&fixture, CHANGED_SCENE, 0, 0, 0));
    memcpy(&source, fixture.system + EVENT_RECORDS_SCRATCH + SOURCES, sizeof(source));
    memcpy(&destination, fixture.system + RECORDS + 2, sizeof(destination));
    CHECK(source == FIRST_SOURCE && destination == FIRST_DESTINATION);
    CHECK(!(fixture.system[RECORDS + (CHANGED_TRACKS - 1) * RECORD_SIZE + 3] & 0x80));
    CHECK(fixture.system[RECORDS + CHANGED_TRACKS * RECORD_SIZE + 3] == 0x80);
    for (unsigned tick = 1; tick <= TICKS; tick++) {
        field_tile_dma_tick(fixture.system, tick);
    }
    CHECK(fixture.system[CT_FIELD_TILE_PHASES + 3] == 1);

    CHECK(dream_route_program(SHARED_SCENE)->tile_program == ct_tile_dma_programs + SHARED_PROGRAM);
    CHECK(event_enter(&fixture, EMPTY_SCENE, 0, 0, 0));
    for (unsigned track = 0; track < EVENT_TILE_TRACKS; track++) {
        CHECK(fixture.system[RECORDS + track * RECORD_SIZE + 3] == 0x80);
        CHECK(fixture.system[CT_FIELD_TILE_PHASES + track] == 0);
    }
    return failed != 0;
}

/* Leene Square (scene 5): object 27 removes both castle guards until their
   story step, and guard 28 loads after it. He must stay out of the square, with
   the kind his own load gives him, as in SNES memory ($1100 = 4, $1A81 = 0). */
static int test_removed_object_stays_hidden(void)
{
    enum {
        LEENE_SQUARE = 5,
        FIRST_GUARD = 27,
        SECOND_GUARD = 28,
        GUARD_STEP = 0x6E,
        GUARDS_WAIT = 5,
        OBJECT_KIND = 0x1100,
        KIND_NPC = 4
    };

    unsigned failed = 0;

    event_init(&fixture);
    CHECK(event_enter(&fixture, LEENE_SQUARE, 392, 704, 0));
    CHECK(!fixture.actors[FIRST_GUARD].visible && !fixture.actors[SECOND_GUARD].visible);
    CHECK(fixture.system[OBJECT_KIND + SECOND_GUARD * 2] == KIND_NPC);
    fixture.global[GUARD_STEP] = GUARDS_WAIT;
    CHECK(event_enter(&fixture, LEENE_SQUARE, 392, 704, 0));
    CHECK(fixture.actors[FIRST_GUARD].visible && fixture.actors[SECOND_GUARD].visible);
    return failed != 0;
}

/* Leaving the Arena, the party comes down on its pillar at the End of Time. */
static int test_arena_exit_reaches_pillar(void)
{
    enum { ARRIVAL_X = 0x0C, ARRIVAL_Y = 0x0D, ARRIVAL_FLAG = 0x5B, FRAMES = 60 };

    unsigned failed = 0;

    event_init(&fixture);
    fixture.scene = CT_ARENA_SCENE;
    fixture.global[ARRIVAL_FLAG] = 1;
    CHECK(event_enter(&fixture, CT_END_OF_TIME_SCENE, 440, 271, 1));
    CHECK(fixture.local[ARRIVAL_X * 2] == CT_ARENA_GATE_X);
    CHECK(fixture.local[ARRIVAL_Y * 2] == CT_ARENA_GATE_Y);
    for (unsigned frame = 0; frame < FRAMES; frame++) {
        event_tick(&fixture, 0);
    }
    const EventActor *lead = fixture.actors + fixture.player_actor;
    CHECK(lead->visible);
    CHECK(lead->x >> 4 == CT_ARENA_GATE_X && (lead->y - 1) >> 4 == CT_ARENA_GATE_Y);
    return failed != 0;
}

/* A prize handed over behind an Arena page leaves the page to the object that opened it,
   whose script goes on when the page closes. */
static int test_arena_prize_keeps_page_owner(void)
{
    enum { PIT_BOSS = 9, FOUND = 0x2E9F, FIRST_ITEM_PRIZE = 5, CLOSED = 2 };

    unsigned failed = 0;

    event_init(&fixture);
    CHECK(event_enter(&fixture, CT_ARENA_SCENE, 40, 224, 1));
    fixture.special_active = CT_ARENA_SPECIAL;
    fixture.dialogue_actor = PIT_BOSS;
    fixture.system[FOUND] = FIRST_ITEM_PRIZE;
    CHECK(ct_arena_rewards[FIRST_ITEM_PRIZE].native_item);
    event_arena_collect(&fixture);
    CHECK(!fixture.system[FOUND] && !fixture.dialogue_active);
    event_special_close(&fixture);
    CHECK(fixture.threads[PIT_BOSS].text_latch == CLOSED);
    return failed != 0;
}

/* Four answers in two columns: up and down keep the column, left and right change it. */
static int test_answers_in_two_columns(void)
{
    enum { UP = -1, DOWN = 1, BESIDE = 0 };

    static const struct {
        uint8_t last, from;
        int8_t move;
        uint8_t to;
    } moves[] = {
        {3, 0, DOWN, 2},   {3, 2, DOWN, 0},   {3, 1, UP, 3}, {3, 3, UP, 1}, {3, 0, BESIDE, 1},
        {3, 3, BESIDE, 2}, {2, 1, DOWN, 2},   {2, 1, UP, 2}, {2, 2, UP, 0}, {2, 2, BESIDE, 2},
        {1, 0, BESIDE, 1}, {1, 1, BESIDE, 0}, {1, 1, UP, 1},
    };
    unsigned failed = 0;

    event_init(&fixture);
    fixture.dialogue_active = fixture.dialogue_choice = 1;
    fixture.dialogue_source = "  A\n  B\n  C\n  D";
    fixture.choice_columns = 2;
    for (unsigned i = 0; i < sizeof moves / sizeof *moves; ++i) {
        fixture.choice_last = moves[i].last;
        fixture.choice_line = moves[i].from;
        if (moves[i].move == BESIDE) {
            event_dialogue_choose_beside(&fixture);
        } else {
            event_dialogue_choose(&fixture, moves[i].move);
        }
        CHECK(fixture.choice_line == moves[i].to);
    }
    fixture.choice_columns = 1;
    fixture.choice_line = 0;
    event_dialogue_choose_beside(&fixture);
    CHECK(fixture.choice_line == 0);
    return failed != 0;
}

/* Naming holds the message state without opening a dialogue box. */
static int test_naming_opens_no_box(void)
{
    unsigned failed = 0;

    event_init(&fixture);
    fixture.dialogue_active = 1;
    CHECK(event_dialogue_boxed(&fixture));
    fixture.special_active = EVENT_SPECIAL_NAMING;
    CHECK(!event_dialogue_boxed(&fixture));
    return failed != 0;
}

/* Cursed Woods (scene 140): object $19 releases the snake of object $17 when
   the published row is $27. A running lead crosses that row in eight frames,
   and the ambush must start whatever the phase of the two script loops. */
static int test_running_lead_springs_ambush(void)
{
    enum {
        WOODS_SCENE = 140,
        ENTRY_X = 136,
        ENTRY_Y = 751,
        SNAKE = 0x17,
        PAUSED = 0x80,
        PAUSE_FLAGS = 0x1000,
        PHASES = 24,
        RUN_STEP = 2,
        RUN_FRAMES = 110,
        ROW_LOCAL = 7,
        STALE_AFTER = 20
    };

    unsigned failed = 0;

    for (unsigned phase = 0; phase < PHASES; phase++) {
        event_init(&fixture);
        fixture.global[0] = 90;
        CHECK(event_enter(&fixture, WOODS_SCENE, ENTRY_X, ENTRY_Y, 0));
        settle(30 + phase, 0);
        CHECK(fixture.system[PAUSE_FLAGS + SNAKE * 2] & PAUSED);
        for (unsigned frame = 0; frame < RUN_FRAMES; frame++) {
            event_move_player(&fixture, 0, -RUN_STEP, 0);
            event_tick(&fixture, 0);
        }
        CHECK(!fixture.fault);
        CHECK(!(fixture.system[PAUSE_FLAGS + SNAKE * 2] & PAUSED));
    }
    /* With its publisher paused, the published row stops following the lead. */
    fixture.system[PAUSE_FLAGS] |= PAUSED;
    settle(STALE_AFTER, 0);
    uint8_t row = fixture.local[ROW_LOCAL * 2];
    event_move_player(&fixture, 0, -64, 0);
    settle(1, 0);
    CHECK(fixture.local[ROW_LOCAL * 2] == row);
    return failed != 0;
}

/* A save point's cue and its standing mark start the flash; the sound alone
   does not. The flash fades by one level a frame and ends by itself. */
static int test_save_point_flash(void)
{
    enum { FLASH_LIMIT = 31 };

    static const uint16_t functions[16] = {0};
    static const uint8_t save_point[] = {0, 0xE8, 0x0B, 0x65, 0x87, 0xCF, 0xB2};
    static const uint8_t sound_only[] = {0, 0xE8, 0x0B, 0x75, 0x0D, 0xB2, 0xB2};
    unsigned failed = 0;

    for (unsigned plain = 0; plain < 2; plain++) {
        EventProgram program = {UINT16_MAX, UINT16_MAX, sizeof save_point,
                                1,          functions,  plain ? sound_only : save_point};
        unsigned level, frames;
        event_init(&fixture);
        fixture.program = &program;
        fixture.actor_count = 1;
        fixture.actors[0].cadence = 1;
        fixture.threads[0].pc = 1;
        fixture.threads[0].active = 1;
        event_tick(&fixture, 0);
        level = fixture.save_flash;
        CHECK(!fixture.fault && (plain ? !level : level && level <= FLASH_LIMIT));
        fixture.threads[0].active = 0;
        for (frames = 0; fixture.save_flash && frames <= FLASH_LIMIT; frames++) {
            event_tick(&fixture, 0);
        }
        CHECK(frames == level);
    }
    fixture.program = 0;
    return failed != 0;
}

/* Scene 621 seeks the view with 9B and walks to an object with 93. Both read
   their operands from locals. */
static int test_ds_local_operands(void)
{
    enum {
        SCENE = 621,
        SEEK_PC = 1103,
        SEEK_X = 0x50,
        SEEK_Y = 0x51,
        TILE_X = 3,
        TILE_Y = 6,
        WALK_PC = 1126,
        WALK_LOCAL = 0x4D,
        TARGET = 1,
        START = 0x0800,
        AWAY = 0x0400
    };

    unsigned failed = 0;

    start_ds_script(SCENE, 1, SEEK_PC);
    fixture.local[SEEK_X * 2] = TILE_X;
    fixture.local[SEEK_Y * 2] = TILE_Y;
    event_tick(&fixture, 0);
    CHECK(!fixture.fault && fixture.effect_count == 1);
    CHECK(fixture.effects[0].opcode == 0xE7 && fixture.effects[0].source_pc == SEEK_PC);
    CHECK(fixture.effects[0].args[0] == TILE_X && fixture.effects[0].args[1] == TILE_Y + 1);
    CHECK(fixture.system[0x1D02] == TILE_X * 2 && fixture.system[0x1D03] == (TILE_Y + 1) * 2);

    start_ds_script(SCENE, TARGET + 1, WALK_PC);
    fixture.local[WALK_LOCAL * 2] = TARGET * 2;
    fixture.actors[0].fixed_x = fixture.actors[0].fixed_y = START;
    fixture.actors[TARGET].fixed_x = START + AWAY;
    fixture.actors[TARGET].fixed_y = START;
    fixture.actors[0].move_speed = 16;
    event_tick(&fixture, 0);
    CHECK(!fixture.fault && fixture.threads[0].pc == WALK_PC);
    CHECK(fixture.actors[0].fixed_x > START && fixture.actors[0].fixed_y == START);
    return (int)failed;
}

/* The three Shades use the IDs of the last original enemies. The field draws
   them from the same sprite table as every other actor. */
static int test_ds_shade_sprites(void)
{
    enum { FIRST = 508, LAST = 510 };

    unsigned failed = 0, found = 0;

    for (unsigned index = 0; index < ct_opening_sprite_count; index++) {
        const CtOpeningSprite *sprite = ct_opening_sprites + index;

        if (sprite->id >= FIRST && sprite->id <= LAST) {
            CHECK(sprite->frame_count);
            found |= 1u << (sprite->id - FIRST);
        }
    }
    CHECK(found == 7);
    return (int)failed;
}

static int test_ds_timed_pages(void)
{
    unsigned failed = 0;
    event_init(&fixture);
    open_ds_text(7, 144);
    CHECK(!fixture.fault && fixture.dialogue_active);
    CHECK(!strcmp(fixture.dialogue_text, "A tidal wave!\005AI"));
    CHECK(event_dialogue_auto(&fixture));
    CHECK(dialogue_pause_frames(DIALOGUE_DS_PAUSE, 8) == 256);
    CHECK(dialogue_pause_frames(DIALOGUE_PAUSE, 8) == 120);
    event_dialogue_advance(&fixture);
    CHECK(!fixture.dialogue_active);
    event_init(&fixture);
    open_ds_text(8, 5);
    for (unsigned page_index = 0; page_index < 3; ++page_index) {
        CHECK(!fixture.fault && fixture.dialogue_active && event_dialogue_auto(&fixture));
        CHECK(contains(fixture.dialogue_text, "\005"));
        event_dialogue_advance(&fixture);
    }
    CHECK(fixture.dialogue_active && !event_dialogue_auto(&fixture));
    CHECK(contains(fixture.dialogue_text, "Glenn!"));
    event_init(&fixture);
    open_ds_text(15, 78);
    CHECK(!fixture.fault && event_dialogue_is_notice(&fixture));
    CHECK(contains(fixture.dialogue_text, "\005"));
    return (int)failed;
}

#include "event_instruction_tests.inc"
#include "event_control_tests.inc"
#include "event_fade_tests.inc"

uint32_t event_run_tests(void)
{
    uint32_t failed = 0;
    unsigned i, seen_wake = 0, seen_mom = 0, seen_marle = 0, choice_intro = 0, choice_options = 0;
    event_test_count = event_test_fail_line = 0;
    CHECK(!test_field_control_load());
    CHECK(!test_literal_actor_state_writes());
    CHECK(!test_brightness_clock());
    CHECK(!test_flash_clock());
    CHECK(!test_result_instructions());
    CHECK(!test_facing_instruction_visits());
    CHECK(!test_display_instruction_visits());
    CHECK(!test_seek_effect_source());
    CHECK(!test_bit_instruction_edges());
    CHECK(!test_call_keeps_counted_wait());
    CHECK(!test_faded_transition_instruction());
    CHECK(!test_story_presentation());
    CHECK(!test_ds_dynamic_text());
    CHECK(!test_ds_item_name_selection());
    CHECK(!test_ds_timed_pages());
    CHECK(!test_ds_abandon_function());
    CHECK(!test_activation_reloads_palette());
    CHECK(!test_room_function_restores_song());
    CHECK(!test_exchange_updates_waiting_members());
    CHECK(!test_ds_palette_programs());
    CHECK(!test_ds_tile_programs());
    CHECK(!test_ds_local_operands());
    CHECK(!test_running_lead_springs_ambush());
    CHECK(!test_removed_object_stays_hidden());
    CHECK(!test_answers_in_two_columns());
    CHECK(!test_naming_opens_no_box());
    CHECK(!test_arena_exit_reaches_pillar());
    CHECK(!test_arena_prize_keeps_page_owner());
    CHECK(!test_save_point_flash());
    CHECK(!test_ds_shade_sprites());
    /* One centred line on the page shown is a notice; dialogue, choices and
       two-line notices are not. A leading page break opens each message at
       its first page through the production pager. */
    {
        static const char *const notices[] = {"\f\n\002             Got 1 \001\037!",
                                              "\f\n\002           HP/MP restored!"};
        static const char *const dialogue[] = {
            "\f\n\002   White Vest's power up!\n\002   Received White Mail!",
            "\fMy tools have been stolen!\nI can't get any work done now.", "\f\n\002  Got it!"};
        /* Spoken pages, then a notice page: Ayla's Power Ring, Mom's allowance. */
        static const char *const later[] = {
            "\fYou plenty strong!\nTake!\f\n\002          Got a Power Ring!",
            "\fMOM: Oh, I almost forgot!\n\002Here's your allowance, dear!\n\002Have fun at the "
            "fair!"
            "\f\002\n\002            Received 200 G!",
            "\fHere's your allowance, dear.\f    \nObtained 200 G!"};
        EventVm probe;
        memset(&probe, 0, sizeof probe);
        for (i = 0; i < 2; i++) {
            probe.dialogue_source = notices[i];
            probe.dialogue_offset = 0;
            probe.dialogue_active = 1;
            event_dialogue_advance(&probe);
            CHECK(event_dialogue_is_notice(&probe));
        }
        for (i = 0; i < 3; i++) {
            probe.dialogue_source = dialogue[i];
            probe.dialogue_offset = 0;
            probe.dialogue_active = 1;
            event_dialogue_advance(&probe);
            CHECK(!event_dialogue_is_notice(&probe));
        }
        for (i = 0; i < sizeof later / sizeof *later; i++) {
            probe.dialogue_source = later[i];
            probe.dialogue_offset = 0;
            probe.dialogue_active = 1;
            event_dialogue_advance(&probe);
            CHECK(!event_dialogue_is_notice(&probe));
            event_dialogue_advance(&probe);
            CHECK(probe.dialogue_active && event_dialogue_is_notice(&probe));
        }
    }

    /* Execute genuine source bytes through the production event scheduler.
       Stop at the final handoff to distinguish discovery from battle victory. */
    static const struct {
        uint8_t portals, stage, vortex_mask, loss;
    } ending_requirements[] = {
        {0, 15, 7, 0},
        {CT_DREAM_PORTAL_ALL, 15, 6, 0},
        {CT_DREAM_PORTAL_ALL, 7, 7, 0},
        {CT_DREAM_PORTAL_ALL, 15, 7, 1},
        {CT_DREAM_PORTAL_ALL, 15, 7, 0},
    };

    for (unsigned gate = 0; gate < sizeof(ending_requirements) / sizeof(ending_requirements[0]);
         ++gate) {
        event_init(&fixture);
        fixture.program = event_find_program(594);
        CHECK(fixture.program && fixture.program == dream_event_program(594));
        fixture.scene = 594;
        fixture.actor_count = 1;
        fixture.threads[0].active = 1;
        fixture.threads[0].pc = 0x7A;
        fixture.global[CT_DREAM_PORTAL_OFFSET] = ending_requirements[gate].portals;
        fixture.global[0x1EC] = ending_requirements[gate].loss;
        fixture.system[CT_DREAM_PROGRESS_OFFSET] = ending_requirements[gate].stage;
        fixture.system[CT_DREAM_PROGRESS_OFFSET + 1] = ending_requirements[gate].vortex_mask;
        event_tick(&fixture, 0);
        if (gate == 4) {
            CHECK(!fixture.fault && fixture.special_active == 6);
            CHECK(fixture.system[0x2F5D] & 0x10);
            CHECK(fixture.system[0x2F60] & 4);
            CHECK(dream_service_read(fixture.system, 0x42) == 0xCD);
        } else {
            CHECK(fixture.fault && fixture.fault_pc == 0x7A);
            CHECK(!(fixture.system[0x2F5D] & 0x10));
        }
    }
    /* Normal object activation selects the DS addendum only at its stage. */
    for (unsigned stage = 0; stage <= 2; ++stage) {
        event_init(&fixture);
        fixture.program = event_find_program(CT_END_OF_TIME_SCENE);
        fixture.scene = CT_END_OF_TIME_SCENE;
        fixture.actor_count = fixture.program->actor_count;
        fixture.global[CT_DREAM_PORTAL_OFFSET] = CT_DREAM_PORTAL_ALL;
        fixture.system[CT_DREAM_PROGRESS_OFFSET] = stage == 2 ? 3 : 1;
        fixture.system[CT_DREAM_PROGRESS_OFFSET + 1] = stage == 0 ? 6 : 7;
        fixture.threads[CT_DREAM_GASPAR_OBJECT].priority = 7;
        fixture.threads[CT_DREAM_BUCKET_OBJECT].priority = 7;
        CHECK(event_activate(&fixture, CT_DREAM_GASPAR_OBJECT));
        CHECK((fixture.threads[CT_DREAM_GASPAR_OBJECT].pc >= CT_DREAM_END_OF_TIME_PC) ==
              (stage == 1));
        CHECK(event_activate(&fixture, CT_DREAM_BUCKET_OBJECT));
        CHECK((fixture.threads[CT_DREAM_BUCKET_OBJECT].pc >= CT_DREAM_END_OF_TIME_PC) ==
              (stage == 2));
    }
    event_init(&fixture);
    fixture.program = event_find_program(592);
    fixture.scene = 592;
    fixture.actor_count = 1;
    fixture.threads[0].active = 1;
    fixture.threads[0].pc = 0x365;
    event_tick(&fixture, 0);
    CHECK(!(fixture.system[0x2F5D] & 0x10));
    event_init(&fixture);
    fixture.program = event_find_program(595);
    fixture.scene = 595;
    fixture.actor_count = 1;
    fixture.threads[0].active = 1;
    {
        /* The first rolled chain's scene change to room 633. */
        const uint8_t *body = fixture.program->body;
        unsigned pc = 0;

        while (pc + 3 < fixture.program->size &&
               (body[pc] != 0xE1 || body[pc + 1] != 0x79 || body[pc + 2] != 0x02)) {
            ++pc;
        }
        fixture.threads[0].pc = (uint16_t)pc;
    }
    event_tick(&fixture, 0);
    CHECK(!fixture.fault && fixture.pending_transition && fixture.transition_scene == 633);
    CHECK(fixture.transition_x == 184 && fixture.transition_y == 32 &&
          fixture.transition_facing == 2);
    /* Atel606:0A0F awards the native equivalent of DS Speed Capsule. */
    event_init(&fixture);
    fixture.program = event_find_program(606);
    fixture.scene = 606;
    fixture.actor_count = 1;
    fixture.threads[0].active = 1;
    fixture.threads[0].pc = 0x0A0F;
    event_tick(&fixture, 0);
    CHECK(event_item_count(&fixture, 0xCF) == 1);
    CHECK(fixture.system[0x2F00 + 48 + 278 / 8] & (1 << (278 % 8)));
    event_init(&fixture);
    fixture.program = event_find_program(593);
    fixture.scene = 593;
    fixture.actor_count = 1;
    memcpy(fixture.names[6], "Janus", 6);
    fixture.text_table = 0x8000001Au;
    fixture.threads[0].active = 1;
    fixture.threads[0].pc = 0x80;
    event_tick(&fixture, 0);
    CHECK(!fixture.fault && fixture.dialogue_active &&
          contains(fixture.dialogue_text, "Janus: So, you mean"));
    CHECK(contains(fixture.dialogue_text, "to save you? What purpose"));
    event_init(&fixture);
    CHECK(event_enter(&fixture, 594, 8, 400, 0));
    CHECK(fixture.actors[1].sprite == 514 && fixture.actors[1].palette < fixture.palette_count);
    {
        unsigned count, row = fixture.actors[1].palette;
        const uint16_t *part = dream_actor_palette(11, &count), *base = dream_sprite_palette(514);
        CHECK(count == 13 && part && base);
        if (row < fixture.palette_count && part && base) {
            unsigned same_part = 1, same_tail = 1;
            for (unsigned color = 0; color < 13; color++) {
                if (fixture.palettes[row].colors[color] != part[color]) {
                    same_part = 0;
                }
            }
            for (unsigned color = 13; color < 16; color++) {
                if (fixture.palettes[row].colors[color] != base[color]) {
                    same_tail = 0;
                }
            }
            CHECK(same_part);
            CHECK(same_tail);
        }
    }
    /* Source Alabaster Shade reward: Marle gains5 vigor,2 speed,5 hit,
       clamped by the source script to99/16/99. */
    for (unsigned cap = 0; cap < 2; cap++) {
        event_init(&fixture);
        fixture.program = event_find_program(645);
        fixture.scene = 645;
        fixture.actor_count = 1;
        fixture.system[0x265C] = (uint8_t)(cap ? 96 : 20);
        fixture.system[0x265D] = (uint8_t)(cap ? 15 : 5);
        fixture.system[0x265F] = (uint8_t)(cap ? 96 : 8);
        fixture.threads[0].active = 1;
        fixture.threads[0].pc = 0x37E;
        for (i = 0; i < 12 && fixture.threads[0].active && !fixture.fault; i++) {
            event_tick(&fixture, 0);
        }
        CHECK(!fixture.fault && !fixture.threads[0].active);
        CHECK(fixture.system[0x265C] == (cap ? 99 : 25));
        CHECK(fixture.system[0x265D] == (cap ? 16 : 7));
        CHECK(fixture.system[0x265F] == (cap ? 99 : 13));
    }
    {
        static const uint8_t starts[] = {0,    0x27, 0x2D, 0x54, 0x66, 0x75,
                                         0x84, 0x8A, 0x99, 0xA2, 0xAB, 0xD4};
        static const uint8_t numbers[] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 11, 1};
        unsigned row = 0, story;
        event_init(&fixture);
        for (story = 0; story < 256; story++) {
            if (row + 1 < sizeof(starts) && story == starts[row + 1]) {
                row++;
            }
            fixture.global[0] = (uint8_t)story;
            fixture.global[0xDD] = 0;
            CHECK(event_lavos_ending_number(&fixture) == numbers[row]);
            fixture.global[0xDD] = 2;
            CHECK(event_lavos_ending_number(&fixture) == 3);
        }
        fixture.global[0xDD] = 0;
        fixture.system[0x2980] = 0x80;
        CHECK(event_lavos_ending_number(&fixture) == 2);
        fixture.system[0x2988] = 0;
        CHECK(event_lavos_ending_number(&fixture) == 1);
        event_init(&fixture);
        CHECK(!event_register_ending(&fixture, 0) && !event_register_ending(&fixture, 14));
        CHECK(event_register_ending(&fixture, 1) && fixture.system[0x2F5C] == 1);
        CHECK(fixture.system[0x2F60] == 2 && fixture.system[0x2F63] == 0x80 &&
              fixture.system[0x2F64] == 0x7F && !fixture.system[0x2F65]);
        CHECK(event_register_ending(&fixture, 13) && fixture.system[0x2F5D] == 0x10);
        CHECK(fixture.system[0x2F60] == 6 && fixture.system[0x2F64] == 0xFF &&
              fixture.system[0x2F65] == 0x7F);
        for (story = 0; story < 9; story++) {
            CHECK(fixture.system[0x2FF0 + story] == 0xFF);
        }
        for (row = 0; row < sizeof(starts); row++) {
            event_init(&fixture);
            fixture.scene = 479;
            fixture.program = event_find_program(479);
            fixture.actor_count = 1;
            fixture.global[0] = starts[row];
            fixture.actors[0].cadence = 1;
            fixture.threads[0].pc = 0x43;
            fixture.threads[0].active = 1;
            event_tick(&fixture, 0);
            story = numbers[row] - 1;
            CHECK(!fixture.fault && (fixture.system[0x2F5C + (story >> 3)] & (1u << (story & 7))));
        }
    }
    {
        static const uint16_t functions[16] = {0};
        uint8_t code[] = {0, 0x65, 0, 0, 0xb2, 0x66, 0, 0, 0xb2};
        EventProgram micro = {0xffff, 0xffff, sizeof(code), 1, functions, code};
        /* Both256-byte flag pages, every bit; neighboring bits survive. */
        for (unsigned at = 0; at < 512; at++) {
            for (unsigned bit = 0; bit < 8; bit++) {
                event_init(&fixture);
                fixture.program = &micro;
                fixture.actor_count = 1;
                fixture.actors[0].cadence = 1;
                fixture.threads[0].pc = 1;
                fixture.threads[0].active = 1;
                code[2] = code[6] = (uint8_t)(bit | (at >= 256 ? 128 : 0));
                code[3] = code[7] = (uint8_t)at;
                unsigned mask = 1u << bit;
                fixture.global[at] = (uint8_t)(0xa5 & ~mask);
                event_tick(&fixture, 0);
                CHECK(!fixture.fault && fixture.global[at] == (uint8_t)(0xa5 | mask));
                fixture.threads[0].pc = 5;
                event_tick(&fixture, 0);
                CHECK(!fixture.fault && fixture.global[at] == (uint8_t)(0xa5 & ~mask));
            }
        }
    }
    {
        /* Every expected record/live-page hash is original-ROM execution,
           including period zero, literal rates, copy-back and retained ends. */
        for (unsigned f = 0;
             f < sizeof(palette_source_fixtures) / sizeof(palette_source_fixtures[0]); f++) {
            const struct PaletteSourceFixture *s = palette_source_fixtures + f;
            const uint8_t seed[12] = {s->mode, 16,     16,       8, 0, s->rate,
                                      s->sub,  s->acc, s->limit, 0, 0, 0};
            uint8_t *r = fixture.system + 0x520;
            uint32_t hash = 2166136261u;
            event_init(&fixture);
            memcpy(r, seed, sizeof(seed));
            fixture.palette_rotations[0].kind = 1;
            for (unsigned c = 0; c < 16; c++) {
                unsigned base = (c * 1513) & 32767, live = (0x1234 + c * 257) & 32767;
                fixture.system[0x2020 + c * 2] = (uint8_t)base;
                fixture.system[0x2021 + c * 2] = (uint8_t)(base >> 8);
                fixture.system[0x2220 + c * 2] = (uint8_t)live;
                fixture.system[0x2221 + c * 2] = (uint8_t)(live >> 8);
            }
            for (unsigned tick = 0; tick < s->ticks; tick++) {
                event_palette_tick(&fixture);
            }
            for (unsigned c = 0; c < 32; c++) {
                hash = (hash ^ fixture.system[0x2220 + c]) * 16777619u;
            }
            CHECK(r[0] == s->final_mode && r[4] == s->clock && r[7] == s->factor);
            CHECK(hash == s->hash);
        }
    }
    {
        static const uint16_t functions[16] = {0};
        static const uint8_t code[] = {0, 0x4b, 0,    4,    0x7f, 0x34, 0x12, 0x54, 0,
                                       4, 1,    0x56, 0xaa, 0x21, 0x15, 0x53, 0x21, 0x15,
                                       2, 0x4b, 255,  3,    0x7f, 0xef, 0xbe, 0x49, 255,
                                       3, 0x7f, 3,    0x48, 0x42, 0x21, 0,    4,    0xb2};
        EventProgram micro = {0xffff, 0xffff, sizeof(code), 1, functions, code};
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 1;
        fixture.actors[0].cadence = 1;
        fixture.threads[0].pc = 1;
        fixture.threads[0].active = 1;
        fixture.audio_ports[1] = 0x87;
        event_tick(&fixture, 0);
        event_tick(&fixture, 0);
        CHECK(!fixture.fault);
        CHECK(fixture.local[2] == 0x34 && fixture.local[3] == 0x12);
        CHECK(fixture.local[4] == 0xaa && fixture.local[6] == 0xef && fixture.local[7] == 0xbe &&
              fixture.local[8] == 0x87);
        CHECK(fixture.system[EVENT_RECORDS_SCRATCH] == 0xbe &&
              fixture.system[EVENT_RECORDS_SCRATCH + 1] == 0x12);
        fixture.global[0x1ff] = 0x5a;
        CHECK(event_enter(&fixture, 2, 232, 112, 0));
        /* Saved flags survive a location load; tile rates reload with the map. */
        CHECK(fixture.global[0x1ff] == 0x5a && fixture.system[EVENT_RECORDS_SCRATCH] == 0xbe);
        CHECK(fixture.system[EVENT_RECORDS_SCRATCH + 1] == 0x12 && fixture.system[0x5B3] == 0x80);
        CHECK(fixture.system[0x1fa] == 0x45);
        fixture.system[EVENT_RECORDS_SCRATCH] = 0xbe;
        CHECK(!fixture.system[EVENT_FIELD_TS]);
        static const uint8_t bad[] = {0, 0x4a, 0, 0x30, 0x7e, 0x99, 0xb2};
        micro.body = bad;
        micro.size = sizeof(bad);
        fixture.program = &micro;
        fixture.actor_count = 1;
        fixture.threads[0].pc = 1;
        fixture.threads[0].active = 1;
        fixture.actors[0].cadence = 1;
        event_tick(&fixture, 0);
        CHECK(fixture.fault && fixture.fault_pc == 1 && fixture.fault_opcode == 0x4a);
        CHECK(fixture.system[EVENT_RECORDS_SCRATCH] ==
              0xbe); /* Private scratch cannot alias source7E:3000. */
    }
    {
        /* Scene 27's ten FD:DE98 records. Zeroing track 0's initial
           delta leaves track 1 running, including after a rate change. */
        uint8_t *m = fixture.system;
        field_tile_dma_load(m, ct_tile_dma_programs + ct_tile_dma_selectors[27]);
        CHECK(m[0x5B2] == 0x50 && m[0x5B3] == 0x43 && m[0x5B4] == 0x7F);
        CHECK(m[EVENT_RECORDS_SCRATCH] == 0 && m[EVENT_RECORDS_SCRATCH + 1] == 1);
        m[EVENT_RECORDS_SCRATCH + 1] = 0;
        for (unsigned f = 1; f <= 12; f++) {
            field_tile_dma_tick(m, f);
        }
        CHECK(m[CT_FIELD_TILE_PHASES] == 0 && m[CT_FIELD_TILE_PHASES + 1] == 1);
        CHECK(m[0x5B1] == 0 && m[0x5B6] == 3 && m[0x5E5] == 0x80);
        m[EVENT_RECORDS_SCRATCH + 1] = 2;
        for (unsigned f = 13; f <= 20; f++) {
            field_tile_dma_tick(m, f);
        }
        CHECK(m[CT_FIELD_TILE_PHASES] == 1 && m[CT_FIELD_TILE_PHASES + 1] == 2);
        CHECK(m[0x5B1] == 3 && m[0x5B6] == 5);
    }
    {
        static const uint16_t functions[16] = {0};
        static const uint8_t code[] = {0, 0xed, 0x75, 1,    0xee, 0x75, 2,    0xb2, 0xde, 0x12,
                                       3, 8,    13,   0xff, 0x61, 0xb2, 0xff, 0x9e, 0xb2};
        EventProgram micro = {0xffff, 0xffff, sizeof(code), 1, functions, code};
        unsigned visits;
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 1;
        fixture.actors[0].cadence = 1;
        fixture.threads[0].pc = 1;
        fixture.threads[0].active = 1;
        fixture.audio_ports[0] = 0x80;
        for (visits = 0; visits < 3; visits++) {
            event_tick(&fixture, 0);
            CHECK(fixture.threads[0].pc == 1 && !fixture.effect_count && !fixture.audio_serial);
        }
        fixture.audio_ports[0] = 0;
        event_tick(&fixture, 0);
        CHECK(fixture.threads[0].pc == 2);
        fixture.threads[0].pc = 4;
        fixture.audio_ports[1] = 0x81;
        event_tick(&fixture, 0);
        CHECK(fixture.threads[0].pc == 4);
        fixture.audio_ports[1] = 0x80;
        event_tick(&fixture, 0);
        CHECK(fixture.threads[0].pc == 5 && !fixture.audio_serial);
        fixture.threads[0].pc = 8;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.special_active == 8 && fixture.threads[0].pc == 13);
        CHECK(fixture.system[0x100] == 0x12 && fixture.system[0x101] == 1 &&
              fixture.system[0x102] == 8 && fixture.system[0x103] == 13);
        CHECK(fixture.system[0x104] == 1 && fixture.system[0x11e] == 1 &&
              fixture.transition_scene == 0x112);
        fixture.special_active = 0;
        fixture.threads[0].pc = 16;
        fixture.system[0x139] = 0;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.system[0x139] == 12 && fixture.threads[0].pc == 16);
        event_tick(&fixture, 0);
        CHECK(fixture.threads[0].pc == 16);
        fixture.system[0x139] = 13;
        event_tick(&fixture, 0);
        CHECK(fixture.threads[0].pc == 18 && fixture.system[0x139] == 13);
    }
    {
        /* Copy three inline bytes across a real helper-call boundary. The
           Thumb interworking epilogue must not replace the destination with
           its return PC and turn this into an unbounded copy. */
        static const uint16_t functions[16] = {0};
        static const uint8_t code[] = {0, 0x4e, 0, 2, 0x7f, 5, 0, 1, 2, 3, 0xb2};
        EventProgram micro = {0xffff, 0xffff, sizeof(code), 1, functions, code};
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 1;
        fixture.actors[0].cadence = 1;
        fixture.threads[0].pc = 1;
        fixture.threads[0].active = 1;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.threads[0].pc == 10);
        CHECK(fixture.local[0] == 1 && fixture.local[1] == 2 && fixture.local[2] == 3);
    }
    {
        /* C2:8C79: D3 with a full party replaces the third member, who heads
           the reserve (Robo joins Crono, Lucca and Marle at the forge). With
           a free slot the member fills it and is marked recruited ($29AF). */
        static const uint16_t functions[16] = {0};
        static const uint8_t code[] = {0, 0xd3, 3, 0xb2};
        static const uint8_t roster[9] = {0, 2, 1, 3, 4, 0x80, 0x80, 0x80, 0x80};
        static const uint8_t expected[9] = {0, 2, 3, 1, 4, 0x80, 0x80, 0x80, 0x80};
        EventProgram micro = {0xffff, 0xffff, sizeof(code), 1, functions, code};
        unsigned slot;
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 1;
        fixture.actors[0].cadence = 1;
        fixture.threads[0].pc = 1;
        fixture.threads[0].active = 1;
        for (slot = 0; slot < 9; slot++) {
            fixture.system[0x2980 + slot] = roster[slot];
        }
        event_tick(&fixture, 0);
        CHECK(!fixture.fault);
        for (slot = 0; slot < 9; slot++) {
            CHECK(fixture.system[0x2980 + slot] == expected[slot]);
        }
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 1;
        fixture.actors[0].cadence = 1;
        fixture.threads[0].pc = 1;
        fixture.threads[0].active = 1;
        for (slot = 0; slot < 9; slot++) {
            fixture.system[0x2980 + slot] = roster[slot];
        }
        fixture.system[0x2982] = 0x80;
        fixture.system[0x29AF] = 0;
        event_tick(&fixture, 0);
        CHECK(fixture.system[0x2982] == 3 && fixture.system[0x2983] == 0x83 &&
              fixture.system[0x29AF] == 0x10);
    }
    {
        /* C2:8CE5: D0 puts a new member in the first empty reserve entry and
           marks him recruited; one already in the roster changes nothing.
           C2:959C starts a new game with Crono's bit alone. */
        static const uint16_t functions[16] = {0};
        static const uint8_t code[] = {0, 0xd0, 6, 0xd0, 2, 0xb2};
        static const uint8_t roster[9] = {1, 2, 3, 5, 0x84, 4, 0x80, 0x80, 0x80};
        EventProgram micro = {0xffff, 0xffff, sizeof(code), 1, functions, code};

        event_init(&fixture);
        CHECK(fixture.system[0x29AF] == 0x80);
        fixture.program = &micro;
        fixture.actor_count = 1;
        fixture.actors[0].cadence = 1;
        fixture.threads[0].pc = 1;
        fixture.threads[0].active = 1;
        for (unsigned slot = 0; slot < 9; ++slot) {
            fixture.system[0x2980 + slot] = roster[slot];
        }
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.system[0x2984] == 6 && fixture.system[0x2986] == 0x80);
        CHECK(fixture.system[0x29AF] == 0x82);
        event_roster_mark_recruited(&fixture);
        CHECK(fixture.system[0x29AF] == 0xFE);
    }
    {
        /* C0:392F: D3 binds the object that already loaded the character,
           to the second seat first and then to the third. A character no
           object has loaded leaves the seats alone. */
        static const uint16_t functions[16] = {0};
        static const uint8_t code[] = {0, 0xd3, 2, 0xd3, 1, 0xd3, 3, 0xb2};
        EventProgram micro = {0xffff, 0xffff, sizeof(code), 1, functions, code};

        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 8;
        fixture.actors[0].cadence = 1;
        fixture.threads[0].pc = 1;
        fixture.threads[0].active = 1;
        for (unsigned seat = 0; seat < 3; ++seat) {
            fixture.party_actors[seat] = 0x80;
            fixture.system[0x197 + seat * 2] = 0x80;
        }
        fixture.system[0x18D + 1] = 4;
        fixture.system[0x18D + 2] = 6;
        fixture.system[0x18D + 3] = 0x80;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault);
        CHECK(fixture.party_actors[1] == 3 && fixture.system[0x199] == 6);
        CHECK(fixture.party_actors[2] == 2 && fixture.system[0x19B] == 4);
    }
    {
        static const uint16_t functions[16] = {0};
        uint8_t code[] = {0, 0xd5, 4, 0x3d, 0xb2, 0xd5, 4, 0, 0xb2};
        EventProgram micro = {0xffff, 0xffff, sizeof(code), 1, functions, code};
        unsigned cid;
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 1;
        fixture.actors[0].cadence = 1;
        fixture.threads[0].pc = 1;
        fixture.threads[0].active = 1;
        fixture.system[0x2769] = 0x3c;
        fixture.system[0x2745] = 44;
        fixture.system[0x2746] = 1;
        fixture.system[0x2400] = 0x3d;
        fixture.system[0x2500] = 1;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.threads[0].pc == 4 && fixture.system[0x2769] == 0x3d);
        CHECK(event_item_count(&fixture, 0x3c) == 1 && !event_item_count(&fixture, 0x3d));
        CHECK(fixture.system[0x2743] == 44 && fixture.system[0x2744] == 1);
        for (cid = 0; cid < 7; cid++) {
            uint8_t *sheet = fixture.system + 0x2600 + cid * 80;
            code[6] = (uint8_t)cid;
            fixture.threads[0].pc = 5;
            sheet[0x29] = 61;
            sheet[0x28] = 0x60;
            sheet[0x27] = 0x80;
            sheet[0x2a] = 0xa0;
            sheet[5] = 44;
            sheet[6] = 1;
            event_tick(&fixture, 0);
            CHECK(!fixture.fault && fixture.threads[0].pc == 8);
            CHECK(sheet[0x29] == (cid == 5 ? 61 : 0) && sheet[0x28] == 0x5a &&
                  sheet[0x27] == 0x7b && sheet[0x2a] == 0x94);
            CHECK(sheet[3] == 44 && sheet[4] == 1 && event_item_count(&fixture, 0x3c) == 1);
        }
    }
    /* The expanded shared families are pinned to original instruction
       fixtures in tools/checks/test_session_event_rom.py. */
    {
        static const uint16_t functions[16] = {0};
        static const uint8_t code[] = {0, 0x5d, 4,    7,    0xb2, 0x7b, 0xf0, 0x10,
                                       3, 4,    0xb2, 0x9a, 20,   30,   3,    0xb2};
        EventProgram micro = {0xffff, 0xffff, sizeof(code), 1, functions, code};
        unsigned tick;
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 1;
        fixture.actors[0].cadence = 1;
        fixture.threads[0].pc = 1;
        fixture.threads[0].active = 1;
        fixture.local[8] = 255;
        fixture.local[9] = 0xa5;
        fixture.local[14] = 1;
        fixture.local[15] = 0x5a;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.local[14] == 0 && fixture.local[15] == 0x5a &&
              fixture.local[9] == 0xa5);
        fixture.threads[0].pc = 5;
        fixture.system[0x1901] = 0x12;
        fixture.system[0x1981] = 0xfd;
        fixture.actors[0].fixed_x = 0x280;
        fixture.actors[0].fixed_y = 0x2ff;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.threads[0].pc == 5 && fixture.actors[0].vector_frames == 3);
        CHECK(fixture.actors[0].velocity_x == 0x12f0 &&
              fixture.actors[0].velocity_y == (int16_t)0xfd13);
        CHECK(fixture.actors[0].fixed_x == 0x1570 && fixture.actors[0].fixed_y == 0x12);
        for (tick = 0; tick < 4; tick++) {
            event_tick(&fixture, 0);
        }
        CHECK(fixture.threads[0].pc == 10 && !fixture.actors[0].moving && !fixture.system[0x1a80] &&
              !fixture.system[0x1b80]);
        fixture.threads[0].pc = 11;
        fixture.actors[0].move_speed = 16;
        fixture.actors[0].fixed_x = 0x280;
        fixture.actors[0].fixed_y = 0x2ff;
        for (tick = 0; tick < 3; tick++) {
            event_tick(&fixture, 0);
            CHECK(!fixture.fault && fixture.threads[0].pc == 11);
        }
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.threads[0].pc == 15 && !fixture.actors[0].moving);
        CHECK((fixture.actors[0].fixed_x >> 8) != 20 || (fixture.actors[0].fixed_y >> 8) != 30);
    }
    {
        static const uint16_t functions[16] = {0};
        static const uint8_t code[] = {0,  0xfe, 3, 10, 20, 20,  10,  0,    255,  255,  0,   37,
                                       37, 2,    3, 3,  2,  128, 127, 0xb2, 0xff, 0x9c, 0xb2};
        static const uint16_t deltas[] = {853, 64683, 21760, 43776, 0, 85, 65451, 65451};
        EventProgram micro = {0xffff, 0xffff, sizeof(code), 1, functions, code};
        unsigned channel;
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 1;
        fixture.actors[0].cadence = 1;
        fixture.threads[0].pc = 1;
        fixture.threads[0].active = 1;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.threads[0].pc == 19 && fixture.system[0x139] == 6 &&
              fixture.screen_channels[0] == 3);
        for (channel = 0; channel < 8; channel++) {
            CHECK((fixture.screen_channels[17 + channel * 2] |
                   fixture.screen_channels[18 + channel * 2] << 8) == deltas[channel]);
        }
        CHECK(!fixture.system[0x360]);
        event_tick(&fixture, 0);
        CHECK(fixture.screen_channels[0] == 2 && fixture.system[0x360] == 10 &&
              fixture.system[0x361] == 20);
        CHECK(fixture.system[0xbdb] == 0x20 && fixture.system[0xbde] == 0x12);
        event_tick(&fixture, 0);
        event_tick(&fixture, 0);
        CHECK(fixture.system[0x139] == 6 && !fixture.screen_channels[0]);
        event_tick(&fixture, 0);
        CHECK(!fixture.system[0x139] && fixture.system[0x360] == 19 && fixture.system[0x361] == 10);
        for (channel = 0; channel < 8; channel++) {
            CHECK((fixture.screen_channels[17 + channel * 2] |
                   fixture.screen_channels[18 + channel * 2] << 8) ==
                  (channel & 1 ? deltas[channel] : 0));
        }
        fixture.threads[0].pc = 20;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.threads[0].pc == 22 && fixture.system[0x139] == 0x0e &&
              fixture.system[0xbdb] == 0x20);
        event_tick(&fixture, 0);
        CHECK(!fixture.system[0x139] && !fixture.system[0xbdb] && fixture.system[0xbde] == 2 &&
              fixture.system[0x121] == 0xe0);
    }
    /* Source5AC5/3154: player interaction has stricter refusal gates than
       scripted CALL. A busy target must never receive a deferred probe. */
    {
        static const uint16_t functions[16] = {0, 1, 2};
        static const uint8_t code[] = {0xb2, 0xb2, 0xb2};
        EventProgram micro = {0xffff, 0xffff, sizeof(code), 1, functions, code};
        unsigned fn, priority, gate, j;
        for (fn = 1; fn <= 2; fn++) {
            for (priority = 0; priority < 8; priority++) {
                for (gate = 0; gate < 5; gate++) {
                    EventThread *thread;
                    int accepted;
                    event_init(&fixture);
                    fixture.program = &micro;
                    fixture.actor_count = 1;
                    thread = fixture.threads;
                    thread->active = 1;
                    thread->pc = 0;
                    thread->priority = (uint8_t)priority;
                    for (j = 0; j < 8; j++) {
                        thread->returns[j] = 0xffff;
                    }
                    if (gate == 1) {
                        thread->invoke_disabled = 1;
                    }
                    if (gate == 2) {
                        fixture.system[0x1c01] = 1;
                    }
                    if (gate == 3) {
                        fixture.system[0x1100] = 0x80;
                    }
                    if (gate == 4) {
                        fixture.system[0x1000] = 0x80;
                    }
                    accepted = fn == 1 ? event_activate(&fixture, 0) : event_touch(&fixture, 0);
                    CHECK(accepted == (gate == 0 && priority > fn));
                    if (accepted) {
                        CHECK(thread->priority == fn && thread->pc == fn);
                        CHECK(thread->returns[priority] == 0);
                    } else {
                        CHECK(thread->priority == priority && thread->pc == 0);
                        for (j = 0; j < 8; j++) {
                            CHECK(thread->returns[j] == 0xffff);
                        }
                    }
                }
            }
        }
    }
    /* Trial/prison input waits: no-input takes the displacement based at
       operand1; A, Select and each direction independently fall through. */
    {
        static const uint16_t functions[16] = {0};
        static const uint8_t code[] = {0, 0x2d, 4, 0x4f, 1, 1, 0xb2};
        static const uint16_t inputs[] = {0, 1, 4, 16, 32, 64, 128};
        EventProgram micro = {0xffff, 0xffff, sizeof(code), 1, functions, code};
        for (i = 0; i < sizeof(inputs) / sizeof(inputs[0]); i++) {
            event_init(&fixture);
            fixture.program = &micro;
            fixture.actor_count = 1;
            fixture.actors[0].cadence = 1;
            fixture.threads[0].pc = 1;
            fixture.threads[0].active = 1;
            event_tick(&fixture, inputs[i]);
            CHECK(!fixture.fault && fixture.threads[0].pc == 6);
            CHECK(fixture.local[2] == (inputs[i] ? 1 : 0));
        }
    }
    {
        static const uint16_t functions[16] = {0};
        static const uint8_t code[] = {0, 0x28, 0, 4, 0x4f, 1, 1, 0xb2};
        static const uint8_t xy[][2] = {{1, 2},   {2, 1},   {2, 2},  {13, 12},
                                        {14, 12}, {13, 13}, {255, 2}};
        EventProgram micro = {0xffff, 0xffff, sizeof(code), 1, functions, code};
        for (i = 0; i < sizeof(xy) / sizeof(xy[0]); i++) {
            event_init(&fixture);
            fixture.program = &micro;
            fixture.actor_count = 1;
            fixture.actors[0].cadence = 1;
            fixture.threads[0].pc = 1;
            fixture.threads[0].active = 1;
            fixture.system[0x1801] = xy[i][0];
            fixture.system[0x1881] = xy[i][1];
            event_tick(&fixture, 0);
            CHECK(!fixture.fault && fixture.threads[0].pc == 7);
            CHECK(fixture.local[2] == (i == 2 || i == 3));
        }
    }
    {
        static const uint16_t functions[16] = {0};
        static const uint8_t code[] = {0, 0xc7, 2, 0xd7, 0xbd, 3, 0x47, 0x9a, 0xb2};
        EventProgram micro = {0xffff, 0xffff, sizeof(code), 1, functions, code};
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 1;
        fixture.local[4] = 0xbd;
        fixture.actors[0].cadence = 1;
        fixture.threads[0].pc = 1;
        fixture.threads[0].active = 1;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.local[6] == 1 && event_item_count(&fixture, 0xbd) == 1);
        CHECK(fixture.system[0x16b] == 0x9a && fixture.threads[0].pc == 8);
        fixture.system[0x2500] = 99;
        fixture.threads[0].pc = 1;
        event_tick(&fixture, 0);
        CHECK(fixture.local[6] == 99 && event_item_count(&fixture, 0xbd) == 99);
    }
    {
        /* 600 A.D. Guardia Forest: object 47's bush gives one Shelter per
           story, not one per visit (docs/source-divergences.md). */
        unsigned visit;
        event_init(&fixture);
        for (visit = 0; visit < 2; visit++) {
            CHECK(event_enter(&fixture, 119, 29 * 16 + 8, 15 * 16 + 15, 0));
            settle(30, 0);
            CHECK(!fixture.fault && event_activate(&fixture, 47));
            settle(400, 1);
            CHECK(!fixture.fault && event_item_count(&fixture, 0xc8) == 1);
            CHECK(fixture.system[0x2e50] & 1);
        }
    }
    {
        /* The telepod after the Queen's rescue: the onlookers' scripts remove them and run
           on into their own lines, which close with them (C0/A910). */
        enum { TELEPOD = 8, AFTER_THE_RESCUE = 24, WOMAN = 22 };

        unsigned i;

        event_init(&fixture);
        fixture.global[0] = AFTER_THE_RESCUE;
        fixture.global[0x55] = 0x92;
        CHECK(event_enter(&fixture, TELEPOD, 128, 208, 0));
        for (i = 0; i < 60; i++) {
            event_tick(&fixture, 0);
            CHECK(!fixture.fault && !fixture.dialogue_active);
        }
        CHECK(fixture.actors[WOMAN].dead);
    }
    {
        /* The Juggler who poses as Mayone says "..." and his fight waits until it is read;
           the true Mayone's does not (DIV-037). */
        enum { MAYONE_ROOM = 173, JUGGLER = 11, ADDED_MESSAGE = 0xFF, TRUE_FIGHT = 0x0352 };

        enum { INSIDE_THE_CASTLE = 136, FADE_RUNNING = 2, PARTY_IN_PLACE = 0x0A };

        enum { JUGGLER_SPRITE = 496 };

        static const uint8_t party[3] = {0, 4, 1};
        unsigned i;

        event_init(&fixture);
        fixture.global[0] = INSIDE_THE_CASTLE;
        for (i = 0; i < 3; i++) {
            fixture.system[0x2980 + i] = party[i];
        }
        CHECK(event_enter(&fixture, MAYONE_ROOM, 120, 383, 0));
        fixture.local[PARTY_IN_PLACE * 2] = 1;
        for (i = 0; i < 3600 && fixture.dialogue_index != ADDED_MESSAGE; i++) {
            fixture.system[0x118] &= (uint8_t)~FADE_RUNNING;
            event_tick(&fixture, 0);
            CHECK(!fixture.fault && !(fixture.system[0x117] & 1));
            if (fixture.dialogue_active && fixture.dialogue_index != ADDED_MESSAGE) {
                event_dialogue_advance(&fixture);
            }
        }
        CHECK(fixture.dialogue_active && fixture.dialogue_actor == JUGGLER);
        CHECK(fixture.actors[JUGGLER].sprite == JUGGLER_SPRITE);
        CHECK(!strcmp(fixture.dialogue_text, "...\003AC"));
        for (i = 0; i < 60; i++) {
            event_tick(&fixture, 0);
            CHECK(fixture.dialogue_active && !(fixture.system[0x117] & 1));
        }
        event_dialogue_advance(&fixture);
        for (i = 0; i < 4 && !(fixture.system[0x117] & 1); i++) {
            event_tick(&fixture, 0);
        }
        CHECK(!fixture.dialogue_active && (fixture.system[0x117] & 1));
        CHECK(source_divergence_battle_speaker(MAYONE_ROOM, TRUE_FIGHT) < 0);
    }
    {
        /* Crono jumps back from the prison's guard without the player's help (DIV-038). */
        enum { TOWERS = 72, FLOOR_Y = 304, LEFT_OF_COLUMN = 248, ON_COLUMN = 260 };

        enum { LANDED_X = 232, CONTROL = 0x11F, STORY_IN_PRISON = 45, FRAME_LIMIT = 400 };

        unsigned i;

        event_init(&fixture);
        fixture.global[0] = STORY_IN_PRISON;
        fixture.system[0x2980] = 0;
        fixture.system[0x2981] = fixture.system[0x2982] = 0x80;
        CHECK(event_enter(&fixture, TOWERS, LEFT_OF_COLUMN, FLOOR_Y, 0));
        for (i = 0; i < 60; i++) {
            event_tick(&fixture, 0);
        }
        CHECK(fixture.system[CONTROL] == 1);
        event_set_player(&fixture, ON_COLUMN, FLOOR_Y, 3);
        for (i = 0; i < FRAME_LIMIT && fixture.system[CONTROL]; i++) {
            event_tick(&fixture, 0);
        }
        CHECK(!fixture.system[CONTROL]);
        for (i = 0; i < FRAME_LIMIT && !fixture.system[CONTROL]; i++) {
            event_tick(&fixture, 0);
        }
        CHECK(fixture.system[CONTROL] == 1 && !fixture.fault);
        CHECK(fixture.actors[fixture.player_actor].x < LANDED_X);
    }
    {
        /* The lower edge of the storeroom bridge's doorways leads out as well (DIV-039). */
        enum { TOWERS = 72, CELLBLOCK = 71 };

        int x = 0x0C, y = 0x09;

        source_divergence_exit_tile(CELLBLOCK, &x, &y);
        CHECK(x == 0x0C && y == 0x09);
        source_divergence_exit_tile(TOWERS, &x, &y);
        CHECK(x == 0x0B && y == 0x08);
        x = 0x19;
        y = 0x2C;
        source_divergence_exit_tile(TOWERS, &x, &y);
        CHECK(x == 0x19 && y == 0x2B);
        source_divergence_exit_tile(TOWERS, &x, &y);
        CHECK(x == 0x19 && y == 0x2B);
    }
    {
        /* The Black Omen's Tubsters give Charm one Power Tab each per story, whatever
           becomes of the fight; no other object or room keeps such a record. */
        static const uint16_t rooms[4][2] = {{316, 8}, {319, 11}, {324, 17}, {324, 18}};
        unsigned i, k;

        event_init(&fixture);
        fixture.system[0x2e50] = 1;
        for (i = 0; i < 4; i++) {
            fixture.scene = rooms[i][0];
            CHECK(!source_divergence_charm_spent(&fixture, rooms[i][1]));
            source_divergence_charm_taken(&fixture, rooms[i][1]);
            source_divergence_charm_taken(&fixture, 9);
            for (k = 0; k < 4; k++) {
                fixture.scene = rooms[k][0];
                CHECK(source_divergence_charm_spent(&fixture, rooms[k][1]) == (k <= i));
                CHECK(!source_divergence_charm_spent(&fixture, 9));
            }
        }
        fixture.scene = 317;
        CHECK(!source_divergence_charm_spent(&fixture, 8) && fixture.system[0x2e50] == 0x1f);
    }
    {
        /* Keeper's Dome hangar: once the Epoch has wings (7F00BA.7) the
           hangar no longer parks the first Epoch (7F00EC.2), while room
           242 reads it set and draws Belthasar's terminal (object 16).
           Without wings the bit is left as the scripts wrote it. */
        enum { KEEPERS_DOME_ROOM = 242, KEEPERS_DOME_HANGAR = 243, BELTHASAR_TERMINAL = 16 };

        unsigned wings;
        for (wings = 0; wings < 2; wings++) {
            event_init(&fixture);
            fixture.global[0xec] = 0x04;
            fixture.global[0xba] = (uint8_t)(wings ? 0x80 : 0);
            CHECK(event_enter(&fixture, KEEPERS_DOME_HANGAR, 12 * 16 + 8, 8 * 16 + 15, 0));
            settle(30, 0);
            CHECK(!fixture.fault);
            CHECK(((fixture.global[0xec] & 0x04) != 0) == !wings);
            CHECK(event_enter(&fixture, KEEPERS_DOME_ROOM, 20 * 16 + 8, 11 * 16 + 15, 0));
            settle(30, 0);
            CHECK(!fixture.fault);
            CHECK(fixture.global[0xec] & 0x04);
            CHECK(fixture.actors[BELTHASAR_TERMINAL].visible);
        }
    }
    {
        /* Mother's allowance (script 323, body 042D): the jingle that follows
           the gift is handed over once while its notice is up, never for
           the words before it, and the script does not play it again. */
        enum { CRONOS_HOUSE = 1, ALLOWANCE = 0x42D, JINGLE = 0xB0, HELD_FRAMES = 4 };

        const uint8_t *jingle;
        unsigned frame, i, early = 0, played = 0, repeated = 0, scripted = 0;
        uint32_t gold;
        event_init(&fixture);
        CHECK(event_enter(&fixture, CRONOS_HOUSE, 8 * 16 + 8, 8 * 16 + 15, 0));
        settle(30, 0);
        gold = event_gold(&fixture);
        fixture.threads[0].pc = ALLOWANCE;
        fixture.threads[0].active = 1;
        fixture.threads[0].text_latch = 0;
        for (frame = 0; frame < 400 && !fixture.fault && event_gold(&fixture) == gold; frame++) {
            unsigned notice = fixture.dialogue_active && event_dialogue_is_notice(&fixture);
            jingle = event_notice_sound(&fixture);
            early += jingle && !notice;
            repeated += jingle && played;
            if (jingle) {
                CHECK(*jingle == JINGLE);
                played = 1;
            }
            event_tick(&fixture, (uint16_t)(frame % 8 == 0 ? 1 : 0));
        }
        CHECK(played && !early && !repeated);
        CHECK(event_gold(&fixture) == gold + 200);
        for (frame = 0; frame < HELD_FRAMES; frame++) {
            fixture.effect_count = 0;
            event_tick(&fixture, 0);
            for (i = 0; i < fixture.effect_count; i++) {
                scripted +=
                    fixture.effects[i].opcode == 0xE8 && fixture.effects[i].args[0] == JINGLE;
            }
        }
        CHECK(!scripted && !fixture.notice_sound_pc && !fixture.fault);
    }
    {
        /* Truce Inn 1000 A.D.: before story A5 the family box (object 17)
           says it is sealed, then EE waits for song 2E. Only that message
           is held for the sound; the spoken one before it is not. */
        enum { TRUCE_INN = 12, FAMILY_BOX = 17, BOX_SPEECH = 0xD2, BOX_SEALED = 0xD5 };

        unsigned frame, spoken_held = 0, sealed_held = 0, sealed_seen = 0;
        event_init(&fixture);
        CHECK(event_enter(&fixture, TRUCE_INN, 8 * 16 + 8, 8 * 16 + 15, 0));
        settle(30, 0);
        fixture.audio_ports[1] = 1;
        CHECK(!fixture.fault && event_activate(&fixture, FAMILY_BOX));
        for (frame = 0; frame < 600 && !fixture.fault; frame++) {
            if (fixture.dialogue_active && fixture.dialogue_index == BOX_SPEECH) {
                spoken_held |= (unsigned)event_dialogue_waits_sound(&fixture);
            }
            if (fixture.dialogue_active && fixture.dialogue_index == BOX_SEALED) {
                sealed_seen = 1;
                sealed_held |= (unsigned)event_dialogue_waits_sound(&fixture);
            }
            event_tick(&fixture, (uint16_t)(frame % 8 == 0 ? 1 : 0));
        }
        CHECK(!fixture.fault);
        CHECK(sealed_seen);
        CHECK(sealed_held);
        CHECK(!spoken_held);
        fixture.audio_ports[1] = 0;
    }
    {
        static const uint16_t functions[16] = {0};
        static const uint8_t code[] = {0, 0xf4, 1, 0xdc, 0x20, 0x97, 7, 9, 0xb2, 0xf4, 0, 0xb2};
        EventProgram micro = {0xffff, 0xffff, sizeof(code), 1, functions, code};
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 1;
        fixture.actors[0].cadence = 1;
        fixture.threads[0].pc = 1;
        fixture.threads[0].active = 1;
        fixture.system[0x1d4e] = 0xf0;
        fixture.system[0x1d4f] = 0x10;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.system[0x1bc] == 1 && fixture.system[0x1d4e] == 0xf0);
        CHECK(fixture.system[0x10a] == 0x20 && fixture.system[0x10b] == 1);
        CHECK(fixture.system[0x10c] == 7 && fixture.system[0x10d] == 9 &&
              fixture.system[0x10e] == 0x8b);
        CHECK(!fixture.pending_transition);
        fixture.threads[0].pc = 9;
        event_tick(&fixture, 0);
        CHECK(!fixture.system[0x1bc] && !fixture.system[0x1d4e] && !fixture.system[0x1d4f]);
    }
    {
        static const uint16_t functions[16] = {0};
        static const uint8_t code[] = {0, 0xc8, 0, 0xb2, 0xc8, 0x41, 0xb2};
        EventProgram micro = {0xffff, 0xffff, sizeof(code), 1, functions, code};
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 1;
        fixture.actors[0].cadence = 1;
        fixture.threads[0].pc = 1;
        fixture.threads[0].active = 1;
        event_tick(&fixture, 0);
        CHECK(fixture.special_active == 4 && fixture.threads[0].pc == 1);
        event_tick(&fixture, 0);
        CHECK(fixture.special_active == 4 && fixture.threads[0].pc == 1);
        event_special_close(&fixture);
        event_tick(&fixture, 0);
        CHECK(!fixture.special_active && fixture.threads[0].pc == 3);
        fixture.threads[0].pc = 4;
        event_tick(&fixture, 0);
        CHECK(fixture.special_active == 5 && fixture.threads[0].pc == 4);
        event_special_close(&fixture);
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.threads[0].pc == 6);
    }
    {
        static const uint16_t functions[16] = {0};
        uint8_t code[] = {0, 0xe0, 0xf2, 0x83, 0, 0, 0xb2};
        EventProgram micro = {0xffff, 0xffff, sizeof(code), 1, functions, code};
        unsigned variant;
        for (variant = 0xdd; variant <= 0xe1; variant++) {
            code[1] = (uint8_t)variant;
            event_init(&fixture);
            fixture.program = &micro;
            fixture.actor_count = 1;
            fixture.actors[0].cadence = 1;
            fixture.threads[0].pc = 1;
            fixture.threads[0].active = 1;
            event_tick(&fixture, 0);
            CHECK(!fixture.fault && fixture.transition_scene == 498 &&
                  fixture.transition_facing == 0x81);
            CHECK(fixture.transition_x == 0 && fixture.transition_y == 0);
        }
        code[1] = 0xe2;
        code[2] = 1;
        code[3] = 2;
        code[4] = 3;
        code[5] = 4;
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 1;
        fixture.local[2] = 0xf2;
        fixture.local[3] = 1;
        fixture.local[4] = 18;
        fixture.local[6] = 35;
        fixture.local[8] = 0x8d;
        fixture.actors[0].cadence = 1;
        fixture.threads[0].pc = 1;
        fixture.threads[0].active = 1;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.pending_transition && fixture.transition_scene == 498);
        CHECK(fixture.transition_facing == 0x8d && fixture.transition_x == 136 &&
              fixture.transition_y == 272);
    }
    {
        static const uint16_t functions[48] = {0};
        static const uint8_t code[] = {0, 0xd6, 3, 0xb2};
        EventProgram micro = {0xffff, 0xffff, sizeof(code), 3, functions, code};
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 3;
        fixture.system[0x2981] = 3;
        fixture.system[0x2982] = 2;
        fixture.system[0x2983] = 4;
        fixture.party_actors[0] = 0;
        fixture.party_actors[1] = 1;
        fixture.party_actors[2] = 2;
        fixture.actors[1].sprite = 3;
        fixture.system[0x1102] = 1;
        fixture.system[0x199] = 2;
        fixture.actors[0].cadence = 1;
        fixture.threads[0].pc = 1;
        fixture.threads[0].active = 1;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.threads[0].pc == 3 && fixture.system[0x1102] == 3);
        CHECK(fixture.system[0x2981] == 0x80 && fixture.party_actors[1] == 0x80 &&
              fixture.system[0x199] == 0x80);
        CHECK(fixture.system[0x2982] == 2 && fixture.party_actors[2] == 2 &&
              fixture.system[0x2983] == 4);
    }
    /* Wipe services park on the original opcode through completion. */
    {
        static const uint16_t functions[16] = {0};
        static const uint8_t code[] = {0, 0xff, 0x93, 0xb2, 0xff, 0x94, 0xb2};
        EventProgram micro = {0xffff, 0xffff, sizeof(code), 1, functions, code};
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 1;
        fixture.actors[0].cadence = 1;
        fixture.threads[0].pc = 1;
        fixture.threads[0].active = 1;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.threads[0].pc == 1 && fixture.system[0x139] == 3);
        CHECK(fixture.system[0x350] == 2 && fixture.system[0x13c] == 1);
        event_tick(&fixture, 0);
        CHECK(fixture.threads[0].pc == 1);
        fixture.system[0x350] = 0;
        fixture.system[0x128] = 0x80;
        event_tick(&fixture, 0);
        CHECK(fixture.threads[0].pc == 3 && !fixture.system[0x139] && !fixture.system[0x128]);
        fixture.threads[0].pc = 4;
        event_tick(&fixture, 0);
        CHECK(fixture.system[0x350] == 1 && fixture.system[0x13c] == 3);
        fixture.system[0x350] = 0;
        event_tick(&fixture, 0);
        CHECK(fixture.threads[0].pc == 6 && !fixture.system[0x119]);
    }
    {
        /* Pause marker stays on the page; 09 and 03 00 need no press. */
        event_init(&fixture);
        fixture.dialogue_active = 1;
        fixture.dialogue_offset = 0;
        fixture.dialogue_source = "\013x\003BCy\004";
        CHECK(event_dialogue_auto(&fixture));
        event_dialogue_advance(&fixture);
        CHECK(!strcmp(fixture.dialogue_text, "x\003BCy") && fixture.dialogue_active);
        CHECK(event_dialogue_auto(&fixture));
        event_dialogue_advance(&fixture);
        CHECK(!fixture.dialogue_active && !event_dialogue_auto(&fixture));
        fixture.dialogue_active = 1;
        fixture.dialogue_offset = 0;
        fixture.dialogue_source = "plain\f";
        CHECK(!event_dialogue_auto(&fixture));
        fixture.dialogue_active = 0;
    }
    {
        static const uint16_t functions[16] = {0};
        static const uint8_t selectors[] = {0x64, 0x84, 0xff};
        static const uint8_t sequences[] = {0x2a, 0x2d, 0x60, 0x63, 0x9b};
        uint8_t code[] = {0, 0xff, 0, 0xb2, 0, 0, 0, 0};
        EventProgram micro = {0xffff, 0xffff, sizeof(code), 1, functions, code};
        for (i = 0; i < sizeof(selectors); i++) {
            code[2] = selectors[i];
            event_init(&fixture);
            fixture.program = &micro;
            fixture.actor_count = 1;
            fixture.actors[0].cadence = 1;
            fixture.threads[0].pc = 1;
            fixture.threads[0].active = 1;
            event_tick(&fixture, 0);
            CHECK(fixture.fault && fixture.fault_opcode == 0xff && fixture.fault_pc == 1 &&
                  fixture.player_locked);
            CHECK(fixture.system[0x1df] == selectors[i] && !fixture.effect_count &&
                  !fixture.pending_transition);
        }
        for (i = 0; i < sizeof(sequences); i++) {
            code[2] = sequences[i];
            event_init(&fixture);
            fixture.program = &micro;
            fixture.actor_count = 1;
            fixture.actors[0].cadence = 1;
            fixture.threads[0].pc = 1;
            fixture.threads[0].active = 1;
            event_tick(&fixture, 0);
            CHECK(!fixture.fault && fixture.special_active == 9 &&
                  fixture.special_arg == sequences[i]);
        }
        code[2] = 2;
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 1;
        fixture.actors[0].cadence = 1;
        fixture.threads[0].pc = 1;
        fixture.threads[0].active = 1;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.special_active == 6 && fixture.special_arg == 2 &&
              fixture.threads[0].pc == 1);
        event_tick(&fixture, 1);
        CHECK(fixture.special_active == 6 && fixture.threads[0].pc == 1);
        code[2] = 0x9d;
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 1;
        fixture.actors[0].cadence = 1;
        fixture.threads[0].pc = 1;
        fixture.threads[0].active = 1;
        fixture.system[0x154] = 0xa7;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.system[0x154] == 0xa5 && fixture.threads[0].pc == 3);
        code[2] = 0x9f;
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 1;
        fixture.actors[0].cadence = 1;
        fixture.threads[0].pc = 1;
        fixture.threads[0].active = 1;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.threads[0].pc == 3 && save_new_game_plus_unlocked());
    }
    {
        static const uint16_t functions[16] = {0};
        static const uint8_t code[] = {0, 0xdb, 0xb2, 0};
        EventProgram micro = {0xffff, 0xffff, sizeof(code), 1, functions, code};
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 1;
        fixture.actors[0].cadence = 1;
        fixture.threads[0].pc = 1;
        fixture.threads[0].active = 1;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.threads[0].pc == 2);
    }
    {
        const CtOpeningScene *black = world_find_scene(433);
        CHECK(black && black->width == 1024 && black->height == 1024 && !black->pixels &&
              !black->layers[0].tiles);
        event_init(&fixture);
        CHECK(event_enter(&fixture, 433, 8, 16, 0));
        for (i = 0; i < 64 && !fixture.fault && fixture.special_active != 6; i++) {
            event_tick(&fixture, 0);
        }
        CHECK(!fixture.fault && fixture.special_active == 6 && fixture.special_arg == 2);
        CHECK(fixture.global[0x62] == 1 && fixture.player_actor >= fixture.actor_count);
    }
    {
        static const uint16_t functions[32] = {0};
        static const uint8_t code[] = {0, 0x81, 0, 0x33, 0, 0xb2, 0x81, 2, 0x33, 8, 0xb2};
        EventProgram micro = {0xffff, 0xffff, sizeof(code), 2, functions, code};
        unsigned row, other;
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 2;
        for (i = 0; i < 2; i++) {
            fixture.actors[i].cadence = 1;
            fixture.threads[i].pc = (uint16_t)(i ? 6 : 1);
            fixture.threads[i].active = 1;
        }
        event_tick(&fixture, 0);
        row = fixture.actors[0].palette;
        other = fixture.actors[1].palette;
        CHECK(!fixture.fault && row < fixture.palette_count && row == other);
        CHECK((fixture.system[0x154] & 0x80) && !fixture.system[0xf81] && !fixture.system[0xf83]);
        CHECK(fixture.palettes[row].group == 0x10);
        for (i = 1; i <= 12; i++) {
            CHECK(fixture.palettes[row].colors[i] ==
                  ct_gba_sprites[ct_opening_sprite_indices[2]].palette[i]);
        }
        CHECK(fixture.threads[0].pc == 5 && fixture.threads[1].pc == 10);
    }
    {
        static const uint16_t functions[32] = {0};
        static const uint8_t code[] = {0,    0x98, 2, 3,    0xb2, 0x99, 2,    3,    0xb2, 0x9e, 2,
                                       0xb2, 0x9f, 2, 0xb2, 0x8f, 2,    0xb2, 0x94, 2,    0xb2};
        EventProgram micro = {0xffff, 0xffff, sizeof(code), 2, functions, code};
        unsigned variant, tick;
        for (variant = 0; variant < 2; variant++) {
            event_init(&fixture);
            fixture.program = &micro;
            fixture.actor_count = 2;
            fixture.party_actors[1] = 1;
            fixture.actors[0].cadence = 1;
            fixture.actors[0].move_speed = 16;
            fixture.actors[0].fixed_x = 0x280;
            fixture.actors[0].fixed_y = 0x2ff;
            fixture.actors[1].fixed_x = 0xc80;
            fixture.actors[1].fixed_y = 0x2ff;
            fixture.threads[0].pc = (uint16_t)(variant ? 5 : 1);
            fixture.threads[0].active = 1;
            for (tick = 0; tick < 3; tick++) {
                event_tick(&fixture, 0);
                CHECK(fixture.threads[0].pc == (variant ? 5 : 1));
            }
            event_tick(&fixture, 0);
            CHECK(!fixture.fault && fixture.threads[0].pc == (variant ? 8 : 4));
            /* Original F840 cardinal magnitude127: speed16 ->7 units. */
            CHECK(fixture.actors[0].fixed_x == 0x295 && !fixture.actors[0].moving);
        }
        for (variant = 0; variant < 2; variant++) {
            event_init(&fixture);
            fixture.program = &micro;
            fixture.actor_count = 2;
            fixture.party_actors[1] = 1;
            fixture.actors[0].cadence = 1;
            fixture.actors[0].move_speed = 16;
            fixture.actors[0].fixed_x = 0x280;
            fixture.actors[0].fixed_y = 0x2ff;
            fixture.actors[1].fixed_x = 0xc80;
            fixture.actors[1].fixed_y = 0x2ff;
            fixture.actors[0].facing = 0;
            fixture.actors[0].animation_mode = 3;
            fixture.actors[0].animation = 0x49;
            fixture.threads[0].pc = (uint16_t)(variant ? 12 : 9);
            fixture.threads[0].active = 1;
            event_tick(&fixture, 0);
            CHECK(!fixture.fault && fixture.actors[0].fixed_x == 0x287);
            CHECK(!fixture.actors[0].facing && fixture.actors[0].animation_mode == 3 &&
                  fixture.actors[0].animation == 0x49);
        }
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 2;
        fixture.party_actors[1] = 1;
        fixture.actors[0].cadence = 1;
        fixture.actors[0].fixed_x = 0x280;
        fixture.actors[0].fixed_y = 0x2ff;
        fixture.system[0x1801] = fixture.system[0x1881] = 2;
        fixture.actors[1].fixed_x = 0xc80;
        fixture.actors[1].fixed_y = 0x2ff;
        fixture.threads[0].pc = 15;
        fixture.threads[0].active = 1;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.threads[0].pc == 17 && fixture.actors[0].fixed_x == 0x280);
        fixture.actors[0].fixed_x = 0xff80;
        fixture.actors[1].fixed_x = 0x80;
        fixture.threads[0].pc = 18;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.threads[0].pc == 20 && !fixture.actors[0].moving);
    }
    {
        unsigned gold;
        event_init(&fixture);
        gold = event_gold(&fixture);
        event_treasure_award(&fixture, 0x8032, 0);
        CHECK(event_gold(&fixture) == gold + 100 && fixture.dialogue_active &&
              fixture.system[0x12a] == 1);
        CHECK(contains(fixture.dialogue_text, "100"));
        event_dialogue_advance(&fixture);
        CHECK(!fixture.dialogue_active);
        event_treasure_award(&fixture, 0xbd, 0);
        CHECK(event_item_count(&fixture, 0xbd) == 1 && fixture.system[0x12a] == 0);
        CHECK(contains(fixture.dialogue_text, "Got 1 Potion!"));
        event_dialogue_advance(&fixture);
        event_treasure_award(&fixture, 0x97, 0);
        /* The accessory icon (shop code 0x29) leads the bare name. */
        CHECK(contains(fixture.dialogue_text, "Got 1 \x89"
                                              "Power Glove!"));
        CHECK(!contains(fixture.dialogue_text, "<RING>"));
        event_dialogue_advance(&fixture);
        event_treasure_award(&fixture, 0xbd, 1);
        CHECK(event_item_count(&fixture, 0xbd) == 1 && contains(fixture.dialogue_text, "Empty"));
    }
    {
        /* Numeric substitution and an item name share exactly one explicit
           separator, regardless of the number of digits. */
        static const unsigned values[] = {0, 1, 9, 10, 99, 100, 999, 65535, 9999999};
        static const char *const expected[] = {
            "Got 0 Potion!",   "Got 1 Potion!",     "Got 9 Potion!",
            "Got 10 Potion!",  "Got 99 Potion!",    "Got 100 Potion!",
            "Got 999 Potion!", "Got 65535 Potion!", "Got 9999999 Potion!"};
        unsigned i;
        for (i = 0; i < sizeof(values) / sizeof(values[0]); i++) {
            event_init(&fixture);
            fixture.dialogue_active = 1;
            fixture.dialogue_source = "\fGot \001\017 \001\037!";
            fixture.dialogue_offset = 0;
            fixture.system[0x200] = (uint8_t)values[i];
            fixture.system[0x201] = (uint8_t)(values[i] >> 8);
            fixture.system[0x202] = (uint8_t)(values[i] >> 16);
            fixture.local[0] = 0xbd;
            event_dialogue_advance(&fixture);
            CHECK(contains(fixture.dialogue_text, expected[i]));
        }
    }
    {
        event_init(&fixture);
        fixture.dialogue_active = 1;
        fixture.dialogue_source = "\f\001\015 \001\015\f\001\015 \001\015";
        fixture.system[0x200] = 59;
        fixture.system[0x201] = 17;
        fixture.system[0x202] = 8;
        fixture.system[0x203] = 42;
        event_dialogue_advance(&fixture);
        CHECK(!strcmp(fixture.dialogue_text, "59 17"));
        event_dialogue_advance(&fixture);
        CHECK(!strcmp(fixture.dialogue_text, "8 42"));
    }
    /* Cathedral save-point input reads the source's filtered A byte;
       the modal service parks the object until its file picker closes. */
    {
        static const uint16_t functions[16] = {0};
        static const uint8_t code[] = {0, 0x31, 4, 0xC8, 0x40, 0xB2, 0x11, 6};
        EventProgram micro = {0xffff, 0xffff, sizeof(code), 1, functions, code};
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 1;
        fixture.actors[0].cadence = 1;
        fixture.threads[0].pc = 1;
        fixture.threads[0].active = 1;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && !fixture.special_active);
        event_tick(&fixture, 1);
        CHECK(!fixture.fault && fixture.special_active == 3);
        CHECK(fixture.special_arg == 0x40 && fixture.threads[0].pc == 3);
        event_tick(&fixture, 0);
        CHECK(fixture.threads[0].pc == 3);
        event_special_close(&fixture);
        event_tick(&fixture, 0);
        CHECK(!fixture.special_active && !fixture.fault && fixture.threads[0].pc == 5);
    }
    {
        static const uint16_t functions[16] = {0};
        static const uint8_t code[] = {0, 0xE7, 0, 2, 0xB2};
        EventProgram micro = {0xffff, 0xffff, sizeof(code), 1, functions, code};
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 1;
        fixture.actors[0].cadence = 1;
        fixture.threads[0].pc = 1;
        fixture.threads[0].active = 1;
        event_tick(&fixture, 0);
        CHECK(fixture.threads[0].pc == 1 && fixture.system[0x1d00] == 1 && !fixture.system[0x11f]);
        CHECK(fixture.system[0x1d02] == 0 && fixture.system[0x1d03] == 4 &&
              fixture.effect_count == 1);
        event_tick(&fixture, 0);
        CHECK(fixture.threads[0].pc == 1 && !fixture.effect_count);
        fixture.system[0x1d00] = 2;
        event_tick(&fixture, 0);
        CHECK(fixture.threads[0].pc == 4 && !fixture.system[0x1d00]);
    }
    /* The source AC/show/hide handlers advance but yield. Keep a visible
       held pose for one real visit before the following animation command. */
    {
        static const uint16_t functions[32] = {0};
        static const uint8_t code[] = {0, 0xAC, 0x49, 0xAA, 1, 0xB2, 0x90, 0x91, 0xB2};
        EventProgram micro = {0xffff, 0xffff, sizeof(code), 2, functions, code};
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 2;
        fixture.actors[1].cadence = 1;
        fixture.actors[1].sprite = 1;
        fixture.threads[1].pc = 1;
        fixture.threads[1].active = 1;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.threads[1].pc == 3);
        CHECK(fixture.actors[1].animation_mode == 3 && fixture.actors[1].animation == 0x49);
        event_tick(&fixture, 0);
        CHECK(fixture.threads[1].pc == 5 && fixture.actors[1].animation_mode == 1);
        fixture.threads[1].pc = 6;
        fixture.actors[1].visible = 0;
        event_tick(&fixture, 0);
        CHECK(fixture.threads[1].pc == 7 && fixture.actors[1].visible);
        event_tick(&fixture, 0);
        CHECK(fixture.threads[1].pc == 8 && !fixture.actors[1].visible);
    }
    /* A higher-priority cutscene call cancels the previous movement ticket.
       The old ten-frame vector must not run underneath the new function. */
    {
        static const uint16_t functions[32] = {[16 + 1] = 4};
        static const uint8_t code[] = {0, 0x02, 2, 0x11, 0xB2};
        EventProgram micro = {0xffff, 0xffff, sizeof(code), 2, functions, code};
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 2;
        fixture.threads[0].pc = 1;
        fixture.threads[0].active = 1;
        fixture.actors[0].cadence = 1;
        fixture.threads[1].active = 1;
        fixture.threads[1].priority = 7;
        fixture.actors[1].moving = 2;
        fixture.actors[1].vector_frames = 10;
        fixture.actors[1].velocity_x = 16;
        fixture.system[0x1a82] = 1;
        fixture.system[0x1a03] = 10;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.threads[1].priority == 1);
        CHECK(!fixture.actors[1].moving && !fixture.actors[1].vector_frames);
        CHECK(!fixture.system[0x1a82] && !fixture.system[0x1a03]);
        {
            int32_t stopped = fixture.actors[1].fixed_x;
            event_tick(&fixture, 0);
            CHECK(fixture.actors[1].fixed_x == stopped);
        }
    }
    {
        /* C0/0097 accumulates edges until C0/6732..6784 consumes them.
           A short tap during a wait/cadence must reach the dancing script;
           one tap must not satisfy two successive checks of that button. */
        static const uint16_t functions[16] = {0};
        static const uint8_t code[] = {0, 0x3F, 5, 0x71, 0, 0xB2, 0xB2, 0xB2};
        static const uint16_t buttons[] = {1, 2, EVENT_KEY_X, EVENT_KEY_Y, 0x200, 0x100};
        static const uint8_t bits[] = {0x80, 8, 0x40, 4, 0x20, 0x10};
        uint8_t check_code[sizeof(code)];
        EventProgram micro = {0xFFFF, 0xFFFF, sizeof(code), 1, functions, check_code};
        unsigned b, j;
        for (b = 0; b < 6; b++) {
            for (j = 0; j < sizeof(code); j++) {
                check_code[j] = code[j];
            }
            check_code[1] = (uint8_t)(0x3F + b);
            event_init(&fixture);
            fixture.program = &micro;
            fixture.actor_count = 1;
            fixture.actors[0].cadence = 1;
            fixture.threads[0].active = 1;
            fixture.threads[0].pc = 1;
            fixture.threads[0].cadence_left = 2;
            event_tick(&fixture, buttons[b]);
            event_tick(&fixture, 0);
            CHECK(fixture.system[0x151] == bits[b] && !fixture.local[0]);
            event_tick(&fixture, 0);
            CHECK(!fixture.fault && fixture.local[0] == 1 && !fixture.system[0x151]);
            fixture.threads[0].pc = 1;
            event_tick(&fixture, 0);
            CHECK(fixture.local[0] == 1 && fixture.threads[0].pc == 7);
        }
        /* A source shoulder and the missing X/Y buttons are distinct. */
        event_tick(&fixture, EVENT_KEY_X | EVENT_KEY_Y | 0x300);
        CHECK(fixture.system[0xF2] == 0x74 && fixture.system[0x151] == 0x74);
        for (b = 0; b < 6; b++) {
            check_code[1] = (uint8_t)(0x34 + b);
            fixture.threads[0].pc = 1;
            event_tick(&fixture, buttons[b]);
            CHECK(!fixture.fault && fixture.local[0] == b + 2);
            /* Held tests never consume the edge latch. */
            CHECK(fixture.system[0x151] & bits[b]);
        }
    }
    {
        /* A choice opcode owns the whole string, but its line operands
           only describe the last original page. Both page-break kinds
           must leave earlier narrative pages free of the pointer. */
        event_init(&fixture);
        fixture.dialogue_active = fixture.dialogue_choice = 1;
        fixture.dialogue_source = "First\fSecond\vLast";
        fixture.choice_first = 1;
        fixture.choice_last = 2;
        fixture.choice_line = 1;
        fixture.dialogue_offset = 5;
        CHECK(!event_dialogue_choice_page(&fixture));
        event_dialogue_choose(&fixture, 1);
        CHECK(fixture.choice_line == 1);
        event_dialogue_choose(&fixture, -1);
        CHECK(fixture.choice_line == 1);
        fixture.dialogue_offset = 12;
        CHECK(!event_dialogue_choice_page(&fixture));
        fixture.dialogue_offset = 17;
        CHECK(event_dialogue_choice_page(&fixture));
        event_dialogue_choose(&fixture, -1);
        CHECK(fixture.choice_line == 2);
        event_dialogue_choose(&fixture, 1);
        CHECK(fixture.choice_line == 1);
        fixture.dialogue_choice = 0;
        CHECK(!event_dialogue_choice_page(&fixture));
        fixture.dialogue_choice = 1;
        fixture.dialogue_active = 0;
        CHECK(!event_dialogue_choice_page(&fixture));
    }
    {
        /* C0:595C runs object0 function1 to its 00 on entry. A counted wait
           (AD 02) yields at one pc before advancing; it is not a stall. */
        static const uint16_t scenes[] = {333, 361, 411, 414, 416, 418};
        for (i = 0; i < 6; i++) {
            event_init(&fixture);
            fixture.global[0] = 201;
            CHECK(event_enter(&fixture, scenes[i], 128, 463, 0));
            CHECK(!fixture.fault);
        }
    }
    {
        /* Source PC loader places the leader BEFORE followers copy its
           anchor. Scene transitions must not leave Marle at map origin. */
        static const uint16_t scenes[] = {5, 439, 6, 7};
        for (i = 0; i < 4; i++) {
            unsigned lead, follower;
            event_init(&fixture);
            fixture.global[0] = 8;
            fixture.system[0x2981] = 1;
            CHECK(event_enter(&fixture, scenes[i], 136, 176, 0));
            lead = fixture.party_actors[0];
            follower = fixture.party_actors[1];
            CHECK(lead < fixture.actor_count && follower < fixture.actor_count);
            CHECK(fixture.actors[follower].fixed_x == fixture.actors[lead].fixed_x);
            CHECK(fixture.actors[follower].fixed_y == fixture.actors[lead].fixed_y);
        }
    }
    {
        /* Actual fair script27: object26 invokes Crono's original bell
           oscillation, and awards one point only at distance21 or22. */
        unsigned pressed = 0;
        event_init(&fixture);
        fixture.global[0] = 8;
        CHECK(event_enter(&fixture, 5, 88, 592, 0));
        settle(60, 0);
        CHECK(event_activate(&fixture, 26));
        for (i = 0; i < 2400 && !fixture.fault; i++) {
            unsigned keys = 0;
            if (fixture.dialogue_active) {
                keys = i % 8 == 0 ? 1 : 0;
            } else {
                if (fixture.local[0x28] == 21) {
                    pressed = 1;
                }
                keys = pressed;
            }
            event_tick(&fixture, (uint16_t)keys);
            if (pressed && !fixture.player_locked) {
                break;
            }
        }
        event_test_trace[20] = fixture.threads[1].pc | ((uint32_t)fixture.local[0x28] << 16);
        CHECK(!fixture.fault && pressed && !fixture.player_locked);
        CHECK(fixture.local[0x36] == 1);
        /* The bell posts controller0's asynchronous point-cap commit
           before releasing the party. Let that original request run. */
        settle(16, 0);
        CHECK(fixture.global[0x52] == 1);
        CHECK(fixture.actors[fixture.player_actor].x >= 80 &&
              fixture.actors[fixture.player_actor].x <= 96);
    }
    {
        /* Original Leene's Bell lunch object28 heals all sheets once,
           removes itself and records the same trial flag as the SNES. */
        event_init(&fixture);
        fixture.global[0] = 8;
        fixture.system[0x2603] = 1;
        fixture.system[0x2604] = 0;
        fixture.system[0x2605] = 70;
        fixture.system[0x2606] = 0;
        fixture.system[0x2607] = 0;
        fixture.system[0x2609] = 8;
        CHECK(event_enter(&fixture, 439, 120, 272, 0));
        settle(60, 0);
        CHECK(event_activate(&fixture, 28));
        settle(300, 1);
        CHECK(!fixture.fault && !fixture.player_locked);
        CHECK((fixture.global[0x54] & 4) && !fixture.actors[28].visible);
        CHECK(fixture.system[0x2603] == 70 && fixture.system[0x2607] == 8);
    }
    {
        /* Original point exchange object30: ten points buy50G. The
           selected line is2, not a zero-based option index. */
        unsigned chosen = 0;
        event_init(&fixture);
        fixture.global[0] = 8;
        fixture.global[0x52] = 10;
        CHECK(event_enter(&fixture, 439, 328, 160, 0));
        settle(60, 0);
        CHECK(event_activate(&fixture, 30));
        for (i = 0; i < 600 && !fixture.fault; i++) {
            if (event_dialogue_choice_page(&fixture) && !chosen) {
                fixture.choice_line = 2;
                chosen = 1;
            }
            event_tick(&fixture, (uint16_t)(i % 8 == 0 ? 1 : 0));
            if (chosen && !fixture.dialogue_active && !fixture.threads[30].active) {
                break;
            }
        }
        CHECK(!fixture.fault && chosen && event_gold(&fixture) == 450);
        CHECK(!fixture.global[0x52]);
    }
    {
        /* Script74's soda challenge runs object27 at cadence2. Exercise
           both tap phases so a real edge between visits cannot disappear. */
        unsigned phase;
        for (phase = 0; phase < 2; phase++) {
            unsigned started = 0, finished = 0;
            event_init(&fixture);
            fixture.global[0] = 8;
            CHECK(event_enter(&fixture, 439, 680, 272, 2));
            settle(60, 0);
            CHECK(event_activate(&fixture, 27));
            for (i = 0; i < 5000 && !fixture.fault; i++) {
                unsigned keys;
                if (fixture.local[0x48]) {
                    started = 1;
                }
                keys = started ? (i + phase) % 2 == 0 : i % 8 == 0;
                event_tick(&fixture, (uint16_t)keys);
                if (started && !fixture.player_locked) {
                    finished = 1;
                    break;
                }
            }
            event_test_trace[21 + phase] =
                fixture.threads[27].pc | ((uint32_t)fixture.local[0x36] << 16);
            CHECK(!fixture.fault && started && finished);
            CHECK(fixture.system[0x200] >= 8 && fixture.global[0x52] == 5);
        }
    }
    {
        /* Scene7 dispatches source Y/R/L/X to the actual party animation
           functions. The virtual face buttons must remain distinct from
           the physical shoulders and reach both active party members. */
        static const uint16_t keys[] = {EVENT_KEY_Y, 0x100, 0x200, EVENT_KEY_X};
        static const uint8_t animations[] = {0x15, 9, 0x1A, 0x1B};
        unsigned b;
        for (b = 0; b < 4; b++) {
            unsigned seen = 0;
            event_init(&fixture);
            fixture.global[0] = 8;
            fixture.system[0x2981] = 1;
            CHECK(event_enter(&fixture, 7, 136, 208, 0));
            settle(30, 0);
            event_tick(&fixture, keys[b]);
            for (i = 0; i < 400 && !fixture.fault; i++) {
                unsigned lead = fixture.party_actors[0], follower = fixture.party_actors[1];
                if (lead < fixture.actor_count && follower < fixture.actor_count &&
                    fixture.actors[lead].animation == animations[b] &&
                    fixture.actors[lead].animation_mode == 2 &&
                    fixture.actors[follower].animation == animations[b] &&
                    fixture.actors[follower].animation_mode == 2) {
                    seen = 1;
                }
                event_tick(&fixture, 0);
            }
            CHECK(!fixture.fault && seen && !fixture.player_locked);
        }
        CHECK(fixture.system[0x110] == 1);
        fixture.system[0x111] = 0x80;
        fixture.system[0x150] = 0x82;
        fixture.system[0x151] = 0xF4;
        CHECK(event_enter(&fixture, 5, 392, 736, 0));
        CHECK(!fixture.system[0x110] && !fixture.system[0x111]);
        CHECK(!fixture.system[0x150] && !fixture.system[0x151]);
    }
    {
        /* Original script71's10-point Vicks/Wedge/Piette shuffle. Follow
           the requested identity through the real target scripts; first
           success gives the leader's Poyozo, repeat gives2oz cat food,
           and a wrong identity still costs the entry fee. */
        unsigned pass;
        event_init(&fixture);
        fixture.global[0] = 8;
        fixture.global[0x52] = 200;
        for (pass = 0; pass < 3; pass++) {
            unsigned selected = 0, points = 200 - pass * 10;
            CHECK(event_enter(&fixture, 434, 136, 176, 0));
            CHECK(tent_choose(0));
            for (i = 0; i < 10000 && !fixture.fault && !fixture.pending_transition; i++) {
                if (!selected && fixture.local[0x16] == 1 && !fixture.player_locked &&
                    !fixture.dialogue_active) {
                    unsigned identity = fixture.local[0x18];
                    if (pass == 2) {
                        identity = identity == 3 ? 1 : identity + 1;
                    }
                    selected = (unsigned)event_activate(&fixture, (uint8_t)(19 + identity));
                }
                event_tick(&fixture, (uint16_t)(i % 8 == 0 ? 1 : 0));
            }
            event_test_trace[23 + pass] =
                fixture.fault
                    ? 0x80000000u | ((uint32_t)fixture.fault_opcode << 16) | fixture.fault_pc
                    : fixture.threads[11].pc | ((uint32_t)fixture.local[0x16] << 16) |
                          ((uint32_t)fixture.local[0x18] << 24);
            CHECK(!fixture.fault && selected && fixture.pending_transition &&
                  fixture.transition_scene == 5);
            CHECK(fixture.global[0x52] == points - 10);
            CHECK((fixture.global[0x5D] & 1) != 0 && fixture.global[0x5F] == (pass ? 2 : 0));
        }
    }
    {
        /*40-point mimic challenge: all22 source stages, source-held
           R/L/A/Y answers, first Clone, repeat10oz, then a wrong answer. */
        static const uint16_t answers[] = {0x100, 0x200, 1, EVENT_KEY_Y};
        unsigned pass;
        event_init(&fixture);
        fixture.global[0] = 8;
        fixture.global[0x52] = 200;
        for (pass = 0; pass < 3; pass++) {
            unsigned prompts = 0, last_stage = 0, points = 200 - pass * 40;
            CHECK(event_enter(&fixture, 434, 136, 176, 0));
            CHECK(tent_choose(1));
            for (i = 0; i < 16000 && !fixture.fault && !fixture.pending_transition; i++) {
                unsigned keys = 0;
                if (fixture.dialogue_active) {
                    keys = i % 8 == 0 ? 1 : 0;
                } else if (fixture.local[0x22] == 0x80) {
                    unsigned expected = fixture.local[0x20] & 3;
                    keys = answers[pass == 2 ? (expected + 1) & 3 : expected];
                    if (last_stage != fixture.local[0x10]) {
                        last_stage = fixture.local[0x10];
                        prompts++;
                    }
                }
                event_tick(&fixture, (uint16_t)keys);
            }
            event_test_trace[26 + pass] =
                fixture.fault
                    ? 0x80000000u | ((uint32_t)fixture.fault_opcode << 16) | fixture.fault_pc
                    : fixture.threads[0].pc | ((uint32_t)fixture.local[0x10] << 16) |
                          ((uint32_t)prompts << 24);
            CHECK(!fixture.fault && fixture.pending_transition && fixture.transition_scene == 5);
            CHECK(prompts == (pass == 2 ? 1 : 22) && fixture.global[0x52] == points - 40);
            CHECK((fixture.global[0x5E] & 1) != 0 && fixture.global[0x5F] == (pass ? 10 : 0));
        }
    }
    {
        /*80-point monster game: activate the actual three throwing
           markers until each original monster returns to its cage. The
           first win gives a cat, the second25oz; source scripts own the
           hostage timer, knockbacks, cage mask, fee and both prizes. */
        unsigned pass;
        event_init(&fixture);
        fixture.global[0] = 8;
        fixture.global[0x52] = 200;
        fixture.system[0x2981] = 1;
        for (pass = 0; pass < 2; pass++) {
            unsigned launched = 0, points = 200 - pass * 80;
            CHECK(event_enter(&fixture, 434, 136, 176, 0));
            CHECK(tent_choose(2));
            for (i = 0; i < 24000 && !fixture.fault && !fixture.pending_transition; i++) {
                unsigned keys = 0, j;
                if (fixture.dialogue_active) {
                    keys = i % 8 == 0 ? 1 : 0;
                } else if (!fixture.player_locked && fixture.global[0x52] == points - 80) {
                    for (j = 0; j < 3; j++) {
                        if (event_activate(&fixture, (uint8_t)(12 + j))) {
                            ++launched;
                        }
                    }
                    /* Raise the hostage through the real blue-light
                       function after its counter can absorb the debit. */
                    if (fixture.actors[8].visible &&
                        (fixture.local[0x24] | ((unsigned)fixture.local[0x25] << 8)) >= 178) {
                        (void)event_activate(&fixture, 8);
                    }
                }
                event_tick(&fixture, (uint16_t)keys);
            }
            event_test_trace[29 + pass] =
                fixture.fault
                    ? 0x80000000u | ((uint32_t)fixture.fault_opcode << 16) | fixture.fault_pc
                    : fixture.threads[1].pc | ((uint32_t)fixture.local[0x32] << 16) |
                          ((uint32_t)fixture.local[0x24] << 24);
            CHECK(!fixture.fault && launched && fixture.pending_transition &&
                  fixture.transition_scene == 5);
            CHECK(fixture.global[0x52] == points - 80);
            CHECK((fixture.global[0x5D] & 0x80) && fixture.global[0x5F] == (pass ? 25 : 0));
        }
    }
    {
        /* Keep all three advancing monsters away from the flame line
           without caging them, wait for the real blue light to appear,
           then exercise its original party-slot1 fn8 rescue. The112
           ticket counter debit must be visible at the completion. */
        unsigned blue = 0, rescued = 0, previous = 0, debit = 0;
        event_init(&fixture);
        fixture.global[0] = 8;
        fixture.global[0x52] = 100;
        fixture.system[0x2981] = 1;
        CHECK(event_enter(&fixture, 434, 136, 176, 0));
        CHECK(tent_choose(2));
        for (i = 0; i < 12000 && !fixture.fault && !fixture.pending_transition && !rescued; i++) {
            unsigned keys = 0, j, current;
            current = fixture.local[0x24] | ((unsigned)fixture.local[0x25] << 8);
            if (blue && current < previous) {
                debit = previous - current;
                rescued = 1;
                break;
            }
            previous = current;
            if (fixture.dialogue_active) {
                keys = i % 8 == 0 ? 1 : 0;
            } else if (!fixture.player_locked && fixture.global[0x52] == 20) {
                for (j = 0; j < 3; j++) {
                    if (fixture.local[0x28 + j * 2] >= 7) {
                        (void)event_activate(&fixture, (uint8_t)(12 + j));
                    }
                }
                if (!blue && fixture.actors[8].visible) {
                    blue = (unsigned)event_activate(&fixture, 8);
                }
            }
            event_tick(&fixture, (uint16_t)keys);
        }
        /* The resumed counter loop can increment once within the same
           five-op visit that subtracts112, leaving a net debit111. */
        event_test_trace[31] =
            rescued ? 0x80000000u | debit
                    : fixture.threads[2].pc |
                          ((uint32_t)(fixture.local[0x24] | ((unsigned)fixture.local[0x25] << 8))
                           << 16);
        CHECK(!fixture.fault && !fixture.pending_transition && blue && rescued);
        CHECK((debit == 111 || debit == 112) && !fixture.actors[8].visible);
        CHECK(fixture.global[0x52] == 20 && !fixture.global[0x5D] && !fixture.global[0x5F]);
    }
    {
        /* Original fair race: observe a deterministic result, then run
           the same seeded field/button sequence with that racer selected.
           The choice cannot alter the independent race controller RNG.
           All runners must finish; claiming the correct guess pays20once. */
        unsigned pass, observed = 0;
        for (pass = 0; pass < 2; pass++) {
            unsigned guess = pass ? observed - 1 : 0, payout;
            event_init(&fixture);
            fixture.global[0] = 8;
            CHECK(event_enter(&fixture, 5, 512, 528, 0));
            CHECK(race_choose(guess));
            for (i = 0; i < 14000 && !fixture.fault && fixture.local[0x2C]; i++) {
                event_tick(&fixture, 0);
            }
            CHECK(!fixture.fault && i < 14000 && fixture.local[0x0C] >= 1 &&
                  fixture.local[0x0C] <= 4);
            if (!pass) {
                observed = fixture.local[0x0C];
            }
            payout = fixture.local[0x0C] == guess + 1;
            CHECK(fixture.local[0x32] == payout);
            if (pass) {
                CHECK(payout);
            }
            CHECK(event_activate(&fixture, 12));
            settle(300, 1);
            CHECK(!fixture.fault && fixture.global[0x52] == (payout ? 20 : 0) &&
                  !fixture.local[0x32]);
            CHECK(event_activate(&fixture, 12));
            settle(100, 1);
            CHECK(fixture.global[0x52] == (payout ? 20 : 0));
        }
    }
    {
        /* The real cat follows the moving leader; the girl accepts it
           only after controller0 samples its X beyond tile25hex. A
           second activation exercises the source frighten/runaway path. */
        unsigned pass;
        for (pass = 0; pass < 2; pass++) {
            event_init(&fixture);
            fixture.global[0] = 8;
            CHECK(event_enter(&fixture, 439, 184, 224, 0));
            settle(60, 0);
            CHECK(event_activate(&fixture, 13));
            settle(30, 0);
            CHECK(!fixture.fault && fixture.local[0x22] == 1 && fixture.actors[13].visible);
            if (pass) {
                CHECK(event_activate(&fixture, 13));
                settle(240, 0);
                CHECK(!fixture.fault && !fixture.local[0x22] && !fixture.actors[13].visible);
                CHECK(!(fixture.global[0x54] & 1));
            } else {
                for (i = 0; i < 228 && !fixture.fault; i++) {
                    event_move_player(&fixture, 2, 0, 3);
                    event_tick(&fixture, 0);
                }
                /* The source cat moves in cadence-limited bursts and
                   cannot keep up with a continuously running leader. */
                for (i = 0; i < 1200 && !fixture.fault && fixture.local[0x32] <= 0x25; i++) {
                    event_tick(&fixture, 0);
                }
                CHECK(!fixture.fault && i < 1200 && fixture.local[0x32] > 0x25);
                CHECK(event_activate(&fixture, 12));
                settle(300, 1);
                CHECK(!fixture.fault && (fixture.global[0x54] & 1) && !(fixture.global[0x54] & 2));
            }
        }
    }
    {
        /* The80-point game checks for a companion before charging, and
           all games reject insufficient credit without consuming points. */
        unsigned pass;
        for (pass = 0; pass < 4; pass++) {
            unsigned seen = 0;
            event_init(&fixture);
            fixture.global[0] = 8;
            fixture.global[0x52] = (uint8_t)(pass ? 0 : 200);
            if (pass) {
                fixture.system[0x2981] = 1;
            }
            CHECK(event_enter(&fixture, 434, 136, 176, 0));
            CHECK(tent_choose(pass ? pass - 1 : 2));
            for (i = 0; i < 1200 && !fixture.fault; i++) {
                if (fixture.dialogue_active && fixture.dialogue_index == (pass ? 0x42 : 0x41)) {
                    seen = 1;
                }
                event_tick(&fixture, (uint16_t)(i % 8 == 0 ? 1 : 0));
            }
            CHECK(!fixture.fault && seen && !fixture.pending_transition && !fixture.player_locked);
            CHECK(fixture.global[0x52] == (pass ? 0 : 200));
            CHECK(!fixture.global[0x5D] && !fixture.global[0x5E] && !fixture.global[0x5F]);
        }
    }
    {
        /* AC followed by an ordinary move releases the held assembly;
           explicit animation and non-animating vector moves retain it. */
        static const uint8_t code[] = {0xae, 0xac, 4, 0x89, 0x40, 0x96, 10, 8, 0xb2};
        static const uint16_t functions[16] = {0};
        static const EventProgram program = {1, 0, sizeof(code), 1, functions, code};
        EventActor *actor;
        event_init(&fixture);
        fixture.program = &program;
        fixture.actor_count = 1;
        actor = fixture.actors;
        actor->defined = actor->visible = actor->positioned = 1;
        actor->cadence = 1;
        actor->fixed_x = 8 * 256 + 128;
        actor->fixed_y = 8 * 256 + 255;
        fixture.threads[0].active = 1;
        fixture.threads[0].priority = 7;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && actor->animation_mode == 3 && actor->animation == 4);
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && actor->fixed_x > 8 * 256 + 128 && actor->animation_mode == 0 &&
              actor->animation == 1);
        for (i = 0; i < 100 && !fixture.fault && actor->animation; i++) {
            event_tick(&fixture, 0);
        }
        CHECK(!fixture.fault && !actor->moving && actor->animation == 0);
        actor->animation_mode = 1;
        actor->animation = 8;
        actor->fixed_x = 8 * 256 + 128;
        fixture.threads[0].pc = 5;
        event_tick(&fixture, 0);
        CHECK(actor->fixed_x > 8 * 256 + 128 && actor->animation == 8 &&
              actor->animation_mode == 1);
    }
    {
        /* The source92 vector selects walk while moving, then calls568B
           to return to idle. 9C/9D preserve the bell's held assembly. */
        static const uint16_t functions[16] = {0};
        static const uint8_t code[] = {0, 0x89, 0x20, 0x92, 0, 2, 0xB2};
        EventProgram micro = {0xFFFF, 0xFFFF, sizeof(code), 1, functions, code};
        EventActor *a;
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 1;
        fixture.threads[0].active = 1;
        fixture.threads[0].pc = 1;
        a = fixture.actors;
        a->cadence = 1;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && a->moving && a->animation == 1);
        event_tick(&fixture, 0);
        CHECK(!a->moving && a->animation == 1);
        event_tick(&fixture, 0);
        CHECK(!a->moving && !a->animation && !a->animation_mode);
        {
            static const uint8_t vector[] = {0, 0x9C, 0, 2, 0xB2};
            micro.body = vector;
            micro.size = sizeof(vector);
            fixture.threads[0].pc = 1;
            a->animation_mode = 3;
            a->animation = 4;
            a->animation_saved = 0xFF;
            event_tick(&fixture, 0);
            CHECK(a->moving && a->animation_mode == 3 && a->animation == 4);
            event_tick(&fixture, 0);
            event_tick(&fixture, 0);
            CHECK(!fixture.fault && !a->moving && a->animation_mode == 3 && a->animation == 4);
        }
    }
    {
        /* AB/B7's temporary $1781 action must return to retained $1680,
           not AC's visible $1301 assembly. FF returns to automatic idle;
           an explicit action6 remains a loop. Both source handlers agree. */
        static const uint16_t functions[16] = {0};
        static const uint8_t once[] = {0, 0xAB, 0x13, 0xB2};
        static const uint8_t repeat[] = {0, 0xB7, 0x13, 2, 0xB2};
        EventProgram micro = {0xffff, 0xffff, 0, 1, functions, 0};
        unsigned op, explicit_action, j;
        for (op = 0; op < 2; op++) {
            for (explicit_action = 0; explicit_action < 2; explicit_action++) {
                EventActor *a;
                event_init(&fixture);
                micro.body = op ? repeat : once;
                micro.size = (uint16_t)(op ? sizeof(repeat) : sizeof(once));
                fixture.program = &micro;
                fixture.actor_count = 1;
                fixture.threads[0].active = 1;
                fixture.threads[0].pc = 1;
                a = fixture.actors;
                a->sprite = 1;
                a->cadence = 1;
                a->animation_mode = 3;
                a->animation = 0x53;
                a->animation_saved = (uint8_t)(explicit_action ? 6 : 0xff);
                fixture.system[0x1680] = a->animation_saved;
                fixture.system[0x1780] = 3;
                event_tick(&fixture, 0);
                CHECK(!fixture.fault && a->animation_mode == 2 && a->animation == 0x13);
                CHECK(fixture.system[0x1680] == (explicit_action ? 6 : 0xff) &&
                      fixture.system[0x1781] == 0x13);
                for (j = 0; j < event_animation_ticks[1][0x13]; j++) {
                    event_tick(&fixture, 0);
                }
                CHECK(!fixture.fault && a->animation_mode == explicit_action &&
                      a->animation == (explicit_action ? 6 : 0));
                CHECK(fixture.system[0x1780] == explicit_action &&
                      fixture.system[0x1680] == (explicit_action ? 6 : 0));
            }
        }
    }
    {
        /* AC interrupting a finite action retains the original $1680 base,
           never the temporary action in $1781. */
        static const uint16_t functions[16] = {0};
        static const uint8_t code[] = {0, 0xac, 0x53, 0xb2};
        EventProgram micro = {0xffff, 0xffff, sizeof(code), 1, functions, code};
        unsigned base;
        for (base = 0; base < 2; base++) {
            EventActor *a;
            event_init(&fixture);
            fixture.program = &micro;
            fixture.actor_count = 1;
            fixture.threads[0].active = 1;
            fixture.threads[0].pc = 1;
            a = fixture.actors;
            a->sprite = 1;
            a->cadence = 1;
            a->animation_mode = 2;
            a->animation = 0x17;
            fixture.system[0x1680] = (uint8_t)(base ? 6 : 0xff);
            fixture.system[0x1780] = 2;
            event_tick(&fixture, 0);
            CHECK(!fixture.fault && a->animation_mode == 3 && a->animation == 0x53);
            CHECK(a->animation_saved == (base ? 6 : 0xff));
        }
    }
    {
        /* Isolated real Marle function2 handoff fixture: execute its AC53
           at023F, then its B7/95 segment at022D with automatic ownership.
           Normal story progression gates a second whole fn2 invocation;
           this checks the original instruction chain's VM ownership only. */
        unsigned j, member = 3;
        EventActor *a;
        event_init(&fixture);
        fixture.global[0] = 5;
        CHECK(event_enter(&fixture, 439, 392, 224, 0));
        /* Controller0's startup at0009 owns B8 FCBA00. Let it select
           the real dialogue table before isolating Marle's thread. */
        event_tick(&fixture, 0);
        CHECK(fixture.program->body[0x23f] == 0xAC && fixture.program->body[0x240] == 0x53);
        CHECK(fixture.program->body[0x22d] == 0xB7 && fixture.program->body[0x234] == 0x95);
        for (j = 0; j < fixture.actor_count; j++) {
            fixture.threads[j].active = 0;
        }
        a = fixture.actors + member;
        a->animation_mode = a->animation = 0;
        a->cadence = 1;
        a->moving = 0;
        a->vector_frames = 0;
        a->fixed_x = 424 * 16;
        a->fixed_y = 224 * 16 - 1;
        a->x = 424;
        a->y = 224;
        fixture.threads[member].active = 1;
        fixture.threads[member].pc = 0x23f;
        fixture.threads[member].cadence_left = 0;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && a->animation_mode == 3 && a->animation == 0x53 &&
              a->animation_saved == 0xff);
        while (fixture.dialogue_active) {
            event_dialogue_advance(&fixture);
        }
        fixture.threads[member].text_latch = 0;
        fixture.threads[member].pc = 0x22d;
        event_tick(&fixture, 0);
        CHECK(a->animation_mode == 2 && a->animation == 0x13 &&
              !fixture.threads[member].animation_base_mode);
        for (j = 0;
             j < event_animation_ticks[1][0x13] + 8u && (a->animation_mode || a->animation != 1);
             j++) {
            event_tick(&fixture, 0);
        }
        CHECK(!fixture.fault && a->fixed_x < 424 * 16 && a->animation == 1 && !a->animation_mode);
        for (j = 0; j < 8; j++) {
            event_tick(&fixture, 0);
        }
        CHECK(!fixture.fault && a->fixed_x < 424 * 16 && a->animation == 1 &&
              a->animation_tick >= 8);
    }
    {
        /* A zero-duration vector is not a one-frame step or a256-frame
           wrap. Both source integrators test the ticket BEFORE moving;
           the issuer yields once and finishes on its following visit. */
        static const uint16_t functions[16] = {0};
        static const uint8_t ops[] = {0x92, 0x9C, 0x9D};
        uint8_t code[] = {0, 0x92, 0, 0, 0xB2};
        EventProgram micro = {0xFFFF, 0xFFFF, sizeof(code), 1, functions, code};
        unsigned op, kind, duration;
        for (op = 0; op < 3; op++) {
            for (kind = 0; kind < 2; kind++) {
                for (duration = 0; duration < 2; duration++) {
                    EventActor *a;
                    event_init(&fixture);
                    fixture.program = &micro;
                    fixture.actor_count = 1;
                    fixture.threads[0].active = 1;
                    fixture.threads[0].pc = 1;
                    a = fixture.actors;
                    a->cadence = 1;
                    a->move_speed = 0x40;
                    a->fixed_x = 1600;
                    a->fixed_y = 1599;
                    fixture.system[0x1100] = (uint8_t)(kind ? 3 : 0);
                    code[1] = ops[op];
                    code[3] = (uint8_t)(op == 2 ? 1 : duration);
                    fixture.local[2] = (uint8_t)duration;
                    event_tick(&fixture, 0);
                    CHECK(!fixture.fault && fixture.threads[0].pc == 1 && !a->vector_frames &&
                          !a->moving);
                    CHECK(a->fixed_x == 1600 + (int)duration * 31 && a->fixed_y == 1599);
                    event_tick(&fixture, 0);
                    CHECK(!fixture.fault && !a->moving && fixture.threads[0].pc == 4);
                    CHECK(a->fixed_x == 1600 + (int)duration * 31 && a->fixed_y == 1599);
                }
            }
        }
    }
    {
        EventActor *a;
        event_init(&fixture);
        fixture.actor_count = 64;
        fixture.player_actor = 1;
        fixture.party_actors[0] = 1;
        fixture.party_actors[1] = 2;
        fixture.party_actors[2] = 3;
        a = fixture.actors + 63;
        a->defined = a->visible = a->positioned = a->solid = 1;
        fixture.system[0x0f00 + 126] = 0x80;
        a->fixed_x = 1600;
        a->fixed_y = 1599;
        CHECK(event_actor_contact(&fixture, 1600, 1599) == 63 && fixture.system[0x1eb] == 126);
        a->solid = 0;
        CHECK(event_actor_contact(&fixture, 1600, 1599) == 63); /* Contact still triggers. */
        a->solid = 1;
        a->visible = 0;
        CHECK(event_actor_contact(&fixture, 1600, 1599) == 0xff);
        a->visible = 1;
        a->dead = 1;
        CHECK(event_actor_contact(&fixture, 1600, 1599) == 0xff);
        a->dead = 0;
        a->positioned = 0;
        CHECK(event_actor_contact(&fixture, 1600, 1599) == 0xff);
        /* Source class7 coordinate triggers have no sprite definition;
           their active latch still accepts the projected contact probe. */
        a->positioned = 1;
        a->defined = 0;
        fixture.system[0x1100 + 126] = 7;
        CHECK(event_actor_contact(&fixture, 1600, 1599) == 63);
        a->defined = 1;
        fixture.system[0x1100 + 126] = 0x80;
        CHECK(event_actor_contact(&fixture, 1600, 1599) == 0xff);
        fixture.system[0x1100 + 126] = 3;
        fixture.system[0x0f00 + 126] = 0;
        CHECK(event_actor_contact(&fixture, 1600, 1599) == 0xff);
        fixture.system[0x0f00 + 126] = 0x80;
        CHECK(event_actor_contact(&fixture, 1600 + 222, 1599) == 63);
        CHECK(event_actor_contact(&fixture, 1600 + 223, 1599) == 0xff);
        CHECK(event_actor_contact(&fixture, 1600 - 224, 1599) == 63);
        CHECK(event_actor_contact(&fixture, 1600 - 225, 1599) == 0xff);
        CHECK(event_actor_contact(&fixture, 1600, 1599 - 223) == 63);
        CHECK(event_actor_contact(&fixture, 1600, 1599 - 224) == 0xff &&
              fixture.system[0x1eb] == 0x80);
        /* Third-party CPX changes Y's carry. X always borrows after the
           accepted Y comparison, regardless of the party's object order. */
        fixture.party_actors[2] = 0x80;
        CHECK(event_actor_contact(&fixture, 1600, 1599 - 224) == 63);
        CHECK(event_actor_contact(&fixture, 1600, 1599 - 225) == 0xff);
        CHECK(event_actor_contact(&fixture, 1600, 1599 + 222) == 63);
        CHECK(event_actor_contact(&fixture, 1600, 1599 + 223) == 0xff);
        fixture.party_actors[2] = 63;
        CHECK(event_actor_contact(&fixture, 1600, 1599) == 0xff);
        fixture.party_actors[2] = 3;
        fixture.player_actor = 63;
        CHECK(event_actor_contact(&fixture, 1600, 1599) == 0xff);
        fixture.player_actor = 1;
        a->priority = 0x81;
        CHECK(event_actor_contact(&fixture, 1600, 1599) == 63);
        fixture.actors[10] = *a;
        fixture.system[0x0f00 + 20] = 0x80;
        CHECK(event_actor_contact(&fixture, 1600, 1599) == 63);
        a->visible = 0;
        CHECK(event_actor_contact(&fixture, 1600, 1599) == 10);
        fixture.actors[10].visible = 0;
        fixture.actors[0] = fixture.actors[10];
        fixture.actors[0].visible = 1;
        CHECK(event_actor_contact(&fixture, 1600, 1599) ==
              0xff); /* Source controller0 is excluded. */
    }
    {
        /* C0/5846 fills03/00 before fn0; the party loader then clears its
           gate. Sprite solidity and the mover's own gate are separate. */
        event_init(&fixture);
        CHECK(event_enter(&fixture, 1, 104, 112, 2));
        CHECK(fixture.system[0x1c80 + fixture.player_actor * 2] == 0);
        CHECK(fixture.actors[fixture.player_actor].solid);
        CHECK(fixture.system[0x1c80 + 15 * 2] == 3);
        CHECK(fixture.actors[15].move_speed == 16);
    }
    {
        static const uint16_t functions[16] = {0};
        static const uint8_t code[] = {0, 0x89, 0x40, 0x92, 0, 4, 0xB2};
        EventProgram micro = {0xffff, 0xffff, sizeof(code), 1, functions, code};
        unsigned pass;
        for (pass = 0; pass < 3; pass++) {
            event_init(&fixture);
            fixture.program = &micro;
            fixture.actor_count = 1;
            fixture.player_actor = 0;
            fixture.actors[0].cadence = 1;
            fixture.threads[0].active = 1;
            fixture.threads[0].pc = 1;
            fixture.system[0x1c80] = pass ? 1 : 0;
            fixture.mover_blocked = test_mover_blocked;
            fixture.mover_context = 0;
            mover_checks = 0;
            mover_rule = pass;
            event_set_player(&fixture, 128, 128, 1);
            event_tick(&fixture, 0);
            CHECK(!fixture.fault);
            if (!pass) {
                CHECK(mover_checks == 0 && fixture.actors[0].velocity_x == 31 &&
                      !fixture.system[0x1f8]);
            } else {
                CHECK(mover_checks == 2 && fixture.system[0x1f8] == 1);
                /* FE00[1]=CA; speed40 -> +7,-30. The second failure
                   publishes0,0, and does not keep searching for a way. */
                CHECK(fixture.actors[0].velocity_x == (pass == 1 ? 7 : 0));
                CHECK(fixture.actors[0].velocity_y == (pass == 1 ? -30 : 0));
            }
            CHECK(fixture.actors[0].facing == 3); /* Map retry does not change facing. */
        }
        /* C0:31B1: touching a pushable object facing a free tile runs the
           push script at 7F:3780 on it, aimed at the next tile. */
        {
            static const uint16_t pushed_functions[32] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                                          0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0,
                                                          0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
            static const uint8_t pushed_code[] = {0, 0xB2};
            EventProgram pushed = {0xffff, 0xffff,           sizeof(pushed_code),
                                   2,      pushed_functions, pushed_code};
            unsigned rule;
            for (rule = 0; rule < 4; rule++) {
                event_init(&fixture);
                fixture.program = &pushed;
                fixture.actor_count = 2;
                fixture.player_actor = 0;
                fixture.threads[1].priority = 7;
                fixture.system[0x1b01 + 2] = rule == 3 ? 0 : 2;
                fixture.mover_blocked = test_mover_blocked;
                fixture.mover_context = 0;
                mover_checks = 0;
                mover_rule = rule == 1 ? 2 : 0;
                fixture.actors[1].fixed_x = (5 * 16 + 8) * 16;
                fixture.actors[1].fixed_y = (6 * 16 + 8) * 16;
                event_set_player(&fixture, 4 * 16 + 8, 6 * 16 + 8, rule == 2 ? 2 : 3);
                if (rule == 2) {
                    fixture.actors[1].fixed_x = 8 * 16;
                }
                CHECK(event_touch(&fixture, 1));
                if (rule) {
                    CHECK(fixture.threads[1].pc == 1 && fixture.threads[1].priority == 2);
                    CHECK(!(fixture.system[0x154] & 2));
                    continue;
                }
                CHECK(fixture.threads[1].pc == 0x177F && fixture.threads[1].builtin);
                CHECK(fixture.threads[1].returns[2] == 1);
                CHECK(fixture.threads[1].priority == 0 && (fixture.system[0x154] & 2));
                CHECK(fixture.party_code[128] == 0x96 && fixture.party_code[129] == 6 &&
                      fixture.party_code[130] == 6);
                CHECK(fixture.party_code[131] == 0xFF && fixture.party_code[132] == 0x9D &&
                      !fixture.party_code[133]);
            }
        }
        /* AC69 is the jump's velocity builder, which ignores map gates. */
        {
            static const uint8_t jump[] = {0, 0x7A, 0x0a, 0x08, 4, 0xB2};
            event_init(&fixture);
            micro.body = jump;
            micro.size = sizeof(jump);
            fixture.program = &micro;
            fixture.actor_count = 1;
            fixture.player_actor = 0;
            fixture.actors[0].cadence = 1;
            fixture.actors[0].move_speed = 0x40;
            fixture.threads[0].active = 1;
            fixture.threads[0].pc = 1;
            fixture.system[0x1c80] = 3;
            fixture.mover_blocked = test_mover_blocked;
            mover_checks = 0;
            mover_rule = 2;
            event_set_player(&fixture, 128, 128, 3);
            event_tick(&fixture, 0);
            CHECK(!fixture.fault && fixture.actors[0].moving == 3 && mover_checks == 0);
        }
    }
    {
        /* 5B95's directional16px boxes honor activation and0D's bit1.
           The negative arms EOR withoutINC, preserving their edge. */
        event_init(&fixture);
        fixture.actor_count = 4;
        fixture.system[0x1c84] = 2;
        fixture.system[0x0f04] = fixture.system[0x0f06] = 0x80;
        fixture.actors[2].fixed_x = fixture.actors[3].fixed_x = 1600;
        fixture.actors[2].fixed_y = 1599;
        fixture.actors[3].fixed_y = 1343;
        fixture.actors[3].solid = 1;
        CHECK(event_actor_mover_contact(&fixture, 2, 0));
        CHECK(!event_actor_mover_contact(&fixture, 2, 1));
        fixture.actors[3].fixed_y = 1342;
        CHECK(!event_actor_mover_contact(&fixture, 2, 0));
        fixture.actors[3].fixed_y = 1599;
        fixture.actors[3].fixed_x = 1855;
        CHECK(event_actor_mover_contact(&fixture, 2, 3));
        fixture.actors[3].fixed_x = 1856;
        CHECK(!event_actor_mover_contact(&fixture, 2, 3));
        fixture.actors[3].fixed_x = 1600;
        fixture.system[0x1c84] = 1;
        CHECK(!event_actor_mover_contact(&fixture, 2, 3));
        fixture.system[0x1c84] = 2;
        fixture.system[0x0f06] = 0;
        CHECK(!event_actor_mover_contact(&fixture, 2, 3));
        fixture.system[0x0f06] = 0x80;
        fixture.actors[3].solid = 0;
        CHECK(!event_actor_mover_contact(&fixture, 2, 3));
        {
            static const uint16_t functions[4 * 16] = {0};
            static const uint8_t code[] = {0, 0x96, 0x0a, 7, 0xB2};
            EventProgram micro = {0xffff, 0xffff, sizeof(code), 4, functions, code};
            fixture.program = &micro;
            fixture.player_actor = 2;
            fixture.actors[2].cadence = 1;
            fixture.actors[2].move_speed = 0x40;
            fixture.threads[2].pc = 1;
            fixture.threads[2].active = 1;
            fixture.actors[3].solid = 1;
            fixture.actors[3].fixed_x = 136 * 16;
            fixture.actors[3].fixed_y = 128 * 16 - 1;
            event_set_player(&fixture, 128, 128, 3);
            event_tick(&fixture, 0);
            CHECK(!fixture.fault && !fixture.actors[2].moving &&
                  fixture.actors[2].fixed_x == 128 * 16 + 12);
            CHECK(fixture.actors[2].velocity_x == 12 && fixture.actors[2].velocity_y == 29 &&
                  fixture.actors[2].facing == 1);
        }
    }
    {
        static const uint16_t functions[3 * 16] = {0};
        static const uint8_t code[] = {0xb2};
        EventProgram micro = {0xffff, 0xffff, sizeof(code), 3, functions, code};
        /* C0/AA07 scripted bursts deliberately cross other people. A generic
           NPC/NPC blocker would deadlock the opening's choreographed motion. */
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 3;
        fixture.player_actor = 0;
        for (i = 1; i < 3; i++) {
            EventActor *a = fixture.actors + i;
            a->defined = a->visible = a->solid = a->positioned = 1;
            a->fixed_x = (int32_t)(i == 1 ? 100 : 104) * 16;
            a->fixed_y = 1599;
            a->x = (int16_t)(a->fixed_x / 16);
            a->y = 100;
            fixture.system[0x1100 + i * 2] = 3;
        }
        fixture.actors[1].moving = 2;
        fixture.actors[1].cross = 0x80;
        fixture.actors[1].velocity_x = 16;
        fixture.actors[1].vector_frames = 8;
        for (i = 0; i < 8; i++) {
            event_tick(&fixture, 0);
        }
        CHECK(fixture.actors[1].x == 108 && fixture.actors[2].x == 104 && !fixture.fault);
    }
    {
        /* Guardia Forest really owns objects0..63. The ARM scheduler must
           dispatch bit63 independently of bit31 and clear both each tick. */
        static const uint16_t functions[64 * 16] = {0};
        static const uint8_t code[] = {0, 0xAF, 0xB2, 0xB0};
        EventProgram micro = {0xFFFF, 0xFFFF, sizeof(code), 64, functions, code};
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 64;
        fixture.actors[31].cadence = fixture.actors[63].cadence = 1;
        fixture.threads[31].active = fixture.threads[63].active = 1;
        fixture.threads[31].pc = fixture.threads[63].pc = 1;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.field_dispatch_mask[0] == 0x80000000u &&
              fixture.field_dispatch_mask[1] == 0x80000000u);
        CHECK(fixture.threads[31].pc == 2 && fixture.threads[63].pc == 2);
        event_tick(&fixture, 0);
        CHECK(!fixture.field_dispatch_mask[0] && !fixture.field_dispatch_mask[1]);
    }
    {
        /* C0/4D06's source arithmetic for Forest's jump: C0/AC69 takes the
           high byte of speed*sine (peak 127), so speed40 hex moves 31/16 px
           per tick and two horizontal tiles take 512/31 = 16 ticks, with
           gravity04 applied before displacement. The source does not snap
           to its target. */
        static const uint16_t functions[16] = {0};
        static const uint8_t code[] = {0, 0x7A, 0x1E, 0x10, 4, 0xB2};
        EventProgram micro = {0xFFFF, 116, sizeof(code), 1, functions, code};
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 1;
        fixture.player_actor = 0;
        fixture.actors[0].cadence = 1;
        fixture.actors[0].move_speed = 0x40;
        fixture.threads[0].active = 1;
        fixture.threads[0].pc = 1;
        event_set_player(&fixture, 0x1C * 16 + 8, 0x10 * 16 + 16, 2);
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.actors[0].moving == 3 &&
              fixture.actors[0].vector_frames == 15);
        CHECK(fixture.actors[0].velocity_x == 31 && fixture.actors[0].velocity_y == -28);
        CHECK(fixture.actors[0].fixed_x == 0x1C9F && fixture.actors[0].fixed_y == 0x10E3);
        event_tick(&fixture, 0);
        CHECK(fixture.actors[0].fixed_x == 0x1CBE && fixture.actors[0].fixed_y == 0x10CB);
        for (i = 1; i < 16; i++) {
            event_tick(&fixture, 0);
        }
        CHECK(!fixture.fault && !fixture.actors[0].moving && fixture.threads[0].pc == 5);
        CHECK(fixture.actors[0].fixed_x == 0x1E70 && fixture.actors[0].fixed_y == 0x111F);
        CHECK(!fixture.system[0x1A80] && !fixture.system[0x1B80]);
    }
    {
        /* Source flash completion follows the final intensity tick. F3
           yields even on completion; its following story write waits. */
        static const uint16_t functions[16] = {0};
        static const uint8_t code[] = {0, 0xF1, 0xE2, 1, 0xF3, 0x56, 7, 0x70, 0, 0xF1, 0, 0xB2};
        EventProgram micro = {0xFFFF, 0xFFFF, sizeof(code), 1, functions, code};
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 1;
        fixture.system[0xbdf] = 0x42;
        fixture.actors[0].cadence = 1;
        fixture.threads[0].active = 1;
        fixture.threads[0].pc = 1;
        event_tick(&fixture, 0);
        CHECK(fixture.threads[0].pc == 4 && fixture.system[0x121] == 0xE0);
        event_tick(&fixture, 0);
        CHECK(fixture.system[0x121] == 0xE0);
        event_tick(&fixture, 0);
        CHECK(fixture.system[0x121] == 0xE1);
        event_tick(&fixture, 0);
        event_tick(&fixture, 0);
        CHECK(fixture.system[0x121] == 0xE2 && (fixture.system[0x118] & 8) &&
              fixture.threads[0].pc == 4);
        event_tick(&fixture, 0);
        CHECK(!(fixture.system[0x118] & 8) && fixture.threads[0].pc == 5 && !fixture.global[0x70]);
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.global[0x70] == 7);
        CHECK(fixture.system[0x121] == 0xe0 && fixture.system[0x122] == 0xe0 &&
              fixture.system[0xbe0] == 0x42);
    }
    {
        /* The inn's shared scene271 uses E2's local WORD destination.
           Keep its ninth bit and use eight-pixel cells for world returns. */
        static const uint16_t functions[16] = {0};
        static const uint8_t code[] = {0, 0xE2, 0, 1, 2, 3, 0xB2};
        EventProgram micro = {0xFFFF, 0xFFFF, sizeof(code), 1, functions, code};
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 1;
        fixture.actors[0].cadence = 1;
        fixture.threads[0].active = 1;
        fixture.threads[0].pc = 1;
        fixture.local[0] = 0xF1;
        fixture.local[1] = 1;
        fixture.local[2] = 55;
        fixture.local[4] = 27;
        fixture.local[6] = 2;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.pending_transition && fixture.transition_scene == 497);
        CHECK(fixture.transition_x == 440 && fixture.transition_y == 216 &&
              fixture.transition_facing == 2);
    }
    {
        /* C2/8D1C recovery caps accessory-boosted HP at999. The MP
           service copies one byte, preserving the neighboring high byte. */
        static const uint16_t functions[16] = {0};
        static const uint8_t code[] = {0, 0xF8, 0xB2};
        EventProgram micro = {0xFFFF, 0xFFFF, sizeof(code), 1, functions, code};
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 1;
        fixture.actors[0].cadence = 1;
        fixture.threads[0].active = 1;
        fixture.threads[0].pc = 1;
        for (i = 0; i < 7; i++) {
            uint8_t *sheet = fixture.system + 0x2600 + i * 80;
            sheet[5] = 0x20;
            sheet[6] = 3;
            sheet[8] = 0xA5;
            sheet[9] = 15;
        }
        fixture.system[0x262A] = 0xA1;
        fixture.system[0x267A] = 0xA0;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.system[0x2603] == 0xE7 && fixture.system[0x2604] == 3);
        CHECK(fixture.system[0x2653] == 0xE7 && fixture.system[0x2654] == 3);
        CHECK(fixture.system[0x26A3] == 0x20 && fixture.system[0x26A4] == 3);
        CHECK(fixture.system[0x27E7] == 15 && fixture.system[0x27E8] == 0xA5);
    }
    {
        /* Script334's actual Blue Imp loads at PCs6B9/6DE/70B. Their
           operands select slots4/5/6, not the first available slots. */
        static const uint16_t functions[15 * 16] = {0};
        static const uint8_t code[] = {0, 0x83, 0x0C, 3,    0xB2, 0x83, 0x0C,
                                       4, 0xB2, 0x83, 0x0C, 5,    0xB2};
        static const uint16_t draw_slots[3] = {0x40, 0x48, 0x60};
        static const uint16_t battle_slots[3] = {0x80, 0xA0, 0xC0};
        EventProgram micro = {0xFFFF, 334, sizeof(code), 15, functions, code};
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 15;
        fixture.party_actors[0] = 3;
        for (i = 12; i < 15; i++) {
            fixture.actors[i].cadence = 1;
            fixture.threads[i].active = 1;
            fixture.threads[i].pc = (uint16_t)(1 + (i - 12) * 4);
            fixture.threads[i].priority = 7;
            fixture.threads[i].wait_object = 0xFF;
        }
        fixture.system[0x0B8C] = fixture.system[0x0B8D] = fixture.system[0x0B8E] = 0xFF;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault);
        for (i = 12; i < 15; i++) {
            unsigned at = i * 2, j = i - 12;
            CHECK(fixture.actors[i].sprite == 268 && fixture.actors[i].solid);
            CHECK(fixture.system[0x1100 + at] == 5 && fixture.system[0x1101 + at] == 0x0C);
            CHECK(fixture.system[0x1B01 + at] == 1 && fixture.system[0x0B8C + j] == at);
            CHECK((fixture.system[0x0D00 + at] | ((unsigned)fixture.system[0x0D01 + at] << 8)) ==
                  draw_slots[j]);
            CHECK((fixture.system[0x1700 + at] | ((unsigned)fixture.system[0x1701 + at] << 8)) ==
                  battle_slots[j]);
            CHECK(fixture.threads[i].pc == 4 + j * 4);
        }
        CHECK(fixture.actors[12].palette < fixture.palette_count);
        CHECK(fixture.actors[12].palette == fixture.actors[13].palette &&
              fixture.actors[13].palette == fixture.actors[14].palette);
        CHECK(fixture.party_actors[0] == 3 && !fixture.system[0x2980]);
    }
    {
        /* C0/4591 loads 82 NPCs as kind 4; C0/5614 then keeps a fast
           scripted mover on the walk action (Taban after the Telepod). */
        static const uint16_t functions[2 * 16] = {0};
        static const uint8_t code[] = {0,    0x82, 0x71, 0x8B, 4,    4,
                                       0x89, 0x30, 0x96, 0x10, 0x10, 0xB2};
        EventProgram micro = {0xFFFF, 8, sizeof(code), 2, functions, code};
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 2;
        fixture.actors[1].cadence = 1;
        fixture.threads[1].active = 1;
        fixture.threads[1].pc = 1;
        fixture.threads[1].priority = 7;
        fixture.threads[1].wait_object = 0xFF;
        for (i = 0; i < 6; i++) {
            event_tick(&fixture, 0);
        }
        CHECK(!fixture.fault && fixture.system[0x1102] == 4 && fixture.actors[1].sprite == 0x78);
        CHECK(fixture.actors[1].fixed_x > 0x480 && fixture.actors[1].fixed_y > 0x480);
        CHECK(fixture.system[0x1682] == 1 && fixture.actors[1].animation == 1);
    }
    {
        /* C0/47A1 increments the masked byte before indexing.127 becomes
          128, so both word high bytes and the0C08 claim must survive. */
        static const uint16_t functions[3 * 16] = {0};
        static const uint8_t operand[7] = {0, 1, 2, 0x7E, 0x7F, 0x80, 0xFF};
        static const uint16_t claim[7] = {0x0B89, 0x0B8A, 0x0B8B, 0x0C07, 0x0C08, 0x0B89, 0x0C08};
        static const uint16_t draw_slot[7] = {8, 0x20, 0x28, 0x7E8, 0x800, 8, 0x800};
        static const uint16_t battle_slot[7] = {0x20, 0x40, 0x60, 0xFE0, 0x1000, 0x20, 0x1000};
        uint8_t code[] = {0, 0x83, 0x0C, 0, 0xB2};
        EventProgram micro = {0xFFFF, 0xFFFF, sizeof(code), 3, functions, code};
        unsigned j;
        for (j = 0; j < 7; j++) {
            event_init(&fixture);
            code[3] = operand[j];
            fixture.program = &micro;
            fixture.actor_count = 3;
            fixture.actors[2].cadence = 1;
            fixture.threads[2].active = 1;
            fixture.threads[2].pc = 1;
            fixture.threads[2].priority = 7;
            fixture.threads[2].wait_object = 0xFF;
            fixture.system[claim[j]] = 0xAA;
            fixture.system[claim[j] - 1] = 0xBB;
            fixture.system[claim[j] + 1] = 0xCC;
            event_tick(&fixture, 0);
            CHECK(!fixture.fault && fixture.threads[2].pc == 4);
            CHECK(fixture.system[0x1104] == (j >= 5 ? 6 : 5) && fixture.system[0x1105] == 0x0C);
            CHECK(fixture.system[claim[j]] == 4 && fixture.system[claim[j] - 1] == 0xBB &&
                  fixture.system[claim[j] + 1] == 0xCC);
            CHECK((fixture.system[0x0D04] | ((unsigned)fixture.system[0x0D05] << 8)) ==
                  draw_slot[j]);
            CHECK((fixture.system[0x1704] | ((unsigned)fixture.system[0x1705] << 8)) ==
                  battle_slot[j]);
        }
    }
    {
        /* Source C0/3A83..3AB6 is a rendezvous, not a battle result. D8 must
           preserve its PC and later story writes until a real service acks.
           Its completion arm also yields, even though it advances by three. */
        static const uint16_t functions[16] = {0};
        static const uint8_t code[] = {0, 0xD8, 0x88, 0x10, 0x56, 0xA6, 0x46, 1, 0xB2};
        EventProgram micro = {0xFFFF, 0xFFFF, sizeof(code), 1, functions, code};
        unsigned j;
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 1;
        fixture.actors[0].cadence = 1;
        fixture.threads[0].active = 1;
        fixture.threads[0].pc = 1;
        fixture.threads[0].priority = 7;
        fixture.threads[0].wait_object = 0xFF;
        fixture.system[0x117] = 0xC0;
        fixture.system[0x118] = 0x84;
        fixture.system[0x2989] = 0x12;
        fixture.system[0x2A1F] = 0x34;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.threads[0].pc == 1);
        CHECK(fixture.system[0x2989] == 0x88 && fixture.system[0x2A1F] == 0x10);
        CHECK(fixture.system[0x117] == 0xE1 && fixture.system[0x118] == 0x84);
        CHECK(!fixture.system[0x11F] && fixture.player_locked);
        CHECK(!fixture.global[0x146] && !fixture.effect_count && !fixture.pending_transition);
        /* Waiting cannot complete the encounter or reissue its operands. */
        fixture.system[0x2989] = 0x5A;
        fixture.system[0x2A1F] = 0xC3;
        for (j = 0; j < 12; j++) {
            event_tick(&fixture, 0);
        }
        CHECK(!fixture.fault && fixture.threads[0].pc == 1);
        CHECK(fixture.system[0x2989] == 0x5A && fixture.system[0x2A1F] == 0xC3);
        CHECK(fixture.system[0x117] == 0xE1 && !fixture.global[0x146]);
        /* A premature ack cannot win while the request is outstanding. */
        fixture.system[0x118] |= 1;
        fixture.system[0x11F] = 0x40;
        event_tick(&fixture, 0);
        CHECK(fixture.threads[0].pc == 1 && fixture.system[0x118] == 0x85);
        CHECK(fixture.system[0x11F] == 0x40 && fixture.system[0x117] == 0xE1);
        /* A real service clears the request, then acknowledges completion.
           D8 clears no unrelated bits and does not itself unlock control. */
        fixture.system[0x117] &= (uint8_t)~1;
        fixture.system[0x11F] = 0;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.threads[0].pc == 4);
        CHECK(fixture.system[0x118] == 0x84 && fixture.system[0x117] == 0xE0);
        CHECK(fixture.system[0x2989] == 0x5A && fixture.system[0x2A1F] == 0xC3);
        CHECK(!fixture.system[0x11F] && fixture.player_locked && !fixture.global[0x146]);
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.global[0x146] == 0xA6 && fixture.threads[0].pc == 8);
        CHECK(!fixture.system[0x11F] && fixture.player_locked);
    }
    {
        /* C0:5545 (A6) returns CLC: a facing ends the visit, so the pose that
           follows it waits for the object's next visit. */
        static const uint16_t functions[16] = {0};
        static const uint8_t code[] = {0, 0xA6, 1, 0xAA, 0x0B, 0xA6, 2, 0xB2};
        EventProgram micro = {0xFFFF, 0xFFFF, sizeof(code), 1, functions, code};
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 1;
        fixture.actors[0].cadence = 1;
        fixture.actors[0].sprite = 0;
        fixture.actors[0].facing = 0;
        fixture.threads[0].active = 1;
        fixture.threads[0].pc = 1;
        fixture.threads[0].priority = 7;
        fixture.threads[0].wait_object = 0xFF;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.threads[0].pc == 3 && fixture.actors[0].facing == 1);
        CHECK(fixture.actors[0].animation != 0x0B);
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.threads[0].pc == 7 && fixture.actors[0].facing == 2);
        CHECK(fixture.actors[0].animation == 0x0B && fixture.actors[0].animation_mode == 1);
    }
    {
        /* 8E sets the priority at once and queues nothing: scene 80's
           initializers give 22 objects a priority before its object 0
           function 1 copies 14 tile rectangles in the same entry. */
        static const uint16_t functions[16] = {0};
        uint8_t code[2 + 2 * 40] = {0};
        EventProgram micro = {0xFFFF, 0xFFFF, sizeof(code), 1, functions, code};
        for (i = 0; i < 40; i++) {
            code[1 + i * 2] = 0x8E;
            code[2 + i * 2] = 0x01;
        }
        code[81] = 0xB2;
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 1;
        fixture.actors[0].cadence = 1;
        fixture.actors[0].sprite = 0;
        fixture.threads[0].active = 1;
        fixture.threads[0].pc = 1;
        fixture.threads[0].priority = 7;
        fixture.threads[0].wait_object = 0xFF;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && !fixture.effect_count && fixture.actors[0].priority == 1);
    }
    {
        /* Scene 36 object 0 has no sprite but seeds physical OBJ slot 0's
           Gate tail with88 8D 08 00 E4 4C 84 40 43 30 (body020C). */
        static const uint16_t functions[4 * 16] = {0};
        static const uint8_t code[] = {0,    0x81, 94,   0xB2, 0x81, 95,   0xB2,
                                       0x81, 87,   0xB2, 0x88, 0x8D, 8,    0,
                                       0xE4, 0x4C, 0x84, 0x40, 0x43, 0x30, 0xB2};
        EventProgram micro = {0xFFFF, 0xFFFF, sizeof(code), 4, functions, code};
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 4;
        for (i = 1; i < 4; ++i) {
            fixture.actors[i].cadence = 1;
            fixture.threads[i].active = 1;
            fixture.threads[i].pc = (uint16_t)(1 + (i - 1) * 3);
            fixture.threads[i].priority = 7;
            fixture.threads[i].wait_object = 0xFF;
        }
        event_tick(&fixture, 0);
        unsigned row = fixture.actors[1].palette;
        unsigned other = fixture.actors[3].palette;
        CHECK(row < fixture.palette_count && row == fixture.actors[2].palette);
        fixture.actors[0].cadence = 1;
        fixture.threads[0].active = 1;
        fixture.threads[0].pc = 10;
        fixture.threads[0].priority = 7;
        fixture.threads[0].wait_object = 0xFF;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.actors[0].palette == 0xFF);
        CHECK(fixture.palettes[row].colors[13] == 0x4CE4);
        CHECK(fixture.palettes[row].colors[14] == 0x4084);
        CHECK(fixture.palettes[row].colors[15] == 0x3043);
        for (i = 13; i < 16; ++i) {
            CHECK(fixture.palettes[other].colors[i] == fixture.palettes[other].source[i]);
        }
    }
    {
        /* Original C0/49F8 uploads thirty bytes for88 81 20 00. Both gate
           actors (sprites94/95, source palette180) must see all fifteen
           colors; an unrelated spectator and Crono must retain theirs. */
        static const uint16_t functions[4 * 16] = {0};
        uint8_t code[96] = {0, 0x81, 94, 0xB2, 0x81, 95, 0xB2, 0x81, 87, 0xB2, 0x57, 0xB2};
        EventProgram micro = {0xFFFF, 0xFFFF, sizeof(code), 4, functions, code};
        uint16_t before[16], left[16], tail[3];
        unsigned row, other, pc, j;
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 4;
        for (i = 0; i < 4; i++) {
            fixture.actors[i].cadence = 1;
            fixture.actors[i].palette = 0xFF;
            fixture.palette_refs[i] = 0xFF;
            fixture.threads[i].active = 1;
            fixture.threads[i].pc = (uint16_t)(1 + i * 3);
            fixture.threads[i].priority = 7;
            fixture.threads[i].wait_object = 0xFF;
        }
        event_tick(&fixture, 0);
        row = fixture.actors[0].palette;
        other = fixture.actors[2].palette;
        pc = fixture.actors[3].palette;
        CHECK(!fixture.fault);
        CHECK(row < fixture.palette_count);
        CHECK(fixture.actors[1].palette == row);
        CHECK(other != row && pc != row && other != pc);
        for (i = 0; i < 16; i++) {
            before[i] = fixture.palettes[other].colors[i];
        }
        code[16] = 0x88;
        code[17] = 0x81;
        code[18] = 0x20;
        code[19] = 0;
        for (i = 0; i < 15; i++) {
            code[20 + i * 2] = (uint8_t)(i + 1);
            code[21 + i * 2] = (uint8_t)(0x10 + i);
        }
        code[50] = 0xB2;
        fixture.threads[0].pc = 16;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault);
        CHECK(fixture.effect_count == 1);
        CHECK(fixture.effects[0].source == code + 17 && fixture.effects[0].source_pc == 16 &&
              fixture.effects[0].length == 33);
        CHECK(fixture.effects[0].source[32] == 0x1E);
        for (i = 1; i < 16; i++) {
            CHECK(fixture.palettes[row].colors[i] == (i | ((0x0F + i) << 8)));
        }
        for (i = 0; i < 16; i++) {
            CHECK(fixture.palettes[other].colors[i] == before[i]);
        }
        for (i = 0; i < 16; i++) {
            CHECK(fixture.palettes[pc].colors[i] == fixture.palettes[pc].source[i]);
        }
        /* A blob does not allocate a reference: restore is then a no-op. */
        code[52] = 0x88;
        code[53] = 0;
        code[54] = 0xB2;
        fixture.threads[0].pc = 52;
        event_tick(&fixture, 0);
        CHECK(fixture.palettes[row].colors[1] == 0x1001);
        code[56] = 0x88;
        code[57] = 0x20;
        code[58] = 0x1E;
        code[59] = 4;
        code[60] = 0xB2;
        fixture.threads[0].pc = 56;
        event_tick(&fixture, 0);
        CHECK(fixture.palette_refs[0] < 8);
        for (j = 0; j < 3; j++) {
            event_tick(&fixture, 0);
            CHECK(fixture.palettes[row].colors[1] == 0x1001);
        }
        event_tick(&fixture, 0);
        CHECK(fixture.palettes[row].colors[1] == 0x1102);
        CHECK(fixture.palettes[row].colors[15] == 0x1001);
        for (i = 0; i < 3; i++) {
            tail[i] = fixture.palettes[row].colors[13 + i];
        }
        fixture.threads[0].pc = 52;
        event_tick(&fixture, 0);
        CHECK(fixture.palette_refs[0] == 0xFF);
        for (i = 1; i <= 12; i++) {
            CHECK(fixture.palettes[row].colors[i] == fixture.palettes[row].source[i]);
        }
        for (i = 0; i < 3; i++) {
            CHECK(fixture.palettes[row].colors[13 + i] == tail[i]);
        }
        /* FD/E4E8 rotates30 right. Interval0 compares after an8-bit
           increment, so its first service is update256, not update1. */
        for (i = 0; i < 16; i++) {
            left[i] = fixture.palettes[row].colors[i];
        }
        code[57] = 0x30;
        code[59] = 0;
        fixture.threads[0].pc = 56;
        event_tick(&fixture, 0);
        for (j = 0; j < 255; j++) {
            event_tick(&fixture, 0);
        }
        for (i = 0; i < 16; i++) {
            CHECK(fixture.palettes[row].colors[i] == left[i]);
        }
        event_tick(&fixture, 0);
        CHECK(fixture.palettes[row].colors[1] == left[15]);
        for (i = 2; i < 16; i++) {
            CHECK(fixture.palettes[row].colors[i] == left[i - 1]);
        }
        CHECK(!fixture.fault);
    }
    /* Opcode micro-tests pin the independent ROM velocity contract. At speed
       0x40, F800 cardinal magnitude127 produces31 original subpixels/frame;
       angle20's magnitude90 produces22. These catch a rotated angle system. */
    {
        static const uint8_t headings[5] = {0, 0x40, 0x80, 0xC0, 0x20};
        static const int16_t expected_x[5] = {2172, 2048, 1924, 2048, 2136};
        static const int16_t expected_y[5] = {2047, 2171, 2047, 1923, 2135};
        static const uint8_t expected_facing[5] = {3, 1, 2, 0, 1};
        static const uint16_t functions[16] = {0};
        uint8_t code[7] = {0, 0x89, 0x40, 0x92, 0, 4, 0xB2};
        EventProgram micro = {0xFFFF, 0xFFFF, 7, 1, functions, code};
        unsigned j;
        for (i = 0; i < 5; i++) {
            event_init(&fixture);
            code[4] = headings[i];
            fixture.program = &micro;
            fixture.actor_count = 1;
            fixture.player_actor = 0;
            fixture.actors[0].sprite = 0;
            fixture.actors[0].cadence = 1;
            fixture.actors[0].visible = fixture.actors[0].defined = 1;
            fixture.threads[0].active = 1;
            fixture.threads[0].pc = 1;
            fixture.threads[0].priority = 7;
            fixture.threads[0].wait_object = 0xFF;
            event_set_player(&fixture, 128, 128, 1);
            for (j = 0; j < 6; j++) {
                event_tick(&fixture, 0);
            }
            CHECK(!fixture.fault);
            CHECK(fixture.actors[0].fixed_x == expected_x[i]);
            CHECK(fixture.actors[0].fixed_y == expected_y[i]);
            CHECK(fixture.actors[0].facing == expected_facing[i]);
            CHECK(!fixture.actors[0].moving);
            event_move_player(&fixture, 1, -1, 3);
            CHECK(fixture.actors[0].fixed_x == expected_x[i] + 16 &&
                  fixture.actors[0].fixed_y == expected_y[i] - 16);
        }
    }
    {
        static const uint16_t functions[16] = {0};
        static const uint8_t fade_code[] = {0, 0xF0, 0x01, 0xF2, 0x56, 7, 0x70, 0, 0xB2};
        static const uint8_t anim_code[] = {0, 0xAA, 3, 0xAB, 0x16, 0xB2};
        EventProgram micro = {0xFFFF, 0xFFFF, sizeof(fade_code), 1, functions, fade_code};
        unsigned j;
        event_init(&fixture);
        fixture.program = &micro;
        fixture.actor_count = 1;
        fixture.player_actor = 0;
        fixture.actors[0].cadence = 1;
        fixture.threads[0].active = 1;
        fixture.threads[0].pc = 1;
        fixture.threads[0].priority = 7;
        fixture.threads[0].wait_object = 0xFF;
        fixture.system[0x119] = 2;
        event_tick(&fixture, 0);
        CHECK(fixture.threads[0].pc == 3);
        CHECK(fixture.global[0x70] == 0);
        event_tick(&fixture, 0);
        CHECK(fixture.system[0x119] == 2);
        event_tick(&fixture, 0);
        CHECK(fixture.system[0x119] == 1);
        CHECK(fixture.global[0x70] == 0);
        event_tick(&fixture, 0);
        event_tick(&fixture, 0);
        /* The settled F2 still ends its visit, so the store after it waits one more. */
        CHECK(fixture.system[0x119] == 0);
        CHECK(fixture.global[0x70] == 0);
        event_tick(&fixture, 0);
        CHECK(fixture.global[0x70] == 7);
        event_init(&fixture);
        micro.size = sizeof(anim_code);
        micro.body = anim_code;
        fixture.program = &micro;
        fixture.actor_count = 1;
        fixture.player_actor = 0;
        fixture.actors[0].sprite = 0;
        fixture.actors[0].cadence = 1;
        fixture.threads[0].active = 1;
        fixture.threads[0].pc = 1;
        fixture.threads[0].priority = 7;
        fixture.threads[0].wait_object = 0xFF;
        event_tick(&fixture, 0);
        CHECK(fixture.actors[0].animation_mode == 2);
        CHECK(fixture.actors[0].animation == 0x16);
        CHECK(fixture.actors[0].animation_repeats == 1);
        for (j = 0; j < 20; j++) {
            event_tick(&fixture, 0);
        }
        CHECK(fixture.actors[0].animation_mode == 1);
        CHECK(fixture.actors[0].animation == 3);
        CHECK(!fixture.fault);
    }
    event_init(&fixture);
    fixture.special_active = 2;
    fixture.special_arg = 0x80;
    CHECK(event_shops[0].count == 2 && event_shops[0].items[0] == 2 &&
          event_shops[0].items[1] == 4);
    CHECK(event_buy_price(&fixture, 2) == 350);
    CHECK(event_sell_price(2) == 175);
    CHECK(event_shop_buy(&fixture, 2, 1));
    CHECK(event_gold(&fixture) == 50);
    CHECK(event_item_count(&fixture, 2) == 1);
    CHECK(!event_shop_buy(&fixture, 2, 1));
    CHECK(fixture.special_result == EVENT_SHOP_NO_GOLD);
    CHECK(event_gold(&fixture) == 50 && event_item_count(&fixture, 2) == 1);
    CHECK(event_shop_sell(&fixture, 2, 1));
    CHECK(event_gold(&fixture) == 225);
    CHECK(!event_item_count(&fixture, 2));
    CHECK(!event_shop_buy(&fixture, 189, 1));
    CHECK(fixture.special_result == EVENT_SHOP_INVALID);
    fixture.special_arg = 0x91;
    CHECK(event_buy_price(&fixture, 189) == 10);
    CHECK(event_shop_buy(&fixture, 189, 2));
    CHECK(event_gold(&fixture) == 205);
    CHECK(event_shop_sell(&fixture, 189, 1));
    CHECK(event_gold(&fixture) == 210 && event_item_count(&fixture, 189) == 1);
    CHECK(!event_shop_buy(&fixture, 189, 99));
    CHECK(fixture.special_result == EVENT_SHOP_FULL);
    fixture.system[0x2401] = 0xD6;
    fixture.system[0x2501] = 1;
    CHECK(!event_shop_sell(&fixture, 0xD6, 1));
    CHECK(fixture.special_result == EVENT_SHOP_PROTECTED);
    CHECK(event_item_count(&fixture, 0xD6) == 1);
    fixture.global[0x1CD] = 0x80;
    CHECK(event_buy_price(&fixture, 189) == 15);
    CHECK(event_sell_price(189) == 5);
    event_special_close(&fixture);
    CHECK(!fixture.special_active);
    CHECK(event_gold(&fixture) == 210);
    event_init(&fixture);
    CHECK(event_enter(&fixture, 271, 136, 144, 2));
    for (i = 0; i < 3000 && !fixture.fault; i++) {
        if (fixture.dialogue_active && contains(fixture.dialogue_text, "Crono")) {
            seen_wake = 1;
        }
        event_tick(&fixture, (uint16_t)(!(i % 8) ? 1 : 0));
        if (fixture.pending_transition) {
            uint16_t scene = fixture.transition_scene;
            int16_t x = fixture.transition_x, y = fixture.transition_y;
            uint8_t f = fixture.transition_facing;
            CHECK(event_enter(&fixture, scene, x, y, f));
        }
        if (fixture.scene == 2 && fixture.global[0] == 3 && !fixture.player_locked) {
            break;
        }
    }
    snapshot(0);
    event_test_trace[1] = fixture.instructions;
    event_test_trace[2] = fixture.threads[8].pc;
    event_test_trace[11] = seen_wake | (fixture.player_locked << 8) |
                           (fixture.system[0x11F] << 16) | (fixture.dialogue_active << 24);
    event_test_trace[12] = fixture.threads[1].pc | ((uint32_t)fixture.actors[1].dead << 16) |
                           ((uint32_t)fixture.system[0x1002] << 24);
    CHECK(!fixture.fault);
    CHECK(seen_wake);
    CHECK(fixture.scene == 2);
    CHECK(fixture.global[0] == 3);
    CHECK(!fixture.player_locked);
    CHECK(fixture.player_actor < fixture.actor_count);
    CHECK(fixture.actors[fixture.player_actor].x > 350);
    CHECK(fixture.system[0x2C53] == 0x90 && fixture.system[0x2C54] == 1);
    {
        int32_t before_x = fixture.actors[fixture.player_actor].fixed_x,
                before_y = fixture.actors[fixture.player_actor].fixed_y;
        unsigned curtain = fixture.global[0x142] & 0x40;
        unsigned toggle;
        /* Object10 fn1 locks controls and requests party-slot0 fn4. That
           function faces up, plays action20, waits18 hex, restores idle,
           and unlocks. Neither function changes actor positions or scene. */
        for (toggle = 0; toggle < 2; toggle++) {
            unsigned seen_lock = 0, seen_arm = 0, copies = 0, copy_masks = 0, j;
            CHECK(event_activate(&fixture, 10));
            for (i = 0; i < 160 && !fixture.fault; i++) {
                event_tick(&fixture, 0);
                CHECK(fixture.scene == 2 && !fixture.pending_transition);
                CHECK(fixture.player_actor == 1);
                CHECK(fixture.actors[1].fixed_x == before_x &&
                      fixture.actors[1].fixed_y == before_y);
                seen_lock |= fixture.player_locked;
                seen_arm |=
                    fixture.actors[1].animation_mode == 1 && fixture.actors[1].animation == 0x20;
                for (j = 0; j < fixture.effect_count; j++) {
                    if (fixture.effects[j].opcode == 0xE5) {
                        const uint8_t *a = fixture.effects[j].args;
                        ++copies;
                        copy_masks |= a[6];
                        CHECK(a[4] == 0x13 && a[5] == 2);
                        CHECK(a[2] - a[0] == 8 && a[3] - a[1] == 10);
                    }
                }
            }
            CHECK(!fixture.fault);
            CHECK(!fixture.player_locked);
            CHECK(seen_lock && seen_arm);
            CHECK((fixture.global[0x142] & 0x40) == (toggle ? curtain : (curtain ^ 0x40)));
            CHECK(copies == 2 && copy_masks == 0x3F);
            CHECK(fixture.actors[1].animation == 0 && fixture.actors[1].animation_mode == 1);
            CHECK(fixture.global[0] == 3 && event_gold(&fixture) == 400);
        }
    }
    CHECK(event_enter(&fixture, 1, 104, 112, 2));
    /* Mom's original autorun waits until Crono descends to tile-row 7. */
    event_set_player(&fixture, 104, 144, 2);
    for (i = 0; i < 3000 && !fixture.fault; i++) {
        if (fixture.dialogue_active && contains(fixture.dialogue_text, "Lucca")) {
            seen_mom = 1;
        }
        event_tick(&fixture, (uint16_t)(!(i % 8) ? 1 : 0));
        if (!fixture.player_locked && seen_mom) {
            break;
        }
    }
    snapshot(3);
    event_test_trace[4] = fixture.threads[15].pc;
    event_test_trace[13] = seen_mom | (fixture.player_locked << 8) | (fixture.system[0x11F] << 16) |
                           (fixture.dialogue_active << 24);
    CHECK(!fixture.fault);
    CHECK(seen_mom);
    CHECK(!fixture.player_locked);
    settle(700, 0);
    CHECK(event_activate(&fixture, 15));
    settle(900, 1);
    CHECK(fixture.system[0x2C53] == 0x58 && fixture.system[0x2C54] == 2);
    CHECK((fixture.global[0x140] & 3) == 3);
    CHECK(event_activate(&fixture, 15));
    settle(500, 1);
    CHECK(fixture.system[0x2C53] == 0x58 && fixture.system[0x2C54] == 2);
    CHECK(event_enter(&fixture, 5, 424, 592, 0));
    settle(300, 0);
    snapshot(5);
    CHECK(!fixture.fault);
    CHECK(fixture.player_actor < fixture.actor_count);
    CHECK(event_activate(&fixture, 24));
    settle(30, 0);
    CHECK(fixture.special_active == 2);
    CHECK(fixture.special_arg == 0x91);
    CHECK(!fixture.fault);
    CHECK(event_shop_buy(&fixture, 189, 1));
    CHECK(event_item_count(&fixture, 189) == 1);
    event_special_close(&fixture);
    settle(30, 1);
    CHECK(!fixture.special_active);
    CHECK(!fixture.fault);
    /* Traverse the south-Fair north exit in the original coordinate system. */
    event_set_player(&fixture, 392, 335, 0);
    settle(60, 0);
    snapshot(6);
    CHECK(event_enter(&fixture, 439, 392, 335, 0));
    settle(300, 0);
    snapshot(7);
    CHECK(!fixture.fault);
    /* Direct touch invokes the actual original Marle function, never a substitute. */
    event_set_player(&fixture, 424, 224, 0);
    event_touch(&fixture, 3);
    for (i = 0; i < 1600 && !fixture.fault; i++) {
        if (fixture.dialogue_active && contains(fixture.dialogue_text, "sorry")) {
            seen_marle = 1;
        }
        event_tick(&fixture, (uint16_t)(!(i % 8) ? 1 : 0));
        if (fixture.global[0] == 6 && !fixture.player_locked) {
            break;
        }
    }
    snapshot(8);
    event_test_trace[9] = fixture.threads[3].pc;
    CHECK(!fixture.fault);
    CHECK(seen_marle);
    CHECK(fixture.global[0] == 6);
    CHECK(event_activate(&fixture, 15));
    settle(200, 1);
    CHECK((fixture.global[0x54] & 0x20) != 0);
    CHECK(event_activate(&fixture, 3));
    for (i = 0; i < 2200 && !fixture.fault; i++) {
        if (fixture.dialogue_active && fixture.dialogue_choice &&
            (fixture.dialogue_index == 41 || fixture.dialogue_index == 43)) {
            unsigned bit = fixture.dialogue_index == 41 ? 1 : 2;
            if (contains(fixture.dialogue_text, "Yes.") ||
                contains(fixture.dialogue_text, "Sure.")) {
                CHECK(event_dialogue_choice_page(&fixture));
                choice_options |= bit;
            } else {
                CHECK(!event_dialogue_choice_page(&fixture));
                choice_intro |= bit;
            }
        }
        event_tick(&fixture, (uint16_t)(!(i % 8) ? 1 : 0));
    }
    CHECK(choice_intro == 3 && choice_options == 3);
    snapshot(14);
    CHECK(!fixture.fault);
    CHECK(fixture.global[0] == 8);
    CHECK(fixture.system[0x2981] == 1);
    CHECK(event_enter(&fixture, 5, 417, 544, 3));
    settle(60, 0);
    CHECK(event_activate(&fixture, 17));
    settle(1400, 1);
    CHECK(!fixture.fault);
    CHECK((fixture.global[0x55] & 0x80) != 0);
    CHECK(event_enter(&fixture, 439, 392, 335, 0));
    settle(60, 0);
    /* Exact original candy autorun rectangle: tile 23<X<26 and Y<4. */
    event_set_player(&fixture, 392, 63, 0);
    settle(2200, 1);
    snapshot(15);
    CHECK(!fixture.fault);
    CHECK((fixture.global[0x55] & 8) == 0);
    CHECK(!fixture.player_locked);
    CHECK(event_enter(&fixture, 8, 136, 224, 0));
    settle(180, 0);
    snapshot(10);
    CHECK(!fixture.fault);
    event_test_trace[16] = fixture.player_locked | (fixture.dialogue_active << 8) |
                           (fixture.dialogue_actor << 16) | (fixture.dialogue_index << 24);
    event_test_trace[17] = fixture.threads[13].pc | ((uint32_t)fixture.actors[13].dead << 16);
    event_test_trace[18] =
        fixture.local[0x10] | (fixture.global[0x54] << 8) | (fixture.global[0x55] << 16);
    CHECK(fixture.dialogue_active);
    CHECK(fixture.dialogue_index == 0x4F);
    settle(1800, 1);
    CHECK(event_activate(&fixture, 13));
    settle(3000, 1);
    snapshot(10);
    CHECK(!fixture.fault);
    CHECK(fixture.global[0] == 10);
    CHECK(event_touch(&fixture, 12));
    settle(3000, 1);
    snapshot(10);
    CHECK(!fixture.fault);
    CHECK((fixture.global[0x56] & 2) != 0);
    CHECK((fixture.system[0x2981] & 0x80) != 0);
    CHECK(fixture.system[0x2983] == 1);
    CHECK(event_activate(&fixture, 14));
    settle(6500, 1);
    snapshot(10);
    CHECK(!fixture.fault);
    CHECK(fixture.global[0] == 12);
    CHECK(!fixture.actors[14].visible);
    CHECK(!fixture.player_locked);
    /* The VM stages the destination. The world host owns the standalone
       FF80 display machine and the later scene load. */
    CHECK(event_activate(&fixture, 11));
    for (i = 0; i < 6500 && !fixture.fault && !fixture.pending_transition; i++) {
        event_tick(&fixture, (uint16_t)(i % 8 == 0 ? 1 : 0));
    }
    snapshot(10);
    CHECK(!fixture.fault);
    CHECK(fixture.pending_transition);
    CHECK(fixture.transition_scene == 113);
    return failed;
}
