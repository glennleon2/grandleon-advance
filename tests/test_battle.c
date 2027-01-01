#include "battle.h"
#include "battle_results.h"
#include "battle_stats.h"
#include "battle_data.h"
#include "battle_items.h"
#include "game.h"
#include "dream_battle.h"
#include "arena.h"
#include "confiscation.h"
#include <string.h>

uint32_t battle_test_count, battle_test_fail_line;
static EventVm vm;
static CtBattle battle;
#define CHECK(c)                                  \
    do {                                          \
        ++battle_test_count;                      \
        if (!(c)) {                               \
            if (!battle_test_fail_line) {         \
                battle_test_fail_line = __LINE__; \
            }                                     \
            return 1;                             \
        }                                         \
    } while (0)

/* The Item command greys out when the bag holds nothing usable at battle
   start (battle.c items_refresh), so tests that walk the command grid
   through Item stock one item first, as a real battle would begin. */
static void setup_bag(unsigned hp, unsigned active, uint8_t item)
{
    unsigned i;
    uint8_t *p = (uint8_t *)&vm;
    for (i = 0; i < sizeof(vm); ++i) {
        p[i] = 0;
    }
    battle_stats_new_game(&vm);
    vm.actor_count = 4;
    vm.party_actors[0] = 0;
    vm.party_actors[1] = vm.party_actors[2] = 0x80;
    vm.system[0x2980] = 0;
    vm.system[0x2981] = vm.system[0x2982] = 0x80;
    vm.system[0x2990] = (uint8_t)(4 | (active ? 0x40 : 0));
    vm.system[0x2991] = 0xA0; /* New Game: battle message speed 5 */
    vm.system[0x2603] = (uint8_t)hp;
    vm.system[0x2604] = (uint8_t)(hp >> 8);
    vm.system[0x2c53] = 0x90;
    vm.system[0x2c54] = 1; /* 400 G */
    vm.system[0x117] = 0x21;
    for (i = 0; i < 4; ++i) {
        EventActor *a = vm.actors + i;
        a->sprite = (uint16_t)(i ? 256 + CT_BATTLE_ENEMY_BLUE_IMP : 0);
        a->defined = a->visible = a->positioned = 1;
        a->x = (int16_t)(i ? 104 + (i - 1) * 32 : 64);
        a->y = 96;
        a->fixed_x = a->x * 16;
        a->fixed_y = a->y * 16 - 1;
        if (i) {
            vm.system[0x1100 + i * 2] = 5;
        }
    }
    if (item) {
        vm.system[0x2400] = item;
        vm.system[0x2500] = 1;
    }
    battle_begin(&battle, &vm);
}

static void setup(unsigned hp, unsigned active)
{
    setup_bag(hp, active, 0);
}

static void advance(unsigned frames)
{
    unsigned i;
    for (i = 0; i < frames; ++i) {
        battle_tick(&battle, &vm, 0);
    }
}

static void tap(unsigned key)
{
    battle_tick(&battle, &vm, (uint16_t)key);
    battle_tick(&battle, &vm, 0);
}

/* CF:FBB8: a member the Blackbird disarmed takes no part; with nobody armed
   the fight is lost as it opens, and Item stays shut until the bag is back. */
static int test_disarmed_party(void)
{
    enum { INTRO_LIMIT = 600, TONIC = 0xBD };

    unsigned frame;

    setup_bag(70, 1, TONIC);
    CHECK(battle.has_items && !battle.units[0].disarmed);
    vm.global[DISARMED_MEMBERS] = 1;
    battle_begin(&battle, &vm);
    CHECK(!battle.units[0].disarmed && battle.has_items);
    vm.global[CONFISCATION_FLAGS] = CONFISCATION_ACTIVE | CONFISCATION_ITEMS_BACK;
    battle_begin(&battle, &vm);
    CHECK(battle.units[0].disarmed && battle.has_items);
    vm.global[CONFISCATION_FLAGS] = CONFISCATION_ACTIVE;
    battle_begin(&battle, &vm);
    CHECK(battle.units[0].disarmed && !battle.has_items);
    for (frame = 0; frame < INTRO_LIMIT && battle.phase != BATTLE_DEFEAT; ++frame) {
        battle_tick(&battle, &vm, 0);
        CHECK(battle.units[0].atb.phase != CT_ATB_READY);
    }
    CHECK(battle.phase == BATTLE_DEFEAT && battle.units[0].stats.hp == 70);
    return 0;
}

static int test_retained_battle_pass_counter(void)
{
    enum { PASS_COUNTER = 0x27, PHASE_SEED = 3, WRAP_SEED = 254, PASS_LIMIT = 10 };

    unsigned frame;
    unsigned actor;

    setup(70, 1);
    vm.system[PASS_COUNTER] = PHASE_SEED;
    battle_begin(&battle, &vm);
    CHECK(battle.turn_pass == PHASE_SEED);
    battle.phase = BATTLE_RUNNING;
    advance(2);
    CHECK(battle.turn_pass == PHASE_SEED + 1);
    CHECK(battle.idle_lost == 0);
    battle.phase = BATTLE_VICTORY;
    battle_finish(&battle, &vm);
    CHECK(vm.system[PASS_COUNTER] == PHASE_SEED + 1);
    for (actor = 1; actor < vm.actor_count; ++actor) {
        vm.actors[actor].visible = 1;
    }
    battle_begin(&battle, &vm);
    CHECK(battle.turn_pass == PHASE_SEED + 1);

    setup(70, 1);
    vm.system[PASS_COUNTER] = WRAP_SEED;
    battle_begin(&battle, &vm);
    battle.phase = BATTLE_RUNNING;
    advance(2);
    CHECK(battle.turn_pass == WRAP_SEED + 1);
    CHECK(battle.idle_lost == 2);
    for (frame = 0; frame < PASS_LIMIT && battle.turn_pass; ++frame) {
        battle_tick(&battle, &vm, 0);
    }
    CHECK(frame < PASS_LIMIT && battle.turn_pass == 0);
    battle.phase = BATTLE_VICTORY;
    battle_finish(&battle, &vm);
    CHECK(vm.system[PASS_COUNTER] == 0);

    setup(70, 1);
    vm.scene = BATTLE_STAGE_SCENE;
    vm.system[PASS_COUNTER] = PHASE_SEED;
    battle_begin(&battle, &vm);
    CHECK(battle.turn_pass == 0);
    battle.turn_pass = PHASE_SEED + 1;
    battle.phase = BATTLE_VICTORY;
    battle_finish(&battle, &vm);
    CHECK(vm.system[PASS_COUNTER] == PHASE_SEED);
    return 0;
}

static int test_effect_recovery_blocks_battle_logic(void)
{
    enum { EFFECT = 0x72, RECOVERY_FRAMES = 21, KEEP_DISPLAY = 0x80 };

    static const uint8_t cases[][4] = {
        {EFFECT, 1, 0, RECOVERY_FRAMES},
        {EFFECT, 1, KEEP_DISPLAY, 5},
        {0x7B, 1, 0, RECOVERY_FRAMES},
        {0xFF, 0, 0, 0},
        {EFFECT, 0, 0, 0},
    };
    unsigned index;

    for (index = 0; index < sizeof(cases) / sizeof(cases[0]); ++index) {
        unsigned frames = cases[index][3];
        unsigned pass;
        unsigned remaining;

        setup(70, 1);
        battle.phase = BATTLE_RUNNING;
        battle.actor = 3;
        battle.action = 1;
        battle.action_landed = 1;
        battle.choreographed = 2;
        battle.script.on = 1;
        battle.script.tail = 1;
        battle.script.program.fx = cases[index][0];
        battle.script.program.done = cases[index][1];
        battle.script.program.arena_kind = cases[index][2];
        battle_tick(&battle, &vm, 0);
        CHECK(!battle.action && battle.effect_recovery == frames);
        pass = battle.turn_pass;
        remaining = battle.units[3].atb.remaining;
        advance(frames);
        CHECK(!battle.effect_recovery && battle.turn_pass == pass);
        CHECK(battle.units[3].atb.remaining == remaining);
        if (frames) {
            advance(2);
            CHECK(battle.turn_pass != pass);
        }
    }

    setup(70, 1);
    battle.phase = BATTLE_RUNNING;
    battle.effect_recovery = RECOVERY_FRAMES;
    battle.units[3].movement = (CtBattleEnemyMove){
        .period = 2,
        .step = 1,
        .divider = 1,
        .active = 1,
        .base_x = 104,
        .base_y = 96,
        .cadence = 7,
    };
    advance(1);
    CHECK(battle.units[3].movement.phase == 1 && battle.units[3].movement.active);
    CHECK(battle.units[3].movement.cadence == 7);
    advance(15);
    CHECK(!battle.units[3].movement.active && !battle.units[3].movement.phase);
    CHECK(battle.units[3].movement.cadence == 7 && battle.effect_recovery == 5);

    setup(70, 1);
    battle.phase = BATTLE_RUNNING;
    battle.effect_recovery = RECOVERY_FRAMES;
    battle_tick(&battle, &vm, GAME_KEY_START);
    CHECK(battle.paused && battle.effect_recovery == RECOVERY_FRAMES);
    advance(3);
    CHECK(battle.effect_recovery == RECOVERY_FRAMES);
    battle_tick(&battle, &vm, GAME_KEY_START);
    CHECK(!battle.paused && battle.effect_recovery == RECOVERY_FRAMES - 1);
    for (index = 3; index < BATTLE_UNITS; ++index) {
        battle.units[index].stats.hp = 0;
    }
    advance(RECOVERY_FRAMES - 2);
    CHECK(battle.phase == BATTLE_RUNNING && battle.effect_recovery == 1);
    advance(1);
    CHECK(battle.phase == BATTLE_VICTORY && !battle.effect_recovery);

    setup(70, 1);
    battle.phase = BATTLE_RUNNING;
    battle.effect_recovery = 1;
    battle.dying = 1u << 3;
    for (index = 3; index < BATTLE_UNITS; ++index) {
        battle.units[index].stats.hp = 0;
    }
    advance(1);
    CHECK(battle.phase == BATTLE_RUNNING && battle.dying && !battle.effect_recovery);

    setup(70, 1);
    vm.scene = BATTLE_STAGE_SCENE;
    battle.phase = BATTLE_RUNNING;
    battle.actor = 3;
    battle.action = 1;
    battle.action_landed = 1;
    battle.choreographed = 2;
    battle.script.on = 1;
    battle.script.tail = 1;
    battle.script.program.fx = EFFECT;
    battle.script.program.done = 1;
    battle_tick(&battle, &vm, 0);
    CHECK(!battle.action && !battle.effect_recovery);
    return 0;
}

static int test_original_obj_palette_service(void)
{
    static const uint16_t colors[] = {0x6bf2, 0x5bff, 0x2a3f, 0x721f, 0x7e35, 0x7ecd};
    uint8_t *r = vm.system + 0x574;
    setup(70, 1);
    r[0] = 0x20;
    r[1] = 0xa1;
    event_battle_palette_begin(&vm);
    CHECK(!r[0]);

    /* The Atropos XR route retains an OBJ rotation, with six colours and
       six refreshes per step. Pause freezes the phase on the next frame. */
    vm.system[0x2a21] = 2;
    r[0] = 0x20;
    r[2] = 5;
    r[5] = 6;
    vm.palette_count = 1;
    vm.palette_rotations[7] = (EventPaletteRotation){.kind = 0x20, .row = 0, .start = 1, .span = 5};
    memcpy(vm.palettes[0].colors + 1, colors, sizeof(colors));
    memcpy(vm.system + EVENT_PALETTE_BASE + 2, colors, sizeof(colors));
    event_battle_palette_begin(&vm);
    CHECK(r[0] == 0x20);
    advance(5);
    CHECK(r[4] == 5 && vm.palettes[0].colors[1] == colors[0]);
    tap(GAME_KEY_START);
    CHECK(battle.paused && !r[4] && vm.palettes[0].colors[1] == colors[1]);
    advance(12);
    CHECK(!r[4] && vm.palettes[0].colors[1] == colors[1]);
    tap(GAME_KEY_START);
    CHECK(!battle.paused && r[4] == 1);
    vm.system[0x2120] = 0x55;
    vm.system[0x21a0] = 0xab;
    vm.system[0x2320] = 0x37;
    vm.system[0x23a0] = 0x93;
    event_battle_palette_swap(&vm);
    CHECK(r[1] == 0xe1 && vm.system[0x2120] == 0xab && vm.system[0x21a0] == 0x55);
    CHECK(vm.system[0x2320] == 0x93 && vm.system[0x23a0] == 0x37);
    event_battle_palette_swap(&vm);
    CHECK(r[1] == 0xa1);
    return 0;
}

/* The enemy Magus and the messages about him show the character's name. */
static int test_magus_shares_the_character_name(void)
{
    enum { SEAT = 3, MAGUS = 249, MAGIC_DEFENSE_DOWN = 46 };

    setup(70, 0);
    memcpy(vm.names[6], "Janus", 6);
    battle.units[SEAT].present = 1;
    battle.units[SEAT].id = MAGUS;
    CHECK(!strcmp(battle_unit_name(&battle, &vm, SEAT), "Janus"));
    battle.box = MAGIC_DEFENSE_DOWN;
    CHECK(!strcmp(battle_message_text(&battle, &vm), "Grandleon decreases Janus's magic defense."));
    settings_set(vm.system, CT_SETTING_SCRIPT, 1);
    CHECK(!strcmp(battle_message_text(&battle, &vm), "Masamune decreases Janus's magic defense."));
    CHECK(!strcmp(battle_tech_name(vm.system, 116), "Mastermune"));
    battle.units[SEAT].id = 153;
    CHECK(!strcmp(battle_unit_name(&battle, &vm, SEAT), "Masa & Mune"));
    settings_set(vm.system, CT_SETTING_SCRIPT, 0);
    return 0;
}

/* A Sight Scope anywhere in the party shows an enemy's HP, except a boss's (C1:19F7). */
static int test_sight_scope_shows_enemy_hp(void)
{
    enum { SEAT = 3, WEARER = 1, ACCESSORY = 3, SIGHT_SCOPE = 0xA4, HIDES_HP = 2, GATO = 0x92 };

    CtBattleUnit *enemy = battle.units + SEAT;

    setup(70, 0);
    memset(battle.units, 0, sizeof(battle.units[0]) * (SEAT + 1));
    enemy->present = 1;
    enemy->id = 0x0C;
    CHECK(!battle_unit_shows_hp(&battle, SEAT));
    battle.units[WEARER].stats.equipment[ACCESSORY] = SIGHT_SCOPE;
    CHECK(!battle_unit_shows_hp(&battle, SEAT)); /* an empty seat */
    battle.units[WEARER].present = 1;
    CHECK(battle_unit_shows_hp(&battle, SEAT));
    CHECK(!battle_unit_shows_hp(&battle, WEARER));
    enemy->stats.enemy_flags = HIDES_HP;
    CHECK(!battle_unit_shows_hp(&battle, SEAT));
    enemy->stats.enemy_flags = 0;
    enemy->id = GATO;
    CHECK(!battle_unit_shows_hp(&battle, SEAT));
    return 0;
}

/* A quoted line belongs to the enemy that says it; a tech's name to nobody. */
static int test_spoken_words(void)
{
    enum { SEAT = 3, KRAWLIE_SPRITE = 256 + 4, SHRED_YOU = 11, WATER_WAVE = 22, BURP = 117 };
    unsigned sprite = 0;

    setup(70, 0);
    battle.units[SEAT].present = 1;
    battle.units[SEAT].saved.sprite = KRAWLIE_SPRITE;
    battle.held_actor = SEAT;
    battle.box = 0;
    CHECK(!battle_spoken_words(&battle, &sprite));
    battle.box = SHRED_YOU;
    const char *words = battle_spoken_words(&battle, &sprite);
    CHECK(words && !strcmp(words, "\"I'll shred ya.\"") && sprite == KRAWLIE_SPRITE);
    battle.box = WATER_WAVE;
    CHECK(!battle_spoken_words(&battle, &sprite));
    battle.box = BURP;
    words = battle_spoken_words(&battle, &sprite);
    CHECK(words && !strcmp(words, "\"Bluuurp!\" / Copying Dalton..."));
    battle.box = SHRED_YOU;
    battle.held_actor = BATTLE_NONE;
    CHECK(!battle_spoken_words(&battle, &sprite));
    return 0;
}

/* Every enemy the target window can name has a name, the parts the SNES leaves blank included. */
static int test_every_enemy_has_a_name(void)
{
    enum {
        SEAT = 3,
        OTHER_SEAT = 7,
        RECORDS = 255,
        INNER_BODY = 203,
        LEFT_ARM = 204,
        RIGHT_ARM = 205,
        SHELL = 202,
        SHELL_PART = 218
    };

    CtBattleUnit *unit = battle.units + SEAT, *other = battle.units + OTHER_SEAT;

    setup(70, 0);
    memcpy(vm.names[6], "Magus", 6); /* enemy Magus bears the character's name */
    memset(battle.units + SEAT, 0, sizeof(battle.units[0]) * (BATTLE_UNITS - SEAT));
    unit->present = 1;
    for (unsigned enemy = 0; enemy < RECORDS; ++enemy) {
        unit->id = (uint8_t)enemy;
        CHECK(battle_unit_name(&battle, &vm, SEAT)[0]);
    }
    unit->id = INNER_BODY;
    CHECK(!strcmp(battle_unit_name(&battle, &vm, SEAT), "Lavos"));
    unit->id = LEFT_ARM;
    CHECK(!strcmp(battle_unit_name(&battle, &vm, SEAT), "Left Arm"));
    unit->id = RIGHT_ARM;
    CHECK(!strcmp(battle_unit_name(&battle, &vm, SEAT), "Right Arm"));
    unit->id = SHELL;
    other->present = 1;
    other->id = SHELL_PART;
    CHECK(!strcmp(battle_unit_name(&battle, &vm, OTHER_SEAT), "Lavos"));
    return 0;
}

/* A line an enemy speaks names whoever speaks it; an announcement does not. */
static int test_spoken_lines_name_their_speaker(void)
{
    enum { SEAT = 3, HECKRAN = 169, HECKRAN_TAUNT = 21, STATED = 192, GOLEM = 149, BURP = 117 };

    static const char expected[] = "Heckran: \"Go ahead! Try and attack...!\"";
    static const char burp[] = "Golem: \"Bluuurp!\" / Copying Dalton...";

    setup(70, 0);
    battle.units[SEAT].present = 1;
    battle.units[SEAT].id = HECKRAN;
    battle.held_actor = SEAT;
    battle.box = HECKRAN_TAUNT;
    CHECK(!strcmp(battle_message_text(&battle, &vm), expected));
    /* The last words outlive their speaker. */
    battle.units[SEAT].present = 0;
    CHECK(!strcmp(battle_message_text(&battle, &vm), expected));
    battle.units[SEAT].present = 1;
    battle.units[SEAT].id = GOLEM;
    battle.box = BURP;
    CHECK(!strcmp(battle_message_text(&battle, &vm), burp));
    battle.box = STATED;
    CHECK(!strcmp(battle_message_text(&battle, &vm), "\"Active Life\" decreases defense power."));
    return 0;
}

static void setup_added(unsigned enemy)
{
    setup(70, 0);
    vm.scene = 595;
    vm.program = event_find_program(595);
    vm.actors[1].sprite = (uint16_t)(256 + enemy);
    battle_begin(&battle, &vm);
}

/* An enemy the DS version adds fights as itself; a field sprite without a
   battle record never turns into another enemy. */
static int test_ds_identity_boundary(void)
{
    enum { ENEMY_SEAT = 3, FIRST_ADDED = 252, LAST_FIELD_SPRITE = 297, FRAMES = 400 };

    for (unsigned enemy = FIRST_ADDED; enemy <= LAST_FIELD_SPRITE; enemy++) {
        const CtDreamEnemy *added = dream_enemy(256 + enemy);
        const CtBattleUnit *unit = battle.units + ENEMY_SEAT;

        if (enemy == 255) {
            continue;
        }
        setup_added(enemy);
        if (!added) {
            CHECK(battle.phase == BATTLE_UNSUPPORTED && battle.unsupported_op == 0x83);
            CHECK(!unit->present && !unit->stats.hp);
            continue;
        }
        CHECK(battle.phase == BATTLE_INTRO && unit->present && unit->id == 255);
        CHECK(!strcmp(battle_unit_name(&battle, &vm, ENEMY_SEAT), added->name));
        CHECK(unit->stats.max_hp == (added->stats[0] | added->stats[1] << 8));
        for (unsigned frame = 0; frame < FRAMES; frame++) {
            battle_tick(&battle, &vm, 0);
        }
        CHECK(battle.phase != BATTLE_UNSUPPORTED && battle.phase != BATTLE_INTRO);
    }
    return 0;
}

/* The three Shades' own attacks run their relocated DS tracks to the end. */
static int test_ds_attack_tracks_complete(void)
{
    enum { ENEMY_SEAT = 3, ATTACK = 1, FRAME_LIMIT = 1800 };

    for (unsigned attack = 0; attack < CT_DREAM_SHADE_COUNT * 2; attack++) {
        setup_added(252 + attack / 2);
        battle.phase = BATTLE_RUNNING;
        battle.hold = 1;
        battle.held_actor = ENEMY_SEAT;
        battle.held_kind = ATTACK;
        battle.held_victim = 0;
        battle.held_arg = (uint8_t)(attack & 1);
        battle_tick(&battle, &vm, 0);
        CHECK(battle.action && battle.choreographed == 2 && battle.script.kind == CT_SCRIPT_ADDED);
        for (unsigned frame = 0;
             frame < FRAME_LIMIT && battle.phase == BATTLE_RUNNING && battle.action; frame++) {
            battle_tick(&battle, &vm, 0);
        }
        CHECK(battle.phase != BATTLE_UNSUPPORTED && !battle.action);
    }
    return 0;
}

/* Fell the first enemy and play its defeat to the end. Returns whether its
   body still shows; `boss_deaths` counts the frames of the long boss death. */
static int fell_enemy(unsigned object_type, unsigned boss, unsigned *boss_deaths)
{
    enum { ENEMY_SEAT = 3, OBJECT_TYPE = 0x1100, FRAME_LIMIT = 3000 };

    unsigned actor;

    setup(70, 0);
    actor = battle.units[ENEMY_SEAT].actor;
    vm.system[OBJECT_TYPE + actor * 2] = (uint8_t)object_type;
    battle.units[ENEMY_SEAT].stats.enemy_flags =
        (uint8_t)((battle.units[ENEMY_SEAT].stats.enemy_flags & ~1u) | boss);
    battle.phase = BATTLE_RUNNING;
    battle.units[ENEMY_SEAT].stats.hp = 1;
    *boss_deaths = 0;
    for (unsigned frame = 0; frame < FRAME_LIMIT; ++frame) {
        if (battle.units[ENEMY_SEAT].stats.hp && !battle.action && !battle.hold) {
            battle.hold = 1;
            battle.held_actor = 0;
            battle.held_kind = 1;
            battle.held_victim = ENEMY_SEAT;
            battle.held_arg = 0;
        }
        battle_tick(&battle, &vm, 0);
        *boss_deaths += battle_boss_dying(&battle) != 0;
        if (!battle.units[ENEMY_SEAT].stats.hp && !battle.action &&
            !(battle.dying & 1u << ENEMY_SEAT)) {
            break;
        }
    }
    return battle.units[ENEMY_SEAT].stats.hp ? -1 : vm.actors[actor].visible;
}

/* C1's defeat: an ordinary enemy dissolves, a boss plays effect 38 first, and an
   object of type 6 stays on the field for its scene to remove. */
static int test_defeated_bodies(void)
{
    enum { ORDINARY = 5, STANDING = 6 };

    unsigned boss_deaths;

    CHECK(fell_enemy(ORDINARY, 0, &boss_deaths) == 0 && !boss_deaths);
    CHECK(fell_enemy(ORDINARY, 1, &boss_deaths) == 0 && boss_deaths > 60);
    CHECK(fell_enemy(STANDING, 0, &boss_deaths) == 1 && !boss_deaths);
    CHECK(fell_enemy(STANDING, 1, &boss_deaths) == 1 && !boss_deaths);
    return 0;
}

