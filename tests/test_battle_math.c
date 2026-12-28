#include "battle_math.h"
#include "battle_data.h"
#include "battle_stats.h"

uint32_t battle_math_test_count, battle_math_test_fail_line;
#define CHECK(c)                                       \
    do {                                               \
        ++battle_math_test_count;                      \
        if (!(c)) {                                    \
            if (!battle_math_test_fail_line)           \
                battle_math_test_fail_line = __LINE__; \
            return __LINE__;                           \
        }                                              \
    } while (0)

static void clear(void *p, unsigned n)
{
    unsigned i;
    for (i = 0; i < n; ++i) {
        ((uint8_t *)p)[i] = 0;
    }
}

static void fixture_stats(CtBattleStats *crono, CtBattleStats *imp)
{
    /* Unmodified original-controller oracle capture canyon-battle-32184:
       WRAM5E2D/5FAD, derived by original FD/AE52,B438 and C1/FC00. */
    clear(crono, sizeof(*crono));
    clear(imp, sizeof(*imp));
    crono->hp = crono->max_hp = 70;
    crono->mp = crono->max_mp = 8;
    crono->level = 1;
    crono->power = 5;
    crono->vigor = 8;
    crono->speed = 13;
    crono->magic = 5;
    crono->hit = 8;
    crono->evade = 8;
    crono->magic_defence = 2;
    crono->defence = 16;
    crono->weapon = 3;
    crono->critical_rate = 10;
    imp->hp = imp->max_hp = 13;
    imp->level = 1;
    imp->vigor = 10;
    imp->speed = 8;
    imp->magic = 1;
    imp->hit = 8;
    imp->evade = 6;
    imp->magic_defence = 50;
    imp->attack = 4;
    imp->defence = 127;
    imp->is_enemy = 1;
}

static void original_effect(CtBattleEffect *e, const uint8_t *header, unsigned crit)
{
    unsigned i;
    clear(e, sizeof(*e));
    for (i = 0; i < 12; ++i) {
        e->header[i] = header[i];
    }
    e->critical_multiplier = (uint8_t)crit;
}

static int test_original_first_encounter(void)
{
    /* Leaf fixtures independently executed by tools/checks/test_battle_math_rom.py:
       DC64 -> E0F5/E575 -> E65F -> DCAD -> ED89. */
    static const uint8_t seed[6] = {0, 1, 2, 7, 9, 255}, crit[6] = {0, 1, 2, 9, 1, 255};
    static const uint8_t crono_damage[6] = {16, 32, 16, 32, 32, 17};
    static const uint8_t imp_damage[6] = {4, 4, 4, 4, 4, 5};
    static const uint8_t main_end[6] = {2, 3, 4, 9, 11, 1};
    CtBattleStats crono, imp;
    CtBattleEffect effect;
    CtBattleRng rng = {ct_battle_rng, 0, 0};
    CtBattleHit result;
    unsigned i;
    fixture_stats(&crono, &imp);
    original_effect(&effect, ct_battle_pc_attacks[0x3A], 2);
    for (i = 0; i < 6; ++i) {
        rng.index = seed[i];
        rng.crit_index = crit[i];
        CHECK(battle_math_resolve(&crono, &imp, &effect, &rng, &result));
        CHECK(!result.missed && !result.unsupported);
        CHECK(result.base == 33 && result.defence == 127);
        CHECK(result.damage == crono_damage[i]);
        CHECK(rng.index == main_end[i] && rng.crit_index == (uint8_t)(crit[i] + 1));
    }
    original_effect(&effect, ct_battle_enemy_attacks[0], 0);
    for (i = 0; i < 6; ++i) {
        rng.index = seed[i];
        rng.crit_index = crit[i];
        CHECK(battle_math_resolve(&imp, &crono, &effect, &rng, &result));
        CHECK(!result.missed && !result.unsupported && !result.critical);
        CHECK(result.base == 5 && result.defence == 16);
        CHECK(result.damage == imp_damage[i]);
        CHECK(rng.index == main_end[i] && rng.crit_index == crit[i]);
    }
    return 0;
}

static int test_original_formula_fixtures(void)
{
    static const uint16_t f[][9] = {/* type,power,stat,weapon,level,seed,base,bonus,cursor */
                                    {1, 8, 5, 3, 1, 0, 33, 1, 1},
                                    {1, 8, 6, 3, 2, 7, 38, 1, 8},
                                    {2, 6, 8, 5, 1, 2, 34, 1, 3},
                                    {3, 10, 8, 0, 1, 3, 72, 0, 4},
                                    {4, 12, 2, 0, 1, 4, 2, 0, 5},
                                    {5, 9, 20, 0, 10, 5, 153, 1, 6},
                                    {1, 255, 99, 255, 99, 31, 34892, 14, 32}};
    CtBattleStats a, t;
    CtBattleEffect e;
    CtBattleRng rng = {ct_battle_rng, 0, 0};
    CtBattleHit out;
    unsigned i;
    for (i = 0; i < sizeof(f) / sizeof(f[0]); ++i) {
        clear(&a, sizeof(a));
        clear(&t, sizeof(t));
        clear(&e, sizeof(e));
        a.level = (uint8_t)f[i][4];
        a.power = a.hit = a.magic = a.attack = (uint8_t)f[i][2];
        a.weapon = (uint8_t)f[i][3];
        t.hp = 65535;
        t.level = a.level;
        e.header[0] = 3;
        e.header[3] = 0x3A;
        e.header[4] = 0x3B;
        e.header[5] = (uint8_t)f[i][0];
        e.header[6] = 0;
        e.header[7] = 0x20;
        e.header[9] = (uint8_t)f[i][1];
        rng.index = (uint8_t)f[i][5];
        CHECK(battle_math_resolve(&a, &t, &e, &rng, &out));
        CHECK(out.base == f[i][6] && out.bonus == f[i][7] && rng.index == f[i][8]);
    }
    return 0;
}

