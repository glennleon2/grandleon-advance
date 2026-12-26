#include "save.h"
#include "platform.h"
#include "world.h"
#include "battle_data.h"
#include "battle_stats.h"
#include "dream_progress.h"
#include "dream_vm.h"
#include "sanctum.h"
#include "arena.h"
#include "arena_match.h"
#include "game.h"
#include "start_menu.h"
#include "field_menu.h"
#include "shop.h"
#include "area_map.h"
#include <string.h>
extern EventVm *world_test_events(void);
extern int arena_tests(void);
uint32_t save_test_count, save_test_fail_line;
static uint8_t story[CT_SAVE_GLOBAL_BYTES], persistent[CT_SAVE_SYSTEM_BYTES];
static uint8_t vehicle_system[0x2a1];
static uint8_t explored[CT_SAVE_EXPLORED_BYTES];
static char names[8][8];
#define FRAM ((volatile uint8_t *)0x0e000000u)
#define CHECK(c)                            \
    do {                                    \
        ++save_test_count;                  \
        if (!(c)) {                         \
            save_test_fail_line = __LINE__; \
            return 1;                       \
        }                                   \
    } while (0)

static void put32(volatile uint8_t *p, uint32_t value)
{
    unsigned i;
    for (i = 0; i < 4; i++) {
        p[i] = (uint8_t)(value >> (i * 8));
    }
}

static void erase_fixture(void)
{
    unsigned i;
    for (i = 0; i < CT_SAVE_FRAM_BYTES; i++) {
        FRAM[i] = 0xff;
    }
}

static void fill(CtSaveData *d, unsigned slot)
{
    unsigned i, j;
    memset(d, 0, sizeof(*d));
    d->global = story;
    d->system = persistent;
    d->names = names;
    d->world_system = vehicle_system;
    d->explored = explored;
    for (i = 0; i < CT_SAVE_EXPLORED_BYTES; i++) {
        explored[i] = (uint8_t)(i * 13 + slot);
    }
    for (i = 0; i < CT_SAVE_VEHICLE_BYTES; i++) {
        vehicle_system[i < 2 ? 0x27e + i : 0x290 + i - 2] = (uint8_t)(i * 17 + slot);
    }
    for (i = 0; i < sizeof(story); i++) {
        story[i] = (uint8_t)(i * 7);
    }
    for (i = 0; i < sizeof(persistent); i++) {
        persistent[i] = (uint8_t)(i * 11);
    }
    memset(persistent + CT_ARENA_GEAR_OFFSET - CT_SAVE_SYSTEM_OFFSET, 0, CT_ARENA_GEAR_COUNT);
    memset(names, 0, sizeof(names));
    for (i = 0; i < 8; i++) {
        for (j = 0; j < 5; j++) {
            names[i][j] = (char)('A' + i + j);
        }
    }
    persistent[0x980] = 0;
    persistent[0x981] = 1;
    persistent[0x982] = 0x80;
    persistent[0x603] = 84;
    persistent[0x604] = 0;
    persistent[0x605] = 88;
    persistent[0x606] = 0;
    persistent[0x607] = 5;
    persistent[0x608] = 0;
    persistent[0x609] = 8;
    persistent[0x60a] = 0;
    persistent[0x612] = 12;
    persistent[0xc53] = 0x90;
    persistent[0xc54] = 1;
    persistent[0xc55] = 0;
    persistent[0x991] = (uint8_t)(0xA0 | slot);
    d->summary.scene = 497;
    d->summary.x = (int16_t)(264 + slot * 16);
    d->summary.y = 312;
    d->summary.facing = 3;
    d->summary.frames = 123456;
    d->summary.movement_steps = 6543;
    d->summary.transitions = 17;
    d->summary.visited = 0x55555555;
    d->summary.previous_scene = 4;
    d->summary.previous_x = 9;
    d->summary.previous_y = 12;
    d->summary.previous_facing = 2;
    d->summary.plane = 2;
    d->summary.rng = 173;
    d->summary.era = (uint8_t)slot;
}

static void rehash(volatile uint8_t *p)
{
    unsigned i;
    uint32_t hash = 2166136261u;
    for (i = 0; i < 12; i++) {
        hash = (hash ^ p[i]) * 16777619u;
    }
    unsigned length = p[6] | (unsigned)p[7] << 8;
    for (i = 0; i < length; i++) {
        hash = (hash ^ p[CT_SAVE_HEADER_BYTES + i]) * 16777619u;
    }
    put32(p + 12, hash);
}