/* The cellblock's gaoler walks away from where the fight ends; any other enemy
   returns to its saved field position. */
static int test_gaoler_keeps_battle_position(void)
{
    enum { CELLBLOCK = 71, GAOLER = 25, SEAT = 3, OTHER = 2, STANDING = 6 };
    enum { BATTLE_X = 150, BATTLE_Y = 130, OTHER_X = 136, OTHER_Y = 96 };

    setup(70, 1);
    vm.scene = CELLBLOCK;
    vm.actor_count = GAOLER + 1;
    vm.actors[GAOLER] = vm.actors[1];
    vm.system[0x1100 + GAOLER * 2] = STANDING;
    battle.units[SEAT].actor = GAOLER;
    vm.actors[GAOLER].fixed_x = vm.actors[OTHER].fixed_x = BATTLE_X * 16;
    vm.actors[GAOLER].fixed_y = vm.actors[OTHER].fixed_y = BATTLE_Y * 16;
    battle.phase = BATTLE_VICTORY;
    battle_finish(&battle, &vm);
    CHECK(vm.actors[GAOLER].x == BATTLE_X && vm.actors[GAOLER].y == BATTLE_Y);
    CHECK(vm.actors[GAOLER].visible);
    CHECK(vm.actors[OTHER].x == OTHER_X && vm.actors[OTHER].y == OTHER_Y);
    return 0;
}

/* An added enemy's death pays its DS rewards. */
static int test_ds_enemy_rewards(void)
{
    enum { ENEMY_SEAT = 3, CHRYSOSAUR = 272, FRAME_LIMIT = 6000 };

    setup_added(CHRYSOSAUR);
    battle.phase = BATTLE_RUNNING;
    battle.units[ENEMY_SEAT].stats.hp = 1;
    for (unsigned frame = 0; frame < FRAME_LIMIT && battle.units[ENEMY_SEAT].stats.hp; frame++) {
        battle_tick(&battle, &vm, 0);
        if (!battle.action && !battle.hold) {
            battle.hold = 1;
            battle.held_actor = 0;
            battle.held_kind = 1;
            battle.held_victim = ENEMY_SEAT;
            battle.held_arg = 0;
        }
    }
    CHECK(!battle.units[ENEMY_SEAT].stats.hp && (battle.dying & 1u << ENEMY_SEAT));
    CHECK(battle.reward_xp == 500 && battle.reward_gold == 1000 && battle.reward_tp == 10);
    return 0;
}

static int test_dream_host_identity_and_planning(void)
{
    unsigned i;
    setup(70, 0);
    vm.scene = 592;
    vm.program = event_find_program(592);
    for (i = 0; i < 3; i++) {
        vm.party_actors[i] = (uint8_t)i;
        vm.system[0x2980 + i] = (uint8_t)i;
        vm.actors[i].sprite = (uint16_t)i;
        vm.system[0x1100 + i * 2] = 0;
    }
    vm.actors[3].sprite = 256 + CT_DREAM_DEVOURER;
    vm.actors[4] = vm.actors[3];
    vm.actors[4].sprite = 256 + 258;
    vm.system[0x1100 + 4 * 2] = 5;
    vm.actor_count = 5;
    battle_begin(&battle, &vm);
    CHECK(battle.phase == BATTLE_INTRO && battle.units[3].present);
    CHECK(!battle.units[4].present);
    CHECK(battle.units[3].saved.sprite == 552 && battle.units[3].id == 255);
    CHECK(battle.units[3].stats.max_hp == 32000 && battle.units[3].stats.magic == 220);
    CHECK(!strcmp(battle_unit_name(&battle, &vm, 3), "Dream Devourer"));
    /* Incapacitated PCs still occupy their DS roster seats. The three-PC
       phase starts with tech 143, not the short-party phase 5. */
    battle.units[2].stats.hp = 0;
    for (i = 0; i < 150 && battle.phase != BATTLE_UNSUPPORTED; i++) {
        battle_tick(&battle, &vm, 0);
    }
    CHECK(battle.units[3].ai.pc_count == 3);
    {
        const uint8_t *action = battle.units[3].ai.bank + battle.units[3].ai.actions;
        CHECK(action[0] == 2 && action[1] == 143 && battle.units[3].planned_arg == 143);
    }
    if (battle.box) {
        CHECK(!strcmp(battle_message_text(&battle, &vm), dream_battle_message(battle.box)));
    }
    for (i = 0; i < 1500 && battle.phase == BATTLE_RUNNING && !battle.action_landed; i++) {
        battle_tick(&battle, &vm, 0);
    }
    CHECK(battle.phase != BATTLE_UNSUPPORTED && battle.action_landed);
    CHECK(battle.choreographed == 2 && battle.actor == 3);
    CHECK(!battle.reward_xp && !battle.reward_gold && !battle.reward_tp);
    CHECK(!(vm.system[0x2F5D] & 0x10));
    return 0;
}

static int test_dream_attack_tracks_complete(void)
{
    enum { ENEMY_SEAT = 3, TECH_ACTION = 2, ENEMY_GROUP = 1, FRAME_LIMIT = 1800 };

    for (unsigned attack = 0; attack < ct_dream_attack_count; attack++) {
        const CtDreamAttack *source = ct_dream_attacks + attack;
        setup(70, 0);
        vm.scene = CT_DREAM_BATTLE_SCENE;
        vm.program = event_find_program(CT_DREAM_BATTLE_SCENE);
        vm.actors[1].sprite = 256 + CT_DREAM_DEVOURER;
        battle_begin(&battle, &vm);
        CHECK(battle.phase == BATTLE_INTRO && battle.units[ENEMY_SEAT].present);
        /* Start at the end of the announcement so every source track runs. */
        battle.phase = BATTLE_RUNNING;
        battle.hold = 1;
        battle.held_actor = ENEMY_SEAT;
        battle.held_kind = TECH_ACTION;
        battle.held_victim = source->target[0] == ENEMY_GROUP ? ENEMY_SEAT : 0;
        battle.held_arg = source->tech;
        battle_tick(&battle, &vm, 0);
        CHECK(battle.action && battle.choreographed == 2);
        for (unsigned frame = 0;
             frame < FRAME_LIMIT && battle.phase == BATTLE_RUNNING && battle.action; frame++) {
            battle_tick(&battle, &vm, 0);
        }
        CHECK(battle.phase != BATTLE_UNSUPPORTED && !battle.action);
    }
    return 0;
}

static int test_dream_knockout_precedes_victory(void)
{
    enum { ENEMY_SEAT = 3, SCRIPTED_KNOCKOUT = 4, FRAME_LIMIT = 1800 };

    setup(70, 0);
    vm.scene = CT_DREAM_BATTLE_SCENE;
    vm.program = event_find_program(CT_DREAM_BATTLE_SCENE);
    vm.actors[1].sprite = 256 + CT_DREAM_DEVOURER;
    battle_begin(&battle, &vm);
    CHECK(battle.units[ENEMY_SEAT].stats.hp == 32000);

    /* Start with the defeat queued, before the knockout track runs. */
    battle.units[ENEMY_SEAT].stats.hp = 0;
    battle.dying = 1u << ENEMY_SEAT;
    battle.phase = BATTLE_RUNNING;
    battle_tick(&battle, &vm, 0);
    CHECK(battle.phase == BATTLE_RUNNING && battle.action && battle.script.on);
    CHECK(battle.action_kind == SCRIPTED_KNOCKOUT &&
          battle.script.selector == CT_DREAM_KNOCKOUT_TECH);
    for (unsigned frame = 0; frame < FRAME_LIMIT && battle.phase == BATTLE_RUNNING; frame++) {
        battle_tick(&battle, &vm, 0);
    }
    CHECK(battle.phase == BATTLE_VICTORY && !battle.unsupported_op && !battle.script.on);
    CHECK(!battle.reward_xp && !battle.reward_gold && !battle.reward_tp);
    CHECK(!(vm.system[0x2F5D] & 0x10));
    return 0;
}

static int test_original_scripted_loss_result_effect(void)
{
    CtBattleProgram *p = &battle.script.program;
    setup(70, 1);
    battle.phase = BATTLE_DEFEAT;
    battle.timer = 1;
    vm.scene = 0x1db;
    vm.system[0x2a1f] = 0x20;
    vm.system[0x2a21] = 0x10;
    CHECK(!battle_tick(&battle, &vm, 0));
    CHECK(battle.result_fx_stage == BATTLE_RESULT_FX_FADE && battle.timer == 35);
    CHECK(battle.animation_events == BATTLE_EVENT_RESULT_FADE);
    advance(35);
    CHECK(battle.result_fx_stage == BATTLE_RESULT_FX_LOAD && battle.timer == 38);
    CHECK(battle.animation_events == BATTLE_EVENT_RESULT_SONG && p->fx == 0x87);
    advance(38);
    CHECK(battle.result_fx_stage == BATTLE_RESULT_FX_PLAY && !p->clock);
    /* Scene 1DB oracle: on the first slot visit, the 0xD0 record has
       already brightened by 8. The remaining three are staggered. */
    advance(1);
    CHECK(p->record[8][1] == 0xd0 && p->record[8][7] == 8);
    CHECK(p->record[9][1] == 0x90 && p->record[9][4] == 3 && !p->record[9][7]);
    CHECK(p->record[10][1] == 0x50 && p->record[10][4] == 2 && !p->record[10][7]);
    CHECK(p->record[11][1] == 0x10 && p->record[11][4] == 1 && !p->record[11][7]);
    advance(128);
    CHECK(battle.result_fx_stage == BATTLE_RESULT_FX_PLAY && !p->slot[0].on);
    advance(1);
    CHECK(battle.result_fx_stage == BATTLE_RESULT_FX_EXIT && battle.timer == 2);
    CHECK(!battle_tick(&battle, &vm, 0) && vm.system[0x2a21] == 0x10);
    CHECK(battle_tick(&battle, &vm, 0));
    battle_finish(&battle, &vm);
    CHECK(!vm.system[0x2a21] && !battle.result_fx_stage && !battle.script.on);
    return 0;
}

static int test_controller_victory_and_rewards_once(void)
{
    unsigned i, saw_first_ko = 0;
    uint32_t gold;
    setup(70, 1);
    vm.system[0x0d02] = 0x40;
    vm.system[0x0d04] = 0x48;
    vm.system[0x0d06] = 0x60;
    battle_begin_at(&battle, &vm, 0, 0);
    CHECK(battle.phase == BATTLE_INTRO && battle.present == 0x39);
    CHECK(battle.units[0].stats.hp == 70 && battle.units[3].stats.hp == 13);
    CHECK(battle.units[0].atb.remaining == 1 && battle.units[3].atb.remaining == 31);
    for (i = 0; i < 4000 && battle.phase != BATTLE_VICTORY && battle.phase != BATTLE_UNSUPPORTED;
         ++i) {
        unsigned keys = 0;
        if (battle.phase == BATTLE_RUNNING && battle.selected != BATTLE_NONE && !(i & 7)) {
            keys = GAME_KEY_A;
        }
        battle_tick(&battle, &vm, (uint16_t)keys);
        if (!saw_first_ko && !battle.units[3].stats.hp) {
            CHECK(battle.phase == BATTLE_RUNNING && battle.units[4].stats.hp &&
                  battle.units[5].stats.hp);
            CHECK(event_gold(&vm) == 400 && !(vm.system[0x118] & 1));
            saw_first_ko = 1;
        }
    }
    CHECK(battle.phase == BATTLE_VICTORY);
    CHECK(saw_first_ko && battle.attacks == 3 && battle.enemy_attacks > 0);
    CHECK(battle.units[0].stats.hp > 0 && battle.units[0].stats.hp < 70);
    CHECK(battle.reward_xp == 6 && battle.reward_gold == 36 && battle.reward_tp == 3);
    CHECK(battle.rewards_applied && event_gold(&vm) == 436);
    CHECK(ct_battle_u16(vm.system + 0x2613) == 6 && ct_battle_u16(vm.system + 0x262b) == 14);
    gold = event_gold(&vm);
    advance(120);
    CHECK(battle.phase == BATTLE_VICTORY && event_gold(&vm) == gold);
    CHECK(ct_battle_u16(vm.system + 0x2613) == 6);
    /* Each victory message is acknowledged separately; the next appears
       after the original gap, and the last one ends the battle. */
    CHECK(battle.result_visible && battle.result_index == 0 && battle.result_count >= 3);
    for (i = 0; i + 1 < battle.result_count; ++i) {
        unsigned k;
        CHECK(battle.result_visible && battle.result_index == i);
        CHECK(!battle_tick(&battle, &vm, GAME_KEY_A));
        CHECK(!battle.result_visible && battle.result_index == i + 1);
        for (k = 0; k < BATTLE_RESULT_GAP + 2 && !battle.result_visible; ++k) {
            CHECK(!battle_tick(&battle, &vm, 0));
        }
    }
    CHECK(battle.result_visible && battle.result_index + 1 == battle.result_count);
    CHECK(battle_tick(&battle, &vm, GAME_KEY_A));
    battle_finish(&battle, &vm);
    CHECK(battle.phase == BATTLE_OFF && (vm.system[0x118] & 1) && !(vm.system[0x117] & 1));
    CHECK(vm.system[0x117] & 0x20);
    CHECK(event_gold(&vm) == gold && ct_battle_u16(vm.system + 0x2613) == 6);
    for (i = 1; i < 4; ++i) {
        CHECK(!vm.actors[i].dead && !vm.actors[i].visible && (vm.system[0x1000 + i * 2] & 0x80));
    }
    return 0;
}

/* C1:35A9: bit 0 of the fight's flags, $2989, leaves the party as it stood. */
static int test_victory_pose_flag(void)
{
    enum { FLAGS = 0x2989, WON = 10 };

    for (unsigned flag = 0; flag < 2; ++flag) {
        setup(70, 1);
        vm.system[FLAGS] |= (uint8_t)flag;
        battle_begin(&battle, &vm);
        battle.phase = BATTLE_RUNNING;
        for (unsigned seat = 3; seat < BATTLE_UNITS; ++seat) {
            battle.units[seat].stats.hp = 0;
        }
        battle.effect_recovery = 1;
        advance(1);
        CHECK(battle.phase == BATTLE_VICTORY);
        CHECK((battle.units[0].pose.window == WON * 4) == !flag);
    }
    return 0;
}

static int test_pause_and_wait_gate(void)
{
    unsigned before, frame;
    setup_bag(70, 0, 0xBD);
    advance(84);
    CHECK(battle.phase == BATTLE_RUNNING && battle.selected == 0 && !battle.menu_open);
    tap(GAME_KEY_A);
    CHECK(battle.menu == BATTLE_COMMAND && battle.menu_open && battle.cursor == 0);
    tap(GAME_KEY_A);
    CHECK(battle.menu == BATTLE_TARGET);
    before = battle.units[3].atb.remaining;
    advance(4);
    CHECK(battle.units[3].atb.remaining < before); /* Attack targeting never freezes. */
    tap(GAME_KEY_B);
    tap(GAME_KEY_DOWN);
    tap(GAME_KEY_A);
    CHECK(battle.menu == BATTLE_ITEMS);
    {
        CtBattleEnemyMove *m = &battle.units[3].movement;
        EventActor *a = vm.actors + battle.units[3].actor;
        int x = a->x, y = a->y;
        m->base_x = (int16_t)x;
        m->base_y = (int16_t)y;
        m->angle = 0;
        m->phase = 0;
        m->period = 2;
        m->step = 1;
        m->divider = 1;
        m->cadence = 7;
        m->active = 1;
        before = battle.units[3].atb.remaining;
        advance(15);
        CHECK(!m->active && a->x == x + 7 && a->y == y && m->cadence == 7);
        CHECK(battle.units[3].atb.remaining == before);
    }
    before = battle.units[3].atb.remaining;
    advance(40);
    CHECK(battle.units[3].atb.remaining == before && !battle.enemy_attacks);
    tap(GAME_KEY_B);
    CHECK(battle.menu == BATTLE_COMMAND);
    advance(4);
    CHECK(battle.units[3].atb.remaining < before);
    tap(GAME_KEY_START);
    CHECK(battle.paused);
    before = battle.units[3].atb.remaining;
    frame = battle.action_frame;
    advance(100);
    CHECK(battle.paused && battle.units[3].atb.remaining == before && battle.action_frame == frame);
    tap(GAME_KEY_START);
    CHECK(!battle.paused);
    setup_bag(70, 1, 0xBD);
    advance(84);
    tap(GAME_KEY_A);
    tap(GAME_KEY_DOWN);
    tap(GAME_KEY_A);
    CHECK(battle.menu == BATTLE_ITEMS);
    before = battle.units[3].atb.remaining;
    advance(12);
    CHECK(battle.units[3].atb.remaining < before);
    return 0;
}

static int test_committed_turn_and_defeat(void)
{
    unsigned i, attacks;
    setup(70, 1);
    advance(84);
    tap(GAME_KEY_A);
    tap(GAME_KEY_A);
    tap(GAME_KEY_A);
    CHECK(battle.units[0].atb.phase == CT_ATB_COMMITTED);
    CHECK(battle.units[0].atb.remaining == 0 && battle.selected == BATTLE_NONE);
    for (i = 0; i < 300 && battle.action; ++i) {
        battle_tick(&battle, &vm, (uint16_t)((i & 1) ? 0 : GAME_KEY_A));
    }
    CHECK(!battle.action && battle.attacks == 1);
    CHECK(battle.units[0].atb.phase == CT_ATB_CHARGING && battle.units[0].atb.remaining > 0);
    attacks = battle.attacks;
    advance(10);
    CHECK(battle.attacks == attacks && battle.selected == BATTLE_NONE);
    setup(1, 1);
    for (i = 0; i < 2000 && (battle.phase == BATTLE_INTRO || battle.phase == BATTLE_RUNNING); ++i) {
        battle_tick(&battle, &vm, 0);
    }
    CHECK(battle.phase == BATTLE_DEFEAT);
    CHECK(battle.units[0].stats.hp == 0 && (battle.units[0].stats.status & 0x80));
    CHECK(!battle.rewards_applied && event_gold(&vm) == 400);
    CHECK(ct_battle_u16(vm.system + 0x2613) == 0);
    CHECK(vm.global[0x1ec] == 1);
    /* The original Gato D8's second operand20 allows the loss script to
       resume. Without it, an ordinary defeat must not return to play. */
    for (i = 0; i < 100; i++) {
        CHECK(!battle_tick(&battle, &vm, 0));
    }
    vm.system[0x2a1f] = 0x20;
    CHECK(battle_tick(&battle, &vm, 0));
    battle_finish(&battle, &vm);
    CHECK(battle.phase == BATTLE_OFF && vm.global[0x1ec] == 1);
    CHECK(!(vm.system[0x117] & 1) && (vm.system[0x118] & 1));
    CHECK(ct_battle_u16(vm.system + 0x2603) == 1 && !vm.system[0x261d]);
    CHECK(!battle.rewards_applied && event_gold(&vm) == 400);
    for (i = 1; i < 7; i++) {
        CHECK(ct_battle_u16(vm.system + 0x2603 + i * 80) > 0);
    }
    return 0;
}

static int test_original_growth_and_tech_progression(void)
{
    unsigned flags;
    setup(70, 1);
    flags = battle_stats_reward(&vm, 0, 6, 3);
    CHECK(!flags && ct_battle_u16(vm.system + 0x2613) == 6);
    CHECK(ct_battle_u16(vm.system + 0x262b) == 14 && ct_battle_u16(vm.system + 0x262d) == 2);
    CHECK(vm.system[0x2830] == 0 && !(vm.system[0x2837] & 0x80));
    flags = battle_stats_reward(&vm, 0, 0, 3);
    CHECK(flags & CT_BATTLE_REWARD_SINGLE);
    CHECK(vm.system[0x2830] == 1 && (vm.system[0x2837] & 0x80));
    CHECK(ct_battle_u16(vm.system + 0x262d) == 89);
    /* Original F623 independently executed on the raw Crono ROM sheet in
       tools/checks/test_battle_math_rom.py: level2, max83/10, core06090C05080803. */
    flags = battle_stats_reward(&vm, 0, 14, 0);
    CHECK(flags & CT_BATTLE_REWARD_LEVEL);
    CHECK(vm.system[0x2612] == 2 && ct_battle_u16(vm.system + 0x2613) == 20);
    CHECK(ct_battle_u16(vm.system + 0x2605) == 83 && ct_battle_u16(vm.system + 0x2609) == 10);
    CHECK(vm.system[0x260b] == 6 && vm.system[0x260c] == 9 && vm.system[0x260d] == 12);
    CHECK(vm.system[0x260e] == 5 && vm.system[0x260f] == 8 && vm.system[0x2610] == 8 &&
          vm.system[0x2611] == 3);
    CHECK(ct_battle_u16(vm.system + 0x2603) == 70 && ct_battle_u16(vm.system + 0x2607) == 8);
    CHECK(ct_battle_u16(vm.system + 0x262b) == 40 && ct_battle_u16(vm.system + 0x262d) == 89);
    return 0;
}

static int test_gato_scripted_loss_after_target_ko(void)
{
    unsigned i, done = 0;
    /* The actual Gato ladder alternates punch, movement and tech10hex.
       With both PCs at1HP it must re-target after Crono falls, execute
       the source minimum-one song, then resume the scripted loss. */
    setup(1, 1);
    vm.system[0x2981] = 1;
    vm.party_actors[1] = 1;
    vm.system[0x2653] = 1;
    vm.system[0x2654] = 0;
    vm.system[0x2a1f] = 0x20;
    vm.actors[1].sprite = 1;
    vm.system[0x1102] = 1;
    vm.actors[2].dead = 1;
    vm.actors[2].visible = 0;
    vm.actors[3].sprite = 256 + CT_BATTLE_ENEMY_GATO;
    vm.system[0x1106] = 6;
    battle_begin(&battle, &vm);
    for (i = 0; i < 5000 && battle.phase != BATTLE_UNSUPPORTED; i++) {
        if (battle_tick(&battle, &vm, 0)) {
            done = 1;
            break;
        }
    }
    CHECK(done && battle.phase == BATTLE_DEFEAT && !battle.unsupported_op);
    CHECK(!battle.attacks && battle.enemy_attacks >= 2);
    CHECK(!battle.units[0].stats.hp && !battle.units[1].stats.hp);
    CHECK(vm.global[0x1ec] == 1 && !battle.rewards_applied);
    battle_finish(&battle, &vm);
    CHECK(ct_battle_u16(vm.system + 0x2603) == 1 && ct_battle_u16(vm.system + 0x2653) == 1);
    CHECK(!vm.system[0x261d] && !vm.system[0x266d]);
    CHECK(vm.global[0x1ec] == 1 && !vm.global[0x52] && event_gold(&vm) == 400);
    CHECK(!vm.actors[3].dead && vm.actors[3].visible);
    return 0;
}

