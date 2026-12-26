#ifndef CTA_FIELD_ANIMATION_H
#define CTA_FIELD_ANIMATION_H
#include <stdint.h>
#include "opening_assets.h"

enum { CT_MAP_PALETTE_TRACKS = 6, CT_MAP_PALETTE_SETS = 91 };

enum { CT_FIELD_TILE_PHASES = 0x3A20 };

typedef struct {
    uint16_t words[16]; /* Eight rate words followed by eight source words. */
    uint16_t destination;
    uint8_t slot;
} CtTileDmaSeed;

typedef struct {
    const CtTileDmaSeed *seeds;
    uint8_t count;
} CtTileDmaProgram;

extern const CtTileDmaProgram ct_tile_dma_programs[64];
extern const uint8_t ct_tile_dma_selectors[512];
/* Reset the twelve tile tracks and arm the program's, as FD:DE98 does. */
void field_tile_dma_load(uint8_t *system, const CtTileDmaProgram *program);
void field_tile_dma_tick(uint8_t *system, uint32_t frame);

typedef struct CtPaletteTrack {
    const uint16_t *colors, *durations;
    uint16_t frame_count, intro, period;
    uint8_t first, count;
} CtPaletteTrack;

typedef struct CtFieldPalette {
    const CtPaletteTrack *tracks;
    uint8_t count;
} CtFieldPalette;

typedef struct CtPaletteBinding {
    uint8_t destination, source;
} CtPaletteBinding;

typedef struct CtMapPalette {
    const CtFieldPalette *program;
    const CtPaletteBinding *bindings;
    uint8_t binding_count;
} CtMapPalette;

extern const CtFieldPalette ct_field_palettes[CT_MAP_PALETTE_SETS];
extern const CtMapPalette ct_map_palettes[CT_OPENING_SCENE_COUNT];
/* One shared timeline selector for chip frames and palette effects. */
unsigned field_animation_phase(const uint16_t *durations, unsigned count, uint32_t tick,
                               unsigned intro, unsigned period);
/* The phase of a looping animation at `tick`, and in *left the ticks until the next one
   (UINT32_MAX when it never changes). */
unsigned field_animation_hold(const uint16_t *durations, unsigned count, uint32_t tick,
                              unsigned *left);
/* Mutable state is only six cached phases. Reapplying after a full-screen
   menu seeks directly to the retained field clock; no catch-up loop. */
int field_palette_apply(const CtMapPalette *map, uint16_t *palette,
                        uint16_t phases[CT_MAP_PALETTE_TRACKS], uint32_t tick);
#endif
