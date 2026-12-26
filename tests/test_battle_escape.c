#include "battle_escape.h"

uint32_t battle_escape_test_count, battle_escape_test_fail_line;
#define CHECK(c)                                     \
    do {                                             \
        ++battle_escape_test_count;                  \
        if (!(c)) {                                  \
            battle_escape_test_fail_line = __LINE__; \
            return 1;                                \
        }                                            \
    } while (0)

uint32_t battle_escape_run_tests(void)
{
    CtBattleEscape s;
    unsigned i;
    battle_escape_test_count = battle_escape_test_fail_line = 0;
    ct_battle_escape_init(&s);
    CHECK(!ct_battle_escape_tick(&s, 1, 0, 0x02) && s.frames == 0);
    for (i = 1; i < 120; ++i) {
        CHECK(!ct_battle_escape_tick(&s, 1, 0, 0x02) && s.frames == i);
    }
    CHECK(ct_battle_escape_tick(&s, 1, 0, 0x02) && s.frames == 120);
    /* Oracle forest: counter frozen for the complete action; the pad reader
       continues sampling, so a release during the action is seen on resume. */
    ct_battle_escape_init(&s);
    for (i = 0; i < 102; ++i) {
        CHECK(!ct_battle_escape_tick(&s, 1, 0, 0x02));
    }
    CHECK(s.frames == 101);
    for (i = 0; i < 178; ++i) {
        CHECK(!ct_battle_escape_tick(&s, 1, 1, 0x02) && s.frames == 101);
    }
    for (i = 102; i < 120; ++i) {
        CHECK(!ct_battle_escape_tick(&s, 1, 0, 0x02) && s.frames == i);
    }
    CHECK(ct_battle_escape_tick(&s, 1, 0, 0x02));
    CHECK(!ct_battle_escape_tick(&s, 0, 1, 0x02) && s.frames == 120);
    CHECK(!ct_battle_escape_tick(&s, 0, 0, 0x02) && s.frames == 0);
    ct_battle_escape_init(&s);
    /* Gato92 and Truce Canyon88 both carry the no-flee bit. Demo bit20 also
       suppresses the end dispatcher independently of the frame counter. */
    for (i = 0; i < 130; ++i) {
        CHECK(!ct_battle_escape_tick(&s, 1, 0, 0x92));
    }
    CHECK(s.frames == 129);
    CHECK(!ct_battle_escape_tick(&s, 1, 0, 0x88));
    CHECK(!ct_battle_escape_tick(&s, 1, 0, 0x20));
    CHECK(ct_battle_escape_tick(&s, 1, 0, 0x02));
    /* Release has one frame of auto-read latency, then resets progress. */
    CHECK(ct_battle_escape_tick(&s, 0, 0, 0x02));
    CHECK(!ct_battle_escape_tick(&s, 0, 0, 0x02) && s.frames == 0);
    return 0;
}