static int test_hit_miss_and_rng_contract(void)
{
    CtBattleStats a, t;
    CtBattleEffect e;
    CtBattleRng rng = {ct_battle_rng, 0, 0};
    CtBattleHit out;
    fixture_stats(&a, &t);
    original_effect(&e, ct_battle_pc_attacks[0x3A], 2);
    a.hit = 2;
    t.evade = 8;
    CHECK(battle_math_resolve(&a, &t, &e, &rng, &out));
    CHECK(out.missed && !out.damage && out.hit_percent == 25 && out.hit_roll == 77);
    CHECK(rng.index == 1 && rng.crit_index == 0); /* miss skips bonus and crit */
    rng.index = 1;
    CHECK(battle_math_resolve(&a, &t, &e, &rng, &out));
    CHECK(!out.missed && out.hit_roll == 2 && rng.index == 3 && rng.crit_index == 1);
    rng.index = 0;
    rng.crit_index = 0;
    e.header[5] = 7;
    CHECK(!battle_math_resolve(&a, &t, &e, &rng, &out));
    CHECK(out.unsupported && rng.index == 0 && rng.crit_index == 0);
    CHECK(battle_math_random(&rng, 1, 0) == 0 && rng.index == 1);
    CHECK(battle_math_random(&rng, 0, 0) == 0 && rng.index == 1);
    CHECK(battle_math_random(&rng, 9, 9) == 9 && rng.index == 1);
    CHECK(battle_math_random(&rng, 255, 0) == ct_battle_rng[1] && rng.index == 1);
    CHECK(battle_math_random(&rng, 12, 255) == 12 && rng.index == 1);
    CHECK(battle_math_enemy_bonus(4) == 0 && battle_math_enemy_bonus(255) == 51);
    /* The source's cannot-miss magic header has unused00/00 stat selectors;
       D306 skips their fetch, so they are not an unsupported selector. */
    original_effect(&e, ct_battle_pc_attacks[2], 0);
    a.level = t.level = 1;
    a.magic = 8;
    t.hp = 100;
    t.magic_defence = 50;
    rng.index = rng.crit_index = 0;
    CHECK(battle_math_resolve(&a, &t, &e, &rng, &out));
    CHECK(out.base == 72 && out.defence == 125 && out.damage == 36);
    CHECK(rng.index == 1 && rng.crit_index == 0);
    return 0;
}

static int test_atb_stagger_and_turn_latch(void)
{
    CtBattleAtb timer[3] = {{72, 0, 0, 0}, {102, 0, 0, 0}, {102, 0, 0, 0}};
    CtBattleStats a, t;
    unsigned i;
    fixture_stats(&a, &t);
    CHECK(battle_math_reload(13, 4, &ct_battle_reload[0][0]) == 72);
    CHECK(battle_math_reload(8, 4, &ct_battle_reload[0][0]) == 102);
    CHECK(battle_math_reload(255, 4, &ct_battle_reload[0][0]) == 54);
    CHECK(battle_math_reload(0, 4, &ct_battle_reload[0][0]) == 144);
    battle_math_atb_initial(timer, 7, 3);
    CHECK(timer[0].remaining == 1 && timer[1].remaining == 31 && timer[2].remaining == 31);
    CHECK(battle_math_atb_tick(timer, &a));
    CHECK(timer[0].phase == CT_ATB_READY && timer[0].remaining == 0);
    CHECK(!battle_math_atb_tick(timer, &a));
    CHECK(battle_math_atb_commit(timer));
    CHECK(!battle_math_atb_commit(timer));
    for (i = 0; i < 80; ++i) {
        CHECK(!battle_math_atb_tick(timer, &a));
    }
    CHECK(timer[0].remaining == 0 && timer[0].phase == CT_ATB_COMMITTED);
    battle_math_atb_finish(timer, &a);
    CHECK(timer[0].remaining == 72 && timer[0].phase == CT_ATB_CHARGING);
    for (i = 0; i < 71; ++i) {
        CHECK(!battle_math_atb_tick(timer, &a));
    }
    CHECK(battle_math_atb_tick(timer, &a));
    a.buff20 = 0x80;
    CHECK(battle_math_reload_status(73, &a) == 36);
    a.ailments = 0x20;
    CHECK(battle_math_reload_status(73, &a) == 72);
    a.buff20 = 0;
    CHECK(battle_math_reload_status(200, &a) == 255);
    a.ailments = 2;
    battle_math_atb_finish(timer, &a);
    CHECK(!battle_math_atb_tick(timer, &a) && timer[0].remaining == 72);
    timer[0].reload = 72;
    timer[1].reload = 54;
    timer[2].reload = 102;
    battle_math_atb_initial(timer, 7, 3);
    CHECK(timer[0].remaining == 19 && timer[1].remaining == 1 && timer[2].remaining == 49);
    return 0;
}

