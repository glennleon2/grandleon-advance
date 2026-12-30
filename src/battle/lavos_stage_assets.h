#ifndef CTA_LAVOS_STAGE_ASSETS_H
#define CTA_LAVOS_STAGE_ASSETS_H
#include <stdint.h>

/* The stages of the fight in 1999 A.D., drawn by tools/lavos_stage_assets.py. A block or tile
   array is a storage_packet.h word packet; an affine map is bytes, stored as words. */

/* A room's front layer (4bpp) and, after it in the same character block, the picture upright
   behind it (8bpp); then its floor from above (8bpp), for the next block. */
extern const uint32_t ct_lavos_shell_block[], ct_lavos_shell_floor[];
extern const uint32_t ct_lavos_inner_block[], ct_lavos_inner_floor[];
extern const uint32_t ct_lavos_shell_back_map[256], ct_lavos_inner_back_map[256]; /* 32x32 cells */
extern const uint32_t ct_lavos_shell_floor_map[64],
    ct_lavos_inner_floor_map[256]; /* 16x16, 32x32 */

/* The front layers' screen entries, 32 a row. The shell has a second picture, its mouth
   opened once it is beaten. */
enum { CT_LAVOS_SHELL_MAP_CELLS = 32 * 12, CT_LAVOS_INNER_MAP_CELLS = 32 * 16 };

extern const uint16_t ct_lavos_shell_map[CT_LAVOS_SHELL_MAP_CELLS];
extern const uint16_t ct_lavos_shell_opened_map[CT_LAVOS_SHELL_MAP_CELLS];
extern const uint16_t ct_lavos_inner_map[CT_LAVOS_INNER_MAP_CELLS];

/* The mist before the shell's upper spines: the last rows of the shell's own screen. */
enum { CT_LAVOS_MIST_ROWS = 3, CT_LAVOS_MIST_MAP_CELLS = 32 * CT_LAVOS_MIST_ROWS };

extern const uint16_t ct_lavos_shell_mist_map[CT_LAVOS_MIST_MAP_CELLS];
/* The light each of its colours adds to the sky, from colour 1. */
enum { CT_LAVOS_MIST_COLOURS = 8 };

extern const uint16_t ct_lavos_shell_mist_colours[CT_LAVOS_MIST_COLOURS];

/* The pipes of the inner body: every picture of their sway replaces the same tiles. */
enum { CT_LAVOS_PIPE_PHASES = 12 };

extern const uint32_t ct_lavos_inner_pipes[];
extern const uint16_t ct_lavos_pipes_first_tile, ct_lavos_pipes_words;

/* Colours. The sky's fifteen shades at each step of its light; a row of turning water and
   the colour that stands still, for the open water and the light on it. */
enum {
    CT_LAVOS_SKY_LEVELS = 8,
    CT_LAVOS_SKY_SHADES = 15,
    CT_LAVOS_WATER_ROWS = 2,
    CT_LAVOS_WATER_COLOURS = 15
};

extern const uint16_t ct_lavos_shell_colours[16], ct_lavos_inner_shade_colours[16];
extern const uint16_t ct_lavos_shell_sky_colours[CT_LAVOS_SKY_LEVELS * CT_LAVOS_SKY_SHADES];
/* The sky shade behind each of the shell's colours, where the storm hides its top edge. */
extern const uint16_t ct_lavos_shell_shades_behind[16];
extern const uint16_t ct_lavos_shell_water_colours[CT_LAVOS_WATER_ROWS * CT_LAVOS_WATER_COLOURS];

/* The pictures over the last room's vortex: up to 512 4bpp tiles, a 32x20 screen and the
   colours of palette rows 2 to 4. The tiles come in parts of a frame's work each. */
enum {
    CT_LAVOS_ERAS = 5,
    CT_LAVOS_ERA_PARTS = 4,
    CT_LAVOS_ERA_PART_TILES = 128,
    CT_LAVOS_ERA_COLOURS = 48,
    CT_LAVOS_ERA_MAP_CELLS = 32 * 20
};

typedef struct CtLavosEra {
    const uint32_t *tiles[CT_LAVOS_ERA_PARTS], *map; /* packets; 0 for a part with no tile */
    const uint16_t *colours;
} CtLavosEra;

extern const CtLavosEra ct_lavos_eras[CT_LAVOS_ERAS];

/* D0:FBE2 by D1:E9EF: the vortex's fourteen shades at each eighth of the core's HP, 8 the
   room's own, and 0 those of its defeat. */
enum { CT_LAVOS_VORTEX_LEVELS = 9, CT_LAVOS_VORTEX_SHADES = 14 };

extern const uint16_t ct_lavos_vortex_colours[CT_LAVOS_VORTEX_LEVELS][CT_LAVOS_VORTEX_SHADES];

#endif
