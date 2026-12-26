#ifndef CT_BATTLE_DISSOLVE_DELTAS_H
#define CT_BATTLE_DISSOLVE_DELTAS_H
#include <stdint.h>

typedef struct CtDissolvePiece {
    uint8_t x, y, attr, tile;
} CtDissolvePiece;

typedef struct CtDissolveDeltaFrame {
    uint16_t stored_size, raw_size;
    uint8_t count[32];
    const uint8_t *data;
    const CtDissolvePiece *pieces;
    uint8_t tile_count, piece_count;
    /* Per tile: dy*8+dx when the tile fades as one 8x8 source chip seen
       through that offset (no events of its own), 255 otherwise. */
    const uint8_t *phases;
} CtDissolveDeltaFrame;

/* The SNES enemies, then the ones the DS version adds. */
enum { CT_DISSOLVE_SPRITES = 297 };

/* Per enemy sprite (id - 256): `frames` gives, by assembly, an index into
   ct_dissolve_frames (0xFFFF: none); `actions` gives, by action, the
   assemblies of its steps (step*4 + facing), or 0. Each table stops at the
   last entry used. */
typedef struct CtDissolveDeltaSprite {
    const uint16_t *frames;
    const uint8_t *const *actions;
    uint16_t frame_count;
    uint8_t action_count;
} CtDissolveDeltaSprite;

extern const CtDissolveDeltaFrame ct_dissolve_frames[];
extern const CtDissolveDeltaSprite ct_dissolve_delta_sprites[CT_DISSOLVE_SPRITES];

/* The dissolve frame of an enemy sprite's assembly, or 0. */
static inline const CtDissolveDeltaFrame *ct_dissolve_frame(unsigned sprite, unsigned assembly)
{
    const CtDissolveDeltaSprite *s = ct_dissolve_delta_sprites + sprite;
    unsigned index = assembly < s->frame_count ? s->frames[assembly] : 0xFFFFu;
    return index == 0xFFFFu ? 0 : ct_dissolve_frames + index;
}

/* The assemblies of an enemy sprite's action, by step*4 + facing, or 0. */
static inline const uint8_t *ct_dissolve_action(unsigned sprite, unsigned action)
{
    const CtDissolveDeltaSprite *s = ct_dissolve_delta_sprites + sprite;
    return action < s->action_count ? s->actions[action] : 0;
}

/* The two chip positions (row*8+column) whose CD:010A threshold is each level. */
extern const uint8_t ct_dissolve_level_positions[32][2];
#endif