static int test_original_gato_song(void)
{
    /* Original CC:707A action10 ->CC:7B89. Source E42F/default0 and
       DCAD independently execute in tools/checks/test_gato_song_rom.py;
       untouched SNES replay records Marle65->64 with no new status. */
    static const uint8_t seeds[] = {0, 1, 2, 7, 9, 255};
    static const uint8_t variants[][4] = {
        {5, 0, 1, 1}, {99, 0, 27, 1}, {99, 1, 22, 2}, {99, 255, 12, 0}};
    CtBattleStats gato, target;
    CtBattleEffect effect;
    CtBattleRng rng = {ct_battle_rng, 0, 0};
    CtBattleHit result;
    unsigned i;
    clear(&gato, sizeof(gato));
    clear(&target, sizeof(target));
    gato.is_enemy = 1;
    gato.level = target.level = 1;
    gato.attack = 8;
    gato.magic = 1;
    target.hp = target.max_hp = 65;
    original_effect(&effect, ct_battle_bank_cc + 0x7B89, 0);
    for (i = 0; i < sizeof(seeds); i++) {
        rng.index = seeds[i];
        rng.crit_index = 19;
        target.ailments = 6;
        CHECK(battle_math_resolve(&gato, &target, &effect, &rng, &result));
        CHECK(!result.unsupported && !result.missed && !result.critical);
        CHECK(!result.base && !result.bonus && result.damage == 1);
        CHECK(rng.index == (uint8_t)(seeds[i] + 1) && rng.crit_index == 19);
        CHECK(result.woke == 6 && !target.ailments && !target.status);
    }
    /* The bounded zero-power formula retains its genuine bonus behavior;
       it does not substitute a hardcoded one-damage Gato exception. */
    for (i = 0; i < sizeof(variants) / sizeof(variants[0]); i++) {
        gato.power = variants[i][0];
        rng.index = variants[i][1];
        CHECK(battle_math_resolve(&gato, &target, &effect, &rng, &result));
        CHECK(!result.base && result.bonus == variants[i][2] && result.damage == variants[i][2]);
        CHECK(rng.index == variants[i][3]);
    }
    effect.header[9] = 1;
    rng.index = 7;
    CHECK(!battle_math_resolve(&gato, &target, &effect, &rng, &result));
    CHECK(result.unsupported && rng.index == 7);
    return 0;
}

static int test_cathedral_source_effect_families(void)
{
    CtBattleStats a, t;
    CtBattleEffect e;
    CtBattleHit hit;
    CtBattleRng rng = {ct_battle_rng, 0, 0};
    unsigned i;
    clear(&a, sizeof(a));
    clear(&t, sizeof(t));
    clear(&e, sizeof(e));
    a.magic = 7;
    t.hp = 5;
    t.max_hp = 70;
    t.max_mp = 10;
    e.header[0] = 0;
    e.header[1] = 10;
    e.header[2] = 128;
    /* Original DA37 executes in tools/checks/test_battle_math_rom.py: 70+2. */
    CHECK(battle_math_resolve(&a, &t, &e, &rng, &hit));
    CHECK(hit.healing && hit.damage == 72 && rng.index == 1 && t.hp == 5);
    e.header[1] = 15;
    rng.index = 0;
    CHECK(battle_math_resolve(&a, &t, &e, &rng, &hit));
    CHECK(hit.healing && hit.damage == 70 && rng.index == 0);
    e.header[0] = 2;
    e.header[1] = 1;
    e.header[2] = 0x20;
    e.action_flags = 0x20;
    CHECK(battle_math_resolve(&a, &t, &e, &rng, &hit));
    CHECK(t.ailments == 0x20 && hit.status_changed && !hit.damage && !rng.index);
    t.ailments = 0;
    t.immunity[1] = 0x20;
    CHECK(battle_math_resolve(&a, &t, &e, &rng, &hit));
    CHECK(!t.ailments && !hit.status_changed);
    /* Source poison repeats; Stop expires after ten 60-visit periods. */
    t.immunity[1] = 0;
    t.max_hp = 100;
    t.vigor = 0;
    {
        unsigned regen = 0;
        CHECK(battle_status_inflict(&t, 1, 0x40));
        for (i = 0; i < 149; i++) {
            CHECK(!battle_status_tick(&t, &regen));
        }
        CHECK(battle_status_tick(&t, &regen) == 12 && (t.ailments & 0x40));
        t.ailments = 0;
        CHECK(battle_status_inflict(&t, 1, 0x80));
        for (i = 0; i < 599; i++) {
            CHECK(!battle_status_tick(&t, &regen));
        }
        CHECK(t.ailments & 0x80);
        CHECK(!battle_status_tick(&t, &regen) && !(t.ailments & 0x80));
        CHECK(!regen);
    }
    /* C1:8AC0: HP Down takes 1 HP every 30 visits, 15 with Haste, 60 with Slow, and never ends. */
    {
        static const struct {
            uint8_t ailments, buff20, buff25;
            unsigned period;
        } speeds[] = {
            {0, 0, 0, 30},    {0, 0x80, 0, 15},    {0, 0, 0x80, 15},
            {0x20, 0, 0, 60}, {0x20, 0, 0x80, 60},
        };

        unsigned n, k;

        for (n = 0; n < sizeof(speeds) / sizeof(speeds[0]); ++n) {
            CtBattleStats lt;

            clear(&lt, sizeof(lt));
            lt.hp = lt.max_hp = 100;
            CHECK(battle_status_inflict(&lt, 1, 0x10));
            for (i = 0; i < 29; i++) {
                CHECK(!battle_status_leak(&lt));
            }
            lt.ailments |= speeds[n].ailments;
            lt.buff20 = speeds[n].buff20;
            lt.buff25 = speeds[n].buff25;
            CHECK(battle_status_leak(&lt) == 1);
            for (k = 0; k < 12; k++) {
                for (i = 1; i < speeds[n].period; i++) {
                    CHECK(!battle_status_leak(&lt));
                }
                CHECK(battle_status_leak(&lt) == 1);
            }
            lt.ailments = 0;
            for (i = 0; i < 70; i++) {
                CHECK(!battle_status_leak(&lt));
            }
        }
    }
    /* The battle host queues each 25-visit MP-regen expiry, while an
       undispatched expiry holds its timer and count. */
    {
        unsigned regen = 0;
        clear(&t, sizeof(t));
        t.hp = t.max_hp = 100;
        t.buff26 = 0x20;
        for (i = 0; i < 24; i++) {
            regen = 0;
            CHECK(!battle_status_tick_deferred(&t, &regen, 0) && !regen);
        }
        regen = 0;
        CHECK(!battle_status_tick_deferred(&t, &regen, 0) && regen == 1 && t.status_count[6] == 10);
        for (i = 0; i < 30; i++) {
            regen = 0;
            CHECK(!battle_status_tick_deferred(&t, &regen, 2) && !regen && t.status_timer[6] == 0);
        }
    }
    /* C1/8B2C chooses the next MP-regen period when its handler runs. */
    {
        CtBattleStats rt;
        unsigned regen = 0;
        clear(&rt, sizeof(rt));
        rt.hp = rt.max_hp = 100;
        rt.buff26 = 0x20;
        battle_status_rearm_regen(&rt);
        CHECK(rt.regen_period == 25);
        rt.buff25 = 0x80;
        battle_status_rearm_regen(&rt);
        CHECK(rt.regen_period == 12);
        for (i = 0; i < 11; i++) {
            regen = 0;
            CHECK(!battle_status_tick_deferred(&rt, &regen, 0) && !regen);
        }
        regen = 0;
        CHECK(!battle_status_tick_deferred(&rt, &regen, 0) && regen == 1);
        rt.ailments = 0x20;
        battle_status_rearm_regen(&rt);
        CHECK(rt.regen_period == 50);
        rt.buff25 = 0;
        rt.ailments = 0;
        for (i = 0; i < 49; i++) {
            regen = 0;
            CHECK(!battle_status_tick_deferred(&rt, &regen, 0) && !regen);
        }
        regen = 0;
        CHECK(!battle_status_tick_deferred(&rt, &regen, 0) && regen == 1);
        rt.ailments = 0x20;
        battle_status_rearm_regen(&rt);
        CHECK(rt.regen_period == 50);
    }
    /* Source elemental leaf EF39 fixture: Ice base36, resistance5 ->28;
       zero nullifies and bit7 changes the staged damage to a restore. */
    a.level = 1;
    a.magic = 8;
    t.hp = 100;
    t.level = 1;
    t.magic_defence = 50;
    original_effect(&e, ct_battle_pc_attacks[2], 0);
    e.extra_effect = 7;
    e.extra_routine = 10;
    e.element = 0x10;
    t.resistance[3] = 5;
    rng.index = 0;
    CHECK(battle_math_resolve(&a, &t, &e, &rng, &hit) && hit.damage == 28 && !hit.healing);
    t.resistance[3] = 0;
    rng.index = 0;
    CHECK(battle_math_resolve(&a, &t, &e, &rng, &hit) && !hit.damage);
    t.resistance[3] = 0x84;
    rng.index = 0;
    CHECK(battle_math_resolve(&a, &t, &e, &rng, &hit) && hit.damage == 36 && hit.healing);
    return 0;
}

