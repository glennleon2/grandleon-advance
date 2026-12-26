#ifndef CT_BATTLE_DISSOLVE_ASSETS_H
#define CT_BATTLE_DISSOLVE_ASSETS_H
#include <stdint.h>

/* Positions are relative to the actor foot. Thresholds are packed five bits
   per raster pixel, least-significant bit first. Transparent pixels have an
   unspecified threshold. Underlays are sorted by pixel index, then by depth;
   each word holds index in bits 0..15, threshold in 16..20, color in 21..24. */
typedef struct CtDissolveFrame {
    int16_t x, y;
    uint16_t width, height, underlay_count;
    const uint8_t *thresholds;
    const uint16_t *offsets; /* independent LZ4 blocks of up to 128 bytes */
    const uint32_t *underlays;
} CtDissolveFrame;

typedef struct CtDissolveSprite {
    const CtDissolveFrame *const *frames; /* 256 original assembly IDs */
    const uint8_t *const *actions;        /* 64 arrays of four IDs per animation step */
} CtDissolveSprite;

extern const CtDissolveSprite ct_dissolve_sprites[256]; /* enemy ID */
#endif
