#include "battle_anim.h"
#include "battle_data.h"
#include <string.h>

uint32_t battle_anim_test_count, battle_anim_test_fail_line;
#define CHECK(c)                                   \
    do {                                           \
        ++battle_anim_test_count;                  \
        if (!(c)) {                                \
            battle_anim_test_fail_line = __LINE__; \
            return 1;                              \
        }                                          \
    } while (0)

static void actor(EventActor *a, unsigned sprite, int x, int y, unsigned facing)
{
    memset(a, 0, sizeof(*a));
    a->sprite = (uint16_t)sprite;
    a->x = (int16_t)x;
    a->y = (int16_t)y;
    a->fixed_x = x * 16;
    a->fixed_y = y * 16 - 1;
    a->facing = (uint8_t)facing;
}

/* Idle movement uses C1's integer battle foot rather than field rounding. */
static void battle_actor(EventActor *a, unsigned sprite, int x, int y, unsigned facing)
{
    actor(a, sprite, x, y, facing);
    a->fixed_y = y * 16;
}

static int move_blocked(void *context, const EventActor *a, int x, int y)
{
    unsigned *count = context;
    (void)a;
    (void)x;
    (void)y;
    ++*count;
    return 1;
}

uint32_t battle_anim_run_tests(void)
{
    CtBattlePose p;
    CtBattleAnim s;
    EventActor a, t;
    CtBattleEnemyMove movement;
    uint8_t dwell;
    unsigned i, flags, hits, beats, done, hit_at = 0, beat_at = 0;
    battle_anim_test_count = battle_anim_test_fail_line = 0;
    CHECK(sizeof(CtBattlePose) == 6);
    CHECK(sizeof(CtBattleAnim) <= 64);
    /* USA E4:3000 / E4:A800: Crono's three original slash cells. */
    CHECK(battle_anim_entry(0, 0xC4, 0, 2, &dwell, 0) == 0x5A && dwell == 15);
    CHECK(battle_anim_entry(0, 0xC4, 1, 2, &dwell, 0) == 0x5B && dwell == 10);
    CHECK(battle_anim_entry(0, 0xC4, 2, 2, &dwell, 0) == 0x5C && dwell == 10);
    CHECK(battle_anim_entry(0, 0xC4, 3, 2, &dwell, 0) == -1 && dwell == 0);
    CHECK(battle_anim_entry(0, 0xC8, 0, 3, &dwell, 0) == 0x62 && dwell == 15);
    /* Blue Imp E4:5A20 / E4:B8D8: action07 is NOT field action2. */
    CHECK(battle_anim_entry(268, 0x1C, 0, 2, &dwell, 0) == 0x14 && dwell == 15);
    CHECK(battle_anim_entry(268, 0x1C, 1, 2, &dwell, 0) == 0x15 && dwell == 5);
    CHECK(battle_anim_entry(268, 0x1C, 2, 2, &dwell, 0) == 0x16 && dwell == 31);
    CHECK(battle_anim_entry(268, 0x1C, 3, 2, &dwell, 0) == -1 && dwell == 0);
    /* Original Gato E4 raw action06 crosses the nominal four-entry
       window: its fifth15/15/15/5/5 record is real, totaling55frames.
       Four-entry enemy-IDLE wrapping must not truncate this action. */
    for (i = 0; i < 4; i++) {
        static const uint8_t song_pose[5] = {13, 14, 15, 14, 14};
        static const uint8_t song_dwell[5] = {15, 15, 15, 5, 5};
        unsigned j, total = 0;
        for (j = 0; j < 5; j++) {
            CHECK(battle_anim_entry(402, 0x18, (uint8_t)j, (uint8_t)i, &dwell, 0) == song_pose[j]);
            CHECK(dwell == song_dwell[j]);
            total += dwell;
        }
        CHECK(total == 55);
        battle_anim_entry(402, 0x18, 5, (uint8_t)i, &dwell, 0);
        CHECK(!dwell);
    }
    CHECK(battle_anim_entry(268, 0x0C, 0, 0, &dwell, 1) == 0x0C &&
          dwell == ct_battle_bank_cc[0xFBCE + 15]);
    CHECK(battle_anim_entry(512, 0x0C, 0, 0, &dwell, 0) == -1);
    CHECK(battle_anim_entry(0, 1024, 0, 0, &dwell, 0) == -1);
    CHECK(battle_anim_entry(0, 0x0C, 0, 4, &dwell, 0) == -1);

    actor(&a, 0, 128, 144, 2);
    battle_anim_pose_begin(&p, &a, 0xC4, CT_POSE_ONCE);
    CHECK(!battle_anim_pose_tick(&p, &a) && a.animation_mode == 3 && a.animation == 0x5A);
    for (i = 0; i < 14; i++) {
        CHECK(!battle_anim_pose_tick(&p, &a) && a.animation == 0x5A);
    }
    CHECK(!battle_anim_pose_tick(&p, &a) && a.animation == 0x5B);
    for (i = 0; i < 9; i++) {
        CHECK(!battle_anim_pose_tick(&p, &a) && a.animation == 0x5B);
    }
    CHECK(!battle_anim_pose_tick(&p, &a) && a.animation == 0x5C);
    for (i = 0; i < 9; i++) {
        CHECK(!battle_anim_pose_tick(&p, &a) && a.animation == 0x5C);
    }
    CHECK(battle_anim_pose_tick(&p, &a) && a.animation == 0x5C && p.mode == CT_POSE_OFF);
    battle_anim_pose_begin(&p, &a, 0x28, CT_POSE_ONCE);
    for (i = 0; i < 90; i++) {
        battle_anim_pose_tick(&p, &a);
    }
    CHECK(p.mode == CT_POSE_OFF && a.animation == 0x6D); /* final victory cell holds */
    battle_anim_pose_begin(&p, &a, 0x0C, CT_POSE_LOOP);
    for (i = 0; i < 100; i++) {
        CHECK(!battle_anim_pose_tick(&p, &a));
    }
    CHECK(p.mode == CT_POSE_LOOP && a.animation_mode == 3);
    /* C1:3489 reloads the NEXT idle entry's remapped duration. Blue Imp
       row0F/0A => 3/2 visits: first cell holds20 native frames, second30. */
    actor(&a, 268, 80, 128, 2);
    battle_anim_pose_begin(&p, &a, 0x0C, CT_POSE_LOOP);
    CHECK(!battle_anim_idle_tick(&p, &a) && a.animation == 0x0C && p.dwell == 2);
    for (i = 0; i < 19; i++) {
        CHECK(!battle_anim_idle_tick(&p, &a) && a.animation == 0x0C);
    }
    CHECK(!battle_anim_idle_tick(&p, &a) && a.animation == 0x0D && p.dwell == 3);
    for (i = 0; i < 29; i++) {
        CHECK(!battle_anim_idle_tick(&p, &a) && a.animation == 0x0D);
    }
    CHECK(!battle_anim_idle_tick(&p, &a) && a.animation == 0x0C && p.dwell == 2);

    /* Source's normal swing is arrival-relative. Two approach distances
       move its hit together; no damage marker can occur before arrival. */
    for (i = 0; i < 2; i++) {
        unsigned n;
        actor(&a, 0, 144 + (int)i * 32, 128, 2);
        actor(&t, 268, 96, 128, 3);
        CHECK(battle_anim_begin(&s, &a, &t, CT_ANIM_PC_ATTACK, 0, 0));
        hits = beats = done = 0;
        for (n = 0; n < 400 && !done; n++) {
            flags = battle_anim_tick(&s, &a);
            if (flags & CT_ANIM_STRIKE) {
                ++hits;
                hit_at = s.frame;
                CHECK(s.frame - s.arrival == 19);
            }
            if (flags & CT_ANIM_BEAT) {
                ++beats;
            }
            if (flags & CT_ANIM_COMPLETE) {
                ++done;
            }
            CHECK(s.active || done);
        }
        CHECK(hits == 1 && !beats && done == 1 && hit_at > 22);
        CHECK(a.x == 144 + (int)i * 32 && a.y == 128 &&
              a.fixed_y == 128 * 16); /* integer part 128 */
        CHECK(!battle_anim_tick(&s, &a));
    }
    actor(&a, 0, 144, 128, 2);
    actor(&t, 268, 96, 128, 3);
    CHECK(battle_anim_begin(&s, &a, &t, CT_ANIM_PC_ATTACK, 0, 1));
    hits = beats = done = 0;
    for (i = 0; i < 400 && !done; i++) {
        flags = battle_anim_tick(&s, &a);
        if (flags & CT_ANIM_STRIKE) {
            ++hits;
            hit_at = s.frame;
            CHECK(s.frame - s.arrival == 20);
        }
        if (flags & CT_ANIM_BEAT) {
            ++beats;
            beat_at = s.frame;
            CHECK(s.frame - s.arrival == 59);
        }
        if (flags & CT_ANIM_COMPLETE) {
            ++done;
        }
    }
    CHECK(hits == 1 && beats == 1 && done == 1 && beat_at - hit_at == 39);
    CHECK(a.x == 144 && a.y == 128 && a.fixed_y == 128 * 16);
    CHECK(!battle_anim_tick(&s, &a));
    /* Already in range: a zero-length approach keeps the victim-facing
       direction, rather than deriving an arbitrary face from (0,0). */
    actor(&a, 0, 144, 128, 2);
    actor(&t, 268, 128, 128, 3);
    CHECK(battle_anim_begin(&s, &a, &t, CT_ANIM_PC_ATTACK, 0, 0));
    hits = done = 0;
    for (i = 0; i < 300 && !done; i++) {
        flags = battle_anim_tick(&s, &a);
        if (flags & CT_ANIM_STRIKE) {
            ++hits;
            CHECK(a.facing == 2 && a.animation == 0x5B);
        }
        if (flags & CT_ANIM_COMPLETE) {
            ++done;
        }
    }
    CHECK(hits == 1 && done == 1 && a.x == 144 && a.y == 128);
    for (i = 0; i < 2; i++) {
        unsigned n;
        actor(&a, 268, 80, 128, 3);
        actor(&t, 0, 144, 128, 2);
        CHECK(battle_anim_begin(&s, &a, &t, CT_ANIM_ENEMY_ATTACK, (uint8_t)i, 0));
        hits = done = 0;
        for (n = 0; n < 300 && !done; n++) {
            flags = battle_anim_tick(&s, &a);
            CHECK(a.x == 80 && a.y == 128); /* source attacks are stationary */
            if (flags & CT_ANIM_STRIKE) {
                hits++;
                CHECK(s.frame == 40 + i * 15);
            }
            if (flags & CT_ANIM_COMPLETE) {
                ++done;
            }
        }
        CHECK(hits == 1 && done == 1 && !battle_anim_tick(&s, &a));
    }
    actor(&a, 268, 80, 128, 3);
    actor(&t, 0, 144, 128, 2);
    CHECK(battle_anim_begin(&s, &a, &t, CT_ANIM_ENEMY_TECH, 7, 0));
    hits = done = 0;
    for (i = 0; i < 400 && !done; i++) {
        flags = battle_anim_tick(&s, &a);
        if (flags & CT_ANIM_STRIKE) {
            ++hits;
        }
        if (flags & CT_ANIM_COMPLETE) {
            ++done;
        }
    }
    CHECK(hits == 1 && done == 1 && a.x == 80 && a.y == 128 && a.fixed_y == 128 * 16);
    CHECK(!battle_anim_tick(&s, &a));
    CHECK(!battle_anim_begin(&s, &a, &t, CT_ANIM_ENEMY_TECH, 8, 0) && !s.active);
    /* Marle's source normal range gate is40px inclusive. Both variants
       remain planted; critical selects the bow even at close range. Four
       target directions resolve through the original atan/facing tables. */
    for (i = 0; i < 8; i++) {
        unsigned n, crit = i & 1, dir = (i >> 1) & 3, mask = 0, poses = 0, moved = 0;
        int ex, ey;
        int dx = dir == 2 ? -64 : dir == 3 ? 64 : 0;
        int dy = dir == 0 ? -64 : dir == 1 ? 64 : 0;
        actor(&a, 1, 128, 128, 3);
        actor(&t, 268, 128 + dx, 128 + dy, 2);
        CHECK(battle_anim_begin(&s, &a, &t, CT_ANIM_PC_ATTACK, 0, (uint8_t)crit));
        CHECK(s.crossbow == 1 && a.facing == battle_anim_facing(dx, dy));
        hits = beats = done = 0;
        for (n = 0; n < 200 && !done; n++) {
            int effect;
            flags = battle_anim_tick(&s, &a);
            CHECK(a.x == 128 && a.y == 128 && a.fixed_x == 2048 && a.fixed_y == 128 * 16);
            if (s.pose.window == CT_BATTLE_SLASH1 && s.pose.cursor < 3) {
                poses |= 1u << s.pose.cursor;
            }
            effect = battle_anim_crossbow_effect(&s, &ex, &ey);
            if (effect >= 0) {
                CHECK(effect < 5);
                mask |= 1u << effect;
                if (effect == 0 || effect == 4) {
                    if (ex != 120 || ey != 104) {
                        moved = 1;
                    }
                    CHECK(battle_anim_crossbow_flip(&s, (unsigned)effect) == (dir == 1   ? 0x2000u
                                                                              : dir == 3 ? 0x1000u
                                                                                         : 0u));
                } else if (!crit) {
                    CHECK(ex == s.goal_x - 8 && ey == s.goal_y - 8);
                }
            }
            if (flags & CT_ANIM_STRIKE) {
                ++hits;
                CHECK(s.frame == (crit ? 70 : 62));
            }
            if (flags & CT_ANIM_BEAT) {
                ++beats;
            }
            if (flags & CT_ANIM_COMPLETE) {
                ++done;
            }
        }
        CHECK(hits == 1 && !beats && done == 1 && mask == (dir < 2 ? 15u : 30u) && poses == 7 &&
              moved);
        CHECK(s.frame == (crit ? 146 : 137) && a.facing == 3);
        CHECK(battle_anim_crossbow_effect(&s, &ex, &ey) == -1);
        CHECK(!battle_anim_tick(&s, &a));
    }
    /* Normal selector02, another genuine input-driven source action:
       Marle faces left but her arrow faces up at Gato's raised centre. */
    actor(&a, 1, 176, 110, 2);
    actor(&t, 402, 143, 86, 3);
    CHECK(battle_anim_begin(&s, &a, &t, CT_ANIM_PC_ATTACK, 0, 0));
    for (i = 1; i <= 75; i++) {
        int ex, ey, cell;
        flags = battle_anim_tick(&s, &a);
        cell = battle_anim_crossbow_effect(&s, &ex, &ey);
        if (i == 23) {
            CHECK(a.animation == 0x37 && a.facing == 2);
        }
        if (i == 33) {
            CHECK(a.animation == 0x8C);
        }
        if (i == 43) {
            CHECK(a.animation == 0x8D);
        }
        if (i == 44) {
            CHECK(cell == 0 && ex == 149 && ey == 54);
        }
        if (i == 45 || i == 46) {
            CHECK(cell == 0 && ex == 139 && ey == 38);
        }
        if (i == 47) {
            CHECK(cell == -1);
        }
        if (i == 50) {
            CHECK(cell == 1 && ex == 135 && ey == 30);
        }
        if (i == 52) {
            CHECK(cell == 2 && ex == 135 && ey == 30);
        }
        if (i == 54) {
            CHECK(cell == 3 && ex == 135 && ey == 30);
        }
        if (i == 60) {
            CHECK(a.animation == 0xD9);
        }
        if (i == 62) {
            CHECK(flags & CT_ANIM_STRIKE);
        }
    }
    /* Genuine read-only SNES Gato trace: PC foot176,110, victim136,115,
       source9708/9713=(0,-48). Its critical shoots twice and retains
       the16px mover's residue, so impact is136,64 rather than128,59. */
    actor(&a, 1, 176, 110, 2);
    actor(&t, 402, 136, 115, 1);
    CHECK(battle_anim_begin(&s, &a, &t, CT_ANIM_PC_ATTACK, 0, 1));
    for (i = 1; i <= 76; i++) {
        int ex, ey, cell;
        flags = battle_anim_tick(&s, &a);
        cell = battle_anim_crossbow_effect(&s, &ex, &ey);
        if (i == 28) {
            CHECK(a.animation == 0x37);
        }
        if (i == 41) {
            CHECK(a.animation == 0x8C);
        }
        if (i == 51) {
            CHECK(a.animation == 0x8D && cell == 4 && ex == 136 && ey == 64);
        }
        if (i == 53) {
            CHECK(cell == 4 && ex == 168 && ey == 86);
        }
        if (i == 54) {
            CHECK(cell == 4 && ex == 152 && ey == 75);
        }
        if (i == 55) {
            CHECK(cell == 4 && ex == 136 && ey == 64);
        }
        if (i == 59) {
            CHECK(cell == 1 && ex == 136 && ey == 64);
        }
        if (i == 61) {
            CHECK(cell == 2 && ex == 136 && ey == 64);
        }
        if (i == 63) {
            CHECK(cell == 3 && ex == 136 && ey == 64);
        }
        if (i == 68) {
            CHECK(a.animation == 0xD9);
        }
        if (i == 70) {
            CHECK(flags & CT_ANIM_STRIKE);
        }
    }
    for (i = 0; i < 3; i++) {
        unsigned n;
        int ex, ey;
        actor(&a, 1, 128, 128, 2);
        actor(&t, 268, 168 + (int)i, 128, 3);
        CHECK(battle_anim_begin(&s, &a, &t, CT_ANIM_PC_ATTACK, 0, (uint8_t)(i == 2)));
        CHECK(s.crossbow == (i ? 1 : 2));
        hits = done = 0;
        for (n = 0; n < 200 && !done; n++) {
            flags = battle_anim_tick(&s, &a);
            if (i) {
                CHECK(a.x == 128 && a.y == 128);
            } else {
                CHECK(a.x >= 128 && a.x <= 144 && a.y == 128);
            }
            if (!i) {
                CHECK(battle_anim_crossbow_effect(&s, &ex, &ey) == -1);
            }
            if (flags & CT_ANIM_STRIKE) {
                ++hits;
            }
            if (flags & CT_ANIM_COMPLETE) {
                ++done;
            }
        }
        CHECK(hits == 1 && done == 1 && s.frame == (i == 2 ? 146 : i ? 137 : 132));
        CHECK(a.x == 128 && a.y == 128);
    }
    /* Original close selector03: cardinal arena-cell engage, re-aim from
       the arrival cell, full raw stock-strike animation, then home snap. */
    actor(&a, 1, 176, 110, 2);
    actor(&t, 402, 145, 87, 3);
    CHECK(battle_anim_begin(&s, &a, &t, CT_ANIM_PC_ATTACK, 0, 0) && s.crossbow == 2);
    for (i = 1; i <= 132; i++) {
        int ex, ey;
        flags = battle_anim_tick(&s, &a);
        CHECK(battle_anim_crossbow_effect(&s, &ex, &ey) == -1);
        CHECK(a.y == 110);
        if (i == 23) {
            CHECK(a.x == 176 && a.animation == 0x24 && a.facing == 2);
        }
        if (i == 24) {
            CHECK(a.x == 174);
        }
        if (i == 29) {
            CHECK(a.x == 164 && a.animation == 0x25);
        }
        if (i == 31) {
            CHECK(a.x == 160 && s.arrival == 31);
        }
        if (i == 32) {
            CHECK(a.x == 160 && a.facing == 0);
        }
        if (i == 34) {
            CHECK(a.animation == 0x2D);
        }
        if (i == 49) {
            CHECK(a.animation == 0x90);
        }
        if (i == 54) {
            CHECK(flags & CT_ANIM_STRIKE);
        }
        if (i == 59) {
            CHECK(a.animation == 0x91);
        }
        if (i == 79) {
            CHECK(a.animation == 0x6F && a.x == 160);
        }
        if (i == 81) {
            CHECK(a.x == 176);
        }
        if (i == 82) {
            CHECK(a.facing == 2);
        }
        if (i == 84) {
            CHECK(a.animation == 0xD9);
        }
        if (i == 132) {
            CHECK(flags & CT_ANIM_COMPLETE);
        }
    }

    /* CD:9EDA's Gato song is stationary and only turns at72:0D's
       casting beat. The source action's victims flinch long before the
       late ShowDamage marker; all flags remain single edge events. */
    for (i = 0; i < 4; i++) {
        unsigned n, flinches = 0, idles = 0;
        int dx = i == 2 ? -64 : i == 3 ? 64 : 0, dy = i == 0 ? -64 : i == 1 ? 64 : 0;
        actor(&a, 402, 128, 128, 3);
        a.animation = 0x71;
        a.animation_mode = 3;
        actor(&t, 0, 128 + dx, 128 + dy, 2);
        CHECK(battle_anim_begin(&s, &a, &t, CT_ANIM_ENEMY_TECH, 0x10, 0));
        CHECK(s.active && s.limit == 309 && s.home_facing == 3);
        hits = beats = done = 0;
        for (n = 1; n <= 309; n++) {
            flags = battle_anim_tick(&s, &a);
            CHECK(s.frame == n);
            CHECK(a.x == 128 && a.y == 128 && a.fixed_x == 2048 &&
                  a.fixed_y == 2047); /* never placed: the helper's word */
            CHECK(a.facing == (n < 41 ? 3 : i));
            if (n < 44) {
                CHECK(a.animation == 0x71);
            } else if (n < 243) {
                /* Independent55-frame raw-dwell fixture. Cursor4 keeps
                   the repeated14 for the final five-frame interval. */
                unsigned phase = (n - 44) % 55;
                unsigned cursor = phase < 15   ? 0
                                  : phase < 30 ? 1
                                  : phase < 45 ? 2
                                  : phase < 50 ? 3
                                               : 4;
                static const uint8_t expected[5] = {13, 14, 15, 14, 14};
                CHECK(s.pose.window == 0x18 && s.pose.cursor == cursor);
                CHECK(s.pose.mode == CT_POSE_LOOP && a.animation == expected[cursor]);
            } else {
                CHECK(a.animation == 1 + i * 3 && s.pose.mode == CT_POSE_OFF);
            }
            if (flags & CT_ANIM_TARGET_FLINCH) {
                ++flinches;
                CHECK(n == 42);
            }
            if (flags & CT_ANIM_TARGET_IDLE) {
                ++idles;
                CHECK(n == 223);
            }
            if (flags & CT_ANIM_STRIKE) {
                ++hits;
                CHECK(n == 244);
            }
            if (flags & CT_ANIM_BEAT) {
                ++beats;
            }
            if (flags & CT_ANIM_COMPLETE) {
                ++done;
                CHECK(n == 309 && !s.active);
            } else {
                CHECK(s.active);
            }
        }
        CHECK(hits == 1 && done == 1 && flinches == 1 && idles == 1 && !beats);
        CHECK(!battle_anim_tick(&s, &a) && s.frame == 309 && a.facing == i);
    }
    /* Genuine source foot143,86: independently staggered five notes,
       exact6-frame atlas loop, and signed source-plane motion. The
       up-right note ends early at arena Ytile0, retaining its outside
       point until the source stop/cleanup pass; no GBA camera bound is
       allowed to kill it sooner. */
    actor(&a, 402, 143, 86, 1);
    actor(&t, 1, 176, 110, 2);
    CHECK(battle_anim_begin(&s, &a, &t, CT_ANIM_ENEMY_TECH, 0x10, 0));
    for (i = 0; i <= 207; i++) {
        static const uint8_t first[5] = {44, 77, 106, 62, 109};
        static const uint8_t absent[5] = {142, 165, 203, 159, 206};
        static const uint8_t cells[4] = {0, 1, 2, 1};
        unsigned j, visible = 0;
        int x, y, cell;
        s.frame = (uint16_t)i;
        for (j = 0; j < 5; j++) {
            cell = battle_anim_gato_song_effect(&s, j, &x, &y);
            if (i < first[j] || i >= absent[j]) {
                CHECK(cell == -1);
            } else {
                CHECK(cell == cells[((i - first[j]) / 6) & 3]);
                ++visible;
                if (i == first[j]) {
                    CHECK(x == 144 && y == 37);
                }
                if (j == 0 && i == 46) {
                    CHECK(x == 144 && y == 37);
                }
                if (j == 0 && i == 48) {
                    CHECK(x == 145 && y == 37);
                }
                if (j == 1 && i == 79) {
                    CHECK(x == 144 && y == 36); /* negative fractional floor */
                }
                if (j == 2 && i == 109) {
                    CHECK(x == 145 && y == 38);
                }
                if (j == 3 && i == 65) {
                    CHECK(x == 145 && y == 37);
                }
                if (j == 4 && i == 112) {
                    CHECK(x == 145 && y == 36);
                }
                if (i == (unsigned)absent[j] - 1) {
                    static const uint8_t last_x[5] = {190, 173, 177, 187, 187};
                    static const uint8_t last_y[5] = {37, 7, 70, 54, 19};
                    CHECK(x == last_x[j] && y == last_y[j]);
                }
            }
        }
        if (i >= 109 && i < 142) {
            CHECK(visible == 5);
        }
    }
    {
        int x = 111, y = 222;
        CHECK(battle_anim_gato_song_effect(&s, 5, &x, &y) == -1 && x == 111 && y == 222);
        s.frame = 100;
        s.active = 0;
        CHECK(battle_anim_gato_song_effect(&s, 0, &x, &y) == -1);
    }
    CHECK(!battle_anim_begin(&s, &a, &t, CT_ANIM_ENEMY_TECH, 0x09, 0) && !s.active);
    CHECK(!battle_anim_begin(&s, &a, &t, CT_ANIM_ENEMY_TECH, 0x11, 0) && !s.active);
    actor(&a, 268, 128, 128, 3);
    CHECK(!battle_anim_begin(&s, &a, &t, CT_ANIM_ENEMY_TECH, 0x10, 0) && !s.active);

    /* CF:F978: Slash's first diagonal leg ends at (130,132).
       A field foot of128 with fraction15 still has battle foot127. */
    actor(&a, 413, 136, 128, 1);
    CHECK(battle_anim_enemy_init(&movement, &a, 0));
    CHECK(movement.base_y == 127);
    movement.cadence = 1;
    CHECK(battle_anim_enemy_arm(&movement, 0x16));
    CHECK(!battle_anim_enemy_tick(&movement, &a, 0, 0, 0));
    CHECK(movement.active && movement.base_y == 127);
    for (i = 0; i < 16 && movement.active; i++) {
        battle_anim_enemy_step(&movement, &a);
    }
    CHECK(!movement.active && a.x == 130 && a.y == 132);
    CHECK(a.fixed_y == 132 * 16);

    /* Original E4 enemy record0C byte9=21: one phase every two frames,
       CC:F544 reload16. Mover precedes the 4-of-5 mode-handler service. */
    battle_actor(&a, 268, 80, 128, 3);
    battle_actor(&t, 0, 144, 128, 2);
    CHECK(sizeof(movement) <= 30);
    CHECK(battle_anim_enemy_init(&movement, &a, 0));
    CHECK(movement.period == 2 && movement.step == 1 && movement.reload == 16 &&
          movement.cadence == 16);
    CHECK(battle_anim_enemy_arm(&movement, 1));
    /* Visits are1,2,3,4,6,...,19: the sixteenth handler count is frame19,
       not20. Stepper-before-handler then makes the first phase frame21. */
    for (i = 1; i <= 19; i++) {
        CHECK(!battle_anim_enemy_tick(&movement, &a, &t, 0, 0));
    }
    CHECK(a.x == 80 && a.y == 128 && movement.active && movement.angle == 0);
    CHECK(!battle_anim_enemy_tick(&movement, &a, &t, 0, 0));
    CHECK(battle_anim_enemy_tick(&movement, &a, &t, 0, 0) & CT_ENEMY_MOVED);
    CHECK(a.x == 80); /* +255/256 rounds down at the first positive phase. */
    for (i = 22; i <= 35; i++) {
        battle_anim_enemy_tick(&movement, &a, &t, 0, 0);
    }
    CHECK(a.x == 87 && a.y == 128 && !movement.active && movement.phase == 0);
    done = 0;
    for (i = 0; i < 200 && !done; i++) {
        flags = battle_anim_enemy_tick(&movement, &a, &t, 0, 0);
        if (flags & CT_ENEMY_ARRIVED) {
            done = 1;
        }
    }
    CHECK(done && a.x == 115 && a.y == 128 && movement.arrived && !movement.active);
    CHECK((t.x - a.x) * (t.x - a.x) <= 32 * 32);
    for (i = 0; i < 50; i++) {
        CHECK(!battle_anim_enemy_tick(&movement, &a, &t, 0, 0) && a.x == 115);
    }
    CHECK(battle_anim_enemy_arm(&movement, 6));
    done = 0;
    for (i = 0; i < 300 && !done; i++) {
        int previous = a.x;
        flags = battle_anim_enemy_tick(&movement, &a, &t, 0, 0);
        CHECK(a.x >= previous - 1 && a.x <= previous + 1);
        if (flags & CT_ENEMY_ARRIVED) {
            done = 1;
        }
    }
    CHECK(done && a.x >= 76 && a.x <= 84 && a.y == 128);
    CHECK(movement.reference_x == 80 && movement.reference_y == 128);
    /* No path is fabricated through an obstacle: projected blocked segments
       retain the source axis-quantized deflection and move no pixels. */
    battle_actor(&a, 268, 80, 128, 3);
    battle_actor(&t, 0, 144, 128, 2);
    CHECK(battle_anim_enemy_init(&movement, &a, 0) && battle_anim_enemy_arm(&movement, 1));
    done = 0;
    hits = 0;
    for (i = 0; i < 60; i++) {
        flags = battle_anim_enemy_tick(&movement, &a, &t, move_blocked, &hits);
        if (flags & CT_ENEMY_BLOCKED) {
            ++done;
        }
        CHECK(a.x == 80 && a.y == 128);
    }
    CHECK(done == 3 && hits == 3 && movement.deflected && !movement.active);
    CHECK(!battle_anim_enemy_arm(&movement, 0x20) && movement.mode == 1);

    /* C1:4021 points at the fixed arena centre and starts the normal
       phase stepper without a target, collision test or arrival latch. */
    battle_actor(&a, 268, 180, 180, 3);
    CHECK(battle_anim_enemy_init(&movement, &a, 0));
    movement.reference_x = 128;
    movement.reference_y = 112;
    movement.cadence = 1;
    hits = 0;
    CHECK(battle_anim_enemy_arm(&movement, 0x19));
    flags = battle_anim_enemy_tick(&movement, &a, 0, move_blocked, &hits);
    CHECK(!flags && movement.active && !movement.arrived && !hits);
    CHECK(movement.angle == battle_anim_bearing(180, 180, 128, 112));
    CHECK(a.facing == (event_mover_table[0x400 + movement.angle] & 3));
    {
        static const uint8_t charge_modes[3] = {0x1b, 0x1e, 0x1f};
        unsigned j;
        battle_actor(&t, 0, 144, 128, 2);
        for (j = 0; j < 3; j++) {
            battle_actor(&a, 268, 80, 128, 3);
            CHECK(battle_anim_enemy_init(&movement, &a, 0));
            movement.cadence = 1;
            hits = 0;
            CHECK(battle_anim_enemy_arm(&movement, charge_modes[j]));
            flags = battle_anim_enemy_tick(&movement, &a, &t, move_blocked, &hits);
            CHECK((flags & (CT_ENEMY_BLOCKED | CT_ENEMY_ARRIVED)) ==
                  (CT_ENEMY_BLOCKED | CT_ENEMY_ARRIVED));
        }
        for (j = 0x1c; j <= 0x1d; j++) {
            battle_actor(&a, 268, 80, 128, 3);
            CHECK(battle_anim_enemy_init(&movement, &a, 0));
            movement.cadence = 1;
            CHECK(battle_anim_enemy_arm(&movement, (uint8_t)j));
            CHECK(battle_anim_enemy_tick(&movement, &a, &t, 0, 0) & CT_ENEMY_ARRIVED);
        }
    }

    /* Source C1:3827 mode05 commits arrival without approaching. Mode04
       preserves the recorded foot, then restores the saved mode on motion. */
    battle_actor(&a, 331, 80, 128, 3);
    battle_actor(&t, 0, 144, 128, 2);
    CHECK(battle_anim_enemy_init(&movement, &a, 0));
    movement.cadence = 1;
    CHECK(battle_anim_enemy_arm(&movement, 5));
    CHECK(battle_anim_enemy_tick(&movement, &a, &t, 0, 0) & CT_ENEMY_ARRIVED);
    CHECK(a.x == 80 && a.y == 128 && movement.saved_mode == 5 && movement.arrived);
    CHECK(battle_anim_enemy_arm(&movement, 4) && movement.arrived);
    movement.cadence = 1;
    CHECK(!battle_anim_enemy_tick(&movement, &a, &t, 0, 0) && movement.mode == 4);
    t.x = 145;
    movement.cadence = 1;
    CHECK(!battle_anim_enemy_tick(&movement, &a, &t, 0, 0));
    CHECK(movement.mode == 5 && !movement.arrived);

    /* C1:3E33 captures centre(selfX,selfY+16), angleC0. Every handler
       increments16; blocked mode0A rewinds30 and reverses, not axis-turns. */
    battle_actor(&a, 328, 128, 128, 3);
    battle_actor(&t, 0, 208, 160, 2);
    CHECK(battle_anim_enemy_init(&movement, &a, 0));
    movement.cadence = 1;
    CHECK(battle_anim_enemy_arm(&movement, 0x0A));
    CHECK(!battle_anim_enemy_tick(&movement, &a, &t, 0, 0));
    CHECK(movement.formation && movement.reference_x == 128 && movement.reference_y == 144);
    CHECK(movement.orbit_angle == 0xD0 && !movement.ellipse_direction && movement.active);
    battle_actor(&a, 328, 128, 128, 3);
    CHECK(battle_anim_enemy_init(&movement, &a, 0));
    movement.cadence = 1;
    hits = 0;
    CHECK(battle_anim_enemy_arm(&movement, 0x0A));
    CHECK(battle_anim_enemy_tick(&movement, &a, &t, move_blocked, &hits) & CT_ENEMY_BLOCKED);
    CHECK(hits == 1 && movement.orbit_angle == 0xA0 && movement.ellipse_direction == 1);
    CHECK(a.x == 128 && a.y == 128 && !movement.active && !movement.deflected);

    /* C1:3E33 reverses $A61D independently of C1:3BC2's $A5F4. */
    CHECK(!movement.orbit_direction && movement.ellipse_direction);
    battle_actor(&a, 328, 33, 94, 3);
    battle_actor(&t, 0, 46, 137, 2);
    movement.cadence = 1;
    CHECK(battle_anim_enemy_arm(&movement, 0x0F));
    CHECK(!battle_anim_enemy_tick(&movement, &a, &t, 0, 0));
    CHECK(movement.active && movement.angle == 18);
    CHECK(!movement.orbit_direction && movement.ellipse_direction);

    /* Wander0E uses radius64 and orbit at distance<=16 from its radial
       reference. It walks around the victim instead of latching arrival. */
    battle_actor(&a, 286, 80, 128, 3);
    battle_actor(&t, 0, 144, 128, 2);
    CHECK(battle_anim_enemy_init(&movement, &a, 0));
    movement.cadence = 1;
    CHECK(battle_anim_enemy_arm(&movement, 0x0E));
    CHECK(!battle_anim_enemy_tick(&movement, &a, &t, 0, 0));
    CHECK(movement.reference_x == 80 && movement.reference_y == 128 && !movement.arrived &&
          movement.active);
    done = 0;
    for (i = 0; i < 100; i++) {
        flags = battle_anim_enemy_tick(&movement, &a, &t, 0, 0);
        CHECK(!(flags & (CT_ENEMY_MOVE_UNSUPPORTED | CT_ENEMY_ARRIVED)));
        if (a.y != 128) {
            done = 1;
        }
    }
    CHECK(done && !movement.arrived);

    /* C1:3B1D skips the settle test for mode10's128-pixel retreat. */
    battle_actor(&a, 284, 80, 128, 3);
    battle_actor(&t, 0, 144, 128, 2);
    CHECK(battle_anim_enemy_init(&movement, &a, 0));
    movement.cadence = 1;
    CHECK(battle_anim_enemy_arm(&movement, 0x10));
    CHECK(!battle_anim_enemy_tick(&movement, &a, &t, 0, 0));
    CHECK(movement.reference_x == 16 && !movement.arrived && movement.active);
    for (i = 0; i < 40; i++) {
        flags = battle_anim_enemy_tick(&movement, &a, &t, 0, 0);
        CHECK(!(flags & CT_ENEMY_ARRIVED));
    }
    CHECK(a.x < 80);
    /* C1/38BF charge: a block completes arrival and records the victim,
       rather than deflecting as class1 does. */
    battle_actor(&a, 268, 80, 128, 3);
    battle_actor(&t, 0, 144, 128, 2);
    CHECK(battle_anim_enemy_init(&movement, &a, 0));
    movement.cadence = 1;
    hits = 0;
    CHECK(battle_anim_enemy_arm(&movement, 7));
    flags = battle_anim_enemy_tick(&movement, &a, &t, move_blocked, &hits);
    CHECK((flags & (CT_ENEMY_BLOCKED | CT_ENEMY_ARRIVED)) == (CT_ENEMY_BLOCKED | CT_ENEMY_ARRIVED));
    CHECK(!movement.active && !movement.deflected && movement.saved_mode == 7 &&
          movement.target_x == 144);
    /* C1/3959 axis charge settles in the same32-pixel cell. */
    battle_actor(&a, 268, 80, 128, 3);
    battle_actor(&t, 0, 144, 140, 2);
    CHECK(battle_anim_enemy_init(&movement, &a, 0));
    movement.cadence = 1;
    CHECK(battle_anim_enemy_arm(&movement, 8));
    CHECK(battle_anim_enemy_tick(&movement, &a, &t, 0, 0) & CT_ENEMY_ARRIVED);
    CHECK(!movement.active && a.x == 80 && a.y == 128 && movement.angle == 0x40);
    /* C1/3F5A: compass movement keeps its own eight bearings/facing
       overrides and never records a victim foot at a blocked segment. */
    {
        static const uint8_t angles[8] = {0xC0, 0x40, 0, 0x80, 0x20, 0x60, 0xA0, 0xE0};
        static const uint8_t faces[8] = {0, 1, 3, 2, 3, 1, 2, 0};
        unsigned mode;
        for (mode = 0x11; mode <= 0x18; mode++) {
            battle_actor(&a, 268, 80, 128, 3);
            CHECK(battle_anim_enemy_init(&movement, &a, 0));
            movement.cadence = 1;
            hits = 0;
            CHECK(battle_anim_enemy_arm(&movement, (uint8_t)mode));
            flags = battle_anim_enemy_tick(&movement, &a, &t, move_blocked, &hits);
            CHECK((flags & CT_ENEMY_BLOCKED) && movement.arrived && !movement.active);
            CHECK(movement.angle == angles[mode - 0x11] && a.facing == faces[mode - 0x11]);
            CHECK(!movement.saved_mode && !movement.target_x && !movement.target_y);
        }
    }
    battle_actor(&a, 0, 80, 128, 3);
    CHECK(!battle_anim_enemy_init(&movement, &a, 0));
    return 0;
}