static int test_title_arena_preserves_story_location(void)
{
    CtStartMenu menu;
    start_menu_begin(&menu, 0, 0);
    CHECK(start_menu_input(&menu, GAME_KEY_RIGHT) == CT_START_NONE &&
          menu.cursor == CT_START_CURSOR_NEW);
    start_menu_begin(&menu, 1, 0);
    CHECK(start_menu_input(&menu, GAME_KEY_UP) == CT_START_NONE &&
          menu.cursor == CT_START_CURSOR_NEW);
    CHECK(start_menu_input(&menu, GAME_KEY_RIGHT) == CT_START_NONE &&
          menu.cursor == CT_START_CURSOR_ARENA);
    CHECK(start_menu_input(&menu, GAME_KEY_A) == CT_START_NONE &&
          menu.plus_select == CT_START_PICK_ARENA);
    CHECK(start_menu_input(&menu, GAME_KEY_A) == CT_START_ARENA && start_menu_slot(&menu) == 0);

    CtSaveData data;
    fill(&data, 0);
    persistent[CT_ARENA_SPECIES - CT_SAVE_SYSTEM_OFFSET] = 1;
    persistent[CT_ARENA_STABLE_FLAGS - CT_SAVE_SYSTEM_OFFSET] = CT_ARENA_TUTORIAL_FLAGS;
    CHECK(ct_save_write(FRAM, 0, &data, UINT32_MAX));
    save_init();
    WorldState *world = (WorldState *)world_test_events();
    CHECK(save_enter_arena(world, 0) && world->events.scene == CT_ARENA_SCENE);
    CHECK(world->events.system[CT_ARENA_SERVICE_OFFSET + CT_ARENA_SERVICE_ENTRY] ==
          CT_ARENA_TITLE_ORIGIN);
    CHECK(world->events.system[CT_ARENA_SERVICE_OFFSET + CT_ARENA_SERVICE_SPECIES] == 1);
    world->events.system[CT_ARENA_SUPPLIES] = 2;
    world->events.global[0] = 0xCF;
    world->events.system[0x2400] = 0;
    world->events.special_active = 3;
    world->events.special_arg = 0x40;
    world->events.system[0x11F] = 1;
    CHECK(save_world(world, 0));
    CtSaveSummary result;
    CHECK(ct_save_probe(FRAM, 0, &result) && result.generation == 2);
    CHECK(result.scene == data.summary.scene && result.x == data.summary.x &&
          result.y == data.summary.y);
    CHECK(result.facing == data.summary.facing && result.frames == data.summary.frames);

    enum {
        SYSTEM_AT = CT_SAVE_HEADER_BYTES + CT_SAVE_META_BYTES + CT_SAVE_GLOBAL_BYTES +
            CT_SAVE_NAME_BYTES,
        STABLE_AT = SYSTEM_AT + CT_ARENA_STATE_OFFSET - CT_SAVE_SYSTEM_OFFSET,
        STABLE_END = STABLE_AT + CT_ARENA_STATE_BYTES,
    };

    for (unsigned index = CT_SAVE_HEADER_BYTES;
         index < CT_SAVE_HEADER_BYTES + CT_SAVE_PAYLOAD_BYTES; ++index) {
        uint8_t expected = index >= STABLE_AT && index < STABLE_END
                               ? world->events.system[CT_ARENA_STATE_OFFSET + index - STABLE_AT]
                               : FRAM[index];
        CHECK(FRAM[CT_SAVE_BANK_BYTES + index] == expected);
    }
    CHECK(ct_save_read(FRAM, 0, &data) &&
          persistent[CT_ARENA_SUPPLIES - CT_SAVE_SYSTEM_OFFSET] == 2);
    erase_fixture();
    return 0;
}

static int test_arena_shop_round_trip(void)
{
    CtSaveData data;
    fill(&data, 0);
    persistent[CT_ARENA_SPECIES - CT_SAVE_SYSTEM_OFFSET] = 1;
    persistent[CT_ARENA_STABLE_FLAGS - CT_SAVE_SYSTEM_OFFSET] = CT_ARENA_TUTORIAL_FLAGS;
    CHECK(ct_save_write(FRAM, 0, &data, UINT32_MAX));
    save_init();
    WorldState *world = (WorldState *)world_test_events();
    CHECK(save_enter_arena(world, 0));
    EventVm *vm = &world->events;
    vm->special_active = 2;
    vm->special_arg = CT_ARENA_SHOP_CATALOG;
    vm->global[0x1CD] = 0;
    vm->global[0x1CE] = 1;
    vm->system[CT_ARENA_SUPPLIES] = 0;
    CHECK(event_shop_buy(vm, CT_ARENA_FIRST_SUPPLY, 2));
    CHECK(event_shop_sell(vm, CT_ARENA_FIRST_SUPPLY, 1));
    CHECK(event_gold(vm) == 250 && vm->system[CT_ARENA_SUPPLIES] == 1);
    vm->special_active = 3;
    vm->special_arg = 0x40;
    vm->system[0x11F] = 1;
    CHECK(save_world(world, 0));
    CHECK(save_continue(world, 0));
    CHECK(vm->scene == data.summary.scene && world->player.x == data.summary.x &&
          world->player.y == data.summary.y);
    CHECK(event_gold(vm) == 250 && vm->system[CT_ARENA_SUPPLIES] == 1);
    CHECK(vm->global[0] == story[0]);
    CHECK(vm->system[0x2F30 + (279 >> 3)] & (1u << (279 & 7)));
    erase_fixture();
    return 0;
}