static int check_gato_song_target_tracks_and_pause(unsigned entry_hp)
{
    unsigned i, hp, old_strikes, old_completions;
    int gx, gy, tx, ty;
    setup(70, 1);
    vm.system[0x2981] = 1;
    vm.party_actors[1] = 1;
    vm.system[0x2653] = (uint8_t)entry_hp;
    vm.system[0x2654] = 0;
    vm.actors[1].sprite = 1;
    vm.system[0x1102] = 1;
    vm.actors[2].dead = 1;
    vm.actors[2].visible = 0;
    vm.actors[3].sprite = 256 + CT_BATTLE_ENEMY_GATO;
    vm.system[0x1106] = 6;
    battle_begin(&battle, &vm);
    battle.phase = BATTLE_RUNNING;
    battle.units[3].planned = 1;
    battle.units[3].planned_op = 2;
    battle.units[3].planned_arg = 0x10;
    battle.units[3].planned_target = 1;
    battle.units[3].atb.phase = CT_ATB_READY;
    battle.units[3].atb.remaining = 0;
    battle.units[3].movement.mode = 0;
    battle.turn_unit = 3; /* C1/847E: the turn channel offers this enemy */
    battle_tick(&battle, &vm, 0);
    CHECK(battle.action && battle.choreographed && battle.actor == 3 && battle.victim == 1);
    CHECK(battle.animation.argument == 0x10 && battle.animation.frame == 0);
    hp = battle.units[1].stats.hp;
    gx = vm.actors[3].x;
    gy = vm.actors[3].y;
    tx = vm.actors[1].x;
    ty = vm.actors[1].y;
    old_strikes = battle.animation_strikes;
    old_completions = battle.animation_completions;
    for (i = 1; i <= 309; i++) {
        if (i == 100) {
            battle_tick(&battle, &vm, GAME_KEY_START);
            CHECK(battle.paused && battle.animation.frame == 99 && battle.units[1].hurt == 124);
            advance(3);
            CHECK(battle.animation.frame == 99 && battle.units[1].hurt == 124);
            battle_tick(&battle, &vm, GAME_KEY_START);
            CHECK(!battle.paused);
        } else {
            battle_tick(&battle, &vm, 0);
        }
        CHECK(battle.animation.frame == i);
        CHECK(vm.actors[3].x == gx && vm.actors[3].y == gy && vm.actors[1].x == tx &&
              vm.actors[1].y == ty);
        CHECK(battle.animation_strikes == old_strikes + (i >= 244));
        CHECK(!battle.units[1].flash);
        if (i >= 42 && i < 223) {
            CHECK(battle.units[1].pose.window == CT_BATTLE_FLINCH && battle.units[1].hurt);
            CHECK(vm.actors[1].animation == 0x5C); /* original right-facing09 */
        }
        if (i >= 223 && i < 309) {
            CHECK(!battle.units[1].hurt && battle.units[1].pose.window == CT_BATTLE_IDLE);
        }
        if (i == 244) {
            CHECK(battle.units[1].popup == 57 && battle.damage == 1);
        }
        CHECK(battle.units[1].stats.hp == hp - (i == 309));
    }
    CHECK(!battle.action && battle.phase == BATTLE_RUNNING && battle.enemy_attacks == 1);
    CHECK(battle.animation_completions == old_completions + 1);
    CHECK(vm.actors[3].facing == 2); /* no restore to its pre-cast field face */
    return 0;
}

static int test_gato_song_target_tracks_and_pause(void)
{
    CHECK(!check_gato_song_target_tracks_and_pause(65));
    CHECK(!check_gato_song_target_tracks_and_pause(1));
    return 0;
}

#include "battle_aim_fixtures.inc"

/* Stand the fixture's party and enemies where the original routine had them. */
static void aim_arena(const struct AimFixture *f)
{
    unsigned seat;

    setup(70, 0);
    advance(84);
    battle.arena_x = battle.arena_y = 0;
    vm.actor_count = BATTLE_UNITS;
    battle.present = f->present;
    for (seat = 0; seat < BATTLE_UNITS; ++seat) {
        CtBattleUnit *u = battle.units + seat;
        EventActor *a = vm.actors + seat;

        if (seat && seat != BATTLE_PARTY_SEATS) {
            *u = battle.units[seat < BATTLE_PARTY_SEATS ? 0 : BATTLE_PARTY_SEATS];
            *a = vm.actors[seat < BATTLE_PARTY_SEATS ? 0 : 1];
        }
        u->actor = (uint8_t)seat;
        u->present = (uint8_t)(f->present >> seat & 1);
        u->hidden = 0;
        u->movement.period = 0;
        u->atb.remaining = 255;
        if (seat < BATTLE_PARTY_SEATS) {
            u->id = f->roster[seat];
        }
        if (seat < BATTLE_PARTY_SEATS) {
            int fallen = f->fallen >> seat & 1;

            u->stats.hp = fallen ? 0 : 70;
            u->stats.status = (uint8_t)(fallen ? 0x80 : 0);
        }
        a->x = f->x[seat];
        a->y = f->y[seat];
        a->fixed_x = a->x * 16;
        a->fixed_y = a->y * 16;
    }
}

/* The cursor's first seat, its walk and the lit seats of every target group,
   as C1/1F79 and C1/1561 give them for the same arenas. */
static int test_aiming_matches_original(void)
{
    static const uint16_t pad[4] = {GAME_KEY_RIGHT, GAME_KEY_LEFT, GAME_KEY_DOWN, GAME_KEY_UP};
    unsigned i, step, key, list;

    for (i = 0; i < sizeof(aim_fixtures) / sizeof(aim_fixtures[0]); ++i) {
        const struct AimFixture *f = aim_fixtures + i;

        aim_arena(f);
        battle.selected = f->chooser;
        battle.menu_open = 1;
        battle.cursor = f->tech ? BATTLE_TECH : BATTLE_ATTACK;
        battle.choice_items[0] = f->tech;
        battle.choice_count = 1;
        battle.choice_cursor = 0;
        battle.menu = f->tech ? BATTLE_TECHS : BATTLE_COMMAND;
        list = battle.menu;
        battle_aim_open(&battle, &vm);
        battle_tick(&battle, &vm, 0);
        if (!f->lit[0]) {
            /* $9613 bit 7: with nobody to reach, targeting never opens. */
            CHECK(battle.menu == list);
            continue;
        }
        for (step = 0;; ++step) {
            CHECK(battle.menu == BATTLE_TARGET);
            CHECK(battle.target_set == f->lit[step]);
            CHECK(battle.target_all || battle.target == f->cursor[step]);
            if (step == AIM_PRESSES) {
                break;
            }
            for (key = 0; !(f->presses[step] >> key & 1); ++key) {}
            tap(pad[key]);
        }
    }
    return 0;
}

/* C1/1369 and C1/1498 leave the list open when nobody fits the choice, and C1/1564
   returns to it when the last one stops fitting: Life with every member standing. */
static int test_aim_needs_somebody(void)
{
    enum { LIFE = 6 };

    const struct AimFixture *f = aim_fixtures;

    while (f->tech != LIFE || !f->fallen) {
        ++f;
    }
    aim_arena(f);
    battle.selected = f->chooser;
    battle.menu_open = 1;
    battle.menu = BATTLE_TECHS;
    battle.cursor = BATTLE_TECH;
    battle.choice_items[0] = f->tech;
    battle.choice_count = 1;
    battle.choice_cursor = 0;
    battle_aim_open(&battle, &vm);
    CHECK(battle.menu == BATTLE_TARGET && battle.target < BATTLE_PARTY_SEATS);
    for (unsigned seat = 0; seat < BATTLE_PARTY_SEATS; ++seat) {
        battle.units[seat].stats.hp = 70;
        battle.units[seat].stats.status = 0;
    }
    battle_tick(&battle, &vm, 0);
    CHECK(battle.menu == BATTLE_TECHS && !battle.target_set);
    battle_aim_open(&battle, &vm);
    CHECK(battle.menu == BATTLE_TECHS && battle.target == BATTLE_NONE);
    return 0;
}

/* The cursor keeps its place in the list as units leave it. */
static int test_aim_keeps_its_place(void)
{
    setup(70, 1);
    advance(84);
    tap(GAME_KEY_A);
    tap(GAME_KEY_A);
    CHECK(battle.menu == BATTLE_TARGET && battle.target == 3);
    battle.units[3].stats.hp = 0;
    tap(0);
    CHECK(battle.target == 4 && battle.target_set == (1u << 4));
    tap(GAME_KEY_DOWN);
    CHECK(battle.target == 5);
    battle.units[5].stats.hp = 0;
    tap(0);
    CHECK(battle.target == 4);
    return 0;
}

/* An attack whose target fell draws among all the living enemies (C1/D677). */
static int test_queued_attack_draws_a_new_target(void)
{
    enum { ATTACK = 1, FALLEN_SEAT = 4, SEEDS = 16 };

    unsigned seed, drawn = 0;

    for (seed = 0; seed < SEEDS; ++seed) {
        CtBattleUnit *u = battle.units;
        CtBattleRng rng;
        unsigned seat;

        setup(70, 1);
        advance(84);
        battle.units[FALLEN_SEAT].stats.hp = 0;
        battle.rng.index = (uint8_t)seed;
        rng = battle.rng;
        do {
            seat = battle_math_random(&rng, BATTLE_UNITS, BATTLE_PARTY_SEATS);
        } while (seat != 3 && seat != 5);
        u->queued = 1;
        u->queued_members = 1;
        u->command = ATTACK;
        u->target = FALLEN_SEAT;
        battle_tick(&battle, &vm, 0);
        CHECK(battle.action && battle.actor == 0 && battle.victim == seat);
        drawn |= 1u << seat;
    }
    CHECK(drawn == ((1u << 3) | (1u << 5)));
    return 0;
}

/* A Tonic for a member who fell first is not used, and the turn is gone. */
static int test_queued_item_for_a_fallen_member_is_lost(void)
{
    enum { ITEM = 3, TONIC = 0xBD };

    CtBattleUnit *u = battle.units;

    setup_bag(70, 1, TONIC);
    advance(84);
    battle.units[1] = battle.units[0];
    battle.units[1].stats.hp = 0;
    battle.units[1].stats.status |= 0x80;
    u->queued = 1;
    u->queued_members = 1;
    u->command = ITEM;
    u->ai.args[4] = TONIC;
    u->target = 1;
    battle_tick(&battle, &vm, 0);
    CHECK(!battle.action && !u->queued && u->atb.phase == CT_ATB_CHARGING);
    CHECK(vm.system[0x2400] == TONIC && vm.system[0x2500] == 1);
    return 0;
}

static int test_killed_counter_does_not_block_dissolve(void)
{
    unsigned i;
    setup(70, 1);
    advance(84);
    tap(GAME_KEY_A);
    tap(GAME_KEY_A);
    CHECK(battle.menu == BATTLE_TARGET && battle.target == 3);
    tap(GAME_KEY_A);
    CHECK(battle.action && battle.actor == 0 && battle.victim == 3);
    /* A reaction still owed when the enemy falls is dropped. */
    battle.units[3].counter = 4;
    for (i = 0; i < 360 && battle.action; ++i) {
        battle_tick(&battle, &vm, 0);
    }
    CHECK(!battle.action && battle.attacks == 1);
    CHECK(battle.units[3].stats.hp == 0 && battle.units[3].counter == 0);
    CHECK((battle.dying & (1u << 3)) && vm.actors[1].visible);
    battle.script.sound_count = 0;
    advance(1);
    CHECK(battle.script.sound_count == 1 && battle.script.sound[0].command == 0x18 &&
          battle.script.sound[0].id == 0x95);
    advance(45);
    CHECK(!battle.dying && battle.death_actor == BATTLE_NONE);
    CHECK(!vm.actors[1].visible && battle.phase == BATTLE_RUNNING);
    CHECK(battle.units[4].stats.hp == 13 && battle.units[5].stats.hp == 13);
    CHECK(vm.actors[2].visible && vm.actors[3].visible);
    return 0;
}

/* C1/2701 measures tiles from the arena bytes $1D0C/$1D23, not from map
   pixels: two Imps 63 pixels apart are three tiles apart at camera x 0 and
   four at camera x 1, so only the first camera puts both inside Cyclone. */
static int cyclone_set_at_camera(int camera_x)
{
    unsigned i;
    setup(70, 1);
    battle_stats_reward(&vm, 0, 6, 3);
    battle_stats_reward(&vm, 0, 0, 3);
    vm.actors[1].x = 96;
    vm.actors[2].x = 159;
    vm.actors[3].x = 232;
    for (i = 1; i < 4; ++i) {
        vm.actors[i].fixed_x = vm.actors[i].x * 16;
    }
    battle_begin(&battle, &vm);
    battle.arena_x = (int16_t)camera_x;
    advance(84);
    tap(GAME_KEY_A);
    tap(GAME_KEY_RIGHT);
    tap(GAME_KEY_A);
    tap(GAME_KEY_A);
    if (battle.menu != BATTLE_TARGET) {
        return -1;
    }
    while (battle.target != 3) {
        unsigned before = battle.target;
        tap(GAME_KEY_LEFT);
        if (battle.target == before) {
            return -1;
        }
    }
    return battle.target_set;
}

static int test_cyclone_radius_uses_arena_tiles(void)
{
    CHECK(cyclone_set_at_camera(0) == 0x18);
    CHECK(cyclone_set_at_camera(1) == 0x08);
    return 0;
}

static int test_controller_cyclone_area_and_mp(void)
{
    unsigned i;
    setup(70, 1);
    battle_stats_reward(&vm, 0, 6, 3);
    battle_stats_reward(&vm, 0, 0, 3);
    CHECK(vm.system[0x2830] == 1 && (vm.system[0x2837] & 0x80));
    /* Prepare a compact field fixture before beginning combat: every Imp is
       within Cyclone's original three-metatile radius of the selected Imp. */
    for (i = 1; i < 4; ++i) {
        vm.actors[i].x = (int16_t)(104 + (i - 1) * 16);
        vm.actors[i].fixed_x = vm.actors[i].x * 16;
    }
    battle_begin(&battle, &vm);
    advance(84);
    tap(GAME_KEY_A);
    tap(GAME_KEY_RIGHT);
    tap(GAME_KEY_A);
    CHECK(battle.menu == BATTLE_TECHS && battle.choice_count == 1 && battle.choice_items[0] == 1);
    tap(GAME_KEY_A);
    CHECK(battle.menu == BATTLE_TARGET && battle.target == 3);
    /* Cyclone's radius lights all three Imps; the cursor stays on one. */
    CHECK(battle.target_set == 0x38 && !battle.target_all);
    tap(GAME_KEY_A);
    CHECK(battle.action && battle.action_kind == 2 && battle.action_item == 1);
    CHECK(battle.units[0].stats.mp == 6 && battle.hit_set == 0x38);
    /* CE/0909 runs the source tracks, including their sound commands. */
    CHECK(battle.choreographed == 2 && battle.script.on);
    for (i = 0; i < 400 && battle.action; ++i) {
        battle_tick(&battle, &vm, 0);
    }
    CHECK(!battle.action && battle.attacks == 1 && vm.actors[0].x == 64 && vm.actors[0].y == 96);
    for (i = 0; i < 400 && battle.phase == BATTLE_RUNNING; ++i) {
        battle_tick(&battle, &vm, 0);
    }
    CHECK(battle.phase == BATTLE_VICTORY && battle.attacks == 1 && !battle.enemy_attacks);
    for (i = 3; i < 6; ++i) {
        CHECK(battle.units[i].stats.hp == 0 && (battle.units[i].stats.status & 0x80));
    }
    CHECK(battle.reward_xp == 6 && battle.reward_gold == 36 && battle.reward_tp == 3);
    CHECK(battle.units[0].stats.mp == 6 && ct_battle_u16(vm.system + 0x2607) == 6);
    CHECK(ct_battle_u16(vm.system + 0x2613) == 12 && event_gold(&vm) == 436);
    return 0;
}

/* With one of everything in the bag, the fight's list holds only what can be
   used there: no weapon, armour or accessory, whose ids end at $BB. */
static int test_item_list_has_no_equipment(void)
{
    enum {
        ITEMS = 0xF2,
        LAST_EQUIPMENT = 0xBB,
        BAG_IDS = 0x2400,
        BAG_COUNTS = 0x2500,
        USABLE = 0x80
    };

    setup_bag(20, 0, 0xBD);
    for (unsigned item = 1; item < ITEMS; ++item) {
        vm.system[BAG_IDS + item] = (uint8_t)item;
        vm.system[BAG_COUNTS + item] = 1;
    }
    advance(84);
    tap(GAME_KEY_A);
    tap(GAME_KEY_DOWN);
    tap(GAME_KEY_A);
    CHECK(battle.menu == BATTLE_ITEMS && battle.choice_count == 14);
    for (unsigned i = 0; i < battle.choice_count; ++i) {
        unsigned item = battle.choice_items[i];
        CHECK(item > LAST_EQUIPMENT);
        CHECK(ct_battle_item_battle[item - LAST_EQUIPMENT - 1][0] & USABLE);
    }
    return 0;
}

static int test_controller_item_consumption(void)
{
    unsigned i;
    setup_bag(20, 0, 0xBD);
    advance(84);
    tap(GAME_KEY_A);
    tap(GAME_KEY_DOWN);
    tap(GAME_KEY_A);
    CHECK(battle.menu == BATTLE_ITEMS && battle.choice_count == 1 &&
          battle.choice_items[0] == 0xBD);
    tap(GAME_KEY_A);
    CHECK(battle.menu == BATTLE_TARGET && battle.target == 0);
    tap(GAME_KEY_A);
    CHECK(battle.action && battle.action_kind == 3 && battle.action_item == 0xBD);
    CHECK(battle.units[0].stats.hp == 20 && vm.system[0x2500] == 1);
    /* Tonic's own script, CD:5C26[1] -> CD:63F0[1] (the SNES spends ~166 frames). */
    CHECK(battle.choreographed == 2);
    for (i = 0; i < 400 && battle.action; ++i) {
        battle_tick(&battle, &vm, 0);
    }
    CHECK(!battle.action && battle.phase == BATTLE_RUNNING);
    CHECK(battle.units[0].stats.hp == 70 && ct_battle_u16(vm.system + 0x2603) == 70);
    CHECK(!vm.system[0x2400] && !vm.system[0x2500]);
    CHECK(!battle.attacks && !battle.enemy_attacks && battle.units[0].stats.mp == 8);
    CHECK(battle.units[0].atb.phase == CT_ATB_CHARGING && battle.units[0].atb.remaining == 72);
    return 0;
}

static int test_gato_counter_preserves_normal_atb(void)
{
    unsigned i, remaining, phase, normal_pc, planned_op, planned_arg, planned_target;
    setup(70, 1);
    vm.actor_count = 2;
    vm.actors[1].sprite = 256 + CT_BATTLE_ENEMY_GATO;
    vm.system[0x1102] = 6; /* Non-removable encounter actor, like the Fair. */
    battle_begin(&battle, &vm);
    advance(84);
    CHECK(battle.present == 9 && battle.units[3].stats.hp == 76);
    tap(GAME_KEY_A);
    tap(GAME_KEY_A);
    tap(GAME_KEY_A);
    for (i = 0; i < 240 && !(battle.action && battle.action_counter); ++i) {
        battle_tick(&battle, &vm, 0);
    }
    CHECK(battle.phase == BATTLE_RUNNING && battle.action && battle.action_counter);
    CHECK(battle.actor == 3 && battle.victim == 0 && battle.attacks == 1);
    remaining = battle.units[3].atb.remaining;
    phase = battle.units[3].atb.phase;
    normal_pc = battle.units[3].ai.pc;
    planned_op = battle.units[3].planned_op;
    planned_arg = battle.units[3].planned_arg;
    planned_target = battle.units[3].planned_target;
    CHECK(remaining > 0 && remaining < 102 && phase == CT_ATB_CHARGING);
    for (i = 0; i < 240 && battle.action; ++i) {
        battle_tick(&battle, &vm, 0);
    }
    CHECK(!battle.action && battle.phase == BATTLE_RUNNING && battle.enemy_attacks == 1);
    CHECK(battle.units[0].stats.hp > 0 && battle.units[0].stats.hp < 70);
    /* The source reaction is timer-independent: neither counter dispatch nor
       completion consumes/reloads the autonomous turn's gauge or AI cursor. */
    CHECK(battle.units[3].atb.remaining == remaining && battle.units[3].atb.phase == phase);
    CHECK(battle.units[3].ai.pc == normal_pc);
    CHECK(battle.units[3].planned_op == planned_op && battle.units[3].planned_arg == planned_arg &&
          battle.units[3].planned_target == planned_target);
    CHECK(!battle.rewards_applied && event_gold(&vm) == 400);
    return 0;
}

static int test_ai_plans_movement_while_charging(void)
{
    unsigned pc, phase, cadence;
    int x, y;
    setup(70, 1);
    y = vm.actors[1].fixed_y >> 4;
    advance(84);
    CHECK(battle.units[3].planned && battle.units[3].planned_op == 1 &&
          battle.units[3].planned_arg == 0);
    CHECK(battle.units[3].planned_target == 0 && battle.units[3].movement.mode == 1);
    pc = battle.units[3].ai.pc;
    CHECK(pc == 0x8F9A); /* original first entry already committed exactly once */
    advance(24);
    CHECK(!battle.action && !battle.enemy_attacks);
    CHECK(vm.actors[1].x > 100 && vm.actors[1].x <= 104 &&
          vm.actors[1].y == y); /* mid-leg; exact frames: tools/checks/battle_trace.py */
    CHECK(battle.units[3].ai.pc == pc && battle.units[3].planned_op == 1);
    tap(GAME_KEY_START);
    phase = battle.units[3].movement.phase;
    cadence = battle.units[3].movement.cadence;
    x = vm.actors[1].x;
    y = vm.actors[1].y;
    advance(100);
    CHECK(battle.paused && vm.actors[1].x == x && vm.actors[1].y == y);
    CHECK(battle.units[3].movement.phase == phase && battle.units[3].movement.cadence == cadence);
    setup_bag(70, 0, 0xBD);
    advance(84);
    tap(GAME_KEY_A);
    tap(GAME_KEY_DOWN);
    tap(GAME_KEY_A);
    CHECK(battle.menu == BATTLE_ITEMS);
    phase = battle.units[3].movement.phase;
    cadence = battle.units[3].movement.cadence;
    x = vm.actors[1].x;
    y = vm.actors[1].y;
    advance(40);
    CHECK(vm.actors[1].x == x && vm.actors[1].y == y && battle.units[3].movement.phase == phase);
    CHECK(battle.units[3].movement.cadence == cadence && battle.units[3].ai.pc == pc);
    return 0;
}

static void ready_far_imp(void)
{
    setup(70, 1);
    vm.actor_count = 2;
    battle_begin(&battle, &vm);
    advance(82);
    /* Source-sized arena fixture: Crono64, Imp104 (40px). Keep the PC
       unqueued and put only the enemy gauge at zero. */
    battle.units[0].atb.remaining = 100;
    battle.units[0].atb.phase = CT_ATB_CHARGING;
    battle.units[3].atb.remaining = 0;
    battle.units[3].atb.phase = CT_ATB_READY;
}

/* A wall two tiles wide between Crono and the Imp of ready_far_imp(). */
static int wall_between(void *context, const EventActor *actor, int x, int y)
{
    enum { WALL_LEFT = 64, WALL_RIGHT = 96 };

    (void)context;
    (void)actor;
    (void)y;
    return x >= WALL_LEFT && x < WALL_RIGHT ? CT_BATTLE_MOVE_SOLID : 0;
}

/* DIV-052: an enemy that a wall keeps from its target strikes once the wall has held it for
   four seconds with a full gauge, and not before. */
static int test_walled_enemy_strikes(void)
{
    enum { SHORTEST = 240, LONGEST = 300 };

    unsigned frames = 0;

    ready_far_imp();
    battle_set_movement_collision(&battle, wall_between, 0);
    while (!battle.action && frames < LONGEST) {
        battle_tick(&battle, &vm, 0);
        ++frames;
    }
    CHECK(battle.action && battle.actor == 3 && battle.victim == 0);
    CHECK(frames > SHORTEST && !battle.units[3].wall_wait);
    return 0;
}

/* C1:3364-3405: a new movement mode changes which pose comes next. The pose on show keeps
   its time, so an enemy that walks and stops does not flicker. */
static int test_movement_keeps_the_pose_timer(void)
{
    enum { FRAMES = 120 };

    unsigned changes = 0;

    ready_far_imp();
    for (unsigned i = 0; i < FRAMES && !battle.action; i++) {
        CtBattlePose before = battle.units[3].pose;

        battle_tick(&battle, &vm, 0);
        if (battle.action || battle.units[3].pose.window == before.window) {
            continue;
        }
        ++changes;
        CHECK(battle.units[3].pose.mode == CT_POSE_LOOP);
        CHECK(battle.units[3].pose.cursor == before.cursor || before.dwell <= 1);
    }
    CHECK(changes);
    return 0;
}

/* A switch of Ozzie's that has been hit ends its fight: nobody gets another command while the
   answer to the hit runs. An untouched one leaves the menus open. */
