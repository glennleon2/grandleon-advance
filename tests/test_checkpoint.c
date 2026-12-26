#include "checkpoint.h"
#include "world.h"
#include "save.h"
#include <stddef.h>
#include <string.h>

/* Reuse the completed world suite's arena: a second WorldState would exhaust
   the regression cartridge's EWRAM. The scenario loader never uses FRAM. */
extern EventVm *world_test_events(void);
uint32_t checkpoint_test_count, checkpoint_test_fail_line;
#define CHECK(c)                                  \
    do {                                          \
        ++checkpoint_test_count;                  \
        if (!(c)) {                               \
            checkpoint_test_fail_line = __LINE__; \
            return 1;                             \
        }                                         \
    } while (0)

static uint32_t digest(const void *data, unsigned size)
{
    const uint8_t *p = data;
    uint32_t hash = 2166136261u;
    while (size--) {
        hash = (hash ^ *p++) * 16777619u;
    }
    return hash;
}

static uint32_t battery_digest(void)
{
    const volatile uint8_t *p = (const volatile uint8_t *)0x0e000000u;
    uint32_t hash = 2166136261u;
    unsigned i;
    for (i = 0; i < CT_SAVE_FRAM_BYTES; i++) {
        hash = (hash ^ p[i]) * 16777619u;
    }
    return hash;
}

static int prepare_encounter(WorldState *w, unsigned index, unsigned frames)
{
    CHECK(checkpoint_load(w, index));
    for (unsigned frame = 0; frame < frames; ++frame) {
        (void)checkpoint_input(w, 0);
    }
    CHECK(checkpoint_status() == CT_CHECKPOINT_RUNNING);
    w->events.player_locked = 0;
    w->events.dialogue_active = 0;
    w->events.special_active = 0;
    return 0;
}

static int encounter_sequence(WorldState *w, unsigned index, unsigned frames)
{
    enum { INPUT_SAMPLE_FRAMES = 20 };

    unsigned presses = 0;
    unsigned keys;
    uint32_t initial;

    CHECK(prepare_encounter(w, index, frames) == 0);
    keys = checkpoint_input(w, 0);
    CHECK(keys == 0 || keys == GAME_KEY_A);
    CHECK(checkpoint_status() == CT_CHECKPOINT_RUNNING);
    w->battle.phase = BATTLE_RUNNING;
    initial = digest(w, sizeof(*w));
    for (unsigned frame = 0; frame < INPUT_SAMPLE_FRAMES; ++frame) {
        keys = checkpoint_input(w, 0);
        CHECK(keys == 0 || keys == GAME_KEY_A);
        presses += keys == GAME_KEY_A;
    }
    CHECK(presses == 1 && digest(w, sizeof(*w)) == initial);
    CHECK(checkpoint_status() == CT_CHECKPOINT_RUNNING);
    w->battle.phase = BATTLE_VICTORY;
    (void)checkpoint_input(w, 0);
    CHECK(checkpoint_status() == CT_CHECKPOINT_RUNNING);
    w->battle.phase = BATTLE_OFF;
    w->events.player_locked = 1;
    (void)checkpoint_input(w, 0);
    CHECK(checkpoint_status() == CT_CHECKPOINT_RUNNING);
    w->events.player_locked = 0;
    w->events.dialogue_active = 1;
    (void)checkpoint_input(w, 0);
    CHECK(checkpoint_status() == CT_CHECKPOINT_RUNNING);
    w->events.dialogue_active = 0;
    w->events.special_active = 1;
    (void)checkpoint_input(w, 0);
    CHECK(checkpoint_status() == CT_CHECKPOINT_RUNNING);
    w->events.special_active = 0;
    (void)checkpoint_input(w, 0);
    w->battle.phase = BATTLE_RUNNING;
    CHECK(checkpoint_input(w, GAME_KEY_RIGHT) == GAME_KEY_RIGHT);
    CHECK(checkpoint_status() == CT_CHECKPOINT_READY);
    return 0;
}

/* The player's A turns pages once a checkpoint has nothing left but presses. */
static int presses_pass(WorldState *w)
{
    unsigned index = 0;

    while (index < checkpoint_count() && strcmp(checkpoint_get(index)->id, "boss-mother-brain")) {
        ++index;
    }
    CHECK(checkpoint_load(w, index));
    w->events.dialogue_active = 0;
    CHECK(!(checkpoint_input(w, GAME_KEY_DOWN) & GAME_KEY_DOWN));
    w->events.dialogue_active = 1;
    CHECK(checkpoint_input(w, GAME_KEY_A) == GAME_KEY_A &&
          checkpoint_status() == CT_CHECKPOINT_RUNNING);
    w->events.dialogue_active = 0;
    checkpoint_cancel();
    return 0;
}