static int test_arena_training_settles_once(void)
{
    enum { PRESENT = 1, FUTURE_WORLD = 2, TRAINING_FRAMES = 10750 };

    WorldState *world = (WorldState *)world_test_events();
    uint8_t *system = world->events.system;
    memset(system + CT_ARENA_STATE_OFFSET, 0, CT_ARENA_STATE_BYTES + CT_ARENA_SERVICE_BYTES);
    arena_adopt(system, 1);
    system[CT_ARENA_SUPPLIES] = 1;
    CHECK(arena_eras(system, 0) == (1u << PRESENT));
    arena_visit_era(system, FUTURE_WORLD);
    CHECK(arena_eras(system, 0) == ((1u << PRESENT) | 1));
    CHECK(arena_stat(system, 0) == 1500);
    arena_menu_begin(system);
    CHECK(!arena_menu_input(system, 0, GAME_KEY_A, 1));
    CHECK(!arena_menu_input(system, 0, GAME_KEY_A, 1));
    CHECK(!arena_menu_input(system, 0, GAME_KEY_DOWN, 1));
    CHECK(!arena_menu_input(system, 0, GAME_KEY_A, 1));
    CHECK(arena_menu_input(system, 0, GAME_KEY_A, 1));
    CHECK(arena_away(system) && !system[CT_ARENA_SUPPLIES]);
    arena_clock(system, TRAINING_FRAMES - 1);
    arena_refresh(system);
    CHECK(arena_away(system) && arena_stat(system, 0) == 1500);
    arena_clock(system, 1);
    CHECK(arena_away(system));
    arena_refresh(system);
    unsigned hp = arena_stat(system, 0);
    CHECK(!arena_away(system) && hp >= 1590 && hp <= 1609);
    arena_refresh(system);
    CHECK(arena_stat(system, 0) == hp && !arena_away(system));
    return 0;
}

static int test_arena_solo_settles_once(void)
{
    EventVm *vm = world_test_events();
    uint8_t *system = vm->system;
    uint8_t *tier = system + CT_ARENA_SERVICE_OFFSET + CT_ARENA_SERVICE_TIER;
    arena_adopt(system, 1);
    *tier = 0;
    CHECK(arena_match_begin(system, 12345));
    CHECK(arena_match_tick(system, GAME_KEY_B) && *tier == 0);
    CHECK(arena_match_begin(system, 12345));
    CHECK(!arena_match_tick(system, GAME_KEY_A));
    const CtArenaFighter *opponent = &g_arena_match.fighters[1];
    CHECK(opponent->species >= 1 && opponent->species <= 4);
    CHECK(opponent->hp == ct_arena_species[opponent->species].stats[CT_ARENA_HP] + 100);
    system[CT_ARENA_SUPPLIES] = 1;
    CHECK(!arena_match_tick(system, GAME_KEY_A) && system[CT_ARENA_SUPPLIES] == 1);
    CHECK(!arena_match_tick(system, GAME_KEY_L) && g_arena_match.items_open);
    CHECK(!arena_match_tick(system, GAME_KEY_B) && !g_arena_match.items_open);
    CHECK(!arena_match_tick(system, GAME_KEY_R) && g_arena_match.items_open);
    CHECK(!arena_match_tick(system, GAME_KEY_A) && g_arena_match.items_open);
    CHECK(!system[CT_ARENA_SUPPLIES] && !g_arena_match.fighters[0].command);
    CHECK(!arena_match_tick(system, GAME_KEY_DOWN) && g_arena_match.fighters[0].command == 0);
    CHECK(!arena_match_tick(system, GAME_KEY_B) && !g_arena_match.items_open);
    for (unsigned frame = 0; frame < 12000 && g_arena_match.phase != CT_ARENA_MATCH_RESULT;
         ++frame) {
        (void)arena_match_tick(system, 0);
    }
    CHECK(g_arena_match.phase == CT_ARENA_MATCH_RESULT && *tier == CT_ARENA_MATCH_SETTLED);
    const CtArenaReward *reward = arena_found(system);
    CHECK(reward && g_arena_match.reward == reward);
    CHECK(!arena_match_tick(system, 0) && arena_found(system) == reward);
    /* A press passes from the outcome to the prize, and the next to the way out. */
    CHECK(!arena_match_tick(system, GAME_KEY_A) &&
          arena_match_result_message() == CT_ARENA_SHOW_PRIZE);
    CHECK(!arena_match_tick(system, GAME_KEY_A) &&
          arena_match_result_message() == CT_ARENA_SHOW_LEAVE);
    CHECK(arena_match_tick(system, GAME_KEY_A));
    return 0;
}

static int test_vortex_chests_are_saved(void)
{
    enum {
        SLOT = 1,
        STORY_SAVE = 3,
        SAVE_ANYWHERE = 0x40,
        CONTROL = 0x11F,
        LAST_CHEST = CT_VORTEX_CHESTS - 1,
        VORTEX_ROOM = 598,
        X = 696,
        Y = 543
    };

    WorldState *world = (WorldState *)world_test_events();
    EventVm *vm = &world->events;
    uint8_t *first = sanctum_chest_byte(vm->system, CT_VORTEX_FIRST_CHEST);
    uint8_t *last = sanctum_chest_byte(vm->system, CT_VORTEX_FIRST_CHEST + LAST_CHEST);

    erase_fixture();
    world_init(world);
    CHECK(world_resume(world, VORTEX_ROOM, X, Y, 0));
    vm->special_active = STORY_SAVE;
    vm->special_arg = SAVE_ANYWHERE;
    vm->system[CONTROL] = 1;
    *first = 0x5A;
    *last = 0xA5;
    CHECK(save_world(world, SLOT));
    *first = *last = 0;
    CHECK(save_continue(world, SLOT));
    CHECK(*first == 0x5A && *last == 0xA5);
    erase_fixture();
    return 0;
}

