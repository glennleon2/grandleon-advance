#ifndef CTA_ENDING_ASSETS_H
#define CTA_ENDING_ASSETS_H
#include <stdint.h>

/* The ending sequences' art, from tools/extract_ending_assets.py. Each picture is one
   src/storage/storage_packet.h packet whose parts follow each other in the order given. */
enum {
    ENDING_STAR_BYTES = 16 * 32,     /* the stars' 8x8 sprites, 4bpp */
    ENDING_CARD_TILE_BYTES = 80 * 32, /* "The End", 4bpp */
    ENDING_CARD_MAP_BYTES = 32 * 32 * 2,
    ENDING_PALETTE_ROW_BYTES = 32,
    ENDING_GROUND_TILE_BYTES = 256 * 64, /* the world's characters, 8bpp */
    ENDING_GROUND_ROW_BYTES = 64,        /* its map's shown half; the rest is character 0 */
    ENDING_GROUND_MAP_BYTES = 128 * ENDING_GROUND_ROW_BYTES,
    ENDING_FOREST_MAP_BYTES = 64 * ENDING_GROUND_ROW_BYTES, /* repeats in both directions */
    ENDING_WORLD_SPRITE_BYTES = 256 * 32,
    ENDING_SHIP_ROWS = 304, /* the Epoch, 32 pixels across: 16 rows a heading, 4bpp */
    ENDING_SHIP_BYTES = ENDING_SHIP_ROWS * 16,
    ENDING_PLANET_TILE_BYTES = 164 * 64, /* 8bpp */
    ENDING_PLANET_MAP_BYTES = 32 * 32,
    ENDING_GLITTER_BYTES = 16 * 32, /* 4bpp */
    ENDING_PLANET_COLOUR_BYTES = 448,
    ENDING_PLANET_PALETTE_BYTES = ENDING_PLANET_COLOUR_BYTES + 2 * ENDING_PALETTE_ROW_BYTES,
    ENDING_MOON_TILE_BYTES = 85 * 64, /* 8bpp */
    ENDING_MOON_MAP_BYTES = 16 * 16,
    ENDING_CLOUD_TILE_BYTES = 96 * 32, /* 4bpp */
    ENDING_FRONT_CLOUD_BYTES = 4 * 64, /* map rows */
    ENDING_BACK_CLOUD_BYTES = 6 * 64,
    ENDING_SKY_BYTES = ENDING_MOON_TILE_BYTES + ENDING_MOON_MAP_BYTES + ENDING_CLOUD_TILE_BYTES +
                       ENDING_FRONT_CLOUD_BYTES + ENDING_BACK_CLOUD_BYTES,
    ENDING_SKY_COLOUR_BYTES = 96,
    ENDING_BALLOON_VIEWS = 4,
    ENDING_BALLOON_FAR_BYTES = 128 * 32, /* 4bpp */
    ENDING_BALLOON_BYTES = 64 * 32,
    ENDING_WORLD_COLOUR_BYTES = 256,
    ENDING_WORLD_PALETTE_BYTES = 4 * ENDING_WORLD_COLOUR_BYTES + 64 + 96 + ENDING_PALETTE_ROW_BYTES
};

/* FF9B: the whirl's 16x16 pattern, in colours 5-7 of its row. */
enum { PORTAL_WHIRL_BYTES = 4 * 32 };
extern const uint32_t ct_portal_whirl_tiles[PORTAL_WHIRL_BYTES / 4];

/* FF2D: the star sprites, the card's tiles, then its map. */
extern const uint32_t ct_ending_stars_packet[];
/* $FE00A8: the card's sixteen SNES colours; $FE0039: the stars'. */
extern const uint8_t ct_ending_card_palette[ENDING_PALETTE_ROW_BYTES];
extern const uint8_t ct_ending_star_palette[ENDING_PALETTE_ROW_BYTES];
/* The world: its characters; its first map, then its sprites; its second map; the Epoch. */
extern const uint32_t ct_ending_ground_packet[];
extern const uint32_t ct_ending_world_packet[];
extern const uint32_t ct_ending_forest_packet[];
extern const uint32_t ct_ending_ship_packet[];
/* The SNES colours $7E:8655-8692 loads: four sets of 256 bytes, then those for CGRAM $80 and
   $C0, then the Epoch's row. */
extern const uint32_t ct_ending_world_palette_packet[];
/* The planet's characters and map, then the glitter behind the comet. */
extern const uint32_t ct_ending_planet_packet[];
/* The planet's colours from CGRAM $10 on, the comet's row, then the text's. */
extern const uint32_t ct_ending_planet_palette_packet[];
/* The moon's characters and map, the clouds' characters, then their front and back maps; and
   the sky's first 48 colours. */
extern const uint32_t ct_ending_sky_packet[];
extern const uint8_t ct_ending_sky_palette[ENDING_SKY_COLOUR_BYTES];
/* The balloons by `$A3`: over the world, before the moon, from above, over the clouds. */
extern const uint32_t ct_ending_balloon_far_packet[];
extern const uint32_t ct_ending_balloon_moon_packet[];
extern const uint32_t ct_ending_balloon_top_packet[];
extern const uint32_t ct_ending_balloon_cloud_packet[];
#endif