static int test_original_cathedral_damage_and_drain(void)
{
    static const uint8_t f[][6] = {
        {30, 5, 0, 1, 32, 3},   {30, 5, 9, 1, 0, 12},   {30, 5, 255, 1, 32, 2},
        {72, 6, 0, 10, 0, 2},   {72, 6, 9, 9, 0, 11},   {72, 6, 255, 9, 0, 1},
        {144, 14, 0, 51, 0, 1}, {144, 14, 7, 49, 0, 8}, {144, 14, 255, 51, 0, 0},
        {144, 77, 0, 15, 0, 1}, {144, 77, 7, 13, 0, 8}, {144, 78, 0, 15, 0, 1},
        {144, 78, 7, 13, 0, 8}};
    CtBattleStats a, t;
    CtBattleEffect e;
    CtBattleHit hit;
    CtBattleRng rng = {ct_battle_rng, 0, 0};
    unsigned i;
    for (i = 0; i < sizeof(f) / sizeof(f[0]); i++) {
        battle_stats_enemy(f[i][0], &a);
        battle_stats_pc(ct_battle_pc_sheets[0], &t);
        CHECK(battle_stats_enemy_attack(f[i][0], 2, f[i][1], &e));
        rng.index = f[i][2];
        CHECK(battle_math_resolve(&a, &t, &e, &rng, &hit));
        CHECK(hit.damage == f[i][3] && t.ailments == f[i][4] && rng.index == f[i][5]);
    }
    battle_stats_enemy(80, &a);
    battle_stats_pc(ct_battle_pc_sheets[0], &t);
    CHECK(battle_stats_enemy_attack(80, 1, 1, &e) && e.header[0] == 5);
    rng.index = 0;
    CHECK(battle_math_resolve(&a, &t, &e, &rng, &hit));
    CHECK(hit.damage == 7 && hit.drain_hp == 7 && rng.index == 1 && t.hp == 70);
    rng.index = 1;
    t.hp = 4;
    CHECK(battle_math_resolve(&a, &t, &e, &rng, &hit));
    CHECK(hit.damage == 4 && hit.drain_hp == 4 && rng.index == 2);
    clear(&t, sizeof(t));
    t.hp = 70;
    t.max_hp = 70;
    t.ailments = 32;
    t.buff20 = 128;
    t.status_count[2] = 4;
    CHECK(battle_status_inflict(&t, 4, 4) && t.ailments == 32 && t.buff20 == 128);
    CHECK(battle_status_inflict(&t, 3, 64) && t.ailments == 32 && t.buff20 == 192);
    CHECK(battle_status_inflict(&t, 1, 32) && t.ailments == 32 && t.buff20 == 64 &&
          t.status_count[2] == 4);
    CHECK(battle_status_inflict(&t, 5, 32) && t.immunity[0] == 32);
    return 0;
}

