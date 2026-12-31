#include "battle_ai.h"
#include "battle_data.h"

uint32_t battle_ai_test_count, battle_ai_test_fail_line;
#define CHECK(c)                                 \
    do {                                         \
        ++battle_ai_test_count;                  \
        if (!(c)) {                              \
            battle_ai_test_fail_line = __LINE__; \
            return 1;                            \
        }                                        \
    } while (0)

typedef struct AiOperandFixture {
    CtBattleStats self, other;
} AiOperandFixture;

static const CtBattleStats *operand_stats(void *context, unsigned seat)
{
    AiOperandFixture *f = context;
    return seat == 3 ? &f->self : &f->other;
}

static int operand_target(void *context, unsigned selector)
{
    (void)context;
    return selector == 4      ? 1
           : selector == 0x28 ? 4
           : selector == 0x2D ? 9
           : selector == 0x17 ? 4
                              : 255;
}

typedef struct ReactionFixture {
    CtBattleStats stats;
    CtBattleRng rng;
} ReactionFixture;

static const CtBattleStats *reaction_stats(void *context, unsigned seat)
{
    ReactionFixture *fixture = context;
    (void)seat;
    return &fixture->stats;
}

static int reaction_target(void *context, unsigned selector)
{
    ReactionFixture *fixture = context;
    unsigned roll;

    if (selector != 5) {
        return 255;
    }
    roll = battle_math_random(&fixture->rng, 99, 0);
    return roll < 33 ? 0 : roll < 66 ? 1 : 2;
}

/* A reaction is one action (C1:8E4D keeps no place in its list). Op 04 draws it from
   four, afresh each time: Magus counters with one spell of any of his elements, and
   the entries after the drawn one do not follow it. */
static int test_random_reaction_is_one_action(void)
{
    enum { MAGUS = 0xF9, STAT_TECH = 0x12, SPELLS = 4, REACTIONS = 40, PERCENT = 100 };

    static const uint8_t spells[SPELLS] = {0x9F, 0x9E, 0x9D, 0x6A};

    CtBattleAi ai;
    ReactionFixture fixture = {0};
    CtBattleAiHost host = {&fixture, reaction_stats, reaction_target, 15};
    unsigned seen = 0;

    fixture.rng.table = ct_battle_rng;
    fixture.stats.hp = fixture.stats.max_hp = 6666;
    ct_battle_ai_init(&ai, MAGUS);
    ct_battle_ai_context(&ai, &fixture.rng, 3, 0, 0, 0, 1, 0);
    ct_battle_ai_self(&ai, &fixture.stats, 0);
    ct_battle_ai_reaction(&ai, 0x40, 0);
    for (unsigned reaction = 0; reaction < REACTIONS; ++reaction) {
        CtBattleRng expected = fixture.rng;
        unsigned pick = battle_math_random(&expected, PERCENT, 0) / (PERCENT / SPELLS);

        CHECK(ct_battle_ai_next_host(&ai, 1, &host) == 1);
        CHECK(ai.op == STAT_TECH && ai.args[0] == spells[pick]);
        CHECK(fixture.rng.index == expected.index);
        seen |= 1u << pick;
    }
    CHECK(seen == (1u << SPELLS) - 1);
    return 0;
}

