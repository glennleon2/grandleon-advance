#ifndef CTA_ECLIPSE_STAGE_ASSETS_H
#define CTA_ECLIPSE_STAGE_ASSETS_H
#include <stdint.h>

/* The Dream Devourer's stage, drawn by tools/eclipse_stage_assets.py.
   The shell: 4bpp tiles (the first blank) and rows of 32 screen entries. */
extern const uint32_t ct_eclipse_shell_tiles[];
extern const uint16_t ct_eclipse_shell_map[];
extern const uint16_t ct_eclipse_shell_tile_count, ct_eclipse_shell_map_cells;
/* The floor and sky: 8bpp tiles and a whole 32x32 affine map, two cells a halfword. */
extern const uint32_t ct_eclipse_floor_tiles[];
extern const uint16_t ct_eclipse_floor_map[];
extern const uint16_t ct_eclipse_floor_tile_count;
extern const uint16_t ct_eclipse_sky_colours[16];

/* The water's colours: rows by distance from the middle, each CT_ECLIPSE_SWIRL_STEPS that
   turn through one crest and one that stands still. */
enum { CT_ECLIPSE_SWIRL_ROWS = 3, CT_ECLIPSE_SWIRL_STEPS = 14 };

extern const uint16_t
    ct_eclipse_swirl_colours[CT_ECLIPSE_SWIRL_ROWS * (CT_ECLIPSE_SWIRL_STEPS + 1)];

#endif
