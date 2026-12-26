#include "battle_items.h"
#include "battle_data.h"

uint32_t battle_items_test_count, battle_items_test_fail_line;
#define CHECK(c)                                        \
    do {                                                \
        ++battle_items_test_count;                      \
        if (!(c)) {                                     \
            if (!battle_items_test_fail_line)           \
                battle_items_test_fail_line = __LINE__; \
            return __LINE__;                            \
        }                                               \
    } while (0)

static void clear(void *p, unsigned n)
{
    unsigned i;
    for (i = 0; i < n; i++) {
        ((uint8_t *)p)[i] = 0;
    }
}

static void crono(CtBattleStats *s)
{
    clear(s, sizeof(*s));
    s->hp = 20;
    s->max_hp = 70;
    s->mp = 1;
    s->max_mp = 8;
}

static int test_cartridge_item_usability(void)
{
    static const uint8_t usable[] = {0xBD, 0xBE, 0xBF, 0xC0, 0xC1, 0xC2, 0xC3,
                                     0xC4, 0xC5, 0xC6, 0xC7, 0xCA, 0xCB, 0xCC};
    unsigned id, i;
    for (id = 0; id < 256; id++) {
        unsigned found = 0;
        for (i = 0; i < sizeof(usable); i++) {
            if (usable[i] == id) {
                found = 1;
            }
        }
        CHECK((unsigned)battle_item_usable((uint8_t)id) == found);
    }
    CHECK(!battle_item_usable(0xC8)); /* Shelter, field-only. */
    CHECK(!battle_item_usable(0xD6)); /* Marle's Pendant, key item. */
    return 0;
}

static int test_exact_hp_and_mp_restores(void)
{
    /* Original C1:DA37/DB5E are independently executed by
       tools/checks/test_battle_math_rom.py: Tonic -50, Ether -10, Elixir -70/-99,
       no RNG draws; cure masks C0/00/C2 or40/00/C2 for Revive. */
    CtBattleStats s;
    CtBattleRng rng = {ct_battle_rng, 37, 91};
    uint16_t shown;
    crono(&s);
    CHECK(battle_item_apply(0xBD, &s, &rng, &shown) == 1);
    CHECK(s.hp == 70 && s.mp == 1 && shown == 50);
    CHECK(rng.index == 37 && rng.crit_index == 91);
    CHECK(battle_item_apply(0xBD, &s, &rng, &shown) == 0);
    CHECK(s.hp == 70 && shown == 50);
    s.hp = 69;
    CHECK(battle_item_apply(0xBD, &s, &rng, &shown) == 1);
    CHECK(s.hp == 70 && shown == 50); /* Popup is not the clamped gain. */
    s.hp = 1;
    s.max_hp = 999;
    CHECK(battle_item_apply(0xBE, &s, &rng, &shown) == 1);
    CHECK(s.hp == 201 && shown == 200);
    CHECK(battle_item_apply(0xBF, &s, &rng, &shown) == 1);
    CHECK(s.hp == 701 && shown == 500); /* Full Tonic is 500, not an Elixir. */
    CHECK(battle_item_apply(0xC0, &s, &rng, &shown) == 1);
    CHECK(s.mp == 8 && shown == 10);
    s.max_mp = 99;
    s.mp = 0;
    CHECK(battle_item_apply(0xC1, &s, &rng, &shown) == 1 && s.mp == 30 && shown == 30);
    CHECK(battle_item_apply(0xC2, &s, &rng, &shown) == 1 && s.mp == 90 && shown == 60);
    CHECK(rng.index == 37 && rng.crit_index == 91);
    return 0;
}

static int test_full_restores_and_all_party_item(void)
{
    CtBattleStats s;
    CtBattleRng rng = {ct_battle_rng, 255, 99};
    uint16_t shown;
    crono(&s);
    s.max_mp = 99;
    CHECK(battle_item_apply(0xC3, &s, &rng, &shown) == 1);
    CHECK(s.hp == 70 && s.mp == 99 && shown == 70);
    s.hp = 1;
    s.mp = 1;
    CHECK(battle_item_apply(0xC4, &s, &rng, &shown) == 1);
    CHECK(s.hp == 1 && s.mp == 99 && shown == 99);
    s.mp = 1;
    CHECK(battle_item_apply(0xC5, &s, &rng, &shown) == 1);
    CHECK(s.hp == 70 && s.mp == 99 && shown == 70);
    s.hp = 1;
    s.max_hp = 999;
    CHECK(battle_item_apply(0xCA, &s, &rng, &shown) == 1);
    CHECK(s.hp == 201 && s.mp == 99 && shown == 200);
    CHECK(rng.index == 255 && rng.crit_index == 99);
    return 0;
}