static int test_arena_equipment_round_trip(void)
{
    enum {
        HELMET = 2,
        ACCESSORY = 3,
        SHEET = 0x2600,
        SHEET_BYTES = 80,
        HELMET_BYTE = 39,
        ACCESSORY_BYTE = 42,
        PARTY = 0x2980,
        MARLE = 1,
        TIARA_DEFENCE = 36
    };

    static const uint8_t owners[] = {MARLE, 3, 0, 4, 2, 6, 5};
    static const uint8_t masks[] = {0x64, 0xFE, 0x80, 0x48, 0x20, 0x02, 0x14};
    CtSaveData data;
    uint8_t rows[256];
    fill(&data, 0);
    memset(persistent + 0x400, 0, 0x200);
    memcpy(persistent + SHEET - CT_SAVE_SYSTEM_OFFSET, ct_battle_bank_cc, SHEET_BYTES * 7);
    for (unsigned pc = 0; pc < 7; ++pc) {
        persistent[PARTY - CT_SAVE_SYSTEM_OFFSET + pc] = (uint8_t)pc;
    }
    memset(persistent + CT_ARENA_GEAR_OFFSET - CT_SAVE_SYSTEM_OFFSET, 1, CT_ARENA_GEAR_COUNT);
    CHECK(ct_save_write(FRAM, 0, &data, UINT32_MAX));
    save_init();
    WorldState *world = (WorldState *)world_test_events();
    CHECK(save_enter_arena(world, 0));
    EventVm *vm = &world->events;
    field_menu_begin(&g_field_menu, world, 0);
    for (unsigned index = 0; index < CT_ARENA_GEAR_COUNT; ++index) {
        unsigned item = CT_ARENA_FIRST_EQUIPMENT + index;
        unsigned gear = index ? ACCESSORY : HELMET;
        CHECK(!vm->system[CT_ARENA_GEAR_OFFSET + index] && event_item_count(vm, item) == 1);
        for (unsigned pc = 0; pc < 7; ++pc) {
            CHECK(shop_can_equip(pc, item) == !!(masks[index] & (0x80u >> pc)));
        }
        unsigned count = field_menu_equipment(vm, owners[index], gear, rows);
        unsigned row = 0;
        while (row < count && rows[row] != item) {
            ++row;
        }
        CHECK(row < count && field_menu_equip(vm, owners[index], gear, rows[row]));
        CHECK(!event_item_count(vm, item));
    }
    vm->special_active = 3;
    vm->special_arg = 0x40;
    vm->system[0x11F] = 1;
    CHECK(save_world(world, 0));
    CHECK(save_continue(world, 0) && world->events.scene == data.summary.scene);
    for (unsigned index = 0; index < CT_ARENA_GEAR_COUNT; ++index) {
        uint8_t *sheet = vm->system + SHEET + owners[index] * SHEET_BYTES;
        unsigned item = CT_ARENA_FIRST_EQUIPMENT + index;
        CHECK(sheet[index ? ACCESSORY_BYTE : HELMET_BYTE] == item);
        CHECK(!event_item_count(vm, item));
    }
    uint8_t *sheet = vm->system + SHEET + MARLE * SHEET_BYTES;
    CtBattleStats equipped, bare;
    battle_stats_pc(sheet, &equipped);
    sheet[HELMET_BYTE] = 0;
    battle_stats_pc(sheet, &bare);
    CHECK(equipped.defence == bare.defence + TIARA_DEFENCE);
    CHECK(battle_math_reload_status(32, &equipped) == 16);
    CHECK(!battle_status_inflict(&equipped, 1, 0x80) && battle_status_inflict(&bare, 1, 0x80));
    erase_fixture();
    return 0;
}

/* Four quarter bits per catalogue scene, two scenes per byte. */
static int test_area_map_quarters(void)
{
    const CtOpeningScene *first = ct_opening_scenes, *second = ct_opening_scenes + 1;
    memset(explored, 0, sizeof(explored));
    CHECK(area_map_quarter(first, first->x, first->y) == 0);
    CHECK(area_map_quarter(first, first->x + first->width - 1, first->y) == 1);
    CHECK(area_map_quarter(first, first->x, first->y + first->height - 1) == 2);
    CHECK(area_map_quarter(first, first->x + first->width - 1, first->y + first->height - 1) == 3);
    CHECK(!area_map_seen(explored, first) && !area_map_seen(explored, second));
    area_map_explore(explored, second, second->x + second->width - 1,
                     second->y + second->height - 1);
    CHECK(explored[0] == 0x80 && !area_map_seen(explored, first) &&
          area_map_seen(explored, second) == 8);
    area_map_explore(explored, first, first->x, first->y + first->height - 1);
    CHECK(explored[0] == 0x84 && area_map_seen(explored, first) == 4);
    /* Feet within AREA_MAP_REACH of the middle line see both top quarters. */
    area_map_explore(explored, first, first->x + first->width / 2 - AREA_MAP_REACH / 2, first->y);
    CHECK(explored[0] == 0x87 && area_map_seen(explored, first) == 7);
    CHECK(area_map_seen(explored, 0) == AREA_MAP_QUARTERS_ALL);
    memset(explored, 0, sizeof(explored));
    return 0;
}

