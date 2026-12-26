#include "platform.h"
#include <string.h>
#include "dream_progress.h"
#include "dream_routes.h"
#include "sanctum.h"

extern uint32_t dream_test_count;
extern uint32_t dream_test_fail_line;
unsigned sanctum_tests(void);

enum { MAX_ACTORS = 64, BEATEN = 5, ACTOR_STATES = 0x1100, ACTOR_CADENCES = 0x1000 };

#define CHECK(condition)                     \
    do {                                     \
        ++dream_test_count;                  \
        if (!(condition)) {                  \
            dream_test_fail_line = __LINE__; \
            return 1;                        \
        }                                    \
    } while (0)

static EventVm vm;
static CtBattleStats stats;

static unsigned item_records(void)
{
    static const uint8_t expected[][2] = {{0x59, 36}, {0x2C, 35}, {0xFD, 92}, {0xFE, 83}};

    for (unsigned index = 1; index < ct_sanctum_item_count; ++index) {
        CHECK(ct_sanctum_items[index - 1].item < ct_sanctum_items[index].item);
    }
    for (unsigned index = 0; index < sizeof expected / sizeof *expected; ++index) {
        const CtSanctumItem *item = sanctum_item(expected[index][0]);
        CHECK(item && item->common.defence == expected[index][1]);
    }
    CHECK(!sanctum_item(0) && !sanctum_item(0x01) && !sanctum_item(0xFF));
    CHECK(sanctum_native_item(0x2019) == 0x59 && sanctum_native_item(0x5019) == 0xE8);
    CHECK(!sanctum_native_item(0x0001));
    CHECK(sanctum_weapon_look(0x01) == 0x01);
    return 0;
}

static unsigned equipment_effects(void)
{
    memset(&stats, 0, sizeof stats);
    stats.power = 97;
    stats.equipment[0] = 0x59;
    stats.equipment[1] = 0xFD;
    for (unsigned element = 0; element < 4; ++element) {
        stats.resistance[element] = 4;
    }
    sanctum_equipment_stats(&stats);
    CHECK(stats.power == 99);
    CHECK(stats.resistance[0] == 8 && stats.resistance[3] == 8);
    CHECK(sanctum_equipment_defence(&stats) == 36 + 92);
    return 0;
}

static unsigned saved_bits(void)
{
    const uint8_t *last = vm.system + CT_SANCTUM_CHEST_OFFSET + CT_SANCTUM_SAVED_BYTES;

    CHECK(sanctum_chest_byte(vm.system, CT_SANCTUM_FIRST_CHEST) ==
          vm.system + CT_SANCTUM_CHEST_OFFSET);
    CHECK(sanctum_chest_byte(vm.system, CT_SANCTUM_FIRST_CHEST + CT_SANCTUM_CHESTS - 1) ==
          vm.system + CT_SANCTUM_ENCOUNTER_OFFSET - 1);
    /* The Vortex's chests take the bytes after the fights and touch nothing before them. */
    CHECK(sanctum_chest_byte(vm.system, CT_VORTEX_FIRST_CHEST) ==
          vm.system + CT_SANCTUM_ENCOUNTER_OFFSET + CT_SANCTUM_ENCOUNTER_BYTES);
    CHECK(sanctum_chest_byte(vm.system, CT_VORTEX_FIRST_CHEST + CT_VORTEX_CHESTS - 1) == last - 1);
    CHECK(ct_sanctum_first_vortex_encounter <= CT_SANCTUM_ENCOUNTER_BYTES * 8);
    CHECK(ct_sanctum_encounter_count - ct_sanctum_first_vortex_encounter <=
          CT_VORTEX_ENCOUNTER_BYTES * 8);
    CHECK(last <= vm.system + CT_DREAM_PROGRESS_OFFSET);
    return 0;
}

static unsigned shops(void)
{
    CHECK(!sanctum_shop(CT_SANCTUM_FIRST_SHOP - 1));
    CHECK(!sanctum_shop(CT_SANCTUM_FIRST_SHOP + CT_SANCTUM_SHOPS));
    for (unsigned index = 0; index < CT_SANCTUM_SHOPS; ++index) {
        CHECK(sanctum_shop(CT_SANCTUM_FIRST_SHOP + index)->count);
    }
    return 0;
}

/* A won fight leaves its enemies beaten, hidden and paused. */
static void beat(const CtSanctumEncounter *encounter)
{
    for (unsigned index = 0; index < CT_SANCTUM_ENCOUNTER_ACTORS && encounter->actors[index];
         ++index) {
        unsigned actor = encounter->actors[index];
        vm.system[ACTOR_STATES + actor * 2] = BEATEN;
        vm.system[ACTOR_CADENCES + actor * 2] = 0x80;
        vm.actors[actor].visible = 0;
    }
}

static unsigned cleared_fights(void)
{
    for (unsigned index = 0; index < ct_sanctum_encounter_count; ++index) {
        const CtSanctumEncounter *encounter = ct_sanctum_encounters + index;
        unsigned pc, mask;
        const uint8_t *saved;

        CHECK(!index || index == ct_sanctum_first_vortex_encounter ||
              encounter[-1].scene <= encounter->scene);
        CHECK(encounter->actors[0] && encounter->actors[0] < MAX_ACTORS);
        memset(vm.system + CT_SANCTUM_CHEST_OFFSET, 0, CT_SANCTUM_SAVED_BYTES);
        memset(vm.system + CT_VORTEX_ENCOUNTER_OFFSET, 0, CT_VORTEX_ENCOUNTER_BYTES);
        memset(vm.system + ACTOR_CADENCES, 0, 0x200);
        vm.scene = encounter->scene;
        vm.program = dream_event_program(encounter->scene);
        CHECK(vm.program);
        pc = vm.program->functions[encounter->battle_object * 16 + encounter->battle_function];
        vm.actors[encounter->actors[0]].visible = 1;
        sanctum_battle_finished(&vm, encounter->battle_object, pc);
        CHECK(!sanctum_fight_cleared(&vm, encounter->object, encounter->function));
        beat(encounter);
        sanctum_battle_finished(&vm, encounter->battle_object, pc);
        CHECK(sanctum_fight_cleared(&vm, encounter->object, encounter->function));
        saved = sanctum_encounter_byte(vm.system, index, &mask);
        CHECK(*saved == mask);
    }
    vm.scene = 1;
    CHECK(!sanctum_fight_cleared(&vm, 8, 3) && !sanctum_enemy_cleared(&vm, 8));
    return 0;
}

unsigned sanctum_tests(void)
{
    return item_records() || equipment_effects() || saved_bits() || shops() || cleared_fights();
}