static int test_hit_switch_closes_the_menus(void)
{
    ready_far_imp();
    battle.units[0].atb.remaining = 0;
    battle.units[0].atb.phase = CT_ATB_READY;
    battle.units[3].atb.remaining = 100;
    battle.units[3].atb.phase = CT_ATB_CHARGING;
    battle.units[3].saved.sprite = CT_BATTLE_SWITCH_SPRITE;
    battle_tick(&battle, &vm, 0);
    CHECK(battle.selected == 0);
    battle_tick(&battle, &vm, GAME_KEY_A);
    CHECK(battle.selected == 0 && battle.menu_open);

    --battle.units[3].stats.hp;
    battle.units[3].counter = 1;
    battle_tick(&battle, &vm, 0);
    CHECK(battle.selected == BATTLE_NONE && !battle.menu_open && battle.menu == BATTLE_COMMAND);
    battle_tick(&battle, &vm, GAME_KEY_A);
    CHECK(battle.selected == BATTLE_NONE && !battle.menu_open);
    return 0;
}

static int test_ready_approach_requires_arrival_but_counter_does_not(void)
{
    unsigned i, pc;
    ready_far_imp();
    CHECK(battle.phase == BATTLE_RUNNING && battle.present == 9);
    /* ATB zero alone cannot dispatch while the approach runs; exact frames
       are compared with the SNES by tools/checks/battle_trace.py. */
    for (i = 1; i <= 120 && !battle.action; i++) {
        pc = battle.units[3].ai.pc;
        battle.turn_unit = 3;
        battle_tick(&battle, &vm, 0);
        if (!battle.action) {
            CHECK(battle.units[3].atb.phase == CT_ATB_READY && !battle.units[3].atb.remaining &&
                  !battle.units[3].movement.arrived);
        }
    }
    CHECK(i > 1 && vm.actors[0].x == 64);
    CHECK(battle.action && !battle.action_counter && battle.actor == 3 && battle.victim == 0);
    CHECK(battle.units[3].atb.phase == CT_ATB_COMMITTED && !battle.units[3].movement.arrived);
    CHECK(battle.units[3].ai.pc == pc && battle.units[3].planned_op == 1);

    ready_far_imp();
    battle_tick(&battle, &vm, 0);
    CHECK(!battle.action && battle.units[3].movement.mode == 1 &&
          !battle.units[3].movement.arrived);
    pc = battle.units[3].ai.pc;
    battle.units[3].counter = 1; /* a queued when-hit reaction */
    battle_tick(&battle, &vm, 0);
    CHECK(battle.action && battle.action_counter && battle.actor == 3 && battle.victim == 0);
    CHECK(!battle.units[3].movement.arrived && vm.actors[1].x - vm.actors[0].x == 40);
    CHECK(battle.units[3].atb.phase == CT_ATB_READY && !battle.units[3].atb.remaining);
    for (i = 0; i < 240 && battle.action; i++) {
        battle_tick(&battle, &vm, 0);
    }
    CHECK(!battle.action && battle.phase == BATTLE_RUNNING && battle.enemy_attacks == 1);
    CHECK(battle.units[3].atb.phase == CT_ATB_READY && !battle.units[3].atb.remaining);
    CHECK(battle.units[3].ai.pc == pc && battle.units[3].planned_op == 1 &&
          battle.units[3].planned_arg == 0);
    return 0;
}

/* An enemy tech that names itself (its record's last byte, C1/9B2A) opens
   the top box and holds the turn 11 frames before acting (CD/0295); the
   box closes CD/019D[4] = 160 frames after its tenth frame. */
static int test_enemy_tech_name_box(void)
{
    unsigned i;
    ready_far_imp();
    battle.units[3].planned = 1;
    battle.units[3].planned_op = 2;
    battle.units[3].planned_arg = 7;
    battle.units[3].planned_message = 0x50;
    battle.units[3].planned_target = 0;
    battle.units[3].movement.mode = 0;
    battle.turn_unit = 3;
    battle_tick(&battle, &vm, 0);
    CHECK(battle.box == 0x50 && battle.hold == 11 && !battle.action);
    CHECK(!strcmp(ct_battle_messages[0x50], "Lock All / Can't use techs or items!"));
    for (i = 0; i < 10; i++) {
        battle_tick(&battle, &vm, 0);
    }
    CHECK(!battle.action && battle.hold == 1);
    battle_tick(&battle, &vm, 0);
    CHECK(battle.action && battle.actor == 3 && battle.action_kind == 2 && battle.box == 0x50);
    for (i = 11; i < 400 && battle.box; i++) {
        battle_tick(&battle, &vm, 0);
    }
    CHECK(!battle.box && i == 170);
    return 0;
}

/* C1/8DB2: a planned tech at an enemy seat with no live unit ends the turn at
   mode 4, with no action and no cursor step. */
static int test_enemy_tech_missing_seat(void)
{
    uint16_t pc;
    ready_far_imp();
    battle.units[3].planned = 1;
    battle.units[3].planned_op = 2;
    battle.units[3].planned_arg = 0xB1;
    battle.units[3].planned_message = 0;
    battle.units[3].planned_target = 9;
    pc = battle.units[3].ai.pc;
    battle.turn_unit = 3;
    battle_tick(&battle, &vm, 0);
    CHECK(!battle.action && !battle.box && !battle.units[3].planned);
    CHECK(battle.units[3].movement.mode == 4 && battle.units[3].ai.pc == (uint16_t)(pc - 6));
    CHECK(battle.units[3].atb.phase != CT_ATB_READY);
    return 0;
}

/* C1/8945: a poison tick runs tech 7F as an action, with PC 0 as its actor, and
   the damage lands when the script shows it. */
static int test_poison_tick_is_an_action(void)
{
    unsigned i, hp;
    ready_far_imp();
    battle.units[3].atb.remaining = 100;
    battle.units[3].atb.phase = CT_ATB_CHARGING;
    hp = battle.units[3].stats.hp;
    battle.status_amount[3] = 1;
    battle.status_poison = 1u << 3;
    battle.status_ready[0] = 3;
    battle_tick(&battle, &vm, 0);
    CHECK(battle.action && battle.actor == 0 && battle.action_kind == 6 && battle.victim == 3 &&
          !battle.status_poison);
    CHECK(battle.units[3].stats.hp == hp);
    for (i = 0; i < 300 && battle.action; i++) {
        battle_tick(&battle, &vm, 0);
    }
    CHECK(!battle.action && battle.units[3].stats.hp == hp - 1);
    return 0;
}

/* $B170 drops by one as the fight opens, so slot 2's first single-target tech
   at seat 0 reads FF and redraws until it lands on the living PC (C1/8DE4). */
static int test_slot2_opening_target_redraws(void)
{
    uint8_t before, at;
    unsigned draws = 0;
    ready_far_imp();
    battle.units[5] = battle.units[3];
    battle.units[3].atb.remaining = 100;
    battle.units[3].atb.phase = CT_ATB_CHARGING;
    battle.units[5].planned = 1;
    battle.units[5].planned_op = 2;
    battle.units[5].planned_arg = 7;
    battle.units[5].planned_message = 0;
    battle.units[5].planned_target = 0;
    battle.slot2_target_drop = 1;
    battle.turn_unit = 5;
    before = at = battle.rng.index;
    while (battle.rng.table[at] % 0x30 >> 4) {
        ++at;
        ++draws;
    }
    ++draws;
    battle_tick(&battle, &vm, 0);
    CHECK(!battle.slot2_target_drop && battle.action && battle.actor == 5 && battle.victim == 0);
    CHECK((uint8_t)(battle.rng.index - before) >= draws);
    return 0;
}

/* A ready member is highlighted first and A opens its in-panel menu
   (Attack/Tech on top, Item below; Combo, under Tech, is skipped without a
   combo). L/R move the highlight, or hand an open
   menu to the next ready member, in either direction; never from Tech,
   Item or targeting; members that are not ready are skipped; L+R together (escape)
   switches nothing. */
static int test_switch_ready_member(void)
{
    setup_bag(70, 0, 0xBD);
    vm.system[0x2830] = 1; /* Cyclone: a lit Tech the cursor may rest on */
    advance(84);
    CHECK(battle.phase == BATTLE_RUNNING && battle.selected == 0 && !battle.menu_open);
    battle.units[1] = battle.units[0];
    battle.units[2] = battle.units[0];
    tap(GAME_KEY_R);
    CHECK(battle.selected == 1 && !battle.menu_open);
    tap(GAME_KEY_L);
    tap(GAME_KEY_L);
    CHECK(battle.selected == 2 && !battle.menu_open);
    tap(GAME_KEY_A);
    CHECK(battle.menu_open && battle.cursor == 0 && battle.menu == BATTLE_COMMAND);
    tap(GAME_KEY_RIGHT);
    CHECK(battle.cursor == 1);
    tap(GAME_KEY_DOWN);
    CHECK(battle.cursor == 2);
    tap(GAME_KEY_UP);
    CHECK(battle.cursor == 1);
    tap(GAME_KEY_R);
    CHECK(battle.selected == 0 && battle.menu_open && battle.cursor == 0);
    tap(GAME_KEY_DOWN);
    tap(GAME_KEY_UP);
    CHECK(battle.cursor == 0);
    tap(GAME_KEY_A);
    CHECK(battle.menu == BATTLE_TARGET && battle.selected == 0);
    tap(GAME_KEY_R);
    CHECK(battle.selected == 0 && battle.menu == BATTLE_TARGET);
    tap(GAME_KEY_B);
    CHECK(battle.menu == BATTLE_COMMAND && battle.menu_open);
    tap(GAME_KEY_DOWN);
    tap(GAME_KEY_A);
    CHECK(battle.menu == BATTLE_ITEMS);
    tap(GAME_KEY_L);
    CHECK(battle.selected == 0 && battle.menu == BATTLE_ITEMS);
    tap(GAME_KEY_B);
    battle.units[1].atb.phase = CT_ATB_COMMITTED; /* acting: not ready */
    tap(GAME_KEY_R);
    CHECK(battle.selected == 2 && battle.menu_open);
    tap(GAME_KEY_B);
    CHECK(!battle.menu_open && battle.selected == 2);
    battle_tick(&battle, &vm, GAME_KEY_L | GAME_KEY_R);
    battle_tick(&battle, &vm, 0);
    CHECK(battle.selected == 2);
    return 0;
}

static void idle_party_bag(uint8_t item)
{
    setup_bag(70, 0, item);
    vm.actors[2] = vm.actors[1];
    vm.actors[1] = vm.actors[0];
    vm.actors[1].sprite = 1;
    vm.actors[1].y = 80;
    vm.actors[1].fixed_y = 80 * 16 - 1;
    vm.actor_count = 3;
    vm.party_actors[1] = 1;
    vm.system[0x2981] = 1;
    vm.system[0x1102] = 0;
    vm.system[0x1104] = 5;
    battle_begin(&battle, &vm);
    battle.phase = BATTLE_RUNNING;
    battle.selected = 0;
    battle.units[0].atb.phase = CT_ATB_READY;
    battle.units[1].atb.phase = CT_ATB_READY;
    battle.units[3].atb.remaining = 255;
    battle.units[3].movement.period = 0;
}

static void idle_party(void)
{
    idle_party_bag(0);
}

static int test_reserve_experience_growth_and_eligibility(void)
{
    enum {
        SHEET = 0x2600,
        SHEET_BYTES = 80,
        EXPERIENCE = 0x13,
        NEXT_XP = 0x2B,
        FIELD_STATUS = 0x1D,
        RECRUITED = 0x29AF
    };

    static const uint16_t awards[] = {0, 1, 2, 3, 4, 2500, 4369, 65535};
    unsigned index, frame, initial_xp[4], initial_tp;

    for (index = 0; index < sizeof(awards) / sizeof(awards[0]); ++index) {
        unsigned expected = (uint32_t)awards[index] * 15 / 20;

        setup(70, 1);
        battle_stats_reserve_reward(&vm, 0, awards[index]);
        CHECK(ct_battle_u16(vm.system + SHEET + EXPERIENCE) == expected);
        CHECK(ct_battle_u16(vm.system + SHEET + 3) == 70);
        CHECK(ct_battle_u16(vm.system + SHEET + 7) == 8);
        CHECK(!vm.system[SHEET + 0x16] && !vm.system[0x2830]);
        if (expected >= 20) {
            CHECK(vm.system[SHEET + 18] == 2);
            CHECK(ct_battle_u16(vm.system + SHEET + NEXT_XP) == 40);
        }
    }
    for (index = 0; index < 2; ++index) {
        setup(0, 1);
        vm.system[SHEET + 18] = 10;
        vm.system[SHEET + NEXT_XP] = 3000 & 255;
        vm.system[SHEET + NEXT_XP + 1] = 3000 >> 8;
        vm.system[SHEET + FIELD_STATUS] = index ? 128 : 0;
        battle_stats_reserve_reward(&vm, 0, 2500);
        CHECK(ct_battle_u16(vm.system + SHEET + EXPERIENCE) == 1875);
        CHECK(ct_battle_u16(vm.system + SHEET + NEXT_XP) == (index ? 3000 : 1125));
        CHECK(!ct_battle_u16(vm.system + SHEET + 3));
    }

    idle_party();
    for (index = 0; index < 4; ++index) {
        initial_xp[index] = ct_battle_u16(vm.system + SHEET + index * SHEET_BYTES + EXPERIENCE);
    }
    initial_tp = vm.system[SHEET + 2 * SHEET_BYTES + 0x16];
    vm.system[RECRUITED] = 0xE0;
    battle.units[1].stats.hp = 0;
    battle.units[1].stats.status = 128;
    battle.units[3].stats.hp = 1;
    tap(GAME_KEY_A);
    tap(GAME_KEY_A);
    tap(GAME_KEY_A);
    for (frame = 0; frame < 1000 && battle.phase == BATTLE_RUNNING; ++frame) {
        battle_tick(&battle, &vm, 0);
    }
    CHECK(frame < 1000 && battle.phase == BATTLE_VICTORY && battle.reward_xp == 2);
    CHECK(ct_battle_u16(vm.system + SHEET + EXPERIENCE) == initial_xp[0] + 2);
    CHECK(ct_battle_u16(vm.system + SHEET + SHEET_BYTES + EXPERIENCE) == initial_xp[1]);
    CHECK(ct_battle_u16(vm.system + SHEET + 2 * SHEET_BYTES + EXPERIENCE) == initial_xp[2] + 1);
    CHECK(ct_battle_u16(vm.system + SHEET + 3 * SHEET_BYTES + EXPERIENCE) == initial_xp[3]);
    CHECK(vm.system[SHEET + 2 * SHEET_BYTES + 0x16] == initial_tp);
    advance(120);
    CHECK(ct_battle_u16(vm.system + SHEET + 2 * SHEET_BYTES + EXPERIENCE) == initial_xp[2] + 1);
    return 0;
}

static int test_original_pc_idle_service(void)
{
    unsigned first, waiting, i, clock, enemy_frame;
    uint8_t dwell;
    idle_party();
    first = vm.actors[0].animation;
    waiting = vm.actors[1].animation;
    CHECK(first == (unsigned)battle_anim_entry(0, CT_BATTLE_IDLE, 0, 3, &dwell, 0));
    CHECK(battle.units[0].pose.dwell == 1); /* raw E4 dwell 5 / divisor 5 */
    advance(6);
    CHECK(vm.actors[0].animation == first && battle.units[0].pose.cursor == 0);
    battle_tick(&battle, &vm, 0);
    CHECK(battle.units[0].pose.cursor == 1);
    CHECK(vm.actors[0].animation ==
          (unsigned)battle_anim_entry(0, CT_BATTLE_IDLE, 1, 3, &dwell, 0));
    CHECK(vm.actors[1].animation == waiting && battle.pc_idle_defer == 2);
    first = vm.actors[0].animation;
    advance(12);
    CHECK(vm.actors[0].animation == first);
    battle_tick(&battle, &vm, 0); /* next visit 13 frames later */
    CHECK(battle.units[0].pose.cursor == 2 && battle.units[1].pose.cursor == 1);
    CHECK(vm.actors[1].animation == waiting);
    advance(7); /* then 7 frames, with the following PC deferred again */
    CHECK(battle.units[0].pose.cursor == 3 && battle.units[1].pose.cursor == 1);
    CHECK(vm.actors[1].animation == waiting);
    first = vm.actors[0].animation;
    battle.selected = 1;
    advance(13);
    CHECK(vm.actors[0].animation == first); /* no longer the active seat */
    CHECK(vm.actors[1].animation != waiting && battle.units[1].pose.cursor == 2);
    /* C1:106E is absent during an action: waiting PCs and enemies hold. */
    clock = battle.pc_idle_clock;
    enemy_frame = vm.actors[2].animation;
    battle.action = 1;
    battle.actor = 0;
    battle.victim = 3;
    battle.choreographed = 1;
    battle.animation.active = 0;
    for (i = 0; i < 16; i++) {
        battle_tick(&battle, &vm, 0);
    }
    CHECK(battle.pc_idle_clock == clock && vm.actors[2].animation == enemy_frame);
    return 0;
}

static int test_original_standby_facing_and_low_hp(void)
{
    static const int8_t delta[4][2] = {{0, -64}, {0, 64}, {-64, 0}, {64, 0}};
    unsigned d, i, expected;
    uint8_t dwell;
    for (d = 0; d < 4; d++) {
        setup(70, 0);
        vm.actor_count = 2;
        vm.actors[1].x = (int16_t)(64 + delta[d][0]);
        vm.actors[1].y = (int16_t)(96 + delta[d][1]);
        vm.actors[1].fixed_x = vm.actors[1].x * 16;
        vm.actors[1].fixed_y = vm.actors[1].y * 16 - 1;
        vm.actors[0].facing = (uint8_t)((d + 1) & 3);
        battle_begin(&battle, &vm);
        CHECK(vm.actors[0].facing == d);
    }
    setup(8, 0); /* 70 / 8 = 8: equality kneels, 9 HP does not. */
    CHECK(battle.units[0].pose.window == CT_BATTLE_LOW_HP);
    expected = (unsigned)battle_anim_entry(0, CT_BATTLE_LOW_HP, 0, 3, &dwell, 0);
    CHECK(vm.actors[0].animation == expected);
    setup(9, 0);
    CHECK(battle.units[0].pose.window == CT_BATTLE_IDLE);
    idle_party();
    battle.units[0].stats.hp = 8;
    advance(7);
    CHECK(battle.units[0].pose.window == CT_BATTLE_LOW_HP && battle.units[0].pose.cursor == 0);
    CHECK(vm.actors[0].animation == expected);
    advance(40);
    CHECK(vm.actors[0].animation == expected && battle.units[0].pose.cursor == 0);
    battle.units[0].stats.hp = 9;
    advance(40);
    CHECK(battle.units[0].pose.window == CT_BATTLE_IDLE);
    /* Re-aim after the nearby enemy crosses to the other side; no action
       or field facing is required to refresh the standby direction. */
    vm.actors[2].x = 0;
    vm.actors[2].fixed_x = 0;
    for (i = 0; i < 120 && vm.actors[0].facing != 2; i++) {
        battle_tick(&battle, &vm, 0);
    }
    CHECK(vm.actors[0].facing == 2);
    /* Aim naturally at the closest enemy above Crono, then choose another
       enemy to his right. A source idle re-aim between controller presses
       must keep that real standby turn rather than testing an artificial
       field-facing byte that the idle service is supposed to replace. */
    setup(70, 1);
    vm.actors[1].x = 64;
    vm.actors[1].y = 64;
    vm.actors[1].fixed_x = 64 * 16;
    vm.actors[1].fixed_y = 64 * 16 - 1;
    vm.actors[2].x = 104;
    vm.actors[2].fixed_x = 104 * 16;
    battle_begin(&battle, &vm);
    for (i = 3; i < 6; i++) {
        battle.units[i].movement.period = 0;
        battle.units[i].atb.remaining = 255;
    }
    advance(84);
    CHECK(vm.actors[0].facing == 0);
    tap(GAME_KEY_A);
    tap(GAME_KEY_A);
    CHECK(battle.target == 3);
    tap(GAME_KEY_DOWN);
    CHECK(battle.target == 4);
    tap(GAME_KEY_A);
    CHECK(battle.action && battle.actor == 0 && battle.victim == 4);
    {
        /* The attack's ROM script turns Crono to the enemy on his right and
           returns him to the standby facing afterwards. */
        unsigned faced_right = 0;
        for (i = 0; i < 300 && battle.action; i++) {
            battle_tick(&battle, &vm, 0);
            faced_right |= vm.actors[0].facing == 3;
        }
        CHECK(faced_right);
    }
    CHECK(!battle.action);
    for (i = 0; i < 120 && vm.actors[0].facing != 0; i++) {
        battle_tick(&battle, &vm, 0);
    }
    CHECK(vm.actors[0].facing == 0);
    return 0;
}

/* Crono and Marle with Aura Whirl learned (C1/CA1A's first dual record).
   Combo sits below Tech; its list shows the dual, marks Marle as the
   partner, greys it while she is not ready, and aims Aura Whirl's group 81
   at both members with no cursor. Execution is not ported, so the final A
   explains that instead of queuing anything. */
static int test_combo_menu(void)
{
    unsigned i;
    idle_party_bag(0xBD);
    vm.system[0x2830] = 1; /* Cyclone keeps Tech lit for the grid walk */
    CHECK(battle.units[1].present && battle.units[1].id == 1);
    battle.units[3].atb.phase = CT_ATB_CHARGING;
    CHECK(!battle_combo_count(&battle, &vm));
    vm.system[0x283E] = 0x80;
    CHECK(battle_combo_count(&battle, &vm) == 1);
    tap(GAME_KEY_A);
    tap(GAME_KEY_RIGHT);
    tap(GAME_KEY_DOWN);
    CHECK(battle.menu_open && battle.cursor == BATTLE_COMBO);
    tap(GAME_KEY_LEFT);
    CHECK(battle.cursor == BATTLE_ITEM);
    tap(GAME_KEY_UP);
    CHECK(battle.cursor == BATTLE_ATTACK);
    tap(GAME_KEY_RIGHT);
    tap(GAME_KEY_DOWN);
    tap(GAME_KEY_A);
    CHECK(battle.menu == BATTLE_COMBOS && battle.choice_count == 1 && battle.combo_split == 1);
    CHECK(battle.choice_items[0] == 0x39 && !battle.combo_tab && battle.combo_partners == 2);
    /* Two members: no Triple tab, so L/R keep the Double list. */
    CHECK(battle_party_size(&battle) == 2 && !battle_combo_tab_usable(&battle, &vm, 1));
    tap(GAME_KEY_R);
    CHECK(!battle.combo_tab && battle.choice_cursor == 0);
    tap(GAME_KEY_L);
    CHECK(!battle.combo_tab && battle.choice_cursor == 0);
    /* Short of MP, Tech and Combo dim; a dim Combo cannot be chosen, and
       restored MP lights it again. */
    CHECK(battle_command_usable(&battle, &vm, BATTLE_COMBO));
    battle.units[1].stats.mp = 0;
    CHECK(!battle_command_usable(&battle, &vm, BATTLE_COMBO));
    tap(GAME_KEY_B);
    CHECK(battle.menu == BATTLE_COMMAND && battle.cursor == BATTLE_COMBO);
    tap(GAME_KEY_A);
    CHECK(battle.menu == BATTLE_COMMAND && battle.menu_open);
    /* Nor can the cursor return to it while it is greyed. */
    tap(GAME_KEY_LEFT);
    CHECK(battle.cursor == BATTLE_ITEM);
    tap(GAME_KEY_RIGHT);
    CHECK(battle.cursor == BATTLE_ITEM);
    battle.units[1].stats.mp = 6;
    tap(GAME_KEY_RIGHT);
    CHECK(battle.cursor == BATTLE_COMBO);
    tap(GAME_KEY_A);
    CHECK(battle.menu == BATTLE_COMBOS);
    /* A solo party shows no Combo at all. */
    battle.units[1].present = 0;
    CHECK(!battle_combo_shown(&battle, &vm) && !battle_combo_count(&battle, &vm));
    battle.units[1].present = 1;
    CHECK(battle_command_usable(&battle, &vm, BATTLE_COMBO));
    battle.units[1].atb.phase = CT_ATB_CHARGING;
    CHECK(!battle_tech_usable(&battle, &vm, 0x39));
    tap(GAME_KEY_A);
    CHECK(battle.menu == BATTLE_COMBOS && battle.message == 4);
    battle.units[1].atb.phase = CT_ATB_READY;
    CHECK(battle_tech_usable(&battle, &vm, 0x39));
    tap(GAME_KEY_A);
    CHECK(battle.menu == BATTLE_TARGET && battle.target_all && battle.target_set == 3 &&
          battle.target == 0);
    CHECK(battle.combo_partners == 2);
    tap(GAME_KEY_DOWN);
    CHECK(battle.target == 0); /* no cursor to move */
    battle.units[0].stats.hp = 20;
    battle.units[1].stats.hp = 20;
    tap(GAME_KEY_A);
    CHECK(battle.action && battle.action_kind == 2 && battle.action_item == 0x39);
    CHECK(battle.hit_set == 3 && battle.action_members == 3);
    CHECK(battle.units[0].stats.mp == 6 && battle.units[1].stats.mp == 5);
    CHECK(battle.units[0].atb.phase == CT_ATB_COMMITTED &&
          battle.units[1].atb.phase == CT_ATB_COMMITTED);
    /* Aura Whirl runs its own script (CD:45A6[39] -> CE/320E). CC:249F[25]
       names Marle then Crono: roles 0 and 1 ($AE91, $AE97, C1/C759). */
    CHECK(battle.choreographed == 2 && battle.script.role[0] == 1 && battle.script.role[1] == 0);
    for (i = 0; i < 600 && battle.action; i++) {
        advance(1);
    }
    CHECK(!battle.action && battle.units[0].stats.hp > 20 && battle.units[1].stats.hp > 20);
    CHECK(battle.units[0].atb.phase == CT_ATB_CHARGING &&
          battle.units[1].atb.phase == CT_ATB_CHARGING);
    CHECK(!battle.units[0].queued && !battle.units[1].queued && battle.units[0].stats.mp == 6 &&
          battle.units[1].stats.mp == 5);
    return 0;
}

