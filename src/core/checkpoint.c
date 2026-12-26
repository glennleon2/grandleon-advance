#include "checkpoint.h"
#include "world.h"
#include "settings.h"
#include "battle_stats.h"
#include "battle_lab.h"
#include <string.h>

/* One runner belongs to the game's one live world. Presets and sequences live
   in ROM; this never reserves another WorldState or touches the save device. */
static const CtCheckpoint *running;
static uint32_t elapsed;
static uint16_t step_frames;
static uint8_t state, step_index;
static uint8_t encounter_state;

enum { ENCOUNTER_PENDING, ENCOUNTER_RUNNING, ENCOUNTER_WON };

unsigned checkpoint_count(void)
{
    return ct_checkpoint_count;
}

const CtCheckpoint *checkpoint_get(unsigned index)
{
    return index < ct_checkpoint_count ? ct_checkpoints + index : 0;
}

unsigned checkpoint_status(void)
{
    return state;
}

int checkpoint_preparing(void)
{
    return running != 0;
}

void checkpoint_cancel(void)
{
    running = 0;
    elapsed = step_frames = 0;
    step_index = 0;
    state = CT_CHECKPOINT_IDLE;
    encounter_state = ENCOUNTER_PENDING;
}

static void finish(unsigned result)
{
    running = 0;
    state = (uint8_t)result;
}

int checkpoint_load(WorldState *w, unsigned index)
{
    const CtCheckpoint *c = checkpoint_get(index);
    const CtOpeningScene *scene;
    unsigned i;
    if (!w || !c) {
        return 0;
    }
#ifdef CTA_DEVELOPER_MENU
    g_battle_lab.active = 0;
#endif
    scene = world_find_scene(c->scene);
    if (!scene || c->x < scene->x || c->y < scene->y || c->x >= scene->x + scene->width ||
        c->y >= scene->y + scene->height || c->facing > 3 || c->plane > 2) {
        return 0;
    }
    for (i = 0; i < c->patch_count; i++) {
        const CtCheckpointPatch *p = c->patches + i;
        if ((p->space != CT_CHECKPOINT_GLOBAL && p->space != CT_CHECKPOINT_SYSTEM) ||
            p->offset >= (p->space == CT_CHECKPOINT_GLOBAL ? 0x200 : 0x4000)) {
            return 0;
        }
    }
    world_init(w);
    /* Discard persistent bytes touched by the introduction's initializer.
       This is the same zeroed source-state baseline used by host fixtures. */
    memset(w->events.global, 0, sizeof(w->events.global));
    memset(w->events.system + 0x2000, 0, 0x1000);
    battle_stats_new_game(&w->events);
    settings_new_game(w->events.system, 0);
    /* Every persistent override is catalogued. Defaults are the same original
       character/equipment tables and names used by a genuine New Game. */
    for (i = 0; i < c->patch_count; i++) {
        const CtCheckpointPatch *p = c->patches + i;
        (p->space == CT_CHECKPOINT_GLOBAL ? w->events.global : w->events.system)[p->offset] =
            p->value;
    }
    event_roster_mark_recruited(&w->events);
    /* After the magic flags and roster: both gate what the rewards teach. */
    for (i = 0; i < 9; i++) {
        if (w->events.system[SAVED_PARTY + i] < 7) {
            battle_stats_scale(&w->events, w->events.system[SAVED_PARTY + i], c->level);
        }
    }
    w->events.global[STORY_CHAPTER] = c->story;
    w->events.scene = c->previous_scene;
    w->events.system[0x102] = c->previous_x;
    w->events.system[0x103] = c->previous_y;
    w->events.system[0x104] = c->facing;
    w->events.system[0x1f8] = c->rng;
    w->era = c->era;
    w->audio_count = 0;
    checkpoint_cancel();
    if (!world_resume(w, c->scene, (int16_t)c->x, (int16_t)c->y, c->facing)) {
        state = CT_CHECKPOINT_FAILED;
        return 0;
    }
    if (c->intro) {
        world_intro_begin(w);
    }
    if (c->plane) {
        w->plane = c->plane;
    }
    w->previous_keys = w->player.prev_keys = w->events.previous_keys = 0;
    w->menu = 0;
    w->player.mode = GAME_MODE_FIELD;
    state = c->step_count ? CT_CHECKPOINT_RUNNING : CT_CHECKPOINT_READY;
    if (c->step_count) {
        running = c;
    }
    return 1;
}

