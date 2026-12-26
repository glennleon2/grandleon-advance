#ifndef CTA_DREAM_SPRITE_ASSETS_H
#define CTA_DREAM_SPRITE_ASSETS_H
#include "opening_assets.h"

enum { CT_DREAM_FIELD_ACTIONS = 128 };

typedef struct CtDreamSpriteSequence {
    const uint16_t *cells, *durations;
    uint16_t count, start_frame;
    uint32_t animation_type, play_mode;
} CtDreamSpriteSequence;

typedef struct CtDreamSprite {
    CtOpeningSprite opening;
    CtGbaSprite gba;
    const CtDreamSpriteSequence *sequences;
    uint16_t logical_id, enemy_id, palette_id, sequence_count;
} CtDreamSprite;

extern const CtDreamSprite ct_dream_sprites[];
extern const unsigned ct_dream_sprite_count;
/* Logical field identity256+enemyID; this is not the Chara resource key. */
const CtDreamSprite *dream_sprite(unsigned logical_id);
const uint16_t *dream_sprite_palette(unsigned logical_id);
/* Opcode88mode8: partial row copy from PS_BIN/AtelObjPalette.bin.
   color_count is the native copy count, not always16. Null rejects invalid IDs. */
const uint16_t *dream_actor_palette(unsigned palette_id, unsigned *color_count);
/* Literal NANR sequence index only. Zero means absent/unsupported; dummy
   NANR files do not acquire invented event-action timings. */
unsigned dream_sprite_sequence_ticks(unsigned logical_id, unsigned sequence);
#endif