/* A party whose dark mage has no combination: Combo stays greyed for him, whatever his
   partners have learned together, until a triple with all three of them is learned. */
static int test_combo_magus(void)
{
    enum { MAGUS = 6, MARLE_AND_LUCCA = 0x48 - 0x39, DARK_TRIPLE = 0x70 };

    unsigned i;

    idle_party_bag(0xBD);
    vm.system[0x2981] = 1;
    vm.actors[3] = vm.actors[2];
    vm.actors[2] = vm.actors[0];
    vm.actors[2].sprite = 2;
    vm.actors[2].x = 48;
    vm.actors[2].y = 112;
    vm.actors[2].fixed_y = 112 * 16 - 1;
    vm.actor_count = 4;
    vm.party_actors[2] = 2;
    vm.system[0x2980] = MAGUS;
    vm.system[0x2982] = 2;
    vm.actors[0].sprite = MAGUS;
    for (i = 0x283E; i < 0x285C; ++i) {
        vm.system[i] = 0;
    }
    vm.system[0x283E + MARLE_AND_LUCCA / 3] = (uint8_t)(0x80 >> MARLE_AND_LUCCA % 3);
    battle_begin(&battle, &vm);
    battle.phase = BATTLE_RUNNING;
    battle.selected = 0;
    CHECK(battle.units[0].id == MAGUS && battle_party_size(&battle) == 3);
    for (i = 0; i < 3; ++i) {
        battle.units[i].atb.phase = CT_ATB_READY;
        battle.units[i].stats.mp = 99;
    }
    CHECK(battle_combo_shown(&battle, &vm));
    CHECK(!battle_combo_count(&battle, &vm) && !battle_command_usable(&battle, &vm, BATTLE_COMBO));
    battle.selected = 1;
    CHECK(battle_command_usable(&battle, &vm, BATTLE_COMBO));
    battle.selected = 0;
    vm.system[0x284D + DARK_TRIPLE - 0x66] = 0x80;
    CHECK(battle_combo_count(&battle, &vm) == 1 &&
          battle_command_usable(&battle, &vm, BATTLE_COMBO));
    CHECK(!battle_combo_tab_usable(&battle, &vm, 0) && battle_combo_tab_usable(&battle, &vm, 1));
    battle.units[2].stats.mp = 0;
    CHECK(!battle_command_usable(&battle, &vm, BATTLE_COMBO));
    return 0;
}

/* Crono, Lucca and Frog with a dual and a triple whose three members are
   all present: the Triple tab opens with L/R; once a partner is downed it
   greys and L/R stay on the Double list. */
/* Crono, Lucca and Frog, who stands at the lower left. */
static void lucca_and_frog_join(void)
{
    idle_party_bag(0xBD);
    vm.system[0x2981] = 2;
    vm.actors[1].sprite = 2;
    vm.actors[3] = vm.actors[2];
    vm.actors[2] = vm.actors[0];
    vm.actors[2].sprite = 4;
    vm.actors[2].x = 48;
    vm.actors[2].y = 112;
    vm.actors[2].fixed_y = 112 * 16 - 1;
    vm.actor_count = 4;
    vm.party_actors[2] = 2;
    vm.system[0x2982] = 4;
    vm.system[0x1104] = 0;
    vm.system[0x1106] = 5;
}

/* C1:80F4 readies the whole party of the attract demo's fights at once. The X Strike of
   record 0 then takes 2 MP from Crono and Frog and reloads their gauges alone. */
static int test_demo_party_is_ready_together(void)
{
    enum { DEMO_FLAG = 0x20, DEMO_MP = 80, X_STRIKE_COST = 2, LONGEST_ACTION = 1200 };

    unsigned i, frame;
    lucca_and_frog_join();
    battle_begin(&battle, &vm);
    CHECK(battle.units[0].atb.remaining != battle.units[1].atb.remaining ||
          battle.units[0].atb.remaining != battle.units[2].atb.remaining);

    lucca_and_frog_join();
    vm.system[SAVED_BATTLE_FLAGS] |= DEMO_FLAG;
    vm.system[SAVED_DEMO_BATTLE] = 0;
    battle_begin(&battle, &vm);
    for (i = 0; i < 3; i++) {
        CHECK(battle.units[i].atb.remaining == 1 && battle.units[i].atb.bar == 1);
    }
    for (frame = 0; frame < LONGEST_ACTION && !battle.action; frame++) {
        battle_tick(&battle, &vm, 0);
    }
    CHECK(battle.action);
    for (i = 0; i < 3; i++) {
        CHECK(battle.units[i].atb.phase != CT_ATB_CHARGING);
    }
    CHECK(battle.units[0].stats.mp == DEMO_MP - X_STRIKE_COST);
    CHECK(battle.units[1].stats.mp == DEMO_MP);
    CHECK(battle.units[2].stats.mp == DEMO_MP - X_STRIKE_COST);
    for (frame = 0; frame < LONGEST_ACTION && battle.phase == BATTLE_RUNNING; frame++) {
        battle_tick(&battle, &vm, 0);
    }
    CHECK(battle.phase == BATTLE_VICTORY);
    CHECK(battle.units[0].atb.phase == CT_ATB_CHARGING);
    CHECK(battle.units[1].atb.phase == CT_ATB_READY);
    CHECK(battle.units[2].atb.phase == CT_ATB_CHARGING);
    return 0;
}

static int test_combo_triple_tab(void)
{
    unsigned i, triple = 0;
    CtBattleTechMembers m;
    lucca_and_frog_join();
    vm.system[0x283F] = 0x80;
    vm.system[0x2991] &= 0x3F;
    battle_begin(&battle, &vm);
    battle.phase = BATTLE_RUNNING;
    battle.selected = 0;
    for (i = 0; i < 3; i++) {
        battle.units[i].atb.phase = CT_ATB_READY;
        battle.units[i].stats.mp = 99;
    }
    battle.units[3].movement.period = 0;
    battle.units[3].atb.remaining = 255;
    for (i = 0x66; i < 0x75 && !triple; i++) {
        battle_tech_members(&battle, &vm, i, &m);
        if (m.count == 3 && m.seat[0] < 3 && m.seat[1] < 3 && m.seat[2] < 3 && i != 0x74) {
            triple = i;
        }
    }
    CHECK(triple);
    vm.system[0x284D + triple - 0x66] = 0x80;
    CHECK(battle_party_size(&battle) == 3 && battle_combo_tab_usable(&battle, &vm, 1));
    tap(GAME_KEY_A);
    tap(GAME_KEY_DOWN);
    tap(GAME_KEY_RIGHT);
    tap(GAME_KEY_A);
    CHECK(battle.menu == BATTLE_COMBOS && !battle.combo_tab);
    tap(GAME_KEY_R);
    CHECK(battle.combo_tab && battle.choice_items[battle.choice_cursor] == triple);
    tap(GAME_KEY_L);
    CHECK(!battle.combo_tab);
    battle.units[2].stats.hp = 0;
    CHECK(!battle_combo_tab_usable(&battle, &vm, 1));
    tap(GAME_KEY_R);
    CHECK(!battle.combo_tab && battle.choice_cursor == 0);
    /* Revived while the list stays open: the next frame lights the tab
       (a redraw) and L/R reach it again. */
    {
        unsigned before = battle.revision;
        battle.units[2].stats.hp = 50;
        battle_tick(&battle, &vm, 0);
        CHECK(battle.revision != before && (battle.usable & 8));
    }
    tap(GAME_KEY_R);
    CHECK(battle.combo_tab);
    return 0;
}

static int test_cathedral_three_member_dual_damage(void)
{
    unsigned i;
    uint16_t preview;
    idle_party_bag(0xBD);
    vm.system[0x2981] = 2;
    vm.actors[1].sprite = 2;
    /* Third member is Frog, with a real actor and original sheet. */
    vm.actors[3] = vm.actors[2];
    vm.actors[2] = vm.actors[0];
    vm.actors[2].sprite = 4;
    vm.actors[2].x = 48;
    vm.actors[2].y = 112;
    vm.actors[2].fixed_y = 112 * 16 - 1;
    vm.actor_count = 4;
    vm.party_actors[2] = 2;
    vm.system[0x2982] = 4;
    vm.system[0x1104] = 0;
    vm.system[0x1106] = 5;
    vm.system[0x283F] = 0x80;
    battle_begin(&battle, &vm);
    battle.phase = BATTLE_RUNNING;
    battle.selected = 0;
    for (i = 0; i < 3; i++) {
        battle.units[i].atb.phase = CT_ATB_READY;
    }
    battle.units[3].movement.period = 0;
    battle.units[3].atb.remaining = 255;
    CHECK(battle.present == 15 && battle.units[1].id == 2 && battle.units[2].id == 4);
    tap(GAME_KEY_A);
    tap(GAME_KEY_DOWN);
    tap(GAME_KEY_RIGHT);
    tap(GAME_KEY_A);
    CHECK(battle.menu == BATTLE_COMBOS && battle.choice_items[0] == 0x3C);
    tap(GAME_KEY_A);
    preview = battle.target_set;
    CHECK(preview == 8);
    tap(GAME_KEY_A);
    CHECK(battle.action && battle.action_members == 3 && battle.hit_set == preview);
    CHECK(battle.units[0].stats.mp == 6 && battle.units[1].stats.mp == 13);
    CHECK(battle.units[2].stats.mp == 17 && battle.units[2].atb.phase == CT_ATB_READY);
    CHECK(battle.pending_hits[3].damage > 13 && !battle.pending_hits[3].healing);
    for (i = 0; i < 900 && battle.phase != BATTLE_VICTORY; i++) {
        battle_tick(&battle, &vm, 0);
    }
    CHECK(battle.phase == BATTLE_VICTORY && !battle.units[3].stats.hp && battle.attacks == 1);
    CHECK(battle.units[0].stats.mp == 6 && battle.units[1].stats.mp == 13);
    return 0;
}

static int test_source_slash_and_flame_toss_bands(void)
{
    static const int xy[6][2] = {{40, 80}, {100, 80}, {140, 80}, {80, 80}, {80, 112}, {80, 96}};
    unsigned which, i;
    for (which = 0; which < 2; which++) {
        setup(70, 0);
        vm.actor_count = 6;
        vm.system[0x2980] = (uint8_t)(which ? 2 : 0);
        vm.actors[0].sprite = (uint16_t)(which ? 2 : 0);
        vm.system[0x2830 + (which ? 2 : 0)] = (uint8_t)(which ? 1 : 2);
        for (i = 0; i < 6; i++) {
            if (i > 3) {
                vm.actors[i] = vm.actors[1];
            }
            vm.actors[i].x = (int16_t)xy[i][0];
            vm.actors[i].y = (int16_t)xy[i][1];
            vm.actors[i].fixed_x = xy[i][0] * 16;
            vm.actors[i].fixed_y = xy[i][1] * 16 - 1;
            if (i) {
                vm.system[0x1100 + i * 2] = 5;
            }
        }
        battle_begin(&battle, &vm);
        battle.phase = BATTLE_RUNNING;
        battle.selected = 0;
        battle.units[0].atb.phase = CT_ATB_READY;
        for (i = 3; i < 8; i++) {
            battle.units[i].movement.period = 0;
            battle.units[i].atb.remaining = 255;
        }
        tap(GAME_KEY_A);
        tap(GAME_KEY_RIGHT);
        tap(GAME_KEY_A);
        if (!which) {
            tap(GAME_KEY_RIGHT); /* Slash, after Cyclone */
        }
        tap(GAME_KEY_A);
        CHECK(battle.menu == BATTLE_TARGET);
        for (i = 0; i < 8 && battle.target != 3; i++) {
            tap(GAME_KEY_UP);
        }
        CHECK(battle.target == 3);
        /* Independent C1/25A3 execution pins these same sets. Slash extends
           beyond the cursor; Flame Toss stops there; y+16 is still inside. */
        CHECK(battle.target_set == (which ? 0xA8 : 0xB8));
        tap(GAME_KEY_A);
        CHECK(battle.action && battle.hit_set == (which ? 0xA8 : 0xB8));
    }
    return 0;
}

static int test_outcome_start_and_poison_ko(void)
{
    unsigned i;
    setup(70, 0);
    battle.phase = BATTLE_DEFEAT;
    battle.timer = 3;
    tap(GAME_KEY_START);
    CHECK(!battle.paused && battle.timer == 1);
    setup(70, 0);
    battle.phase = BATTLE_RUNNING;
    battle.units[0].stats.hp = 1;
    battle.units[0].stats.ailments = 0x40;
    battle.units[0].stats.status_timer[1] = 157;
    battle.units[0].stats.vigor = 8;
    /* The tick runs tech 7F; the KO lands when that action shows the damage. */
    for (i = 0; i < 300 && battle.phase == BATTLE_RUNNING; i++) {
        battle_tick(&battle, &vm, 0);
    }
    CHECK(battle.phase == BATTLE_DEFEAT && !battle.units[0].stats.hp && vm.global[0x1EC] == 1);
    return 0;
}

/* C1:8AF3: HP Down takes a point every 30 ticks without an action, and can end the fight. */
static int test_hp_down_ticks_and_ko(void)
{
    unsigned i;
    setup(70, 0);
    battle.phase = BATTLE_RUNNING;
    battle.units[0].atb.remaining = 255;
    battle.units[3].stats.ailments = 0x80;
    battle.units[0].stats.hp = 2;
    battle_status_inflict(&battle.units[0].stats, 1, 0x10);
    for (i = 0; i < 100 && battle.units[0].stats.hp == 2; ++i) {
        battle_tick(&battle, &vm, 0);
        CHECK(!battle.action);
    }
    CHECK(battle.units[0].stats.hp == 1 && i > 60 && battle.phase == BATTLE_RUNNING);
    for (i = 0; i < 100 && battle.phase == BATTLE_RUNNING; ++i) {
        battle_tick(&battle, &vm, 0);
    }
    CHECK(battle.phase == BATTLE_DEFEAT && !battle.units[0].stats.hp);
    setup(70, 0);
    battle.phase = BATTLE_RUNNING;
    battle.units[0].atb.remaining = 255;
    battle.units[4].present = battle.units[5].present = 0;
    battle.units[3].stats.hp = 1;
    battle_status_inflict(&battle.units[3].stats, 1, 0x10);
    battle.units[3].stats.ailments |= 0x80;
    for (i = 0; i < 600 && battle.phase == BATTLE_RUNNING; ++i) {
        battle_tick(&battle, &vm, 0);
    }
    CHECK(battle.phase == BATTLE_VICTORY && !battle.units[3].stats.hp);
    return 0;
}

static int test_mad_bat_hp_drain_span_end(void)
{
    unsigned i, drain;
    setup(70, 0);
    vm.actor_count = 2;
    vm.actors[1].sprite = 256 + 80;
    battle_begin(&battle, &vm);
    battle.phase = BATTLE_RUNNING;
    battle.units[0].atb.remaining = 255;
    battle.units[3].stats.hp = 5;
    battle.units[3].atb.phase = CT_ATB_READY;
    battle.units[3].movement.mode = 0;
    battle.units[3].movement.period = 0;
    battle.units[3].planned = 1;
    battle.units[3].planned_op = 1;
    battle.units[3].planned_arg = 1;
    battle.units[3].planned_target = 0;
    battle.turn_unit = 3;
    battle_tick(&battle, &vm, 0);
    drain = battle.pending_hits[0].drain_hp;
    CHECK(battle.action && battle.actor == 3 && drain > 0 && drain < 70);
    CHECK(battle.units[0].stats.hp == 70 && battle.units[3].stats.hp == 5);
    for (i = 0; i < 240 && battle.action; i++) {
        battle_tick(&battle, &vm, 0); /* the script, its 22-frame staging lead and 2-frame close */
    }
    CHECK(!battle.action && battle.phase == BATTLE_RUNNING);
    CHECK(battle.units[0].stats.hp == 70 - drain && battle.units[3].stats.hp == 5 + drain);
    CHECK(battle.enemy_attacks == 1);
    return 0;
}

static int test_grand_dream_uses_frog_weapon(void)
{
    unsigned i;
    idle_party();
    battle.units[2] = battle.units[0];
    battle.units[0].id = 4;
    battle.units[1].id = 1;
    battle.units[2].id = 3;
    for (i = 0; i < 3; i++) {
        battle.units[i].stats.mp = 99;
        battle.units[i].atb.phase = CT_ATB_READY;
        battle.units[i].queued = 0;
    }
    vm.system[0x2600 + 3 * 80 + 0x29] = 0x42;
    vm.system[0x2600 + 4 * 80 + 0x29] = 0;
    CHECK(!battle_tech_usable(&battle, &vm, 0x74));
    vm.system[0x2600 + 3 * 80 + 0x29] = 0;
    vm.system[0x2600 + 4 * 80 + 0x29] = 0x42;
    CHECK(battle_tech_usable(&battle, &vm, 0x74));
    return 0;
}

/* Two columns: Left/Right in reading order, Up/Down by line, both wrap;
   the first visible line follows the cursor. */
static int test_tech_list_grid(void)
{
    setup(70, 0);
    vm.system[0x2830] = 5;
    vm.system[0x2837] = 0xF8;
    vm.system[0x2991] &= 0x3F; /* cursor memory off: earlier tests left Crono's */
    battle_begin(&battle, &vm);
    advance(84);
    tap(GAME_KEY_A);
    tap(GAME_KEY_RIGHT);
    tap(GAME_KEY_A);
    CHECK(battle.menu == BATTLE_TECHS && battle.choice_count == 5 && battle.choice_cursor == 0);
    CHECK(battle_command_usable(&battle, &vm, BATTLE_TECH));
    battle.units[0].stats.mp = 0;
    CHECK(!battle_command_usable(&battle, &vm, BATTLE_TECH));
    battle.units[0].stats.mp = 8;
    CHECK(battle_command_usable(&battle, &vm, BATTLE_TECH));
    tap(GAME_KEY_RIGHT);
    CHECK(battle.choice_cursor == 1);
    tap(GAME_KEY_DOWN);
    CHECK(battle.choice_cursor == 3 && battle.choice_top == 0);
    tap(GAME_KEY_DOWN);
    CHECK(battle.choice_cursor == 4 && battle.choice_top == 1);
    tap(GAME_KEY_DOWN);
    CHECK(battle.choice_cursor == 0 && battle.choice_top == 0);
    tap(GAME_KEY_LEFT);
    CHECK(battle.choice_cursor == 4 && battle.choice_top == 1);
    tap(GAME_KEY_UP);
    CHECK(battle.choice_cursor == 2 && battle.choice_top == 1);
    tap(GAME_KEY_UP);
    CHECK(battle.choice_cursor == 0 && battle.choice_top == 0);
    return 0;
}

/* Victory shows only the rewards actually earned, in the original order. */
static int test_result_plan_skips_zero_rewards(void)
{
    static CtBattle b;
    unsigned i;
    uint8_t *p = (uint8_t *)&b; /* 6 KiB: not on the 1.5 KiB stack */
    for (i = 0; i < sizeof(b); ++i) {
        p[i] = 0;
    }
    b.reward_xp = 6;
    b.reward_tp = 3;
    b.reward_gold = 36;
    battle_results_plan(&b);
    CHECK(b.result_count == 3 && b.result_kinds[0] == BATTLE_RESULT_XP &&
          b.result_kinds[1] == BATTLE_RESULT_TP && b.result_kinds[2] == BATTLE_RESULT_GOLD);
    b.reward_tp = 0;
    b.reward_gold = 0;
    battle_results_plan(&b);
    CHECK(b.result_count == 1 && b.result_kinds[0] == BATTLE_RESULT_XP);
    b.reward_xp = 0;
    b.reward_gold = 5;
    b.learned = CT_BATTLE_REWARD_LEVEL;
    b.learned_count = 2;
    b.learned_techs[0] = 1;
    b.learned_techs[1] = CT_TECH_FIRST_TRIPLE;
    battle_results_plan(&b);
    CHECK(b.result_count == 4 && b.result_kinds[0] == BATTLE_RESULT_GOLD &&
          b.result_kinds[1] == BATTLE_RESULT_LEVEL && b.result_kinds[2] == BATTLE_RESULT_LEARNED &&
          b.result_kinds[3] == BATTLE_RESULT_LEARNED);
    b.result_index = 2;
    CHECK(battle_result_tech(&b) == 1);
    b.result_index = 3;
    CHECK(battle_result_tech(&b) == CT_TECH_FIRST_TRIPLE);
    b.learned_count = 0;
    b.reward_gold = 0;
    b.learned = 0;
    battle_results_plan(&b);
    CHECK(b.result_count == 0 && !b.result_index && !b.result_visible);
    b.escaped = 1;
    b.reward_xp = 9;
    battle_results_plan(&b);
    CHECK(b.result_count == 1 && b.result_kinds[0] == BATTLE_RESULT_ESCAPED);
    return 0;
}

static int test_new_tech_messages(void)
{
    enum { CYCLONE = 1, AURA_WHIRL = CT_TECH_FIRST_DUAL, ETERNAL_DARKNESS = 112 };

    char line[48];
    unsigned tech;

    setup(70, 1);
    memcpy(vm.names[0], "Crono", sizeof("Crono"));
    battle_result_learned(line, &vm, CYCLONE);
    CHECK(!strcmp(line, "Crono learned Cyclone!"));
    battle_result_learned(line, &vm, AURA_WHIRL);
    CHECK(!strcmp(line, "Learned Aura Whirl dual tech!"));
    battle_result_learned(line, &vm, ETERNAL_DARKNESS);
    CHECK(!strcmp(line, "Learned Eternal Darkness triple tech!"));
    for (tech = CYCLONE; tech < CT_TECH_END; ++tech) {
        battle_result_learned(line, &vm, tech);
        CHECK(strlen(line) < sizeof(line));
    }
    return 0;
}