static void advance_step(void)
{
    step_frames = 0;
    encounter_state = ENCOUNTER_PENDING;
    if (++step_index >= running->step_count) {
        finish(CT_CHECKPOINT_READY);
    }
}

static uint16_t encounter_input(WorldState *w, const CtCheckpointStep *s)
{
    enum { ENCOUNTER_PRESS_PERIOD = 20 };

    /* A completed prelude must return free field control before the
       remaining input recipe can approach the target encounter. */
    if (w->battle.phase == BATTLE_DEFEAT || ++step_frames >= s->frames) {
        finish(CT_CHECKPOINT_FAILED);
        return 0;
    }
    if (w->battle.phase == BATTLE_RUNNING) {
        encounter_state = ENCOUNTER_RUNNING;
    } else if (w->battle.phase == BATTLE_VICTORY && encounter_state == ENCOUNTER_RUNNING) {
        encounter_state = ENCOUNTER_WON;
    }
    if (w->battle.phase == BATTLE_OFF && encounter_state == ENCOUNTER_WON &&
        !w->events.player_locked && !w->events.dialogue_active && !w->events.special_active) {
        advance_step();
        return 0;
    }
    /* Repeated A presses select ordinary attacks and acknowledge the
       original result windows; no combat state is replaced. */
    return elapsed % ENCOUNTER_PRESS_PERIOD == 0 ? GAME_KEY_A : 0;
}

/* Whether the recorded inputs still to come only press A. */
static int only_presses_left(void)
{
    for (unsigned i = step_index; i < running->step_count; ++i) {
        const CtCheckpointStep *s = running->steps + i;

        if (s->kind != CT_CHECKPOINT_WAIT && s->kind != CT_CHECKPOINT_BATTLE &&
            (s->kind != CT_CHECKPOINT_HOLD || (s->keys & ~GAME_KEY_A))) {
            return 0;
        }
    }
    return 1;
}

uint16_t checkpoint_input(WorldState *w, uint16_t user_keys)
{
    const CtCheckpointStep *s;
    uint16_t keys = 0;
    if (!running || !w) {
        return user_keys;
    }
    if (w->events.fault || w->frontier_scene || w->battle.phase == BATTLE_UNSUPPORTED ||
        ++elapsed > running->timeout) {
        finish(CT_CHECKPOINT_FAILED);
        return 0;
    }
    s = running->steps + step_index;
    if (w->battle.phase && s->kind != CT_CHECKPOINT_ENCOUNTER) {
        finish(CT_CHECKPOINT_READY);
        return user_keys;
    }
    if (user_keys & GAME_KEY_B) {
        checkpoint_cancel();
        return user_keys;
    }
    /* No walking is left to disturb, so the player turns the speech's pages
       at any pace. A fight's own opening can run for half a minute. */
    if (w->events.dialogue_active && (user_keys & GAME_KEY_A) && only_presses_left()) {
        return GAME_KEY_A;
    }
    switch (s->kind) {
    case CT_CHECKPOINT_WAIT:
        ++step_frames;
        break;
    case CT_CHECKPOINT_HOLD:
        keys = s->keys;
        ++step_frames;
        break;
    case CT_CHECKPOINT_FREE:
        if (!w->events.player_locked && !w->events.dialogue_active && !w->events.special_active) {
            ++step_frames;
        } else {
            step_frames = 0;
        }
        break;
    case CT_CHECKPOINT_APPROACH:
        if (w->events.player_locked || w->events.dialogue_active) {
            step_frames = s->frames;
        } else {
            keys = s->keys;
            if (++step_frames >= s->frames) {
                finish(CT_CHECKPOINT_FAILED);
                return 0;
            }
        }
        break;
    case CT_CHECKPOINT_INVOKE: /* keys: object | function << 6 */
        (void)event_invoke(&w->events, (uint8_t)(s->keys & 63), (uint8_t)(s->keys >> 6));
        step_frames = s->frames;
        break;
    case CT_CHECKPOINT_ENCOUNTER:
        return encounter_input(w, s);
    case CT_CHECKPOINT_BATTLE:
        /* Dialogue acknowledgement is still ordinary A input. The original
           script alone chooses its battle, actors, positions and formation. */
        if (w->events.dialogue_active && !w->dialogue_typing && elapsed % 24 == 0) {
            keys = GAME_KEY_A;
        }
        return keys;
    default:
        finish(CT_CHECKPOINT_FAILED);
        return 0;
    }
    if (step_frames >= s->frames) {
        advance_step();
    }
    return keys;
}