static int test_source_expanded_formula_and_effects(void)
{
    static const uint16_t f[][7] = {/* curHP,maxHP,vigor,seed,base,bonus,source RNG end */
                                    {50, 800, 128, 0, 6857, 21, 1},
                                    {200, 200, 20, 0, 0, 0, 1},
                                    {1, 999, 99, 9, 7057, 0, 10},
                                    {998, 999, 99, 255, 7, 0, 0}};
    static const uint8_t status_seed[5] = {0, 5, 6, 3, 73}, status_mask[5] = {4, 128, 2, 64, 100};
    CtBattleStats a, t;
    CtBattleEffect e;
    CtBattleHit h;
    CtBattleRng rng = {ct_battle_rng, 0, 0};
    unsigned i;
    clear(&a, sizeof(a));
    clear(&t, sizeof(t));
    clear(&e, sizeof(e));
    t.hp = t.max_hp = 70;
    e.header[0] = 3;
    e.header[3] = 0x3A;
    e.header[4] = 0x3B;
    e.header[5] = 6;
    e.header[7] = 0x20;
    e.header[9] = 10;
    for (i = 0; i < 4; i++) {
        a.hp = f[i][0];
        a.max_hp = f[i][1];
        a.vigor = (uint8_t)f[i][2];
        rng.index = (uint8_t)f[i][3];
        CHECK(battle_math_resolve(&a, &t, &e, &rng, &h));
        CHECK(h.base == f[i][4] && h.bonus == f[i][5] && rng.index == (uint8_t)f[i][6]);
    }
    /* A zero-power default formula draws one variance byte, then invokes
       the exact extra leaf. Original leaves are executed separately in
       tools/checks/test_combat_expansion_rom.py, including the101-way status roll. */
    clear(&a, sizeof(a));
    e.header[5] = 0;
    e.header[9] = 0;
    e.extra_effect = 0x36;
    e.extra_routine = 6;
    for (i = 0; i < 5; i++) {
        clear(&t, sizeof(t));
        t.hp = t.max_hp = 70;
        rng.index = status_seed[i];
        CHECK(battle_math_resolve(&a, &t, &e, &rng, &h));
        CHECK(t.ailments == status_mask[i] && h.status_changed &&
              rng.index == (uint8_t)(status_seed[i] + 2));
    }
    clear(&t, sizeof(t));
    t.hp = t.max_hp = 70;
    t.buff21 = 4;
    e.extra_effect = 14;
    e.extra_routine = 9;
    e.extra_a = 50;
    rng.index = 0;
    CHECK(battle_math_resolve(&a, &t, &e, &rng, &h) && h.damage == 69 && rng.index == 2);
    CHECK(h.script_flags & CT_HIT_PROTECTION_OFF);
    t.buff21 = 0;
    e.extra_routine = 14;
    rng.index = 0;
    CHECK(battle_math_resolve(&a, &t, &e, &rng, &h) && h.damage == 35 && rng.index == 2);
    t.enemy_class = 128;
    rng.index = 0;
    CHECK(battle_math_resolve(&a, &t, &e, &rng, &h) && h.damage == 1 && rng.index == 1);
    /* C1:DD11: Protect and Magic Wall take a hit of 1 to nothing until an
       effect of routine 9 has landed in the battle; then they stop counting. */
    t.buff21 = 0x44;
    rng.index = 0;
    CHECK(battle_math_resolve(&a, &t, &e, &rng, &h) && !h.damage);
    CHECK(!(h.script_flags & CT_HIT_PROTECTION_OFF));
    e.protection_off = 1;
    rng.index = 0;
    CHECK(battle_math_resolve(&a, &t, &e, &rng, &h) && h.damage == 1);
    e.protection_off = 0;
    t.enemy_class = 0;
    t.buff21 = 0xFF;
    e.extra_routine = 15;
    e.extra_a = 0x21;
    e.extra_b = 0x44;
    rng.index = 0;
    CHECK(battle_math_resolve(&a, &t, &e, &rng, &h) && t.buff21 == 0xBB && h.status_changed &&
          rng.index == 1);
    t.buff21 = 0;
    t.immunity[1] = 0xFF;
    e.extra_a = 0x23;
    e.extra_b = 255;
    CHECK(battle_math_resolve(&a, &t, &e, &rng, &h) && !t.immunity[1]);
    e.extra_routine = 18;
    e.extra_a = 40;
    rng.index = 0;
    CHECK(battle_math_resolve(&a, &t, &e, &rng, &h) && h.lethal && t.hp == 70 && rng.index == 2);
    t.enemy_class = 128;
    rng.index = 0;
    CHECK(battle_math_resolve(&a, &t, &e, &rng, &h) && !h.lethal && h.missed && rng.index == 1);
    battle_stats_enemy(212, &a);
    battle_stats_enemy(207, &t);
    CHECK(battle_stats_enemy_attack(212, 2, 0x7F, &e));
    rng.index = 0;
    CHECK(battle_math_resolve(&a, &t, &e, &rng, &h) && h.lethal && !h.damage && !h.sacrifice &&
          t.hp == 200);
    e.extra_b = 0;
    rng.index = 0;
    CHECK(battle_math_resolve(&a, &t, &e, &rng, &h) && !h.lethal && h.sacrifice && t.hp == 200);
    return 0;
}

static int test_original_header_accuracy_and_sacrifice_heal(void)
{
    CtBattleStats a, t;
    CtBattleEffect e;
    CtBattleHit h;
    CtBattleRng rng = {ct_battle_rng, 0, 0};
    unsigned i;
    static const uint8_t seeds[4] = {0, 1, 9, 255}, ends[4] = {1, 3, 11, 0};
    static const uint16_t damage[4] = {0, 44, 43, 0};
    fixture_stats(&t, &a);
    battle_stats_enemy(84, &a);
    t.magic = 255; /* Same deliberately high target operand as the source fixture. */
    CHECK(battle_stats_enemy_attack(84, 2, 20, &e));
    CHECK(e.header[3] == 0x39 && e.header[4] == 0x39 && !(e.action_flags & 0x20));
    for (i = 0; i < 4; i++) {
        rng.index = seeds[i];
        CHECK(battle_math_resolve(&a, &t, &e, &rng, &h));
        CHECK(h.damage == damage[i] && h.missed == (damage[i] == 0) && rng.index == ends[i]);
    }
    e.header[3] = 0x7F;
    rng.index = 9;
    CHECK(!battle_math_resolve(&a, &t, &e, &rng, &h) && h.unsupported && rng.index == 9);
    clear(&e, sizeof(e));
    e.header[0] = 7;
    e.header[1] = 15;
    e.header[2] = 128;
    t.hp = 5;
    t.max_hp = 70;
    CHECK(battle_math_resolve(&a, &t, &e, &rng, &h));
    CHECK(h.healing && h.damage == 70 && h.sacrifice && t.hp == 5 && rng.index == 9);
    battle_stats_pc(ct_battle_bank_cc, &t);
    CHECK(battle_stat_read(&t, 0) == 0 && battle_stat_read(&t, 0x29) == ct_battle_bank_cc[0x29]);
    CHECK(battle_stat_read(&t, 3) == 70 && battle_stat_read(&t, 4) == 0 &&
          battle_stat_read(&t, 0x7F) == -1);
    return 0;
}