static int test_source_field_eligibility_and_formation(void)
{
    enum { ROOM_FUNCTION = 1, ROOM_FUNCTION_END = 8 };

    static const uint16_t functions[5 * 16] = {[ROOM_FUNCTION] = ROOM_FUNCTION_END};
    static const uint8_t code[] = {0x04, 2, 0x33, 0x0c, 2, 0x7c, 2, 0xb2, 0};
    const EventProgram respawn = {0xffff, 0xffff, sizeof(code), 5, functions, code};
    EventActor leader;
    unsigned i;
    setup(70, 0);
    vm.actor_count = 5;
    vm.actors[4] = vm.actors[3];
    vm.actors[4].x = 900;
    vm.actors[4].fixed_x = 900 * 16;
    vm.system[0x1108] = 5;
    for (i = 1; i < 5; i++) {
        unsigned t = i + 3;
        vm.system[0x0d00 + i * 2] = (uint8_t)(((t & 0xfe) << 4) + ((t & 1) << 3));
        vm.system[0x1a81 + i * 2] = 1;
    }
    battle_begin_at(&battle, &vm, 0, 0);
    CHECK(battle.present == 0x39 && battle.units[3].actor == 1 && battle.units[5].actor == 3);
    CHECK(vm.system[0x19d] == 6 && vm.system[0x19e] == 4 && vm.system[0x19f] == 2 &&
          vm.system[0x1a0] == 0x80);
    CHECK(vm.system[0x1a3] == 2 && vm.system[0x1a5] == 6);
    battle_finish(&battle, &vm);
    CHECK(!vm.actors[4].dead && vm.actors[4].visible);
    CHECK(!vm.actors[1].visible && (vm.system[0x1002] & 0x80));
    vm.program = &respawn;
    vm.threads[0].active = 1;
    vm.threads[0].wait_object = 0xff;
    event_tick(&vm, 0);
    CHECK(!vm.fault && vm.actors[1].visible && !(vm.system[0x1002] & 0x80));
    CHECK(vm.threads[0].pc == 7 && vm.threads[0].wait_object == 0xff && !vm.threads[1].active);
    battle_begin_at(&battle, &vm, 0, 0);
    CHECK(battle.present == 9 && battle.units[3].actor == 1);
    battle_finish(&battle, &vm);
    leader = vm.actors[0];
    vm.system[0x117] |= 1;
    vm.system[0x118] = vm.system[0x11f] = 0;
    battle_begin_at(&battle, &vm, 1200, 0);
    CHECK(battle.phase == BATTLE_OFF && !(vm.system[0x117] & 1) && (vm.system[0x118] & 1));
    CHECK(vm.system[0x11f] == 1 && vm.actors[0].facing == leader.facing &&
          vm.actors[0].animation == leader.animation &&
          vm.actors[0].animation_mode == leader.animation_mode);
    return 0;
}

/* Hidden transformation forms count in the source's twelve-object field scan. */
static int test_full_field_formation_keeps_hidden_forms(void)
{
    setup(70, 0);
    EventActor enemy = vm.actors[1];
    vm.actor_count = 9;
    for (unsigned object = 1; object <= 8; ++object) {
        unsigned seat = object + 3;
        vm.actors[object] = enemy;
        vm.actors[object].visible = object != 1;
        vm.actors[object].x = 64;
        vm.actors[object].y = 96;
        vm.actors[object].fixed_x = 64 * 16;
        vm.actors[object].fixed_y = 96 * 16;
        vm.system[0x1100 + object * 2] = 5;
        vm.system[0x0D00 + object * 2] = (uint8_t)(((seat & 0xFE) << 4) + ((seat & 1) << 3));
        vm.system[0x1A81 + object * 2] = object == 1 ? 0x80 : 1;
    }
    battle_begin_at(&battle, &vm, 0, 0);
    for (unsigned seat = 3; seat < 11; ++seat) {
        CHECK(battle.units[seat].present && battle.units[seat].actor == seat - 2);
    }
    CHECK(battle.units[3].hidden);
    return 0;
}

static int test_dragon_tank_original_ally_heal(void)
{
    unsigned i, frame, pc_hp;
    uint16_t normal_pc;
    setup(70, 1);
    vm.actors[1].sprite = 256 + 147;
    vm.actors[2].sprite = 256 + 148;
    vm.actors[3].sprite = 256 + 173;
    battle_begin(&battle, &vm);
    advance(84);
    CHECK(battle.phase == BATTLE_RUNNING && !battle.action);
    for (i = 0; i < 11; i++) {
        if (battle.units[i].present) {
            battle.units[i].atb.phase = CT_ATB_CHARGING;
            battle.units[i].atb.remaining = 255;
        }
    }
    battle.units[3].stats.hp = battle.units[4].stats.hp = 50;
    battle.units[5].stats.hp = 100;
    battle.units[5].atb.phase = CT_ATB_READY;
    battle.units[5].planned = 0;
    battle.rng.index = 0;
    pc_hp = battle.units[0].stats.hp;
    for (frame = 0; frame < 300 && (!battle.enemy_attacks || battle.action || battle.hold);
         frame++) {
        battle_tick(&battle, &vm, 0);
        CHECK(battle.phase == BATTLE_RUNNING);
    }
    CHECK(frame < 300 && battle.enemy_attacks == 1 && battle.hit_set == 0x38);
    CHECK(battle.last_actor == 5 && battle.last_target == 5 && battle.action_item == 126);
    CHECK(battle.units[3].stats.hp > 50 && battle.units[4].stats.hp > 50 &&
          battle.units[5].stats.hp > 100);
    CHECK(battle.units[0].stats.hp == pc_hp);
    /* The head's original Cyclone reaction is independent of its already
       planned normal turn; a reaction uses the self target and group01. */
    normal_pc = battle.units[5].ai.pc;
    ct_battle_ai_reaction(&battle.units[5].ai, 0x40, 1);
    battle.units[5].counter = 1;
    for (frame = 0; frame < 300 && (battle.enemy_attacks < 2 || battle.action || battle.hold);
         frame++) {
        battle_tick(&battle, &vm, 0);
        CHECK(battle.phase == BATTLE_RUNNING);
    }
    CHECK(frame < 300 && battle.enemy_attacks == 2 && battle.action_counter &&
          battle.hit_set == 0x38);
    CHECK(battle.units[5].ai.pc == normal_pc && battle.units[0].stats.hp == pc_hp);
    return 0;
}

/* Runs the battle until the current action has closed. */
static unsigned finish_action(void)
{
    enum { FRAMES = 600 };

    unsigned frame;

    for (frame = 0; frame < FRAMES && (battle.action || battle.hold); ++frame) {
        battle_tick(&battle, &vm, 0);
    }
    return frame < FRAMES;
}

static int test_prison_hidden_transformation_and_victory(void)
{
    unsigned i, frame;
    setup(70, 1);
    vm.actors[1].sprite = 256 + 62;
    vm.actors[2].sprite = 256 + 63;
    vm.actors[2].visible = 0;
    vm.actors[3].defined = vm.actors[3].visible = 0;
    vm.system[0x0d02] = 0x40;
    vm.system[0x0d04] = 0x48;
    vm.system[0x1a83] = 1;
    vm.system[0x1a85] = 128;
    battle_begin_at(&battle, &vm, 0, 0);
    CHECK(battle.present == 0x19 && battle.units[4].hidden && !battle.units[3].hidden);
    CHECK(battle.units[4].atb.remaining == 255 && battle.units[3].forwarding == 3 &&
          battle.units[4].forwarding == 4);
    advance(84);
    CHECK(battle.phase == BATTLE_RUNNING);
    for (i = 0; i < 11; i++) {
        if (battle.units[i].present) {
            battle.units[i].atb.phase = CT_ATB_CHARGING;
            battle.units[i].atb.remaining = 255;
        }
    }
    battle.units[3].stats.hp = 21;
    battle.units[3].planned = 0;
    battle.units[3].atb.phase = CT_ATB_READY;
    battle.rng.index = 9; /* Source zero draw selects07. */
    battle.turn_unit = 3;
    battle_tick(&battle, &vm, 0);
    CHECK(battle.phase == BATTLE_RUNNING && battle.units[3].hidden && !battle.units[4].hidden);
    CHECK(battle.units[4].stats.hp == 21);
    /* Script 7D blinks the old form out and the new one in, where the old one stood. */
    CHECK(battle.action_kind == BATTLE_ACTION_FORM_CHANGE && battle.action_item == 0x7D &&
          battle.hit_set == (1u << 4));
    CHECK(vm.actors[1].visible && !vm.actors[2].visible);
    CHECK(finish_action() && battle.phase == BATTLE_RUNNING);
    CHECK(!vm.actors[1].visible && vm.actors[2].visible);
    CHECK(vm.actors[1].x == vm.actors[2].x && vm.actors[1].y == vm.actors[2].y);
    CHECK(battle.units[3].forwarding == 4 && battle.units[4].forwarding == 3);
    /* A queued attack on the old seat follows the source's one-hop map. */
    battle.selected = 0;
    battle.menu = BATTLE_TARGET;
    battle.cursor = BATTLE_ATTACK;
    battle.target = 3;
    battle_tick(&battle, &vm, 0);
    CHECK(battle.target == 4 && battle.target_set == (1u << 4));
    battle.menu = BATTLE_COMMAND;
    battle.menu_open = 0;
    battle.units[4].planned = 0;
    battle.units[4].atb.phase = CT_ATB_READY;
    battle.rng.index = 9;
    for (frame = 0; frame < 100 && battle.units[3].hidden; ++frame) {
        /* Its movement may draw first, so ask again until the draw selects 07. */
        battle.units[4].planned = 0;
        battle.units[4].atb.phase = CT_ATB_READY;
        battle.rng.index = 9;
        battle.turn_unit = 4;
        battle_tick(&battle, &vm, 0);
    }
    CHECK(!battle.units[3].hidden && battle.units[4].hidden && battle.units[3].stats.hp == 21);
    CHECK(battle.units[3].forwarding == 3 && battle.units[4].forwarding == 4);
    CHECK(finish_action() && vm.actors[1].visible && !vm.actors[2].visible);
    /* No hidden counterpart remains to hold the victory open. */
    battle.units[3].stats.hp = 1;
    battle.units[3].atb.phase = CT_ATB_CHARGING;
    battle.units[3].atb.remaining = 255;
    battle.units[0].atb.phase = CT_ATB_READY;
    battle.selected = 0;
    tap(GAME_KEY_A);
    tap(GAME_KEY_A);
    tap(GAME_KEY_A);
    for (frame = 0; frame < 1000 && battle.phase == BATTLE_RUNNING; frame++) {
        battle_tick(&battle, &vm, 0);
    }
    CHECK(battle.phase == BATTLE_VICTORY && frame < 1000);
    CHECK(battle.reward_xp == ct_battle_u16(ct_battle_rewards[62]));
    battle_finish(&battle, &vm);
    CHECK(!vm.actors[1].visible && !vm.actors[2].visible && (vm.system[0x118] & 1));
    /* Missing replacement follows AF24=2: no invented enemy, no turn step. */
    setup(70, 1);
    vm.actors[1].sprite = 256 + 62;
    vm.actors[2].defined = vm.actors[3].defined = 0;
    battle_begin(&battle, &vm);
    advance(84);
    battle.units[3].planned = 0;
    battle.units[3].atb.phase = CT_ATB_READY;
    battle.rng.index = 9;
    battle.turn_unit = 3;
    battle_tick(&battle, &vm, 0);
    CHECK(battle.phase == BATTLE_RUNNING && !battle.units[3].hidden &&
          battle.units[3].atb.phase == CT_ATB_READY);
    CHECK(!battle.units[3].planned && battle.units[3].ai.pc == 0x98E7 &&
          !battle.units[3].ai.unsupported);
    return 0;
}

/* Ogan (74) answers fire, element 10, by losing its hammer: 07 71 70 00. */
static int test_reaction_changes_form(void)
{
    enum { ARMED = 0x74, UNARMED = 0x71, FIRE = 0x10, HAMMER_BURNS = 0x70, HP = 100 };

    unsigned i;

    setup(70, 1);
    vm.actors[1].sprite = 256 + ARMED;
    vm.actors[2].sprite = 256 + UNARMED;
    vm.actors[2].visible = 0;
    vm.actors[3].defined = vm.actors[3].visible = 0;
    vm.system[0x0d02] = 0x40;
    vm.system[0x0d04] = 0x48;
    vm.system[0x1a83] = 1;
    vm.system[0x1a85] = 128;
    battle_begin_at(&battle, &vm, 0, 0);
    advance(84);
    CHECK(battle.phase == BATTLE_RUNNING && battle.units[4].hidden);
    for (i = 0; i < 11; i++) {
        if (battle.units[i].present) {
            battle.units[i].atb.phase = CT_ATB_CHARGING;
            battle.units[i].atb.remaining = 255;
        }
    }
    battle.units[3].stats.hp = HP;
    battle.units[3].last_attacker = 0;
    battle.units[3].counter = 1;
    ct_battle_ai_element(&battle.units[3].ai, FIRE);
    battle_tick(&battle, &vm, 0);
    CHECK(battle.action && battle.action_counter &&
          battle.action_kind == BATTLE_ACTION_FORM_CHANGE);
    CHECK(battle.action_item == HAMMER_BURNS && vm.actors[1].visible && !vm.actors[2].visible);
    CHECK(finish_action() && battle.phase == BATTLE_RUNNING && !battle.unsupported_op);
    CHECK(battle.units[3].hidden && !battle.units[4].hidden && battle.units[4].stats.hp == HP);
    CHECK(!vm.actors[1].visible && vm.actors[2].visible && !battle.units[3].counter);
    return 0;
}

/* C1:8626 plays the reactions to an action inside the turn that made it. A command
   chosen before they show must not start first and take their place. */
static int test_reaction_precedes_queued_command(void)
{
    enum {
        ENEMY_SEAT = 3,
        FORM_SEAT = 4,
        ARMED_OGAN = 0x74,
        UNARMED_OGAN = 0x71,
        REPTITE = 0x3D,
        FIRE = 0x10,
        LIGHTNING = 0x80,
        ATTACK = 1,
        REACTION_WAIT = 4,
        DEFENCE = 0x3E,
        SHOCKED_DEFENCE = 0x4B,
        SHOCK_MESSAGE = 0x39,
        HP = 200,
        LIMIT = 60
    };

    for (unsigned shocked = 0; shocked < 2; ++shocked) {
        CtBattleUnit *enemy = battle.units + ENEMY_SEAT;
        CtBattleUnit *member = battle.units;
        unsigned frame;

        setup(700, 1);
        vm.actors[1].sprite = 256 + (shocked ? REPTITE : ARMED_OGAN);
        vm.actors[2].sprite = 256 + UNARMED_OGAN;
        vm.actors[2].visible = 0;
        vm.actors[3].defined = vm.actors[3].visible = 0;
        vm.system[0x0d02] = 0x40;
        vm.system[0x0d04] = 0x48;
        vm.system[0x1a83] = 1;
        vm.system[0x1a85] = 128;
        battle_begin_at(&battle, &vm, 0, 0);
        advance(84);
        CHECK(battle.phase == BATTLE_RUNNING && battle.units[FORM_SEAT].hidden);
        for (unsigned seat = 0; seat < BATTLE_UNITS; ++seat) {
            battle.units[seat].atb.phase = CT_ATB_CHARGING;
            battle.units[seat].atb.remaining = 255;
        }
        enemy->stats.hp = HP;
        enemy->last_attacker = 0;
        enemy->counter = REACTION_WAIT;
        ct_battle_ai_element(&enemy->ai, shocked ? LIGHTNING : FIRE);
        member->atb.phase = CT_ATB_READY;
        member->queued = 1;
        member->command = ATTACK;
        member->target = ENEMY_SEAT;

        for (frame = 0; frame < LIMIT && !battle.action; ++frame) {
            battle_tick(&battle, &vm, 0);
        }
        CHECK(battle.action && !enemy->counter && !battle.unsupported_op);
        if (shocked) {
            CHECK(ct_battle_ai_stat_read(&enemy->stats, DEFENCE) == SHOCKED_DEFENCE);
            CHECK(battle.box == SHOCK_MESSAGE);
        } else {
            CHECK(battle.action_kind == BATTLE_ACTION_FORM_CHANGE && battle.action_counter);
            CHECK(member->queued == 1);
            CHECK(finish_action());
            CHECK(enemy->hidden && !battle.units[FORM_SEAT].hidden);
            for (frame = 0; frame < LIMIT && !battle.action; ++frame) {
                battle_tick(&battle, &vm, 0);
            }
        }
        CHECK(battle.action && battle.actor == 0 && battle.action_kind == ATTACK);
        CHECK(battle.victim == (shocked ? ENEMY_SEAT : FORM_SEAT));
    }
    return 0;
}

static void guardian_fixture(void)
{
    unsigned i;
    setup(70, 1);
    vm.actors[1].sprite = 256 + 212;
    vm.actors[2].sprite = vm.actors[3].sprite = 256 + 207;
    battle_begin(&battle, &vm);
    advance(84);
    for (i = 0; i < 11; i++) {
        if (battle.units[i].present) {
            battle.units[i].atb.phase = CT_ATB_CHARGING;
            battle.units[i].atb.remaining = 255;
        }
    }
}

static int test_guardian_revive_and_declared_death_reaction(void)
{
    unsigned mode, frame;
    static const uint16_t hp[4] = {200, 100, 50, 1};
    guardian_fixture();
    CHECK(battle.phase == BATTLE_RUNNING);
    for (mode = 0; mode < 4; mode++) {
        CtBattleUnit *bit = battle.units + 4, *hidden = battle.units + 5, *body = battle.units + 3;
        bit->stats.hp = 0;
        bit->stats.status = 128;
        bit->ai.turn_count = 7;
        hidden->stats.hp = 0;
        hidden->stats.status = 128;
        hidden->hidden = 1;
        vm.actors[2].visible = vm.actors[3].visible = 0;
        battle.dying = 1u << 4;
        battle.death_actor = 4;
        battle.death_age = 0;
        body->planned = 1;
        body->planned_op = 0x10;
        body->planned_arg = (uint8_t)mode;
        body->planned_message = 0;
        body->planned_target = 0xAA;
        body->atb.phase = CT_ATB_READY;
        for (frame = 0; frame < 100 && !bit->stats.hp && battle.phase == BATTLE_RUNNING; frame++) {
            battle.turn_unit = 3;
            battle_tick(&battle, &vm, 0);
        }
        CHECK(frame < 100);
        CHECK(battle.phase == BATTLE_RUNNING && bit->stats.hp == hp[mode] &&
              bit->stats.max_hp == 200);
        CHECK(!bit->stats.status && bit->ai.turn_count == 7);
        CHECK(battle.action_kind == BATTLE_ACTION_REVIVAL && battle.action_item == 0xAA &&
              !vm.actors[2].visible);
        CHECK(body->planned && finish_action() && vm.actors[2].visible);
        CHECK(!body->planned && body->atb.phase == CT_ATB_CHARGING);
        CHECK(!battle.dying && battle.death_actor == BATTLE_NONE && !hidden->stats.hp &&
              !vm.actors[3].visible);
        CHECK(!battle.reward_xp && !battle.reward_tp && !battle.reward_gold);
    }
    /* A real native Attack kills the body. Only scripts declaring20 get
       a death turn: Guardian's source7F then destroys the surviving Bits. */
    guardian_fixture();
    CHECK(battle.phase == BATTLE_RUNNING);
    battle.units[3].stats.hp = 1;
    battle.units[0].stats.hp = battle.units[0].stats.max_hp = 999;
    battle.units[0].atb.phase = CT_ATB_READY;
    battle.selected = 0;
    tap(GAME_KEY_A);
    tap(GAME_KEY_A);
    CHECK(battle.target == 3);
    tap(GAME_KEY_A);
    for (frame = 0; frame < 3000 && battle.phase == BATTLE_RUNNING; frame++) {
        battle_tick(&battle, &vm, 0);
    }
    CHECK(frame < 3000 && battle.phase == BATTLE_VICTORY);
    CHECK(!battle.units[3].stats.hp && !battle.units[4].stats.hp && !battle.units[5].stats.hp);
    CHECK(battle.reward_xp == 300 && battle.reward_tp == 5 && battle.reward_gold == 1000);
    CHECK(!battle.units[3].ai.dying && !battle.units[3].counter);
    return 0;
}

static int test_r_series_enemy_tech_co_actor(void)
{
    unsigned i;
    EventActor enemy;
    setup(70, 1);
    enemy = vm.actors[1];
    vm.actor_count = 6;
    for (i = 1; i < 3; i++) {
        vm.party_actors[i] = (uint8_t)i;
        vm.system[0x2980 + i] = (uint8_t)i;
        vm.actors[i] = vm.actors[0];
        vm.actors[i].sprite = (uint16_t)i;
        vm.system[0x1100 + i * 2] = 1;
    }
    for (i = 3; i < 6; i++) {
        vm.actors[i] = enemy;
        vm.actors[i].sprite = 256 + 248;
        vm.actors[i].x = (int16_t)(104 + (i - 3) * 32);
        vm.actors[i].fixed_x = vm.actors[i].x * 16;
        vm.system[0x1100 + i * 2] = 5;
    }
    battle_begin(&battle, &vm);
    battle.phase = BATTLE_RUNNING;
    for (i = 0; i < 11; i++) {
        if (battle.units[i].present) {
            battle.units[i].atb.phase = CT_ATB_CHARGING;
            battle.units[i].atb.remaining = 255;
        }
    }
    battle.units[3].counter = 1;
    battle.units[3].last_attacker = 0;
    battle_tick(&battle, &vm, 0);
    CHECK(battle.action && battle.action_counter && battle.actor == 3 &&
          battle.action_item == 0x4F);
    CHECK(battle.hit_set == 7 && battle.enemy_co_actor[0] == 5 &&
          battle.enemy_co_actor[1] == BATTLE_NONE);
    CHECK(battle.choreographed == 2 && battle.script.role[0] == 3 && battle.script.role[1] == 5 &&
          battle.script.role[2] < 0);
    return 0;
}

static void later_enemy_fixture(unsigned id)
{
    unsigned i;
    setup(700, 1);
    vm.actors[1].sprite = (uint16_t)(256 + id);
    vm.actors[2].defined = vm.actors[3].defined = 0;
    battle_begin(&battle, &vm);
    battle.phase = BATTLE_RUNNING;
    for (i = 0; i < 11; i++) {
        if (battle.units[i].present) {
            battle.units[i].atb.phase = CT_ATB_CHARGING;
            battle.units[i].atb.remaining = 255;
        }
    }
}

/* The last member falls while an enemy whose corpse stands waits for its death
   reaction. The fight must still end. */
static int test_party_falls_before_death_reaction(void)
{
    enum { STANDING_CORPSE_ENEMY = 0x95, KNOCKED_OUT = 0x80, REACTION_WAIT = 4, LIMIT = 60 };

    CtBattleUnit *enemy;
    unsigned frame;

    later_enemy_fixture(STANDING_CORPSE_ENEMY);
    CHECK(battle.phase == BATTLE_RUNNING);
    enemy = battle.units + 3;
    enemy->stats.hp = 0;
    enemy->stats.status |= KNOCKED_OUT;
    CHECK(ct_battle_ai_begin_death(&enemy->ai));
    enemy->counter = REACTION_WAIT;
    for (unsigned seat = 0; seat < 3; ++seat) {
        battle.units[seat].stats.hp = 0;
        battle.units[seat].stats.status |= KNOCKED_OUT;
    }
    for (frame = 0; frame < LIMIT && battle.phase == BATTLE_RUNNING; ++frame) {
        battle_tick(&battle, &vm, 0);
    }
    CHECK(battle.phase == BATTLE_DEFEAT);
    CHECK(!enemy->ai.dying && !enemy->counter);
    return 0;
}

/* A member who acts alone while a list is open must not leave that list's
   Wait-mode hold behind. */