uint32_t battle_ai_run_tests(void)
{
    CtBattleAi ai;
    unsigned i, j;
    uint16_t normal_pc;
    /* Literal original ROM entries: CC:8F91 Blue Imp, CC:A77B Gato.
       The original C1:99B8 move turn must survive between their attacks and
       techs. Returning a tech on that turn makes both enemies one ATB early.
       These expectations are independent of the interpreter's control flow. */
    static const uint8_t imp_ops[3] = {1, 0, 2};
    static const uint8_t imp_args[3][5] = {{0, 6, 1, 0, 0}, {0, 6, 6, 0, 0}, {7, 6, 0, 0, 0}};
    static const uint8_t gato_ops[3] = {1, 0, 2};
    static const uint8_t gato_args[3][5] = {{0, 5, 1, 0, 0}, {0, 6, 6, 0, 0}, {16, 5, 0, 0, 0}};
    battle_ai_test_count = battle_ai_test_fail_line = 0;
    if (test_random_reaction_is_one_action()) {
        return 1;
    }
    {
        const uint8_t order[11] = {5, 3, 4, 0, 1, 2, 6, 7, 8, 9, 10};
        uint8_t after[8] = {4, 255, 255, 255, 255, 255, 255, 255}, cursor = 0;
        uint16_t pending = (1u << 3) | (1u << 4);
        CHECK(ct_battle_status_cursor(order, after, pending, &cursor) == 3 && cursor == 2);
        pending &= (uint16_t)~(1u << 3);
        CHECK(ct_battle_status_cursor(order, after, pending, &cursor) == 4 && cursor == 3);
        CHECK(ct_battle_status_cursor(order, after, 0, &cursor) == 255 && cursor == 0);
        cursor = 11;
        CHECK(ct_battle_status_cursor(order, after, pending, &cursor) == 4 && cursor == 12);
    }
    {
        static const uint8_t enemies[] = {0xB3, 0xDE};
        unsigned enemy_index;
        unsigned phase;

        /* C1:874E/8769 plans each passing condition. The paired Zombor
           death/presence checks consume a discarded random target and retain
           the original fallback scan in both the boss and Lavos imitation. */
        for (enemy_index = 0; enemy_index < sizeof(enemies); ++enemy_index) {
            for (phase = 0; phase < 3; ++phase) {
                ReactionFixture fixture = {0};
                CtBattleAiHost host = {&fixture, reaction_stats, reaction_target, 15};
                uint16_t roster[8] = {0, 255, 255, 255, 255, 255, 255, 255};
                int result;

                fixture.rng.table = ct_battle_rng;
                fixture.stats.hp = fixture.stats.max_hp = 100;
                roster[0] = enemies[enemy_index];
                roster[1] = phase == 1 ? 255 : 0xB4;
                ct_battle_ai_init(&ai, enemies[enemy_index]);
                ct_battle_ai_context(&ai, &fixture.rng, 3, 0, 0, 0, 2, 0);
                ct_battle_ai_self(&ai, &fixture.stats, 0);
                ct_battle_ai_roster(&ai, roster);
                if (phase) {
                    CHECK(ct_battle_ai_begin_death(&ai));
                }
                result = ct_battle_ai_next_host(&ai, 1, &host);
                CHECK(fixture.rng.index == 1);
                CHECK(!ai.unsupported);
                if (!phase) {
                    CHECK(result == 0);
                } else if (phase == 1) {
                    CHECK(result == 1 && ai.op == 0);
                } else {
                    CHECK(result == 1 && ai.op == 2 && ai.args[0] == 0x4C);
                }
            }
        }
    }
    CHECK(sizeof(CtBattleAi) <= 88);
    ct_battle_ai_init(&ai, CT_BATTLE_ENEMY_BLUE_IMP);
    CHECK(!ai.unsupported && ai.start == 0x8F91 && ai.distance_sq == UINT32_MAX);
    for (i = 0; i < 9; ++i) {
        CHECK(ct_battle_ai_next(&ai, 0) == 1);
        CHECK(ai.op == imp_ops[i % 3]);
        for (j = 0; j < 5; ++j) {
            CHECK(ai.args[j] == imp_args[i % 3][j]);
        }
        CHECK(!ai.unsupported);
        normal_pc = ai.pc;
        /* A real counter uses attack B and does not advance the normal cycle. */
        CHECK(ct_battle_ai_next(&ai, 1) == 1);
        CHECK(ai.op == 1 && ai.args[0] == 1 && ai.args[1] == 6 && ai.args[2] == 0);
        CHECK(ai.args[3] == 0 && ai.args[4] == 0);
        CHECK(ai.pc == normal_pc && ai.actions == 0x8F96);
    }
    CHECK(ai.counter_start == 0x8FA6);

    ct_battle_ai_init(&ai, CT_BATTLE_ENEMY_GATO);
    CHECK(ai.start == 0xA77B && !ai.unsupported);
    for (i = 0; i < 6; ++i) {
        CHECK(ct_battle_ai_next(&ai, 0) == 1);
        CHECK(ai.op == gato_ops[i % 3]);
        for (j = 0; j < 5; ++j) {
            CHECK(ai.args[j] == gato_args[i % 3][j]);
        }
    }
    normal_pc = ai.pc;
    /* Cond 1F is Euclidean distance squared <= $0900. Its next section is
       an unconditional message 03, rather than an invented distant attack. */
    ct_battle_ai_set_distance(&ai, 48u * 48u - 1);
    CHECK(ct_battle_ai_next(&ai, 1) == 1 && ai.op == 1 && ai.args[0] == 1);
    CHECK(ai.args[1] == 6 && ai.args[2] == 0);
    ct_battle_ai_set_distance(&ai, 48u * 48u);
    CHECK(ct_battle_ai_next(&ai, 1) == 1 && ai.op == 1 && ai.args[0] == 1);
    ct_battle_ai_set_distance(&ai, 48u * 48u + 1);
    CHECK(ct_battle_ai_next(&ai, 1) == 1 && ai.op == 0x0F && ai.args[0] == 3);
    CHECK(ai.args[1] == 0 && ai.args[2] == 0 && ai.args[3] == 0 && ai.args[4] == 0);
    CHECK(ai.pc == normal_pc);
    ct_battle_ai_set_distance(&ai, UINT32_MAX);
    CHECK(ct_battle_ai_next(&ai, 1) == 1 && ai.op == 0x0F && ai.args[0] == 3);
    CHECK(!ai.unsupported && ai.counter_start == 0xA790);

    /* A reaction between attack and move must not consume the move turn. */
    ct_battle_ai_init(&ai, CT_BATTLE_ENEMY_GATO);
    CHECK(ct_battle_ai_next(&ai, 0) == 1 && ai.op == 1);
    ct_battle_ai_set_distance(&ai, 0);
    CHECK(ct_battle_ai_next(&ai, 1) == 1 && ai.op == 1 && ai.args[0] == 1);
    CHECK(ct_battle_ai_next(&ai, 0) == 1 && ai.op == 0 && ai.args[2] == 6);
    CHECK(ct_battle_ai_next(&ai, 0) == 1 && ai.op == 2 && ai.args[0] == 16);

    /* A native stat context is required before a source block-byte test. */
    ct_battle_ai_init(&ai, 2);
    CHECK(ct_battle_ai_next(&ai, 0) == -1 && ai.unsupported && ai.op == 0x0B);
    CHECK(ct_battle_ai_next(&ai, 0) == -1);
    /* A cursor on a byte from $80 up restarts the list (C1/8CAC). The
       bank ends in FF bytes, so no operand read crosses its end. */
    ct_battle_ai_init(&ai, CT_BATTLE_ENEMY_BLUE_IMP);
    CHECK(ct_battle_ai_next(&ai, 0) == 1);
    {
        uint8_t first = ai.op;
        uint16_t after = ai.pc;
        ai.pc = 0xFFFF;
        CHECK(ct_battle_ai_next(&ai, 0) == 1 && ai.op == first && ai.pc == after &&
              !ai.unsupported);
    }
    /* The Blue Beast's (127) last normal action list ends in FF with no
       FE; C1/B49A finds its counter sections after that first FF byte. */
    ct_battle_ai_init(&ai, 127);
    (void)ct_battle_ai_next(&ai, 1);
    CHECK(ai.counter_start == 0xA3FD);
    {
        CtBattleRng rng = {ct_battle_rng, 9, 0};
        /* Original Naga-ette: 16% Slow kiss section, otherwise the ordinary
           movement/attack cycle. The zero source draw selects the kiss. */
        ct_battle_ai_init(&ai, 30);
        ct_battle_ai_context(&ai, &rng, 3, 0, 0, 0, 1, 0);
        CHECK(ct_battle_ai_next(&ai, 0) == 1 && ai.op == 2 && ai.args[0] == 5 && rng.index == 10);
        CHECK(ct_battle_ai_next(&ai, 1) == 1 && ai.op == 0);
        ct_battle_ai_init(&ai, 72);
        rng.index = 9;
        ct_battle_ai_context(&ai, &rng, 3, 0, 0, 0, 1, 0);
        CHECK(ct_battle_ai_next(&ai, 0) == 1 && ai.op == 2 && ai.args[0] == 6);
        ct_battle_ai_init(&ai, 144);
        rng.index = 0;
        ct_battle_ai_set_distance(&ai, 5000);
        ct_battle_ai_context(&ai, &rng, 3, 0, 0, 0, 1, 5000);
        CHECK(ct_battle_ai_next(&ai, 1) == 1 && ai.op == 2 && ai.args[0] == 0x4E);
        ct_battle_ai_context(&ai, &rng, 2, 0, 0, 0, 1, 5000);
        CHECK(ct_battle_ai_next(&ai, 1) == 1 && ai.op == 0); /* fewer than three: no wave */
        ct_battle_ai_init(&ai, 80);
        rng.index = 0;
        ct_battle_ai_context(&ai, &rng, 3, 0, 0, 0, 1, 0);
        CHECK(ct_battle_ai_next(&ai, 0) == 1 && !ai.unsupported);
        {
            static const uint32_t d2[4] = {48u * 48u, 49u * 49u, 34u * 34u + 34u * 34u,
                                           183u * 183u + 183u * 183u};
            static const uint8_t ops[4] = {0x0F, 2, 2, 0x0F};
            for (i = 0; i < 4; i++) {
                ct_battle_ai_init(&ai, 144);
                rng.index = 0;
                ct_battle_ai_set_distance(&ai, 1); /* another PC is much closer */
                ct_battle_ai_context(&ai, &rng, 3, 0, 0, 0, 1, d2[i]);
                CHECK(ct_battle_ai_next(&ai, 1) == 1 && ai.op == ops[i]);
                CHECK(ai.args[0] == (ops[i] == 2 ? 0x4E : 4) && rng.index == 1);
            }
        }
    }
    {
        CtBattleRng rng = {ct_battle_rng, 0, 0};
        static const uint16_t ids[8] = {147, 148, 173, 255, 255, 255, 255, 255};
        uint16_t gone[8];
        for (i = 0; i < 8; i++) {
            gone[i] = ids[i];
        }
        /* Dragon Tank: live Grinder keeps the second normal section.
           The source condition04 checks the exact id94, not enemy count. */
        ct_battle_ai_init(&ai, 147);
        ct_battle_ai_context(&ai, &rng, 2, 0, 0, 1, 3, 0);
        ct_battle_ai_roster(&ai, ids);
        CHECK(ct_battle_ai_next(&ai, 0) == 1 && ai.op == 0);
        gone[1] = 255;
        ct_battle_ai_roster(&ai, gone);
        CHECK(ct_battle_ai_next(&ai, 0) == 1 && ai.op == 2 && ai.args[0] == 12);
        CHECK(ct_battle_ai_next(&ai, 1) == 1 && ai.op == 2 && ai.args[0] == 21);
        /* Tank Head counters Cyclone with its original group-heal tech.
           A physical attack and another tech choose its idle section. */
        ct_battle_ai_init(&ai, 173);
        ct_battle_ai_reaction(&ai, 0x80, 0);
        CHECK(ct_battle_ai_next(&ai, 1) == 1 && ai.op == 0);
        ct_battle_ai_reaction(&ai, 0x40, 2);
        CHECK(ct_battle_ai_next(&ai, 1) == 1 && ai.op == 0);
        ct_battle_ai_reaction(&ai, 0x40, 1);
        CHECK(ct_battle_ai_next(&ai, 1) == 1 && ai.op == 2 && ai.args[0] == 126 && ai.args[1] == 3);
        /* Proto2's four equal branches: original98C5 fixtures use one
           source draw every normal commit, even in the same section. */
        {
            static const uint8_t seed[4] = {1, 2, 11, 0};
            static const uint8_t selector[4] = {6, 6, 6, 6};
            static const uint8_t mode[4] = {0x13, 0x14, 0x11, 0x12};
            static const uint8_t branch[4] = {1, 1, 1, 1};
            for (i = 0; i < 4; i++) {
                ct_battle_ai_init(&ai, 137);
                rng.index = seed[i];
                ai.start = 0xA5C7; /* Actual unconditional third section. */
                ct_battle_ai_context(&ai, &rng, 3, 0, 0, 1, 3, 0);
                CHECK(ct_battle_ai_next(&ai, 0) == 1 && !ai.unsupported);
                CHECK(ai.op == branch[i] && ai.args[1] == selector[i] && ai.args[2] == mode[i]);
                CHECK(rng.index == (uint8_t)(seed[i] + 1));
            }
        }
        ct_battle_ai_init(&ai, 1);
        ct_battle_ai_context(&ai, &rng, 3, 0, 0, 0, 1, 0);
        CHECK(ct_battle_ai_flag(&ai, 4) && ai.turn_count == 1);
        CHECK(ct_battle_ai_next(&ai, 0) == 1 && ai.op == 0 && ai.args[2] == 4);
        CHECK(ct_battle_ai_flag(&ai, 0x40) && !ai.turn_count);
        CHECK(!ct_battle_ai_flag(&ai, 0x20) && !ct_battle_ai_flag(&ai, 8));
        /* Shadow's source counter0C boundary includes exactly32 pixels. */
        ct_battle_ai_init(&ai, 102);
        ct_battle_ai_set_distance(&ai, 1024);
        CHECK(ct_battle_ai_next(&ai, 1) == 1 && ai.op == 2 && ai.args[0] == 3);
        ct_battle_ai_set_distance(&ai, 1025);
        CHECK(ct_battle_ai_next(&ai, 1) == 1 && ai.op == 0);
        /* Bugger's first normal branch depends on the farthest enemy's ID. */
        ct_battle_ai_init(&ai, 84);
        ct_battle_ai_context(&ai, &rng, 3, 0, 0, 1, 2, 0);
        ct_battle_ai_spatial(&ai, 100, 100, 134, 134, 100);
        CHECK(ct_battle_ai_next(&ai, 0) == 1 && ai.op == 2 && ai.args[0] == 20);
        /* Guardian must scan past its unselected countdown/revive section
           before either Bit falls. The source10 length is four bytes. */
        {
            static const uint16_t roster[8] = {212, 207, 207, 255, 255, 255, 255, 255};
            static const uint16_t gone_bits[8] = {212, 255, 255, 255, 255, 255, 255, 255};
            static const uint8_t messages[6] = {0x42, 0x41, 0x30, 0x31, 0x32, 0x33};
            ct_battle_ai_init(&ai, 212);
            ct_battle_ai_context(&ai, &rng, 3, 0, 0, 1, 3, 0);
            ct_battle_ai_roster(&ai, roster);
            CHECK(ct_battle_ai_next(&ai, 0) == 1 && ai.op == 0 && !ai.unsupported);
            ct_battle_ai_roster(&ai, gone_bits);
            CHECK(ct_battle_ai_next(&ai, 0) == 1 && ai.op == 0x0D && ai.args[0] == 4);
            CHECK(ct_battle_ai_flag(&ai, 4));
            for (i = 0; i < 6; i++) {
                CHECK(ct_battle_ai_next(&ai, 0) == 1 && ai.op == 0x0F && ai.args[0] == messages[i]);
            }
            CHECK(ct_battle_ai_next(&ai, 0) == 1 && ai.op == 0x10 && ai.args[0] == 0 &&
                  ai.args[1] == 0xAA && ai.args[2] == 0x17);
            CHECK(ct_battle_ai_next(&ai, 0) == 1 && ai.op == 0x0D && ai.args[0] == 0x40);
            CHECK(ct_battle_ai_begin_death(&ai) && ai.dying);
            CHECK(ct_battle_ai_next(&ai, 1) == 1 && ai.op == 2 && ai.args[0] == 0x7F &&
                  ai.args[1] == 3);
            ct_battle_ai_init(&ai, CT_BATTLE_ENEMY_BLUE_IMP);
            CHECK(!ct_battle_ai_begin_death(&ai) && !ai.dying && !ai.unsupported);
        }
    }
    {
        CtBattleStats stats = {0};
        CtBattleRng rng = {ct_battle_rng, 0, 0};
        static const uint16_t ids[8] = {2, 255, 255, 255, 255, 255, 255, 255};
        static const uint8_t invalid_pairs[4] = {0x3E, 64, 0x7F, 1};
        static const uint8_t read_only_pairs[4] = {0x3E, 64, 3, 1};
        static const uint8_t repeated_pairs[4] = {0x37, 1, 0x37, 10};
        stats.hp = stats.max_hp = 100;
        stats.defence = 230;
        ct_battle_ai_init(&ai, 2);
        ct_battle_ai_self(&ai, &stats, 0);
        ct_battle_ai_roster(&ai, ids);
        ct_battle_ai_context(&ai, &rng, 3, 0, 0, 0, 1, 0);
        CHECK(ct_battle_ai_next(&ai, 0) == 1 && ai.op == 0 && ai.args[2] == 4);
        /* Terrasaur's untouched elemental reaction lowers defence to40.
           Physical class80 has no lightning flag; source15 tests B1A0. */
        ct_battle_ai_reaction(&ai, 0x80, 0);
        ct_battle_ai_element(&ai, 0x80);
        CHECK(ct_battle_ai_next(&ai, 1) == 1 && ai.op == 0x0B && ai.args[0] == 0x3E &&
              ai.args[1] == 64);
        CHECK(ct_battle_ai_stat_action(&stats, ai.op, ai.args[0], ai.args[1], ai.args[2]) &&
              stats.defence == 64);
        CHECK(ct_battle_ai_next(&ai, 0) == 1 && ai.op == 0);
        CHECK(ct_battle_ai_next(&ai, 0) == 1 && ai.op == 0);
        CHECK(ct_battle_ai_next(&ai, 0) == 1 && ai.op == 0x0B && ai.args[1] == 230);
        CHECK(ct_battle_ai_stat_action(&stats, ai.op, ai.args[0], ai.args[1], ai.args[2]) &&
              stats.defence == 230);
        CHECK(!ct_battle_ai_stat_pairs(&stats, 0x11, invalid_pairs, 2) && stats.defence == 230);
        CHECK(ct_battle_ai_stat_read(&stats, 3) == 100);
        CHECK(!ct_battle_ai_stat_pairs(&stats, 0x11, read_only_pairs, 2) && stats.defence == 230 &&
              stats.hp == 100);
        CHECK(ct_battle_ai_stat_pairs(&stats, 0x11, repeated_pairs, 2) && stats.vigor == 10);
        CHECK(ct_battle_ai_stat_read(&stats, 0x7F) == -1);
        stats.defence = 200;
        CHECK(ct_battle_ai_stat_action(&stats, 0x0C, 0x3E, 0x81, 0) && !stats.defence);
        stats.defence = 200;
        CHECK(ct_battle_ai_stat_action(&stats, 0x14, 0x3E, 0x81, 0) && stats.defence == 199);
        CHECK(ct_battle_ai_stat_action(&stats, 0x14, 0x3E, 100, 0) && stats.defence == 255);
        /* Gran & Leon's source+37 byte is the real vigor operand. Their
           wind-up/action12 resets it via five ordered stat stores. */
        ct_battle_ai_init(&ai, 153);
        ct_battle_ai_self(&ai, &stats, 0);
        ct_battle_ai_context(&ai, &rng, 3, 0, 0, 0, 1, 0);
        stats.vigor = 1;
        CHECK(ct_battle_ai_next(&ai, 0) == 1 && ai.op == 0);
        CHECK(ct_battle_ai_next(&ai, 0) == 1 && ai.op == 0x0F && ai.args[0] == 0x1D);
        CHECK(ct_battle_ai_next(&ai, 0) == 1 && ai.op == 0x12 && ai.args[0] == 0x23 &&
              ai.args[14] == 0x1F);
        CHECK(ct_battle_ai_stat_pairs(&stats, ai.op, ai.args + 4, 5) && stats.vigor == 10);
        stats.hp = 50;
        CHECK(ct_battle_ai_next(&ai, 0) == 1 && ai.op == 1 && ai.args[0] == 1 && ai.args[1] == 8);
        /* Stored action class50 has bit4, class40 does not: Panel13. */
        ct_battle_ai_init(&ai, 9);
        ct_battle_ai_reaction(&ai, 0x50, 0);
        CHECK(ct_battle_ai_next(&ai, 1) == 1 && ai.op == 2 && ai.args[0] == 0x5B);
        ct_battle_ai_reaction(&ai, 0x40, 0);
        CHECK(ct_battle_ai_next(&ai, 1) == 1 && ai.op == 0);
        /* Arbitrary excluded id: both Octopods pass; another enemy fails. */
        {
            uint16_t roster[8] = {34, 34, 255, 255, 255, 255, 255, 255};
            ct_battle_ai_init(&ai, 34);
            ct_battle_ai_self(&ai, &stats, 0);
            ct_battle_ai_roster(&ai, roster);
            CHECK(ct_battle_ai_next(&ai, 0) == 1 && ai.op == 1 && ai.args[0] == 1);
            roster[1] = 35;
            ct_battle_ai_roster(&ai, roster);
            CHECK(ct_battle_ai_next(&ai, 0) == 1 && ai.op == 1 && !ai.args[0]);
        }
    }
    {
        AiOperandFixture f = {0};
        CtBattleAiHost host = {&f, operand_stats, operand_target, 3};
        CtBattleRng rng = {ct_battle_rng, 0, 0};
        for (i = 0; i < 3; i++) {
            /* Retinite's two original sword-specific reaction rows. */
            ct_battle_ai_init(&ai, 10);
            ai.start = 0x8F52;
            f.other.equipment[2] = (uint8_t)(i == 0 ? 0 : i == 1 ? 61 : 66);
            CHECK(ct_battle_ai_next_host(&ai, 0, &host) == 1);
            CHECK(ai.op == (i ? 2 : 0));
            if (i) {
                CHECK(ai.args[0] == 1 && ai.args[1] == 4);
            }
        }
        for (i = 0; i < 3; i++) {
            /* Jinn reads the HP of fixed enemy seat4. */
            f.other.hp = (uint16_t)(i == 1 ? 51 : 50);
            f.other.max_hp = 100;
            f.other.ailments = (uint8_t)(i == 2 ? 128 : 0);
            ct_battle_ai_init(&ai, 88);
            ct_battle_ai_self(&ai, &f.self, 0);
            ct_battle_ai_context(&ai, &rng, 3, 0, 0, 1, 2, 0);
            CHECK(ct_battle_ai_next_host(&ai, 0, &host) == 1 && !ai.unsupported);
            CHECK(ai.op == (i ? 0x0B : 2));
            if (!i) {
                CHECK(ai.args[0] == 0x72 && ai.args[1] == 0x28);
            }
        }
        /* Enemy239's16 stat+revive row is structurally admitted, including
           repeated destination bytes and its original twelve-byte length. */
        ct_battle_ai_init(&ai, 239);
        ai.actions = 0xC6C0;
        ai.pc = 0xC6CC;
        f.self.hp = 100;
        f.self.max_hp = 100;
        f.self.defence = 127;
        ct_battle_ai_self(&ai, &f.self, 0);
        ct_battle_ai_context(&ai, &rng, 3, 0, 0, 0, 1, 0);
        CHECK(ct_battle_ai_next_host(&ai, 0, &host) == 1 && ai.op == 0x16);
        CHECK(ai.args[0] == 0 && ai.args[1] == 0x7A && ai.args[10] == 0xC3);
        CHECK(ct_battle_ai_stat_pairs(&f.self, 0x16, ai.args + 2, 4));
        CHECK(f.self.defence == 127 && f.self.magic_defence == 50 && f.self.vigor == 99);
    }
    return 0;
}