static int test_original_multi_hit_and_charm(void)
{
    CtBattleStats a, t;
    CtBattleEffect e;
    CtBattleHit h;
    CtBattleRng rng = {ct_battle_rng, 0, 0};
    unsigned i, k;
    clear(&a, sizeof(a));
    clear(&t, sizeof(t));
    a.hp = a.max_hp = 70;
    a.level = 1;
    a.power = 5;
    a.hit = 8;
    a.weapon = 3;
    t.hp = t.max_hp = 1000;
    t.level = 1;
    t.defence = 16;
    t.evade = 8;
    t.is_enemy = 1;
    for (k = 0; k < 2; k++) {
        CHECK(battle_stats_pc_tech((uint8_t)(k ? 48 : 7), &e));
        for (i = 0; i < 3; i++) {
            rng.index = (uint8_t)(i == 2 ? 9 : i);
            CHECK(battle_math_resolve(&a, &t, &e, &rng, &h));
            CHECK(h.damage == (k ? 138 : 112) &&
                  rng.index == (uint8_t)((i == 2 ? 9 : i) + (k ? 4 : 5)));
            CHECK(h.strikes == (k ? 3 : 4) && !h.strike_miss && !h.missed);
            CHECK(h.strike_damage[0] == (k ? 46 : 28) && t.hp == 1000);
        }
    }
    CHECK(battle_stats_pc_tech(45, &e));
    rng.index = 0;
    CHECK(battle_math_resolve(&a, &t, &e, &rng, &h) && h.missed && !h.charm && rng.index == 1);
    rng.index = 1;
    CHECK(battle_math_resolve(&a, &t, &e, &rng, &h) && !h.missed && h.charm == 2 && rng.index == 3);
    a.equipment[3] = 0xA5;
    rng.index = 0;
    CHECK(battle_math_resolve(&a, &t, &e, &rng, &h) && !h.missed && h.charm == 2 && rng.index == 2);
    for (i = 0; i < 117; i++) {
        for (k = 0; k < 3; k++) {
            if (battle_stats_tech_effect((uint8_t)i, k, &e)) {
                CHECK(battle_effect_supported(&e));
            }
        }
    }
    return 0;
}

static int test_original_enemy_high_effect_indices(void)
{
    static const uint8_t enemy[3] = {2, 188, 239}, tech[3] = {176, 185, 186}, seed[3] = {0, 1, 9};
    static const uint16_t damages[3][3] = {{226, 226, 224}, {197, 198, 197}, {573, 568, 566}};
    CtBattleStats a, t;
    CtBattleEffect e;
    CtBattleHit h;
    CtBattleRng rng = {ct_battle_rng, 0, 0};
    unsigned i, k;
    for (i = 0; i < 3; i++) {
        fixture_stats(&t, &a);
        battle_stats_enemy(enemy[i], &a);
        for (k = 0; k < 4; k++) {
            t.resistance[k] = (uint8_t)(k ? 4 : 5);
        }
        CHECK(battle_stats_enemy_attack(enemy[i], 2, tech[i], &e));
        CHECK(e.header[0] == 3 && ct_battle_tech_actions[tech[i]][4] >= 128);
        for (k = 0; k < 3; k++) {
            rng.index = seed[k];
            CHECK(battle_math_resolve(&a, &t, &e, &rng, &h));
            CHECK(h.damage == damages[i][k] && !h.missed && rng.index == (uint8_t)(seed[k] + 1));
        }
    }
    CHECK(battle_stats_enemy_attack(2, 2, 255, &e) && e.header[0] == 255);
    rng.index = 9;
    CHECK(battle_math_resolve(&a, &t, &e, &rng, &h));
    CHECK(!h.damage && !h.missed && !h.unsupported && rng.index == 9);
    return 0;
}

/* One landed basic attack by `character` with the given gear and stats. */
static CtBattleHit armed_strike(CtBattleStats *attacker, CtBattleStats *target, unsigned digit,
                                unsigned gaps)
{
    CtBattleRng rng = {ct_battle_rng, 0, 0};
    CtBattleEffect effect;
    CtBattleHit hit = {0};

    battle_stats_pc_attack(attacker->identity, &effect);
    effect.action_flags |= 0x20; /* no accuracy roll */
    effect.clock_digit = (uint8_t)digit;
    effect.party_gaps = (uint8_t)gaps;
    battle_math_resolve(attacker, target, &effect, &rng, &hit);
    return hit;
}

