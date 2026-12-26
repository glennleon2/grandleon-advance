#ifndef CTA_EXTRAS_CONTENT_ASSETS_H
#define CTA_EXTRAS_CONTENT_ASSETS_H
#include <stdint.h>
#include "extras_viewer_assets.h"

/* Storage packet, row-major 4bpp. The decoded byte count is
   ((width+1)/2)*height; palettes contain sixteen GBA BGR555 colours.
   The Dojo's pictures use one byte per pixel, 1 to CT_EXTRAS_SKILL_COLOURS. */
enum { CT_EXTRAS_SKILL_COLOURS = 79 };

typedef struct CtExtraBitmap {
    const uint8_t *data;
    const uint16_t *palette;
    uint16_t width, height;
} CtExtraBitmap;

/* An enemy the original draws as background, or whose sprite is one part of it. */
typedef struct CtExtraEnemyBitmap {
    CtExtraBitmap bitmap;
    uint16_t enemy_id;
} CtExtraEnemyBitmap;

typedef struct CtExtraAtlasPoint {
    uint16_t x, y;
    const char *label;
} CtExtraAtlasPoint;

typedef struct CtExtraAtlasMap {
    CtExtrasEntry entry;
    CtExtraBitmap bitmap;
    const CtExtraAtlasPoint *points;
    uint16_t map_width, map_height, point_count;
    uint8_t era;
} CtExtraAtlasMap;

extern const CtExtraBitmap ct_extras_skill_bitmaps[116];
extern const CtExtrasEntry ct_extras_theater[10];
extern const CtExtrasEntry ct_extras_dojo[116];
extern const unsigned ct_extras_dojo_count;
extern const CtExtraEnemyBitmap ct_extras_enemy_bitmaps[];
extern const unsigned ct_extras_enemy_bitmap_count;
extern const unsigned ct_extras_theater_count;
extern const CtExtraAtlasMap ct_extras_atlas_maps[];
extern const unsigned ct_extras_atlas_count;
extern const char *const ct_extras_atlas_eras[8];
#endif
