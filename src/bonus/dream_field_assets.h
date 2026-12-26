#ifndef CTA_DREAM_FIELD_ASSETS_H
#define CTA_DREAM_FIELD_ASSETS_H
#include "opening_assets.h"

enum { CT_DREAM_FIELD_SCENE_COUNT = 126 };

extern const CtOpeningScene ct_dream_field_scenes[CT_DREAM_FIELD_SCENE_COUNT];
/* These scenes are not part of ct_gba_scenes. Do not index the original
   ct_bg_tile_indices dictionary or subtract ct_gba_scenes from their pointers. */
extern const CtGbaScene ct_dream_field_graphics[CT_DREAM_FIELD_SCENE_COUNT];
const CtOpeningScene *dream_field_scene(unsigned id);
const CtGbaScene *dream_field_graphics(unsigned id);
/* Cartridge builds pool the DS tiles (tools/pack_scene_maps.py): logical tile
   number -> entry of that scene's CtGbaScene.tiles dictionary. */
const uint16_t *dream_field_tile_indices(unsigned id);
#endif
