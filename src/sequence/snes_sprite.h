#ifndef CTA_SNES_SPRITE_H
#define CTA_SNES_SPRITE_H
/* One sprite of the original's OAM shadow as a GBA one. ARM code, inlined into each sequence's
   own IWRAM frame bank. */
#include <stdint.h>

/* The part of the 256x224 SNES picture that is shown. */
typedef struct SnesView {
    int left, top, width, height;
} SnesView;

/* `high` holds the sprite's two bits of the high table: X bit 8, and 16x16 instead of 8x8. The
   512 SNES tiles fill the left half of the GBA's two-dimensional tile map, 16 to a row. Returns
   0, with nothing written, for a sprite outside the view. */
__attribute__((target("arm"), always_inline)) static inline int
snes_sprite_convert(uint16_t out[4], const uint8_t sprite[4], unsigned high, const SnesView *view)
{
    enum { TALLEST_LINE = 224, FLIP_X = 0x1000, FLIP_Y = 0x2000, LARGE = 0x4000 };

    static const uint8_t priority[4] = {3, 1, 1, 0};
    int size = (high & 2) ? 16 : 8;
    int y = sprite[1];
    if (y >= TALLEST_LINE) {
        y -= 256;
    }
    y -= view->top;
    if (y >= view->height || y + size <= 0) {
        return 0;
    }
    unsigned attribute = sprite[3], tile = sprite[2] | (attribute & 1) << 8;
    int x = (int)(sprite[0] | (high & 1) << 8);
    if (x >= 256) {
        x -= 512;
    }
    x -= view->left;
    if (x >= view->width || x + size <= 0) {
        return 0;
    }
    out[0] = (uint16_t)(y & 255);
    out[1] = (uint16_t)((x & 511) | ((high & 2) ? LARGE : 0) | ((attribute & 0x40) ? FLIP_X : 0) |
                        ((attribute & 0x80) ? FLIP_Y : 0));
    out[2] = (uint16_t)((tile + 16 * (tile >> 4)) | priority[(attribute >> 4) & 3] << 10 |
                        ((attribute >> 1) & 7) << 12);
    out[3] = 0;
    return 1;
}
#endif
