#ifndef CTA_CHECKPOINT_H
#define CTA_CHECKPOINT_H
#include <stdint.h>

struct WorldState;

enum { CT_CHECKPOINT_GLOBAL = 1, CT_CHECKPOINT_SYSTEM = 2 };

enum {
    CT_CHECKPOINT_WAIT,
    CT_CHECKPOINT_HOLD,
    CT_CHECKPOINT_FREE,
    CT_CHECKPOINT_APPROACH,
    CT_CHECKPOINT_BATTLE,
    CT_CHECKPOINT_INVOKE,
    CT_CHECKPOINT_ENCOUNTER
};

enum { CT_CHECKPOINT_IDLE, CT_CHECKPOINT_RUNNING, CT_CHECKPOINT_READY, CT_CHECKPOINT_FAILED };

typedef struct CtCheckpointPatch {
    uint16_t offset;
    uint8_t space, value;
} CtCheckpointPatch;

typedef struct CtCheckpointStep {
    uint16_t keys, frames;
    uint8_t kind;
} CtCheckpointStep;

typedef struct CtCheckpoint {
    const char *id, *label, *description;
    uint16_t scene, x, y, previous_scene;
    uint8_t facing, story, previous_x, previous_y, era, plane, rng;
    const CtCheckpointPatch *patches;
    const CtCheckpointStep *steps;
    uint16_t timeout;
    uint8_t patch_count, step_count;
    uint8_t intro; /* start the New Game world-map opening */
    uint8_t level; /* roster level; applied by the menu, not serialized in fixtures */
} CtCheckpoint;

extern const CtCheckpoint ct_checkpoints[];
extern const unsigned ct_checkpoint_count;
/* Return the number of scenario presets in the catalog. */
unsigned checkpoint_count(void);
/* Return a catalog preset, or null for an invalid index. */
const CtCheckpoint *checkpoint_get(unsigned index);
/* Fresh deterministic new-game state plus the preset's persistent state;
   normal scene entry executes the original event scripts. Never writes FRAM. */
int checkpoint_load(struct WorldState *world, unsigned index);
/* Call once before world_tick. Battle presets supply bounded ordinary input
   through original events, completing any preludes before target combat. */
uint16_t checkpoint_input(struct WorldState *world, uint16_t user_keys);
/* Release the input recipe and reset its prelude lifecycle. */
void checkpoint_cancel(void);
/* Return the current recipe status. */
unsigned checkpoint_status(void);
/* Report whether a recipe still owns ordinary input preparation. */
int checkpoint_preparing(void);
#endif
