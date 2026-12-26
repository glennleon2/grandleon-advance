#include "title_intro.h"
#include "boot_assets.h"
#include "game.h"
#include <stdint.h>
#include <string.h>

uint32_t title_test_count, title_test_fail_line;
uint32_t title_test_trace[8];
static CtTitleIntro fixture;
#define CHECK(c)                             \
    do {                                     \
        ++title_test_count;                  \
        if (!(c)) {                          \
            title_test_fail_line = __LINE__; \
            return 1;                        \
        }                                    \
    } while (0)

static uint32_t hash_part(uint32_t hash, const void *data, unsigned count)
{
    const uint8_t *bytes = data;
    while (count--) {
        hash = (hash ^ *bytes++) * 16777619u;
    }
    return hash;
}

static uint32_t state_hash(const CtTitleIntro *t)
{
    uint32_t h = 2166136261u;
#define HASH(member) h = hash_part(h, &t->member, sizeof(t->member))
    HASH(scr[0].reg);
    h = hash_part(h, t->scr[0].ctr, 14);
    HASH(scr[0].ip);
    HASH(scr[0].ret);
    HASH(task);
    HASH(vbl);
    /* $00FE is temporary arithmetic scratch, overwritten by the original
       dispatcher after the pendulum task; it is not carried to the next tick. */
    h = hash_part(h, t->cell, sizeof(t->cell) - sizeof(t->cell[CT_TI_CFE]));
    HASH(slide);
    HASH(tgt);
    HASH(wave);
    HASH(oam);
    HASH(f);
    HASH(palShadow);
#undef HASH
    return h;
}

uint32_t title_run_tests(void)
{
    unsigned frame, checkpoint = 0;
    memset(&fixture, 0, sizeof(fixture));
    CtTitleIntroReset(&fixture);
    for (frame = 0; frame <= 1900; frame++) {
        CHECK(CtTitleIntroTick(&fixture));
        if (checkpoint < sizeof(ctTitleTestFrames) / sizeof(ctTitleTestFrames[0]) &&
            frame == ctTitleTestFrames[checkpoint]) {
            uint32_t actual = state_hash(&fixture);
            title_test_trace[0] = frame;
            title_test_trace[1] = actual;
            title_test_trace[2] = ctTitleTestHashes[checkpoint];
            title_test_trace[3] = fixture.scr[0].ip;
            CHECK(actual == ctTitleTestHashes[checkpoint]);
            ++checkpoint;
        }
        if (frame == 0) {
            CHECK(fixture.mode == 7);
        }
        if (frame == 800) {
            CHECK(fixture.mode == 2);
        }
    }
    CHECK(checkpoint == sizeof(ctTitleTestFrames) / sizeof(ctTitleTestFrames[0]));
    CHECK(fixture.mode == 2 && !fixture.done);
    /* Idle: the original script blocks Start ($6E), fades out by itself at
       title tick 2010 ($08) and hands over to the attract demo, never the field. */
    for (; frame < 2100 && CtTitleIntroTick(&fixture); frame++) {}
    title_test_trace[4] = frame;
    title_test_trace[5] = fixture.cell[CT_TI_C08];
    CHECK(fixture.done && !fixture.exitFlag && fixture.cell[CT_TI_C6E] == 1);
    CHECK(fixture.cell[CT_TI_C08] == 2010 && !fixture.bri);
    CtTitleIntroInput(&fixture, 0x1000); /* Start fades out once, then finishes. */
    for (frame = 0; frame < 30 && CtTitleIntroTick(&fixture); frame++) {}
    CHECK(fixture.done && frame < 20);
    CtTitleIntroReset(&fixture);
    CtTitleIntroInput(&fixture, 0x80); /* Held A from boot. */
    for (frame = 0; frame < 45; frame++) {
        CHECK(CtTitleIntroTick(&fixture));
    }
    CHECK(!fixture.done);
    for (; frame < 90 && CtTitleIntroTick(&fixture); frame++) {}
    CHECK(fixture.done && frame < 80);
    return 0;
}