static int test_uncontrolled_attack_closes_list(void)
{
    enum { WAIT_MODE_OFF = 0x40, BERSERK = 0x80, STOPPED = 0x80, LIMIT = 1200 };

    CtBattleUnit *member;
    unsigned frame;

    later_enemy_fixture(2);
    member = battle.units;
    battle.units[3].stats.hp = battle.units[3].stats.max_hp = 30000;
    battle.units[3].stats.ailments |= STOPPED;
    vm.system[0x2990] &= (uint8_t)~WAIT_MODE_OFF;
    member->atb.phase = CT_ATB_READY;
    member->stats.buff26 |= BERSERK;
    battle.selected = 0;
    battle.menu = BATTLE_ITEMS;
    battle.cursor = BATTLE_ITEM;
    for (frame = 0; frame < LIMIT && !battle.attacks; ++frame) {
        battle_tick(&battle, &vm, 0);
    }
    for (; frame < LIMIT && battle.action; ++frame) {
        battle_tick(&battle, &vm, 0);
    }
    CHECK(battle.attacks == 1 && battle.selected == BATTLE_NONE);
    CHECK(battle.menu == BATTLE_COMMAND && !battle.menu_open);
    for (; frame < LIMIT && battle.attacks < 2 && battle.phase == BATTLE_RUNNING; ++frame) {
        battle_tick(&battle, &vm, 0);
    }
    CHECK(battle.attacks == 2);
    return 0;
}

/* A tech the host cannot resolve would stop its battle for good. */
static int test_every_scripted_enemy_tech_resolves(void)
{
    enum {
        ENEMIES = 251,
        FIRST_SCRIPT = 0x8D08,
        NO_SCRIPT = 0xFFFF,
        CONDITIONS_END = 0xFE,
        SCRIPT_END = 0xFF,
        CONDITION_BYTES = 4,
        PARTS = 2
    };

    unsigned techs = 0;

    for (unsigned enemy = 0; enemy < ENEMIES; ++enemy) {
        unsigned at = ct_battle_u16(ct_battle_ai_pointers + enemy * 2);

        if (at < FIRST_SCRIPT || at == NO_SCRIPT) {
            continue;
        }
        for (unsigned part = 0; part < PARTS; ++part, ++at) {
            while (ct_battle_bank_cc[at] != SCRIPT_END) {
                while (ct_battle_bank_cc[at] != CONDITIONS_END) {
                    at += CONDITION_BYTES;
                }
                ++at;
                while (ct_battle_bank_cc[at] < CONDITIONS_END) {
                    unsigned op = ct_battle_bank_cc[at];

                    if (op == 0x02 || op == 0x12 || op == 0x15) {
                        CtBattleEffect effect;

                        CHECK(battle_stats_enemy_attack((uint8_t)enemy, 2,
                                                        ct_battle_bank_cc[at + 1], &effect));
                        CHECK(battle_effect_supported(&effect));
                        ++techs;
                    }
                    at += op == 0x04 ? 1 : ct_battle_ai_action_lengths[op];
                }
                if (ct_battle_bank_cc[at] == SCRIPT_END) {
                    break;
                }
                ++at;
            }
        }
    }
    CHECK(techs > 200);
    return 0;
}

static int test_later_enemy_stat_turns_and_counters(void)
{
    CtBattleUnit *u;
    unsigned i;
    later_enemy_fixture(2);
    u = battle.units + 3;
    u->stats.defence = 230;
    u->counter = 1;
    u->last_attacker = 0;
    ct_battle_ai_reaction(&u->ai, 0x80, 0);
    ct_battle_ai_element(&u->ai, 0x80);
    battle_tick(&battle, &vm, 0);
    CHECK(battle.phase == BATTLE_RUNNING && u->stats.defence == 64);
    CHECK(!u->counter && u->atb.phase == CT_ATB_CHARGING && u->atb.remaining == 255);
    CHECK(battle.box == 0x39 && battle.hold == 11 && !battle.action);
    /* A normal source0B at8DBC restores230 and consumes the ready turn. */
    battle.hold = 0;
    battle.box = 0;
    u->planned = 0;
    u->ai.actions = 0x8DB4;
    u->ai.pc = 0x8DBC;
    u->atb.phase = CT_ATB_READY;
    battle.turn_unit = 3;
    battle_tick(&battle, &vm, 0);
    CHECK(battle.phase == BATTLE_RUNNING && u->stats.defence == 230 && !u->planned);
    CHECK(u->atb.phase == CT_ATB_CHARGING && battle.box == 0x22);
    /* Nizbel's original11 counter performs all four stores in order. */
    later_enemy_fixture(155);
    u = battle.units + 3;
    u->stats.defence = 253;
    u->stats.magic_defence = 100;
    u->counter = 1;
    u->last_attacker = 0;
    ct_battle_ai_reaction(&u->ai, 0x80, 0);
    ct_battle_ai_element(&u->ai, 0x80);
    battle_tick(&battle, &vm, 0);
    CHECK(battle.phase == BATTLE_RUNNING && u->stats.defence == 127 &&
          u->stats.magic_defence == 50);
    CHECK(!battle.action && !u->counter && battle.box == 0x39);
    /* Gran & Leon execute12's five native stores before its real tech,
       using the planned payload even when a later reaction overwrote args. */
    later_enemy_fixture(153);
    u = battle.units + 3;
    u->tech_target = 0; /* Original earlier ordinary tech's retained B16E. */
    u->stats.vigor = 1;
    u->planned = 0;
    u->ai.actions = 0xA9B9;
    u->ai.pc = 0xA9BF;
    battle_tick(&battle, &vm, 0);
    CHECK(battle.phase == BATTLE_RUNNING && u->planned && u->planned_op == 0x12);
    CHECK(u->planned_message == 0x1F && u->stats.vigor == 1);
    for (i = 0; i < sizeof(u->ai.args); i++) {
        u->ai.args[i] = 255;
    }
    u->atb.phase = CT_ATB_READY;
    battle.turn_unit = 3;
    battle_tick(&battle, &vm, 0);
    CHECK(battle.phase == BATTLE_RUNNING && u->stats.vigor == 10);
    CHECK(battle.box == 0x1F && battle.hold == 11 && battle.held_kind == 2 &&
          battle.held_arg == 0x23);
    return 0;
}

static int test_scripted_removal_rewards_and_revive(void)
{
    enum {
        SHITAKE = 0x5D,
        ESCAPE_EFFECT = 0x93,
        OTHER_XP = 7,
        OTHER_GOLD = 11,
        OTHER_TP = 13,
        OTHER_DEFEATED = 2
    };

    unsigned credited, frame, item;

    for (credited = 0; credited < 2; ++credited) {
        CtBattleUnit *unit;
        const uint8_t *rewards = ct_battle_rewards[SHITAKE];

        later_enemy_fixture(SHITAKE);
        unit = battle.units + 3;
        battle.reward_xp = OTHER_XP + (credited ? ct_battle_u16(rewards) : 0);
        battle.reward_gold = OTHER_GOLD + (credited ? ct_battle_u16(rewards + 2) : 0);
        battle.reward_tp = OTHER_TP + (credited ? rewards[6] : 0);
        battle.defeated = OTHER_DEFEATED | credited;
        unit->planned = 1;
        unit->planned_op = 0x0A;
        unit->planned_arg = ESCAPE_EFFECT;
        unit->planned_message = 0;
        unit->atb.phase = CT_ATB_READY;
        battle.turn_unit = 3;
        battle_tick(&battle, &vm, 0);
        CHECK(!unit->stats.hp && (unit->stats.status & 128));
        CHECK(battle.reward_xp == OTHER_XP && battle.reward_gold == OTHER_GOLD);
        CHECK(battle.reward_tp == OTHER_TP && battle.defeated == (OTHER_DEFEATED | credited));
        for (frame = 0; frame < 1600 && battle.phase == BATTLE_RUNNING; ++frame) {
            battle_tick(&battle, &vm, 0);
        }
        CHECK(frame < 1600 && battle.phase == BATTLE_VICTORY);
        CHECK(event_gold(&vm) == 400 + OTHER_GOLD);
        for (item = 0; item < 256; ++item) {
            CHECK(vm.system[0x2400 + item] != rewards[4]);
        }
    }

    /* C1:9E98 cannot restore an AF0D identity erased by C1:9CD5. */
    guardian_fixture();
    battle.units[4].stats.hp = 0;
    battle.units[4].stats.status = 128;
    battle.units[4].loot_taken = 128;
    battle.units[5].hidden = 1;
    battle.units[3].planned = 1;
    battle.units[3].planned_op = 0x10;
    battle.units[3].planned_arg = 0;
    battle.units[3].planned_message = 0;
    battle.units[3].atb.phase = CT_ATB_READY;
    battle.turn_unit = 3;
    battle_tick(&battle, &vm, 0);
    CHECK(battle.phase == BATTLE_RUNNING && !battle.units[4].stats.hp);
    CHECK(!battle.reward_xp && !battle.reward_gold && !battle.reward_tp);
    return 0;
}

static int test_original_scripted_death_and_stat_revive(void)
{
    CtBattleUnit *u;
    unsigned i, xp, gold;
    later_enemy_fixture(58);
    u = battle.units + 3;
    u->atb.phase = CT_ATB_READY;
    battle.turn_unit = 3;
    xp = ct_battle_u16(ct_battle_rewards[58]);
    gold = ct_battle_u16(ct_battle_rewards[58] + 2);
    battle_tick(&battle, &vm, 0);
    CHECK(battle.phase == BATTLE_RUNNING && !u->stats.hp && (u->stats.status & 128));
    CHECK(battle.hold == 11 && battle.held_kind == 4 && battle.box == 0x48);
    CHECK(xp && gold);
    CHECK(!battle.reward_xp && !battle.reward_gold && !battle.reward_tp);
    CHECK(!battle.defeated && event_gold(&vm) == 400);
    for (i = 0; i < 1600 && battle.phase == BATTLE_RUNNING; i++) {
        battle_tick(&battle, &vm, 0);
    }
    CHECK(battle.phase == BATTLE_VICTORY && !battle.action && !battle.hold);
    CHECK(!vm.actors[u->actor].visible && !u->counter && !u->ai.dying && !battle.dying);
    CHECK(!battle.reward_xp && !battle.reward_gold && !battle.reward_tp);
    CHECK(!battle.defeated && event_gold(&vm) == 400);

    later_enemy_fixture(239);
    u = battle.units + 3;
    vm.actors[2] = vm.actors[1];
    vm.actors[2].defined = 1;
    vm.actors[2].visible = 0;
    battle.units[4] = battle.units[3];
    battle.units[4].id = 207;
    battle.units[4].actor = 2;
    battle.units[4].forwarding = 4;
    battle.units[4].present = 1;
    battle_stats_enemy(207, &battle.units[4].stats);
    battle.units[4].stats.hp = 0;
    battle.units[4].stats.status |= 128;
    battle.present |= 1u << 4;
    u->stats.defence = 127;
    u->stats.magic_defence = 100;
    u->stats.vigor = 1;
    u->ai.actions = 0xC6C0;
    u->ai.pc = 0xC6CC;
    battle_tick(&battle, &vm, 0);
    CHECK(u->planned && u->planned_op == 0x16 && u->planned_message == 0xC3);
    for (i = 0; i < sizeof(u->ai.args); i++) {
        u->ai.args[i] = 255;
    }
    u->atb.phase = CT_ATB_READY;
    battle.turn_unit = 3;
    battle_tick(&battle, &vm, 0);
    CHECK(battle.phase == BATTLE_RUNNING && u->stats.defence == 127);
    CHECK(u->stats.magic_defence == 50 && u->stats.vigor == 99 && battle.box == 0xC3);
    CHECK(battle.units[4].stats.hp == battle.units[4].stats.max_hp && !vm.actors[2].visible);
    CHECK(battle.held_kind == BATTLE_ACTION_REVIVAL && battle.held_arg == 0x7A);
    CHECK(finish_action() && vm.actors[2].visible && !u->planned);
    CHECK(u->atb.phase == CT_ATB_CHARGING && !battle.units[4].stats.status);
    return 0;
}

/* Ozzie's Fort: a hit on the switch ($F1) makes its counter drop the blade,
   which fells Ozzie ($A7) and the switch itself. A counter arms no reaction,
   so the blade drops once and the fight ends. */
static int test_counter_that_fells_its_own_enemy(void)
{
    enum { SWITCH = 0xF1, OZZIE = 0xA7, FRAMES = 3000 };

    CtBattleUnit *sw = 0;
    unsigned i, uses = 0, busy = 0;
    setup(700, 1);
    vm.actors[1].sprite = (uint16_t)(256 + OZZIE);
    vm.actors[2] = vm.actors[1];
    vm.actors[2].sprite = (uint16_t)(256 + SWITCH);
    vm.actors[2].defined = 1;
    vm.actors[3].defined = 0;
    battle_begin(&battle, &vm);
    battle.phase = BATTLE_RUNNING;
    for (i = 3; i < 11; i++) {
        if (battle.units[i].present) {
            battle.units[i].atb.phase = CT_ATB_CHARGING;
            battle.units[i].atb.remaining = 255;
            if (battle.units[i].id == SWITCH) {
                sw = battle.units + i;
            }
        }
    }
    CHECK(sw != 0);
    sw->counter = 1;
    sw->last_attacker = 0;
    ct_battle_ai_reaction(&sw->ai, 0x80, 0);
    for (i = 0; i < FRAMES && battle.phase == BATTLE_RUNNING; i++) {
        battle_tick(&battle, &vm, 0);
        uses += battle.action && !busy;
        busy = battle.action;
    }
    CHECK(battle.phase == BATTLE_VICTORY && !battle.dying);
    CHECK(uses == 1);
    for (i = 3; i < 11; i++) {
        CHECK(!battle.units[i].present || (!battle.units[i].stats.hp && !battle.units[i].counter));
    }
    return 0;
}

static void queue_test_tech(unsigned tech)
{
    CtBattleUnit *u = battle.units;
    u->queued = 1;
    u->queued_members = 1;
    u->command = 2;
    u->target = 3;
    u->ai.args[4] = (uint8_t)tech;
    u->stats.mp = 99;
    u->atb.phase = CT_ATB_COMMITTED;
    battle.units[3].counter = 0;
    battle.units[3].planned = 1;
    battle.units[3].planned_op = 0;
    battle.units[3].atb.phase = CT_ATB_CHARGING;
    battle.units[3].atb.remaining = 255;
}

static int test_native_charm_inventory_and_multi_hit_lifecycle(void)
{
    unsigned i, k, hits;
    later_enemy_fixture(1);
    battle.units[0].id = 5;
    vm.system[0x2980] = 5;
    vm.actors[0].sprite = 5;
    vm.system[0x2835] = 8;
    vm.system[0x283C] = 255;
    for (k = 0; k < 3; k++) {
        queue_test_tech(45);
        battle.rng.index = 1;
        battle_tick(&battle, &vm, 0);
        CHECK(battle.action && battle.action_item == 45 && battle.pending_hits[3].charm == 2);
        CHECK(!battle.pending_hits[3].damage && battle.units[3].stats.hp);
        for (i = 0; i < 1600 && battle.action; i++) {
            battle_tick(&battle, &vm, 0);
        }
        CHECK(!battle.action && battle.phase == BATTLE_RUNNING);
        /* CD/01B3: the item taken, then "It was the thought that counted". */
        CHECK(battle.system_message ==
              (k < 2 ? CT_BATTLE_SYSTEM_GOT_ITEM : CT_BATTLE_SYSTEM_THOUGHT_COUNTED));
        CHECK(battle.system_timer > 16 && !battle_system_message_shown(&battle));
        for (i = 0; i < 200 && battle.system_timer; i++) {
            battle_tick(&battle, &vm, 0);
        }
        CHECK(!battle.system_timer && !battle.system_message);
        CHECK(event_item_count(&vm, 51) == 1 && event_item_count(&vm, 208) == (k ? 1u : 0u));
        CHECK(battle.units[3].loot_taken == (k ? 3 : 1));
    }
    /* Triple Kick's original three SHOW sets feed three popups, and HP
       changes at span end. A stolen drop must not be awarded again. */
    battle.units[3].stats.hp = 1;
    hits = battle.animation_strikes;
    queue_test_tech(48);
    battle.rng.index = 1;
    battle_tick(&battle, &vm, 0);
    CHECK(battle.action && battle.action_item == 48 && battle.pending_hits[3].strikes == 3);
    CHECK(battle.units[3].stats.hp == 1);
    for (i = 0; i < 1600 && battle.phase == BATTLE_RUNNING; i++) {
        battle_tick(&battle, &vm, 0);
    }
    CHECK(battle.phase == BATTLE_VICTORY && battle.animation_strikes == hits + 3);
    CHECK(event_item_count(&vm, 51) == 1 && event_item_count(&vm, 208) == 1);
    return 0;
}

static int test_native_high_index_enemy_spell(void)
{
    CtBattleUnit *u;
    unsigned i;
    later_enemy_fixture(2);
    u = battle.units + 3;
    u->planned = 1;
    u->planned_op = 2;
    u->planned_arg = 0xB0;
    u->planned_target = 0;
    u->planned_message = 0;
    u->atb.phase = CT_ATB_READY;
    battle.turn_unit = 3;
    battle.rng.index = 0;
    battle_tick(&battle, &vm, 0);
    CHECK(battle.action && battle.action_kind == 2 && battle.action_item == 0xB0);
    CHECK(battle.pending_hits[0].damage == 226 && battle.units[0].stats.hp);
    for (i = 0; i < 1600 && battle.action; i++) {
        battle_tick(&battle, &vm, 0);
    }
    while (battle.effect_recovery) {
        CHECK(battle.phase == BATTLE_RUNNING);
        advance(1);
    }
    CHECK(!battle.action && battle.phase == BATTLE_DEFEAT && !battle.units[0].stats.hp);
    CHECK(!battle.script.faulted && !battle.unsupported_op);
    return 0;
}

/* GreenDream raises its wearer once; Berserker takes the menu away. */
static int test_self_acting_accessories(void)
{
    enum {
        PLAYER = 0,
        FOE = 3,
        ATTACK = 1,
        ACCESSORY = 0x262A,
        GREENDREAM = 0xAA,
        BERSERKER = 0xAB,
        MAGIC = 9,
        HP = 900,
        LIMIT = 1600
    };

    CtBattleUnit *player = &battle.units[PLAYER];
    unsigned frame;

    setup(70, 1);
    vm.actor_count = 2;
    vm.system[ACCESSORY] = GREENDREAM;
    battle_begin(&battle, &vm);
    battle.phase = BATTLE_RUNNING;
    player->stats.magic = MAGIC;
    for (unsigned fall = 0; fall < 2; ++fall) {
        player->stats.hp = 1;
        player->stats.evade = 0;
        battle.units[FOE].stats.hp = HP;
        battle.units[FOE].stats.hit = 255;
        battle.hold = 1;
        battle.held_actor = FOE;
        battle.held_victim = PLAYER;
        battle.held_kind = ATTACK;
        battle.held_arg = 0;
        for (frame = 0; frame < LIMIT && player->stats.hp == 1; ++frame) {
            advance(1);
        }
        CHECK(!player->stats.hp);
        for (frame = 0; frame < LIMIT && !player->stats.hp && battle.phase == BATTLE_RUNNING;
             ++frame) {
            advance(1);
        }
        CHECK(!battle.unsupported_op && !battle.script.faulted);
        CHECK(fall ? battle.phase == BATTLE_DEFEAT : player->stats.hp == MAGIC * 5);
    }

    setup(70, 1);
    vm.actor_count = 2;
    vm.system[ACCESSORY] = BERSERKER;
    battle_begin(&battle, &vm);
    battle.phase = BATTLE_RUNNING;
    battle.units[FOE].stats.hp = HP;
    player->atb.phase = CT_ATB_READY;
    for (frame = 0; frame < LIMIT && !(battle.action && battle.actor == PLAYER); ++frame) {
        advance(1);
        CHECK(battle.selected != PLAYER);
    }
    CHECK(battle.action && battle.action_kind == ATTACK && battle.victim >= FOE);
    return 0;
}

/* C1:B41A, FD:AB77: confusion closes the menu and restarts a full gauge; the
   next full gauge attacks someone else, and only a blow ends the state. */
static int test_confused_member_attacks(void)
{
    enum {
        PLAYER = 0,
        FOE = 3,
        ATTACK = 1,
        TECH = 2,
        CONFUSE_TECH = 0x21,
        CONFUSED = 4,
        HP = 900,
        LIMIT = 1600
    };

    CtBattleUnit *player = &battle.units[PLAYER];
    CtBattleUnit *foe = &battle.units[FOE];
    unsigned frame;

    setup(70, 1);
    vm.actor_count = 2;
    battle_begin(&battle, &vm);
    battle.phase = BATTLE_RUNNING;
    foe->stats.hp = foe->stats.max_hp = HP;
    player->atb.phase = CT_ATB_READY;
    battle.hold = 1;
    battle.held_actor = FOE;
    battle.held_victim = PLAYER;
    battle.held_kind = TECH;
    battle.held_arg = CONFUSE_TECH;
    for (frame = 0; frame < LIMIT && !(player->stats.ailments & CONFUSED); ++frame) {
        advance(1);
    }
    CHECK(player->stats.ailments == CONFUSED);
    CHECK(player->atb.phase == CT_ATB_CHARGING && player->atb.remaining);
    battle.hold = 0;
    for (frame = 0; frame < LIMIT && !(battle.action && battle.actor == PLAYER); ++frame) {
        foe->atb.remaining = 255;
        advance(1);
        CHECK(battle.action || battle.selected != PLAYER);
    }
    CHECK(battle.action && battle.actor == PLAYER && battle.action_kind == ATTACK &&
          battle.victim == FOE);
    for (frame = 0; frame < LIMIT && battle.action && battle.actor == PLAYER; ++frame) {
        advance(1);
    }
    CHECK(!battle.unsupported_op && !battle.script.faulted);
    CHECK(player->stats.ailments == CONFUSED);
    return 0;
}

/* C1:B1EC: confusion voids the plan an enemy already holds. */
static int test_confusion_voids_enemy_plan(void)
{
    enum { FOE = 3, ALLY = 4, TECH = 2, CONFUSE_TECH = 0x21, CONFUSED = 4, HP = 900, LIMIT = 1600 };

    CtBattleUnit *foe = &battle.units[FOE];
    unsigned frame;

    setup(999, 0);
    vm.actor_count = 3;
    battle_begin(&battle, &vm);
    battle.phase = BATTLE_RUNNING;
    foe->stats.immunity[1] = 0;
    foe->stats.hp = foe->stats.max_hp = HP;
    for (frame = 0; frame < LIMIT && !foe->planned; ++frame) {
        advance(1);
    }
    CHECK(foe->planned && foe->planned_op && foe->ai.actions && !battle.action);
    battle.hold = 1;
    battle.held_actor = ALLY;
    battle.held_victim = FOE;
    battle.held_kind = TECH;
    battle.held_arg = CONFUSE_TECH;
    for (frame = 0; frame < LIMIT && !(foe->stats.ailments & CONFUSED); ++frame) {
        advance(1);
    }
    CHECK(foe->stats.ailments == CONFUSED);
    CHECK(foe->planned && !foe->planned_op && !foe->ai.actions);
    return 0;
}

/* C1:B4AA: a confused enemy makes only basic attacks, on the party and on
   other enemies, and keeps its own script for when it recovers. */
static int test_confused_enemy_attacks(void)
{
    enum {
        PLAYER = 0,
        FOE = 3,
        ALLY = 4,
        ATTACK = 1,
        CONFUSED = 4,
        HP = 9000,
        ACTIONS = 16,
        LIMIT = 20000,
        SCRIPT_FIRST = 0x8D1E,
        SCRIPT_LAST = 0x8D40
    };

    CtBattleUnit *foe = &battle.units[FOE];
    unsigned party_hits = 0;
    unsigned enemy_hits = 0;
    unsigned acting = 0;
    unsigned own_start;

    setup(999, 0);
    vm.actor_count = 3;
    battle_begin(&battle, &vm);
    battle.phase = BATTLE_RUNNING;
    foe->stats.immunity[1] = 0;
    foe->stats.ailments = CONFUSED;
    own_start = foe->ai.start;
    for (unsigned frame = 0; frame < LIMIT && party_hits + enemy_hits < ACTIONS; ++frame) {
        battle.units[PLAYER].stats.hp = 999;
        foe->stats.hp = foe->stats.max_hp = HP;
        battle.units[ALLY].stats.hp = battle.units[ALLY].stats.max_hp = HP;
        battle.units[ALLY].atb.remaining = 255;
        battle.units[PLAYER].atb.remaining = 255;
        advance(1);
        CHECK(battle.phase == BATTLE_RUNNING && !battle.unsupported_op && !battle.script.faulted);
        CHECK(foe->ai.start == own_start && foe->stats.ailments == CONFUSED);
        if (battle.action && !acting) {
            CHECK(battle.actor == FOE && battle.action_kind == ATTACK && battle.victim != FOE);
            party_hits += battle.victim == PLAYER;
            enemy_hits += battle.victim == ALLY;
        }
        acting = battle.action;
    }
    CHECK(party_hits && enemy_hits && party_hits + enemy_hits == ACTIONS);
    CHECK(foe->ai.actions >= SCRIPT_FIRST && foe->ai.actions < SCRIPT_LAST);
    return 0;
}