static int encounter_failures(WorldState *w, unsigned index, unsigned frames, unsigned limit)
{
    CHECK(prepare_encounter(w, index, frames) == 0);
    w->battle.phase = BATTLE_DEFEAT;
    CHECK(checkpoint_input(w, 0) == 0);
    CHECK(checkpoint_status() == CT_CHECKPOINT_FAILED);
    CHECK(prepare_encounter(w, index, frames) == 0);
    for (unsigned frame = 0; frame <= limit && checkpoint_preparing(); ++frame) {
        (void)checkpoint_input(w, 0);
    }
    CHECK(checkpoint_status() == CT_CHECKPOINT_FAILED);
    CHECK(prepare_encounter(w, index, frames) == 0);
    w->battle.phase = BATTLE_RUNNING;
    CHECK(checkpoint_input(w, GAME_KEY_B) == GAME_KEY_B);
    CHECK(checkpoint_status() == CT_CHECKPOINT_IDLE && w->battle.phase == BATTLE_RUNNING);
    CHECK(prepare_encounter(w, index, frames) == 0);
    (void)checkpoint_input(w, 0);
    CHECK(checkpoint_status() == CT_CHECKPOINT_RUNNING);
    checkpoint_cancel();
    return 0;
}

static int encounter_steps(WorldState *w)
{
    for (unsigned index = 0; index < checkpoint_count(); ++index) {
        const CtCheckpoint *c = checkpoint_get(index);
        unsigned frames = 0;

        for (unsigned step = 0; step < c->step_count; ++step) {
            if (c->steps[step].kind == CT_CHECKPOINT_ENCOUNTER) {
                CHECK(encounter_sequence(w, index, frames) == 0);
                CHECK(encounter_failures(w, index, frames, c->steps[step].frames) == 0);
                return 0;
            }
            frames += c->steps[step].frames;
        }
    }
    CHECK(0);
    return 1;
}

uint32_t checkpoint_run_tests(void)
{
    WorldState *w = (WorldState *)((char *)world_test_events() - offsetof(WorldState, events));
    unsigned i, j, battles = 0;
    uint32_t battery = battery_digest();
    checkpoint_test_count = checkpoint_test_fail_line = 0;
    CHECK(checkpoint_count() > 6);
    CHECK(!checkpoint_get(checkpoint_count()) && !checkpoint_get(~0u));
    for (i = 0; i < checkpoint_count(); i++) {
        const CtCheckpoint *c = checkpoint_get(i);
        uint32_t initial;
        CHECK(c && c->id && c->id[0] && c->label && c->label[0] && c->description);
        for (j = 0; j < i; j++) {
            CHECK(strcmp(c->id, checkpoint_get(j)->id) != 0);
        }
        CHECK(checkpoint_load(w, i));
        CHECK(w->scene && w->scene->id == c->scene && !w->events.fault && !w->frontier_scene);
        CHECK(w->events.priority_context == w && w->events.mover_context == w);
        CHECK(checkpoint_status() == (c->step_count ? CT_CHECKPOINT_RUNNING : CT_CHECKPOINT_READY));
        initial = digest(w, sizeof(*w));
        /* A reset must clear leftover event/battle/transient state as well as
           restoring coordinates and the visible story byte. */
        w->events.global[511] ^= 0xa5;
        w->events.local[17] ^= 0x5a;
        w->events.system[0x2603] ^= 31;
        w->battle.attacks = 731;
        w->player.x += 11;
        w->transitions = 9999;
        w->menu = 8;
        CHECK(checkpoint_load(w, i));
        CHECK(digest(w, sizeof(*w)) == initial);
        CHECK(!checkpoint_load(w, checkpoint_count()));
        CHECK(digest(w, sizeof(*w)) == initial);
        CHECK(!checkpoint_load(w, ~0u));
        CHECK(digest(w, sizeof(*w)) == initial);
        checkpoint_cancel();
        CHECK(checkpoint_status() == CT_CHECKPOINT_IDLE);
        CHECK(digest(w, sizeof(*w)) == initial);
        CHECK(checkpoint_input(w, GAME_KEY_RIGHT | GAME_KEY_B) == (GAME_KEY_RIGHT | GAME_KEY_B));
        if (!strcmp(c->id, "gato") || !strcmp(c->id, "blue-imps")) {
            unsigned ticks;
            CHECK(checkpoint_load(w, i));
            for (ticks = 0;
                 ticks < (unsigned)c->timeout + 4 && checkpoint_status() == CT_CHECKPOINT_RUNNING;
                 ticks++) {
                uint16_t keys = checkpoint_input(w, 0);
                CHECK(!(keys & ~0x03ffu));
                world_tick(w, keys);
                CHECK(!w->events.fault && !w->frontier_scene);
            }
            CHECK(checkpoint_status() == CT_CHECKPOINT_READY);
            CHECK(w->player.mode == GAME_MODE_BATTLE && w->battle.phase != BATTLE_UNSUPPORTED);
            CHECK(w->battle.present & 7);
            CHECK(w->battle.present & 0x7f8);
            CHECK(checkpoint_input(w, GAME_KEY_A) == GAME_KEY_A);
            CHECK(battery_digest() == battery);
            ++battles;
        }
    }
    CHECK(battles == 2);
    CHECK(presses_pass(w) == 0);
    CHECK(encounter_steps(w) == 0);
    /* One battery hash after every load: a load that wrote the save would
       still change it, without re-reading 32 KiB of FRAM per checkpoint. */
    CHECK(battery_digest() == battery);
    checkpoint_cancel();
    return 0;
}
