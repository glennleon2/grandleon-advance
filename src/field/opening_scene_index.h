#ifndef CTA_OPENING_SCENE_INDEX_H
#define CTA_OPENING_SCENE_INDEX_H

#include "opening_assets.h"

enum { CT_SNES_SCENE_IDS = 512 };

extern const uint16_t ct_opening_scene_indices[CT_SNES_SCENE_IDS];

/* Return the native scene's slot, or CT_OPENING_SCENE_COUNT when absent. */
static inline unsigned ct_opening_scene_index(unsigned id)
{
    return id < CT_SNES_SCENE_IDS ? ct_opening_scene_indices[id] : CT_OPENING_SCENE_COUNT;
}

#endif