static int test_arena_prize_battle_actions(void)
{
    enum {
        PLAYER = 0,
        FOE = 3,
        ATTACK = 1,
        TECH = 2,
        LIGHT_TECH = 0x27,
        ARCANA_GUARD = 2,
        HP = 900,
        LIMIT = 1600
    };

    static const uint8_t rng_zero[256];
    static const uint8_t blocked_elements[] = {0x80, 0x20, 0x10, 0x40, 0x04};
    for (unsigned item = CT_ARENA_NU_ARCANA; item < CT_ARENA_FIRST_EQUIPMENT + CT_ARENA_GEAR_COUNT;
         ++item) {
        unsigned arcana = item == CT_ARENA_NU_ARCANA;
        unsigned physical = item == CT_ARENA_FIRST_EQUIPMENT + CT_ARENA_GEAR_COUNT - 1;
        setup(70, 1);
        vm.actor_count = 2;
        vm.system[0x262A] = (uint8_t)item;
        battle_begin(&battle, &vm);
        battle.phase = BATTLE_RUNNING;
        battle.rng.table = rng_zero;
        battle.units[PLAYER].stats.hp = battle.units[FOE].stats.hp = HP;
        battle.units[FOE].stats.enemy_flags = 0;
        if (arcana) {
            CtBattleStats guarded = battle.units[FOE].stats;
            CtBattleEffect strike;
            CtBattleHit hit;
            CtBattleRng trial = battle.rng;
            guarded.enemy_flags = ARCANA_GUARD;
            CHECK(battle_stats_pc_attack(battle.units[PLAYER].id, &strike));
            CHECK(
                battle_math_resolve(&battle.units[PLAYER].stats, &guarded, &strike, &trial, &hit));
            CHECK(hit.damage < HP - 1);
        } else {
            CtBattleEffect blocked = {0};
            blocked.element = blocked_elements[item - CT_ARENA_NU_ARCANA - 1];
            CHECK(!battle_mirror_counter(&battle.units[PLAYER].stats, &blocked, &battle.rng));
        }
        battle.hold = 1;
        battle.held_actor = arcana ? PLAYER : FOE;
        battle.held_victim = arcana ? FOE : PLAYER;
        battle.held_kind = physical ? TECH : ATTACK;
        battle.held_arg = physical ? LIGHT_TECH : 0;
        advance(1);
        CHECK(battle.action && battle.phase == BATTLE_RUNNING);
        if (arcana) {
            CHECK(battle.pending_hits[FOE].damage == HP - 1);
        }
        for (unsigned frame = 0; frame < LIMIT && battle.action; ++frame) {
            advance(1);
        }
        CHECK(!battle.action && battle.phase == BATTLE_RUNNING);
        if (arcana) {
            CHECK(battle.units[FOE].stats.hp == 1);
            continue;
        }
        CHECK(battle.units[PLAYER].stats.hp < HP && battle.units[PLAYER].counter == FOE + 1);
        unsigned charge = battle.units[PLAYER].atb.remaining;
        while (battle.effect_recovery) {
            advance(1);
            CHECK(battle.units[PLAYER].atb.remaining == charge);
            CHECK(!battle.action && battle.units[PLAYER].counter == FOE + 1);
        }
        advance(1);
        CHECK(battle.action && battle.action_counter && battle.actor == PLAYER &&
              battle.victim == FOE);
        for (unsigned frame = 0; frame < LIMIT && battle.action; ++frame) {
            advance(1);
        }
        CHECK(!battle.action && battle.units[FOE].stats.hp < HP);
        CHECK(battle.units[PLAYER].atb.remaining == charge);
    }
    return 0;
}

static int test_companion_hit_flash(void)
{
    enum { PRIMARY = 3, COMPANION = 4, NEIGHBOR = 5, MOTHER_BRAIN = 190, BODY = 191, STALKER = 34 };

    memset(&battle, 0, sizeof battle);
    for (unsigned seat = PRIMARY; seat <= NEIGHBOR; ++seat) {
        CtBattleUnit *unit = battle.units + seat;
        unit->present = 1;
        unit->id = seat == PRIMARY ? MOTHER_BRAIN : seat == COMPANION ? BODY : STALKER;
        unit->saved.palette = 4;
        unit->saved.fixed_x = 160 * 16;
        unit->saved.fixed_y = 111 * 16;
    }
    battle.units[PRIMARY].flash = 9;
    CHECK(battle_flash_owner(&battle, PRIMARY) == battle.units + PRIMARY);
    CHECK(battle_flash_owner(&battle, COMPANION) == battle.units + PRIMARY);
    CHECK(battle_flash_owner(&battle, NEIGHBOR) == battle.units + NEIGHBOR);
    battle.units[COMPANION].saved.fixed_x += 16;
    CHECK(battle_flash_owner(&battle, COMPANION) == battle.units + COMPANION);
    battle.units[COMPANION].saved.fixed_x -= 16;
    battle.units[COMPANION].saved.palette = 5;
    CHECK(battle_flash_owner(&battle, COMPANION) == battle.units + COMPANION);
    battle.units[COMPANION].flash = 4;
    CHECK(battle_flash_owner(&battle, COMPANION) == battle.units + COMPANION);
    return 0;
}

static int test_arena_body_flash(void)
{
    enum { SEAT = 3, GUARDIAN = 0xD4, POD = 0xD5, GIGA_GAIA = 0xD1, GOLD_ROW = 4 };
    enum { ENEMY_SPRITE = 256 }; /* the sprite number of enemy 0 */

    unsigned first = 0;

    memset(&battle, 0, sizeof battle);
    battle.phase = BATTLE_RUNNING;
    battle.script.on = 1;
    battle.units[SEAT].present = 1;
    battle.units[SEAT].id = GUARDIAN;
    battle.units[SEAT].saved.sprite = ENEMY_SPRITE + GUARDIAN;
    battle.units[SEAT].flash_id = GOLD_ROW;
    CHECK(!battle_body_flash(&battle, &first));
    battle.units[SEAT].flash = 2;
    CHECK(battle_body_flash(&battle, &first) == GOLD_ROW && first == 0x60);
    battle.units[SEAT].id = GIGA_GAIA;
    battle.units[SEAT].saved.sprite = ENEMY_SPRITE + GIGA_GAIA;
    CHECK(battle_body_flash(&battle, &first) == GOLD_ROW && first == 0x70);
    battle.units[SEAT].id = POD;
    battle.units[SEAT].saved.sprite = ENEMY_SPRITE + POD;
    CHECK(!battle_body_flash(&battle, &first));
    return 0;
}

static int test_zombor_discarded_counter_plan(void)
{
    enum { UPPER_SEAT = 3, LOWER_SEAT = 4, UPPER_ID = 0xB3, LOWER_ID = 0xB4 };

    unsigned seat;

    setup(70, 1);
    vm.actor_count = 3;
    vm.actors[1].sprite = 256 + UPPER_ID;
    vm.actors[2].sprite = 256 + LOWER_ID;
    battle_begin(&battle, &vm);
    battle.phase = BATTLE_RUNNING;
    for (seat = 0; seat < BATTLE_UNITS; ++seat) {
        CtBattleUnit *unit = battle.units + seat;
        if (!unit->present) {
            continue;
        }
        unit->atb.phase = CT_ATB_CHARGING;
        unit->atb.remaining = 255;
        if (seat >= 3) {
            unit->planned = 1;
            unit->planned_op = 0;
            unit->planned_target = 0;
        }
    }
    CHECK(battle.units[UPPER_SEAT].id == UPPER_ID);
    CHECK(battle.units[LOWER_SEAT].id == LOWER_ID);
    battle.rng.index = 0;
    battle.units[UPPER_SEAT].counter = 1;
    battle.units[UPPER_SEAT].last_attacker = 0;
    ct_battle_ai_reaction(&battle.units[UPPER_SEAT].ai, 0x40, 0);
    battle_tick(&battle, &vm, 0);
    CHECK(battle.phase == BATTLE_RUNNING && !battle.unsupported_op);
    CHECK(!battle.action && !battle.units[UPPER_SEAT].counter);
    /* FD:BA61 starts with rolls 78 and 4: the absent third PC is redrawn. */
    CHECK(battle.rng.index == 2);
    return 0;
}

static int test_lavos_allied_tech_arms_right_arm_reaction(void)
{
    enum {
        RIGHT_SEAT = 3,
        LEFT_SEAT = 4,
        RIGHT_ID = 0xCD,
        LEFT_ID = 0xCC,
        ARM_TECH = 0xB1,
        COUNTER_TECH = 0x43,
        MAGIC_CLASS = 0x50,
        LIGHT_ELEMENT = 4,
        PARTY_SEATS = 3,
        ACTION_LIMIT = 600,
    };

    unsigned frame;
    unsigned seat;

    setup(999, 1);
    vm.actor_count = 3;
    vm.actors[1].sprite = 256 + RIGHT_ID;
    vm.actors[2].sprite = 256 + LEFT_ID;
    battle_begin(&battle, &vm);
    battle.phase = BATTLE_RUNNING;
    for (seat = 0; seat < BATTLE_UNITS; ++seat) {
        CtBattleUnit *unit = battle.units + seat;
        if (unit->present) {
            unit->atb.phase = CT_ATB_CHARGING;
            unit->atb.remaining = 255;
            unit->planned = seat >= PARTY_SEATS;
            unit->planned_op = 0;
            unit->planned_target = 0;
        }
    }
    battle.units[LEFT_SEAT].atb.phase = CT_ATB_READY;
    battle.units[LEFT_SEAT].planned_op = 2;
    battle.units[LEFT_SEAT].planned_arg = ARM_TECH;
    battle.units[LEFT_SEAT].planned_target = RIGHT_SEAT;
    battle.turn_unit = LEFT_SEAT;
    battle_tick(&battle, &vm, 0);
    CHECK(battle.action && battle.actor == LEFT_SEAT && battle.action_item == ARM_TECH);
    for (frame = 0; frame < ACTION_LIMIT && battle.action; ++frame) {
        battle_tick(&battle, &vm, 0);
    }
    CHECK(frame < ACTION_LIMIT && !battle.unsupported_op);
    CHECK(battle.units[RIGHT_SEAT].last_attacker == LEFT_SEAT);
    CHECK(battle.units[RIGHT_SEAT].ai.reaction_class == MAGIC_CLASS);
    CHECK(battle.units[RIGHT_SEAT].ai.reaction_action == ARM_TECH);
    CHECK(battle.units[RIGHT_SEAT].ai.reaction_element == LIGHT_ELEMENT);
    CHECK(battle.units[RIGHT_SEAT].counter);
    for (frame = 0; frame < ACTION_LIMIT && !battle.action; ++frame) {
        battle_tick(&battle, &vm, 0);
    }
    CHECK(frame < ACTION_LIMIT && battle.actor == RIGHT_SEAT);
    CHECK(battle.action_counter && battle.action_item == COUNTER_TECH);
    return 0;
}

/* C1:8626 scans the targets of the action a turn committed. A tech whose
   element has bit 3 (C1:8E97), an action by a confused enemy (C1:8657) and an
   enemy's counter arm no reaction, though each is still recorded. */
static int test_enemy_actions_without_reactions(void)
{
    enum {
        TARGET_SEAT = 3,
        CASTER_SEAT = 4,
        TARGET_ID = 0xCD,
        CASTER_ID = 0xCC,
        ATTACK_TECH = 0xB1,
        HEAL_TECH = 0x7E,
        CONFUSED = 4,
        ACTION_LIMIT = 600
    };

    static const struct {
        uint8_t tech, ailments, counter, arms;
    } cases[] = {
        {ATTACK_TECH, 0, 0, 1},
        {HEAL_TECH, 0, 0, 0},
        {ATTACK_TECH, CONFUSED, 0, 0},
        {ATTACK_TECH, 0, 1, 0},
    };

    for (unsigned index = 0; index < sizeof cases / sizeof cases[0]; ++index) {
        unsigned frame;

        setup(999, 1);
        vm.actor_count = 3;
        vm.actors[1].sprite = 256 + TARGET_ID;
        vm.actors[2].sprite = 256 + CASTER_ID;
        battle_begin(&battle, &vm);
        battle.phase = BATTLE_RUNNING;
        for (unsigned seat = 0; seat < BATTLE_UNITS; ++seat) {
            CtBattleUnit *unit = battle.units + seat;
            if (unit->present) {
                unit->atb.phase = CT_ATB_CHARGING;
                unit->atb.remaining = 255;
                unit->planned = seat >= TARGET_SEAT;
                unit->planned_op = 0;
                unit->planned_target = 0;
            }
        }
        battle.units[CASTER_SEAT].atb.phase = CT_ATB_READY;
        battle.units[CASTER_SEAT].planned_op = 2;
        battle.units[CASTER_SEAT].planned_arg = cases[index].tech;
        battle.units[CASTER_SEAT].planned_target = TARGET_SEAT;
        battle.turn_unit = CASTER_SEAT;
        battle_tick(&battle, &vm, 0);
        CHECK(battle.action && battle.actor == CASTER_SEAT &&
              battle.action_item == cases[index].tech);
        battle.units[CASTER_SEAT].stats.ailments = cases[index].ailments;
        battle.action_counter = cases[index].counter;
        for (frame = 0; frame < ACTION_LIMIT && battle.action; ++frame) {
            battle_tick(&battle, &vm, 0);
        }
        CHECK(frame < ACTION_LIMIT && !battle.unsupported_op);
        CHECK(battle.units[TARGET_SEAT].last_attacker == CASTER_SEAT);
        CHECK(!battle.units[TARGET_SEAT].counter == !cases[index].arms);
    }
    return 0;
}

/* Ops 12 and 15 name the enemy's remembered tech target, which is FF until its
   first op 2. C1/C1DD and C1/8DB1 still find a victim, and only a tech on one
   opponent draws for it. */
static int test_stat_tech_without_remembered_target(void)
{
    enum {
        ACTOR_SEAT = 3,
        EMPTY_SEAT = 4,
        PC_SEAT = 0,
        STAT_TECH = 0x12,
        STAT_PAIRS = 5,
        TURNS = 2
    };

    static const struct {
        uint16_t entry;
        uint8_t enemy, tech, target, draws;
    } cases[] = {
        {0xC9A3, 0xF9, 0x69, BATTLE_NONE, 1}, {0xBDE7, 0xCE, 0x98, BATTLE_NONE, 1},
        {0xBDE7, 0xCE, 0x98, EMPTY_SEAT, 1},  {0x8F0E, 0x0A, 0x8E, BATTLE_NONE, 0},
        {0x8F0E, 0x0A, 0x8E, EMPTY_SEAT, 0},
    };

    for (unsigned index = 0; index < sizeof cases / sizeof cases[0]; ++index) {
        const uint8_t *entry = ct_battle_bank_cc + cases[index].entry;
        uint8_t used[TURNS];

        /* The first turn names a living target and measures the action's own draws. */
        for (unsigned turn = 0; turn < TURNS; ++turn) {
            CtBattleUnit *unit;
            unsigned first_draw;

            later_enemy_fixture(cases[index].enemy);
            unit = battle.units + ACTOR_SEAT;
            unit->planned = 1;
            unit->planned_op = STAT_TECH;
            unit->planned_arg = entry[1];
            unit->planned_target = turn ? cases[index].target : PC_SEAT;
            unit->planned_message = 0;
            for (unsigned byte = 0; byte < sizeof unit->planned_stats; ++byte) {
                unit->planned_stats[byte] = entry[STAT_PAIRS + byte];
            }
            unit->movement.arrived = 1;
            unit->atb.phase = CT_ATB_READY;
            battle.turn_unit = ACTOR_SEAT;
            first_draw = battle.rng.index;
            battle_tick(&battle, &vm, 0);
            CHECK(battle.phase == BATTLE_RUNNING && !battle.unsupported_op);
            CHECK(battle.action && battle.actor == ACTOR_SEAT &&
                  battle.action_item == cases[index].tech);
            CHECK(battle.victim == PC_SEAT);
            used[turn] = (uint8_t)(battle.rng.index - first_draw);
        }
        CHECK((used[1] > used[0]) == cases[index].draws);
    }
    return 0;
}

/* An enemy that spends itself does not answer its own fall with the same tech
   again. Tech 76 targets the party, so C1:8626 never scans its user; tech 7F
   fells its own side, but its element has bit 3 and arms nothing (C1:8E97). */
static int test_self_destruct_runs_once(void)
{
    enum { ENEMY_SEAT = 3, PC_SEAT = 0, TECH = 2, ENDURING_HP = 30000, LIMIT = 3000 };

    static const struct {
        uint8_t enemy, tech;
    } cases[] = {
        {0xC0, 0x76},
        {0x97, 0x7F},
        {0x98, 0x7F},
        {0xA6, 0x7F},
    };

    for (unsigned index = 0; index < sizeof cases / sizeof cases[0]; ++index) {
        CtBattleUnit *enemy;
        unsigned uses = 0, busy = 0;

        later_enemy_fixture(cases[index].enemy);
        enemy = battle.units + ENEMY_SEAT;
        battle.units[PC_SEAT].stats.hp = battle.units[PC_SEAT].stats.max_hp = ENDURING_HP;
        enemy->planned = 1;
        enemy->planned_op = TECH;
        enemy->planned_arg = cases[index].tech;
        enemy->planned_target = PC_SEAT;
        enemy->movement.arrived = 1;
        enemy->atb.phase = CT_ATB_READY;
        battle.turn_unit = ENEMY_SEAT;
        for (unsigned frame = 0; frame < LIMIT && battle.phase == BATTLE_RUNNING; ++frame) {
            battle_tick(&battle, &vm, 0);
            uses += battle.action && !busy && battle.actor == ENEMY_SEAT;
            busy = battle.action;
        }
        CHECK(battle.phase == BATTLE_VICTORY && !battle.unsupported_op);
        CHECK(uses == 1 && !enemy->stats.hp);
        CHECK(!battle.dying && !enemy->ai.dying && !enemy->counter);
    }
    return 0;
}

uint32_t battle_run_tests(void)
{
    uint32_t failed = 0;
    battle_test_count = battle_test_fail_line = 0;
    failed += test_companion_hit_flash() != 0;
    failed += test_arena_body_flash() != 0;
    failed += test_sight_scope_shows_enemy_hp() != 0;
    failed += test_spoken_words() != 0;
    failed += test_magus_shares_the_character_name() != 0;
    failed += test_spoken_lines_name_their_speaker() != 0;
    failed += test_item_list_has_no_equipment() != 0;
    failed += test_ds_identity_boundary() != 0;
    failed += test_ds_attack_tracks_complete() != 0;
    failed += test_ds_enemy_rewards() != 0;
    failed += test_defeated_bodies() != 0;
    failed += test_dream_host_identity_and_planning() != 0;
    failed += test_dream_attack_tracks_complete() != 0;
    failed += test_dream_knockout_precedes_victory() != 0;
    failed += test_disarmed_party() != 0;
    failed += test_retained_battle_pass_counter() != 0;
    failed += test_gaoler_keeps_battle_position() != 0;
    failed += test_effect_recovery_blocks_battle_logic() != 0;
    failed += test_original_obj_palette_service() != 0;
    failed += test_original_scripted_loss_result_effect() != 0;
    failed += test_original_scripted_death_and_stat_revive() != 0;
    failed += test_scripted_removal_rewards_and_revive() != 0;
    failed += test_counter_that_fells_its_own_enemy() != 0;
    failed += test_native_charm_inventory_and_multi_hit_lifecycle() != 0;
    failed += test_native_high_index_enemy_spell() != 0;
    failed += test_arena_prize_battle_actions() != 0;
    failed += test_self_acting_accessories() != 0;
    failed += test_confused_member_attacks() != 0;
    failed += test_confusion_voids_enemy_plan() != 0;
    failed += test_confused_enemy_attacks() != 0;
    failed += test_source_field_eligibility_and_formation() != 0;
    failed += test_full_field_formation_keeps_hidden_forms() != 0;
    failed += test_dragon_tank_original_ally_heal() != 0;
    failed += test_prison_hidden_transformation_and_victory() != 0;
    failed += test_reaction_changes_form() != 0;
    failed += test_reaction_precedes_queued_command() != 0;
    failed += test_guardian_revive_and_declared_death_reaction() != 0;
    failed += test_r_series_enemy_tech_co_actor() != 0;
    failed += test_later_enemy_stat_turns_and_counters() != 0;
    failed += test_party_falls_before_death_reaction() != 0;
    failed += test_uncontrolled_attack_closes_list() != 0;
    failed += test_every_scripted_enemy_tech_resolves() != 0;
    failed += test_controller_victory_and_rewards_once() != 0;
    failed += test_victory_pose_flag() != 0;
    failed += test_switch_ready_member() != 0;
    failed += test_combo_menu() != 0;
    failed += test_demo_party_is_ready_together() != 0;
    failed += test_combo_triple_tab() != 0;
    failed += test_combo_magus() != 0;
    failed += test_cathedral_three_member_dual_damage() != 0;
    failed += test_source_slash_and_flame_toss_bands() != 0;
    failed += test_outcome_start_and_poison_ko() != 0;
    failed += test_hp_down_ticks_and_ko() != 0;
    failed += test_mad_bat_hp_drain_span_end() != 0;
    failed += test_grand_dream_uses_frog_weapon() != 0;
    failed += test_enemy_tech_name_box() != 0;
    failed += test_enemy_tech_missing_seat() != 0;
    failed += test_slot2_opening_target_redraws() != 0;
    failed += test_poison_tick_is_an_action() != 0;
    failed += test_tech_list_grid() != 0;
    failed += test_result_plan_skips_zero_rewards() != 0;
    failed += test_original_pc_idle_service() != 0;
    failed += test_original_standby_facing_and_low_hp() != 0;
    failed += test_pause_and_wait_gate() != 0;
    failed += test_committed_turn_and_defeat() != 0;
    failed += test_gato_scripted_loss_after_target_ko() != 0;
    failed += test_gato_song_target_tracks_and_pause() != 0;
    failed += test_killed_counter_does_not_block_dissolve() != 0;
    failed += test_aiming_matches_original() != 0;
    failed += test_aim_keeps_its_place() != 0;
    failed += test_aim_needs_somebody() != 0;
    failed += test_walled_enemy_strikes() != 0;
    failed += test_movement_keeps_the_pose_timer() != 0;
    failed += test_hit_switch_closes_the_menus() != 0;
    failed += test_queued_attack_draws_a_new_target() != 0;
    failed += test_queued_item_for_a_fallen_member_is_lost() != 0;
    failed += test_original_growth_and_tech_progression() != 0;
    failed += test_new_tech_messages() != 0;
    failed += test_reserve_experience_growth_and_eligibility() != 0;
    failed += test_controller_cyclone_area_and_mp() != 0;
    failed += test_cyclone_radius_uses_arena_tiles() != 0;
    failed += test_controller_item_consumption() != 0;
    failed += test_gato_counter_preserves_normal_atb() != 0;
    failed += test_ai_plans_movement_while_charging() != 0;
    failed += test_ready_approach_requires_arrival_but_counter_does_not() != 0;
    failed += test_zombor_discarded_counter_plan() != 0;
    failed += test_lavos_allied_tech_arms_right_arm_reaction() != 0;
    failed += test_enemy_actions_without_reactions() != 0;
    failed += test_stat_tech_without_remembered_target() != 0;
    failed += test_self_destruct_runs_once() != 0;
    failed += test_every_enemy_has_a_name() != 0;
    return failed;
}