static int test_cure_and_revive_masks(void)
{
    CtBattleStats s;
    CtBattleRng rng = {ct_battle_rng, 17, 99};
    uint16_t shown;
    crono(&s);
    s.status = 0x7F;
    s.ailments = 255;
    s.status2 = 255;
    s.buff20 = 255;
    s.buff21 = 255;
    s.buff25 = 255;
    s.buff26 = 255;
    CHECK(battle_item_apply(0xC6, &s, &rng, &shown) == 1);
    CHECK(s.status == 0x40 && s.ailments == 0 && s.status2 == 0xC2 && shown == 0);
    CHECK(s.buff20 == 255 && s.buff21 == 255 && s.buff25 == 255 && s.buff26 == 255);
    CHECK(s.hp == 20 && s.mp == 1);
    s.hp = 0;
    s.status = 0xFF;
    s.ailments = 255;
    s.status2 = 255;
    CHECK(battle_item_apply(0xC6, &s, &rng, &shown) == 0);
    CHECK(s.hp == 0 && s.status == 0xFF && s.ailments == 255);
    CHECK(battle_item_apply(0xC7, &s, &rng, &shown) == 1);
    CHECK(s.hp == 50 && s.status == 0x40 && s.ailments == 0 && s.status2 == 0xC2 && shown == 50);
    CHECK(s.mp == 1 && rng.index == 17 && rng.crit_index == 99);
    CHECK(battle_item_apply(0xC7, &s, &rng, &shown) == 0);
    CHECK(s.hp == 50);
    s.hp = 0;
    s.status = 128;
    s.max_hp = 30;
    CHECK(battle_item_apply(0xC7, &s, &rng, &shown) == 1);
    CHECK(s.hp == 30 && !(s.status & 128) && shown == 50);
    return 0;
}

static int test_party_targets_and_no_enemy_targets(void)
{
    CtBattleStats s[11];
    unsigned i;
    for (i = 0; i < 11; i++) {
        crono(s + i);
    }
    for (i = 3; i < 11; i++) {
        s[i].is_enemy = 1;
    }
    CHECK(battle_item_target_mask(0xBD, s, 0x7FF, 0) == 1);
    CHECK(battle_item_target_mask(0xBD, s, 0x7FF, 2) == 4);
    CHECK(!battle_item_target_mask(0xBD, s, 0x7FF, 3));
    CHECK(battle_item_target_mask(0xC5, s, 0x7FF, 0) == 7);
    CHECK(battle_item_target_mask(0xCA, s, 0x7FF, 2) == 7);
    s[1].hp = 0;
    s[1].status = 128;
    CHECK(battle_item_target_mask(0xC5, s, 0x7FF, 0) == 5);
    CHECK(!battle_item_target_mask(0xBD, s, 0x7FF, 1));
    CHECK(battle_item_target_mask(0xC7, s, 0x7FF, 1) == 2);
    CHECK(!battle_item_target_mask(0xC7, s, 0x7FF, 0));
    CHECK(!battle_item_target_mask(0xC7, s, 5, 1));
    CHECK(!battle_item_target_mask(0xC8, s, 0x7FF, 0));
    CHECK(!battle_item_target_mask(0xD6, s, 0x7FF, 0));
    return 0;
}

static int test_unsupported_and_dead_resource_guards(void)
{
    CtBattleStats s;
    CtBattleRng rng = {ct_battle_rng, 17, 99};
    uint16_t shown;
    crono(&s);
    s.hp = 0;
    s.status = 128;
    CHECK(!battle_item_apply(0xBD, &s, &rng, &shown));
    CHECK(!battle_item_apply(0xC3, &s, &rng, &shown));
    CHECK(s.hp == 0 && s.mp == 1 && s.status == 128);
    crono(&s);
    CHECK(battle_item_apply(0xCB, &s, &rng, &shown) == 1);
    CHECK(battle_item_apply(0xCC, &s, &rng, &shown) == 1);
    CHECK(s.buff21 == 0x44 && s.hp == 20 && s.mp == 1);
    CHECK(!battle_item_apply(0xC8, &s, &rng, &shown));
    CHECK(!battle_item_apply(0xD6, &s, &rng, &shown));
    s.is_enemy = 1;
    CHECK(!battle_item_apply(0xBD, &s, &rng, &shown));
    CHECK(s.hp == 20 && rng.index == 17 && rng.crit_index == 99);
    return 0;
}

uint32_t battle_items_run_tests(void)
{
    uint32_t failed = 0;
    battle_items_test_count = battle_items_test_fail_line = 0;
    failed += test_cartridge_item_usability() != 0;
    failed += test_exact_hp_and_mp_restores() != 0;
    failed += test_full_restores_and_all_party_item() != 0;
    failed += test_cure_and_revive_masks() != 0;
    failed += test_party_targets_and_no_enemy_targets() != 0;
    failed += test_unsupported_and_dead_resource_guards() != 0;
    return failed;
}
