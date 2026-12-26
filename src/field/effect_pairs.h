#ifndef CTA_EFFECT_PAIRS_H
#define CTA_EFFECT_PAIRS_H
#include "opening_assets.h"
#include "field_animation.h"

/* What a battle effect's layer loan needs to know about each pair of screen
   entries a fight room can overlap, settled by tools/effect_pair_tables.py. A
   value is the composite's palette row, whether that row holds its colours
   exactly, and the pair's rank by the light its back cell shows. */
enum {
    CT_EFFECT_PAIR_ROW = 15,
    CT_EFFECT_PAIR_EXACT = 16,
    CT_EFFECT_PAIR_RANK_SHIFT = 5,
    CT_EFFECT_PAIR_LIMIT = 1024 /* Most pairs, and so ranks, in a room */
};

/* The colours of palette row `rows >> 4` in row `rows & 15`: colour k's index there is
   nibble k of ct_effect_colour_maps[map], the equal colour or else the nearest. */
typedef struct {
    uint8_t rows;
    uint8_t pad;
    uint16_t map;
} CtEffectRowMap;

typedef struct {
    const uint32_t *keys; /* Ascending front << 16 | back entries */
    const uint16_t *values;
    const CtEffectRowMap *maps; /* Every move between two rows the values ask for */
    const CtPaletteBinding
        *colours; /* Colours for palette entries the room leaves unused, by source */
    uint16_t count;
    uint16_t peak; /* Most pairs one screen can show */
    uint8_t map_count, colour_count;
} CtEffectPairs;

/* Indexed like ct_gba_scenes; `count` is 0 in rooms without a table. */
extern const uint32_t ct_effect_colour_maps[][2];
extern const CtEffectPairs ct_effect_pairs[CT_OPENING_SCENE_COUNT];
#endif