uint32_t save_run_tests(void)
{
    unsigned i, j, slot;
    CtSaveData data;
    CtSaveSummary summary;
    save_test_count = save_test_fail_line = 0;
    save_init();
    erase_fixture();
    CHECK(CT_SAVE_SLOTS * CT_SAVE_SLOT_BYTES == CT_SAVE_COMPLETION_OFFSET);
    CHECK(CT_SAVE_HEADER_BYTES + CT_SAVE_PAYLOAD_BYTES <= CT_SAVE_BANK_BYTES);
    CHECK(!ct_save_completion_probe(FRAM));
    CHECK(!test_title_arena_preserves_story_location());
    CHECK(!test_arena_shop_round_trip());
    CHECK(!test_arena_training_settles_once());
    CHECK(!test_arena_solo_settles_once());
    CHECK(!test_arena_equipment_round_trip());
    if (arena_tests()) {
        return 1;
    }
    CHECK(!test_vortex_chests_are_saved());
    for (slot = 0; slot < CT_SAVE_SLOTS; slot++) {
        fill(&data, slot);
        CHECK(!ct_save_probe(FRAM, slot, &summary));
        CHECK(ct_save_write(FRAM, slot, &data, UINT32_MAX));
        CHECK(ct_save_probe(FRAM, slot, &summary) && summary.generation == 1 &&
              summary.scene == 497);
        CHECK(summary.x == (int)(264 + slot * 16) && summary.y == 312 && summary.facing == 3 &&
              summary.frames == 123456);
        CHECK(summary.movement_steps == 6543 && summary.transitions == 17 &&
              summary.visited == 0x55555555);
        CHECK(summary.previous_scene == 4 && summary.previous_x == 9 && summary.previous_y == 12 &&
              summary.previous_facing == 2);
        CHECK(summary.plane == 2 && summary.rng == 173 && summary.era == slot &&
              summary.gold == 400);
        CHECK(summary.window_colour == slot);
        CHECK(!strcmp(summary.name, "ABCDE") && summary.party[0].id == 0 &&
              summary.party[1].id == 1 && summary.party[2].id == 0x80);
        CHECK(summary.party[0].hp == 84 && summary.party[0].max_hp == 88 &&
              summary.party[0].mp == 5 && summary.party[0].level == 12);
        data.summary.x = (int16_t)(280 + slot * 16);
        story[0] = 99;
        persistent[0xc53] = 0x34;
        persistent[0xc54] = 0x12;
        /* Exhaust every physical write boundary independently in all3 files. */
        for (i = 0; i < CT_SAVE_WRITE_BYTES; i++) {
            CHECK(!ct_save_write(FRAM, slot, &data, i));
            CHECK(ct_save_probe(FRAM, slot, &summary) && summary.generation == 1 &&
                  summary.x == (int)(264 + slot * 16));
        }
        CHECK(ct_save_write(FRAM, slot, &data, CT_SAVE_WRITE_BYTES));
        CHECK(ct_save_probe(FRAM, slot, &summary) && summary.generation == 2 &&
              summary.x == (int)(280 + slot * 16) && summary.chapter == 99);
        CHECK(summary.gold == 0x1234 && !ct_save_completion_probe(FRAM));
        memset(story, 0, sizeof(story));
        memset(persistent, 0, sizeof(persistent));
        memset(names, 0, sizeof(names));
        memset(vehicle_system, 0, sizeof(vehicle_system));
        memset(explored, 0, sizeof(explored));
        CHECK(ct_save_read(FRAM, slot, &data));
        for (i = 0; i < CT_SAVE_VEHICLE_BYTES; i++) {
            CHECK(vehicle_system[i < 2 ? 0x27e + i : 0x290 + i - 2] == (uint8_t)(i * 17 + slot));
        }
        for (i = 0; i < CT_SAVE_EXPLORED_BYTES; i++) {
            CHECK(explored[i] == (uint8_t)(i * 13 + slot));
        }
        CHECK(story[0] == 99 && story[31] == (uint8_t)(31 * 7));
        for (i = 1; i < CT_SAVE_GLOBAL_BYTES; i++) {
            CHECK(story[i] == (uint8_t)(i * 7));
        }
        CHECK(persistent[0xc53] == 0x34 && persistent[0xc54] == 0x12 &&
              persistent[0x777] == (uint8_t)(0x777 * 11));
        CHECK(!strcmp(names[0], "ABCDE") && !strcmp(names[6], "GHIJK"));
        for (j = 0; j <= slot; j++) {
            CHECK(ct_save_probe(FRAM, j, &summary) && summary.generation == 2 &&
                  summary.x == (int)(280 + j * 16));
        }
    }
    CHECK(!ct_save_probe(FRAM, 3, &summary) && !ct_save_read(FRAM, 3, &data) &&
          !ct_save_write(FRAM, 3, &data, UINT32_MAX));
    for (slot = 0; slot < CT_SAVE_SLOTS; slot++) {
        static const unsigned offsets[] = {
            0, 4, 6, 8, 12, 16, 20, 21, 24, 100, CT_SAVE_HEADER_BYTES + CT_SAVE_PAYLOAD_BYTES - 1};
        for (i = 0; i < sizeof(offsets) / sizeof(offsets[0]); i++) {
            unsigned at = slot * CT_SAVE_SLOT_BYTES + CT_SAVE_BANK_BYTES + offsets[i];
            uint8_t old = FRAM[at];
            FRAM[at] ^= 1;
            CHECK(ct_save_probe(FRAM, slot, &summary) && summary.generation == 1 &&
                  summary.x == (int)(264 + slot * 16));
            FRAM[at] = old;
        }
    }
    for (i = 0; i < CT_SAVE_COMPLETION_WRITES; i++) {
        CHECK(!ct_save_completion_mark(FRAM, i));
        CHECK(!ct_save_completion_probe(FRAM));
    }
    CHECK(ct_save_completion_mark(FRAM, CT_SAVE_COMPLETION_WRITES) &&
          ct_save_completion_probe(FRAM));
    for (i = 0; i < CT_SAVE_COMPLETION_WRITES; i++) {
        CHECK(!ct_save_completion_mark(FRAM, i));
        CHECK(ct_save_completion_probe(FRAM));
    }
    CHECK(ct_save_completion_mark(FRAM, CT_SAVE_COMPLETION_WRITES));
    FRAM[CT_SAVE_COMPLETION_OFFSET + CT_SAVE_COMPLETION_BANK_BYTES] ^= 1;
    CHECK(ct_save_completion_probe(FRAM));
    for (slot = 0; slot < CT_SAVE_SLOTS; slot++) {
        CHECK(ct_save_probe(FRAM, slot, &summary) && summary.generation == 2);
    }
    /* Migrate version1 banks at0/16384 before file2 overlaps the old bank. */
    erase_fixture();
    fill(&data, 0);
    CHECK(ct_save_write(FRAM, 0, &data, UINT32_MAX));
    FRAM[4] = 1;
    FRAM[6] = (uint8_t)CT_SAVE_LEGACY_PAYLOAD_BYTES;
    FRAM[7] = (uint8_t)(CT_SAVE_LEGACY_PAYLOAD_BYTES >> 8);
    rehash(FRAM);
    for (i = 0; i < CT_SAVE_HEADER_BYTES + CT_SAVE_PAYLOAD_BYTES; i++) {
        FRAM[16384 + i] = FRAM[i];
    }
    put32(FRAM + 16384 + 8, 2);
    put32(FRAM + 16384 + 16, ~2u);
    FRAM[16384 + CT_SAVE_HEADER_BYTES + 2] = 0x60;
    FRAM[16384 + CT_SAVE_HEADER_BYTES + 3] = 1;
    rehash(FRAM + 16384);
    CHECK(ct_save_probe(FRAM, 0, &summary) && summary.generation == 2 && summary.x == 352);
    CHECK(!ct_save_migrate_legacy(FRAM, CT_SAVE_WRITE_BYTES - 1));
    CHECK(ct_save_probe(FRAM, 0, &summary) && summary.generation == 2 && summary.x == 352);
    CHECK(ct_save_migrate_legacy(FRAM, CT_SAVE_WRITE_BYTES));
    CHECK(ct_save_probe(FRAM, 0, &summary) && summary.generation == 3 && summary.x == 352);
    CHECK(ct_save_write(FRAM, 1, &data, UINT32_MAX) && ct_save_write(FRAM, 1, &data, UINT32_MAX));
    CHECK(ct_save_probe(FRAM, 0, &summary) && summary.generation == 3 && summary.x == 352);
    /* Existing version2 files retain their original payload and load with
       absent vehicle records cleared; the next write upgrades atomically. */
    erase_fixture();
    fill(&data, 1);
    CHECK(ct_save_write(FRAM, 1, &data, UINT32_MAX));
    {
        volatile uint8_t *p = FRAM + CT_SAVE_SLOT_BYTES;
        p[4] = 2;
        p[6] = (uint8_t)CT_SAVE_LEGACY_PAYLOAD_BYTES;
        p[7] = (uint8_t)(CT_SAVE_LEGACY_PAYLOAD_BYTES >> 8);
        rehash(p);
        memset(vehicle_system, 0xa5, sizeof(vehicle_system));
        memset(explored, 0xa5, sizeof(explored));
        CHECK(ct_save_read(FRAM, 1, &data) && data.summary.scene == 497);
        for (i = 0; i < CT_SAVE_VEHICLE_BYTES; i++) {
            CHECK(!vehicle_system[i < 2 ? 0x27e + i : 0x290 + i - 2]);
        }
        for (i = 0; i < CT_SAVE_EXPLORED_BYTES; i++) {
            CHECK(!explored[i]);
        }
        CHECK(ct_save_write(FRAM, 1, &data, UINT32_MAX));
        CHECK(FRAM[CT_SAVE_SLOT_BYTES + CT_SAVE_BANK_BYTES + 4] == 4);
    }
    /* Version3 files keep their vehicle records and load with no area map
       quarters seen; the next write upgrades to version4. */
    erase_fixture();
    fill(&data, 1);
    CHECK(ct_save_write(FRAM, 1, &data, UINT32_MAX));
    {
        volatile uint8_t *p = FRAM + CT_SAVE_SLOT_BYTES;
        p[4] = 3;
        p[6] = (uint8_t)CT_SAVE_V3_PAYLOAD_BYTES;
        p[7] = (uint8_t)(CT_SAVE_V3_PAYLOAD_BYTES >> 8);
        rehash(p);
        memset(vehicle_system, 0, sizeof(vehicle_system));
        memset(explored, 0xa5, sizeof(explored));
        CHECK(ct_save_read(FRAM, 1, &data) && data.summary.scene == 497);
        for (i = 0; i < CT_SAVE_VEHICLE_BYTES; i++) {
            CHECK(vehicle_system[i < 2 ? 0x27e + i : 0x290 + i - 2] == (uint8_t)(i * 17 + 1));
        }
        for (i = 0; i < CT_SAVE_EXPLORED_BYTES; i++) {
            CHECK(!explored[i]);
        }
        CHECK(ct_save_write(FRAM, 1, &data, UINT32_MAX));
        CHECK(FRAM[CT_SAVE_SLOT_BYTES + CT_SAVE_BANK_BYTES + 4] == 4);
        p[4] = 3;
        rehash(p);
        CHECK(ct_save_probe(FRAM, 1, &summary) && summary.generation == 2);
    }
    CHECK(!test_area_map_quarters());
    erase_fixture();
    story[0] = 0x71;
    CHECK(!ct_save_read(FRAM, 0, &data) && story[0] == 0x71);
    CHECK(!ct_save_completion_probe(FRAM));
    {
        enum {
            COLLECTION = CT_SAVE_META_BYTES + CT_SAVE_GLOBAL_BYTES + CT_SAVE_NAME_BYTES + 0xF00
        };

        unsigned base = 2 * CT_SAVE_SLOT_BYTES;
        fill(&data, 2);
        CHECK(ct_save_write(FRAM, 2, &data, UINT32_MAX));
        memset(persistent + 0xF00, 0, 256);
        persistent[0xF5C] = 0x20;
        persistent[0xFF0] = 0xFF;
        CHECK(!ct_save_collection_mark(FRAM, 3, persistent + 0xF00, UINT32_MAX));
        CHECK(!ct_save_collection_mark(FRAM, 0, persistent + 0xF00, UINT32_MAX));
        for (i = 0; i < CT_SAVE_WRITE_BYTES; i++) {
            CHECK(!ct_save_collection_mark(FRAM, 2, persistent + 0xF00, i));
            CHECK(ct_save_probe(FRAM, 2, &summary) && summary.generation == 1 &&
                  summary.scene == 497);
        }
        CHECK(ct_save_collection_mark(FRAM, 2, persistent + 0xF00, CT_SAVE_WRITE_BYTES));
        CHECK(ct_save_probe(FRAM, 2, &summary) && summary.generation == 2 && summary.x == 296 &&
              summary.frames == 123456);
        for (i = 0; i < CT_SAVE_PAYLOAD_BYTES; i++) {
            uint8_t old = FRAM[base + CT_SAVE_HEADER_BYTES + i],
                    now = FRAM[base + CT_SAVE_BANK_BYTES + CT_SAVE_HEADER_BYTES + i];
            unsigned add = i == COLLECTION + 0x5C ? 0x20 : i == COLLECTION + 0xF0 ? 0xFF : 0;
            CHECK(now == (uint8_t)(old | add));
        }
        erase_fixture();
    }
    {
        WorldState *w = (WorldState *)world_test_events();
        EventVm *v = &w->events;
        uint32_t before = 2166136261u, after = 2166136261u;
        fill(&data, 0);
        memcpy(persistent + 0x600, ct_battle_bank_cc, 0x280);
        memset(persistent + 0x400, 0, 0x200);
        memset(persistent + 0x830, 0, 0x150);
        persistent[0x400] = 0xd0;
        persistent[0x500] = 3; /* Ordinary item. */
        persistent[0x401] = 0xd6;
        persistent[0x501] = 1; /* Source key-item flag. */
        persistent[0xc53] = 0x12;
        persistent[0xc54] = 0x34;
        persistent[0xc55] = 1;
        story[0] = 0xe0;
        story[0x1e0] = 0x47;
        story[0x1cf] = 0x80;
        persistent[0x980] = 6;
        persistent[0x981] = 4;
        persistent[0x982] = 5;
        persistent[0x990] = 0xff;
        persistent[0x991] = 0xff;
        persistent[0xE0A] = 4;
        persistent[0xE22] = 7;
        persistent[CT_DREAM_PROGRESS_OFFSET - CT_SAVE_SYSTEM_OFFSET] = 15;
        persistent[CT_DREAM_PROGRESS_OFFSET - CT_SAVE_SYSTEM_OFFSET + 1] = 7;
        persistent[0xF5D] = 0x10;
        for (i = 0; i < 7; i++) {
            uint8_t *sheet = persistent + 0x600 + i * 80;
            sheet[3] = 1;
            sheet[4] = 0;
            sheet[5] = (uint8_t)(200 + i);
            sheet[6] = 1;
            sheet[7] = 1;
            sheet[8] = 0;
            sheet[9] = (uint8_t)(40 + i);
            sheet[10] = 0;
            sheet[18] = 70;
            sheet[19] = 0x12;
            sheet[20] = 0x34;
            sheet[21] = 5;
            sheet[0x29] = (uint8_t)(i == 5 ? 0x44 : i == 4 ? 0x3d : 0x3c);
            sheet[0x27] = (uint8_t)(i == 0 ? 0x90 : 0x8f);
            sheet[0x28] = 0x70;
            sheet[0x2a] = 0xb0;
            persistent[0x830 + i] = 8;
            persistent[0x837 + i] = 255;
        }
        CHECK(event_items[0xd6].flags & 0x10);
        CHECK(ct_save_write(FRAM, 1, &data, UINT32_MAX));
        world_init(w);
        v->global[2] = 0x71;
        CHECK(!save_new_game_plus(w, 1) && v->global[2] == 0x71); /* No completion. */
        CHECK(ct_save_completion_mark(FRAM, UINT32_MAX));
        CHECK(!save_new_game_plus(w, 2) && v->global[2] == 0x71); /* Empty file. */
        FRAM[CT_SAVE_SLOT_BYTES] ^= 1;
        CHECK(!save_new_game_plus(w, 1) && v->global[2] == 0x71); /* Damaged donor. */
        FRAM[CT_SAVE_SLOT_BYTES] ^= 1;
        for (i = 0; i < CT_SAVE_FRAM_BYTES; i++) {
            before = (before ^ FRAM[i]) * 16777619u;
        }
        CHECK(save_new_game_plus(w, 1));
        for (i = 0; i < CT_SAVE_FRAM_BYTES; i++) {
            after = (after ^ FRAM[i]) * 16777619u;
        }
        CHECK(before == after); /* Starting NG+ cannot rewrite its donor. */
        CHECK(v->system[CT_DREAM_SERVICE_OFFSET] == 1 &&
              !v->system[CT_DREAM_SERVICE_OFFSET + 0x0A] &&
              !v->system[CT_DREAM_SERVICE_OFFSET + 0x22]);
        CHECK(!dream_gate_stage(v->system) && !v->system[CT_DREAM_PROGRESS_OFFSET + 1]);
        CHECK(v->global[CT_DREAM_PORTAL_OFFSET] == CT_DREAM_PORTAL_ALL);
        CHECK(v->system[0x2F5D] & 0x10); /* Ending discovery carries; quest clears reset. */
        CHECK(w->scene->id == 271 && !w->player.frame && !w->transitions);
        CHECK(v->global[0] == 0 && v->global[2] == 0 && v->global[0x54] == 0x80 &&
              v->global[0x61] == 1);
        CHECK(v->global[0x1e0] == 0x47 && v->global[0x1cf] == 0x10 && v->global[0x1ce] == 1);
        CHECK(v->system[0x2980] == 0 && v->system[0x2981] == 0x80 && v->system[0x2982] == 0x80);
        CHECK(!v->system[0x2990] && !v->system[0x2991]); /* Boot mode selector applies defaults. */
        CHECK(event_item_count(v, 0xd0) == 3 && !event_item_count(v, 0xd6));
        CHECK(event_item_count(v, 0x3c) == 5 &&
              !event_item_count(v, 0x3d)); /* Grandleon removed. */
        CHECK(event_item_count(v, 0x8f) == 6 && !event_item_count(v, 0x90) &&
              event_item_count(v, 0x70) == 7);
        CHECK(event_item_count(v, 0xb0) == 7 && !event_item_count(v, 0x44));
        CHECK(v->system[0x2c53] == 0x12 && v->system[0x2c54] == 0x34 && v->system[0x2c55] == 1);
        CHECK(!strcmp(v->names[0], "ABCDE") && !strcmp(v->names[6], "GHIJK"));
        for (i = 0; i < 7; i++) {
            const uint8_t *sheet = v->system + 0x2600 + i * 80;
            CHECK(sheet[18] == 70 && sheet[19] == 0x12 && sheet[20] == 0x34 && sheet[21] == 5);
            CHECK(ct_battle_u16(sheet + 3) == 456 + i && ct_battle_u16(sheet + 7) == 40 + i);
            CHECK(sheet[0x29] == (i == 5 ? 0x44 : ct_battle_pc_sheets[i][0x29]));
            CHECK(sheet[0x27] == ct_battle_pc_sheets[i][0x27] &&
                  sheet[0x28] == ct_battle_pc_sheets[i][0x28]);
            CHECK(sheet[0x2a] == ct_battle_pc_sheets[i][0x2a] && v->system[0x2830 + i] == 8 &&
                  v->system[0x2837 + i] == 255);
        }
        CHECK(save_active_slot() == 1);
        CHECK(ct_save_probe(FRAM, 1, &summary) && summary.generation == 1 &&
              summary.chapter == 0xe0);
    }
    return 0;
}
