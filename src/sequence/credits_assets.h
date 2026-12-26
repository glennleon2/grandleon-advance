#ifndef CTA_CREDITS_ASSETS_H
#define CTA_CREDITS_ASSETS_H
#include <stdint.h>

/* Original five staff pages selected by sequence-table entry 1 (FF01/61).
   Each page is one 4bpp background drawn in the port's menu and window fonts
   with even spacing. Its deflate packet holds the 32x20 visible map rows, then the
   page's own tiles (tile 0 is blank). */
enum {
    CT_CREDITS_PAGES = 5,
    CT_CREDITS_TICKS = 105,
    CT_CREDITS_MAP_BYTES = 32 * 20 * 2,
    CT_CREDITS_TILE_BYTES = 32,
};

typedef struct CtCreditsPageAssets {
    const uint8_t *packet;
    uint16_t tile_count;
} CtCreditsPageAssets;

extern const uint16_t ct_credits_palette[16][2];
extern const CtCreditsPageAssets ct_credits_pages[CT_CREDITS_PAGES];
/* Original-ROM execution fixture; post-NMI source $038D at counters1..105. */
extern const uint8_t ct_credits_source_brightness[CT_CREDITS_TICKS];
#endif
