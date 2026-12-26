#ifndef CTA_ENDING_ASSETS_H
#define CTA_ENDING_ASSETS_H
#include <stdint.h>

/* The ending sequences' art, from tools/extract_ending_assets.py. Each picture is one
   src/storage/storage_packet.h packet whose parts follow each other in the order given. */
enum {
    ENDING_STAR_BYTES = 16 * 32,     /* the stars' 8x8 sprites, 4bpp */
    ENDING_CARD_TILE_BYTES = 80 * 32, /* "The End", 4bpp */
    ENDING_CARD_MAP_BYTES = 32 * 32 * 2,
    ENDING_PALETTE_ROW_BYTES = 32
};

/* FF2D: the star sprites, the card's tiles, then its map. */
extern const uint32_t ct_ending_stars_packet[];
/* $FE00A8: the card's sixteen SNES colours; $FE0039: the stars'. */
extern const uint8_t ct_ending_card_palette[ENDING_PALETTE_ROW_BYTES];
extern const uint8_t ct_ending_star_palette[ENDING_PALETTE_ROW_BYTES];
#endif