static int test_weapon_effects(void)
{
    enum {
        WEAPON = 2,
        LUCCA = 2,
        ROBO = 3,
        MAGUS = 6,
        FROG = 4,
        MAGICAL = 8,
        WONDERSHOT = 0x28,
        CRISIS_ARM = 0x39,
        DOOM_SCYTHE = 0x4E,
        DEMONSLAYER = 0x43,
        SUZAKU = 0x0E,
        GRAEDUS = 0x29,
        NOT_HALVED = 0x80,
        KRAWLIE = 4,
        MOTHER_BRAIN = 190,
        HIT_POINTS = 9000
    };

    static const uint8_t halves[10] = {0, 1, 1, 2, 2, 3, 3, 4, 4, 6};
    CtBattleStats attacker, target, unused;
    CtBattleHit plain, hit;

    fixture_stats(&attacker, &unused);
    attacker.level = 40;
    attacker.power = attacker.hit = 40;
    attacker.weapon = 100;
    attacker.critical_rate = 0;
    clear(&target, sizeof(target));
    target.hp = target.max_hp = HIT_POINTS;
    target.is_enemy = 1;
    target.level = 40;
    target.defence = 127;

    attacker.identity = LUCCA;
    plain = armed_strike(&attacker, &target, 0, 0);
    CHECK(plain.damage && !plain.critical);
    attacker.equipment[WEAPON] = WONDERSHOT;
    for (unsigned digit = 0; digit < 10; ++digit) {
        hit = armed_strike(&attacker, &target, digit, 0);
        CHECK(hit.damage == (digit ? plain.damage * halves[digit] / 2u : plain.damage / 10u));
    }
    attacker.equipment[WEAPON] = GRAEDUS;
    hit = armed_strike(&attacker, &target, 0, 0);
    CHECK(!hit.missed && (hit.damage == plain.damage || hit.damage == HIT_POINTS / 2));
    target.enemy_class = NOT_HALVED;
    hit = armed_strike(&attacker, &target, 0, 0);
    CHECK(!hit.missed && hit.damage == plain.damage);
    target.enemy_class = 0;
    for (unsigned flag = 1; flag <= 2; ++flag) {
        target.enemy_flags = (uint8_t)flag;
        hit = armed_strike(&attacker, &target, 0, 0);
        CHECK(!hit.missed && !hit.damage && !hit.status_changed);
    }
    target.enemy_flags = 0;
    battle_stats_enemy(KRAWLIE, &unused);
    hit = armed_strike(&attacker, &unused, 0, 0);
    CHECK(!hit.missed && !hit.damage);
    battle_stats_enemy(MOTHER_BRAIN, &unused);
    hit = armed_strike(&attacker, &unused, 0, 0);
    CHECK(!hit.missed && !hit.damage);
    attacker.identity = ROBO;
    attacker.equipment[WEAPON] = 0;
    plain = armed_strike(&attacker, &target, 0, 0);
    attacker.equipment[WEAPON] = CRISIS_ARM;
    for (unsigned hp = 500; hp < 510; ++hp) {
        attacker.hp = (uint16_t)hp;
        CHECK(armed_strike(&attacker, &target, 0, 0).damage == hp % 10u * plain.damage / 2u);
    }
    attacker.identity = MAGUS;
    attacker.equipment[WEAPON] = 0;
    plain = armed_strike(&attacker, &target, 0, 0);
    attacker.equipment[WEAPON] = DOOM_SCYTHE;
    for (unsigned gaps = 0; gaps < 3; ++gaps) {
        CHECK(armed_strike(&attacker, &target, 0, gaps).damage == plain.damage * (gaps + 1));
    }
    attacker.identity = FROG;
    attacker.equipment[WEAPON] = 0;
    plain = armed_strike(&attacker, &target, 0, 0);
    attacker.equipment[WEAPON] = DEMONSLAYER;
    CHECK(armed_strike(&attacker, &target, 0, 0).damage == plain.damage);
    target.enemy_class = MAGICAL;
    CHECK(armed_strike(&attacker, &target, 0, 0).damage == plain.damage * 2u);
    target.enemy_class = 0;
    attacker.identity = 0;
    attacker.critical_rate = 100;
    attacker.equipment[WEAPON] = 0;
    plain = armed_strike(&attacker, &target, 0, 0);
    attacker.equipment[WEAPON] = SUZAKU;
    hit = armed_strike(&attacker, &target, 0, 0);
    CHECK(plain.critical && hit.critical && hit.damage == plain.damage * 2u);
    return 0;
}

/* The eight pieces of gear only the Dimensional Vortex holds. */
static int test_vortex_gear(void)
{
    enum {
        HELMET,
        ARMOR,
        WEAPON,
        VENUS_BOW = 0x2D,
        SPELLSLINGER = 0x49,
        APOCALYPSE_ARM = 0x4A,
        DREAMREAPER = 0xBC,
        REGAL_GOWN = 0x46,
        SHADOWPLUME = 0x47,
        MASTERS_CROWN = 0x48,
        PROTECT = 4,
        BARRIER = 0x40,
        MARLE = 1,
        LUCCA = 2,
        ROBO = 3,
        MAGUS = 6
    };

    uint8_t sheet[80] = {0};
    CtBattleStats attacker, target;
    CtBattleHit plain, hit;

    clear(&target, sizeof(target));
    target.hp = target.max_hp = 9999;
    target.is_enemy = 1;
    target.defence = 127;
    sheet[3] = sheet[5] = 200;
    sheet[7] = 37;
    sheet[9] = 99;
    for (unsigned stat = 11; stat <= 17; ++stat) {
        sheet[stat] = 30;
    }
    sheet[18] = 40;
    sheet[0] = MARLE;
    sheet[0x29] = VENUS_BOW;
    battle_stats_pc(sheet, &attacker);
    CHECK(armed_strike(&attacker, &target, 0, 0).damage == 777);
    sheet[0] = LUCCA;
    sheet[0x29] = 0;
    battle_stats_pc(sheet, &attacker);
    attacker.critical_rate = 0;
    plain = armed_strike(&attacker, &target, 0, 0);
    sheet[0x29] = SPELLSLINGER;
    battle_stats_pc(sheet, &attacker);
    CHECK(armed_strike(&attacker, &target, 0, 0).damage == plain.damage * 7u / 2u);
    sheet[0] = ROBO;
    sheet[0x29] = APOCALYPSE_ARM;
    battle_stats_pc(sheet, &attacker);
    CHECK(attacker.critical_rate == 10);
    attacker.critical_rate = 100;
    CHECK(armed_strike(&attacker, &target, 0, 0).damage == 9999);
    sheet[0] = MAGUS;
    sheet[0x29] = DREAMREAPER;
    battle_stats_pc(sheet, &attacker);
    CHECK(attacker.weapon == 180 && attacker.critical_rate == 20);
    attacker.critical_rate = 0;
    plain = armed_strike(&attacker, &target, 0, 0);
    attacker.critical_rate = 100;
    hit = armed_strike(&attacker, &target, 0, 0);
    CHECK(hit.damage == plain.damage * 4u);
    attacker.critical_rate = 0;
    attacker.equipment[HELMET] = MASTERS_CROWN;
    CHECK(armed_strike(&attacker, &target, 0, 0).damage == plain.damage * 125u / 100u);

    sheet[0x27] = MASTERS_CROWN;
    battle_stats_pc(sheet, &attacker);
    CHECK(attacker.immunity[1] == 0xFF);
    sheet[0x28] = REGAL_GOWN;
    battle_stats_pc(sheet, &attacker);
    CHECK((attacker.buff26 & (PROTECT | BARRIER)) == (PROTECT | BARRIER));
    sheet[0x28] = SHADOWPLUME;
    battle_stats_pc(sheet, &attacker);
    CHECK((attacker.buff26 & (PROTECT | BARRIER)) == BARRIER && attacker.magic_defence == 50);
    return 0;
}

/* FD:B385's flags for each accessory that has them, and Relic's bonus. */
static int test_accessory_records(void)
{
    enum {
        AMULET = 0x9A,
        THIRD_EYE = 0xA8,
        GREENDREAM = 0xAA,
        BERSERKER = 0xAB,
        RELIC = 0xB8,
        SERAPH_SONG = 0xB9,
        SUNGLASSES = 0xBA,
        PRISM_SPECS = 0xBB,
        AYLA = 5
    };

    uint8_t sheet[80] = {0};
    CtBattleStats stats;

    sheet[3] = sheet[5] = 100;
    sheet[17] = 20;
    sheet[0x2A] = AMULET;
    battle_stats_pc(sheet, &stats);
    CHECK(stats.immunity[1] == 0xFF);
    sheet[0x2A] = THIRD_EYE;
    battle_stats_pc(sheet, &stats);
    CHECK(stats.buff25 == 0x40);
    sheet[0x2A] = GREENDREAM;
    battle_stats_pc(sheet, &stats);
    CHECK(stats.immunity[0] & 0x80);
    sheet[0x2A] = BERSERKER;
    battle_stats_pc(sheet, &stats);
    CHECK(stats.buff26 == 0x84);
    sheet[0x2A] = SERAPH_SONG;
    battle_stats_pc(sheet, &stats);
    CHECK(stats.buff26 == 0x20);
    sheet[0x2A] = SUNGLASSES;
    battle_stats_pc(sheet, &stats);
    CHECK(stats.buff26 == 0x02);
    sheet[0x2A] = PRISM_SPECS;
    battle_stats_pc(sheet, &stats);
    CHECK(stats.buff26 == 0x08);
    sheet[0x2A] = RELIC;
    battle_stats_pc(sheet, &stats);
    CHECK(stats.magic_defence == 35 && !stats.buff26);

    /* C1:FAD0: a new fist every 24 levels. */
    for (unsigned level = 1; level < 100; ++level) {
        CHECK(battle_stats_weapon_row(AYLA, level, 0x44) == 0x44 + level / 24);
    }
    CHECK(battle_stats_weapon_row(0, 99, 0x44) == 0x44);
    return 0;
}

static int test_original_script_variant_flags(void)
{
    enum { BLACK_HOLE = 55, DROP_KICK = 95, IMMUNE_CLASS = 0x80, PHYSICAL_CLASS = 4 };

    CtBattleStats attacker, target;
    CtBattleEffect effect;
    CtBattleHit hit;
    CtBattleRng rng = {ct_battle_rng, 0, 0};
    clear(&attacker, sizeof(attacker));
    clear(&target, sizeof(target));
    target.hp = target.max_hp = 70;
    target.is_enemy = 1;
    target.enemy_class = IMMUNE_CLASS;
    CHECK(sizeof(hit) == 38);
    CHECK(battle_stats_pc_tech(BLACK_HOLE, &effect));
    CHECK(battle_math_resolve(&attacker, &target, &effect, &rng, &hit));
    CHECK(hit.missed && hit.script_flags == CT_HIT_REMOVE_TARGET);
    target.enemy_class = PHYSICAL_CLASS;
    CHECK(battle_stats_tech_effect(DROP_KICK, 0, &effect));
    CHECK(battle_math_resolve(&attacker, &target, &effect, &rng, &hit));
    CHECK(hit.missed && hit.script_flags == CT_HIT_MISS_VARIANT);
    CHECK(battle_stats_tech_effect(DROP_KICK, 1, &effect));
    CHECK(battle_math_resolve(&attacker, &target, &effect, &rng, &hit));
    CHECK(hit.missed && !hit.script_flags);
    return 0;
}

uint32_t battle_math_run_tests(void)
{
    uint32_t failed = 0;
    battle_math_test_count = battle_math_test_fail_line = 0;
    failed += test_original_header_accuracy_and_sacrifice_heal() != 0;
    failed += test_original_multi_hit_and_charm() != 0;
    failed += test_original_enemy_high_effect_indices() != 0;
    failed += test_original_first_encounter() != 0;
    failed += test_original_formula_fixtures() != 0;
    failed += test_hit_miss_and_rng_contract() != 0;
    failed += test_original_gato_song() != 0;
    failed += test_atb_stagger_and_turn_latch() != 0;
    failed += test_cathedral_source_effect_families() != 0;
    failed += test_original_cathedral_damage_and_drain() != 0;
    failed += test_source_expanded_formula_and_effects() != 0;
    failed += test_original_script_variant_flags() != 0;
    failed += test_weapon_effects() != 0;
    failed += test_vortex_gear() != 0;
    failed += test_accessory_records() != 0;
    return failed;
}
