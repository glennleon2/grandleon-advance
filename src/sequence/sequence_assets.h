#ifndef CTA_SEQUENCE_ASSETS_H
#define CTA_SEQUENCE_ASSETS_H
#include <stdint.h>

enum {
    CT_SEQUENCE_ROM_BYTES = 0x400000,
    CT_SEQUENCE_OVERLAY_BASE = 0x3000,
    CT_SEQUENCE_OVERLAY_BYTES = 34175,
    CT_RACE_BIKE_BASE = 0x0A00,
    CT_RACE_BIKE_BYTES = 0xBC00
};

/* Read-only original table reader for native C3 logic. This is game data,
   not a CPU interpreter. All source reads use verified HiROM file offsets. */
extern const uint8_t ct_sequence_rom[CT_SEQUENCE_ROM_BYTES];

/* Only these 4 KiB pages reach the cartridge; see extract_sequence_assets.py. */
enum { CT_SEQUENCE_ROM_PAGES = 3 };

extern const uint8_t ct_sequence_rom_pages[CT_SEQUENCE_ROM_PAGES * 4096];
extern const uint16_t ct_sequence_rom_page_ids[CT_SEQUENCE_ROM_PAGES];
extern const uint8_t ct_sequence_overlay[CT_SEQUENCE_OVERLAY_BYTES];

typedef struct CtRaceDisplayAssets {
    const uint8_t *road_tiles;     /*128 native8bpp affine tiles,8192bytes */
    const uint8_t *road_map;       /*128x128byte affine map,16384bytes */
    const uint32_t *sky_tiles;     /* GBA4bpp, sky_tile_count*8words */
    const uint16_t *sky_maps[3];   /* original BG1/BG2/BG3,32x32 each */
    const uint16_t *bg_palette;    /* original256-color CGRAM, OBJ half included */
    const uint32_t *hud_obj_tiles; /*42 native4bpp tiles from sourceword5000 */
    const uint8_t *bike_pixels;    /* immutable7F0A00..C5FF source rasters */
    uint16_t sky_tile_count, hud_obj_tile_count;
} CtRaceDisplayAssets;

extern const CtRaceDisplayAssets ct_race_display;

typedef struct CtEntry7DisplayAssets {
    const uint8_t *planet_tiles; /*180 native8bpp tiles */
    const uint16_t *planet_map;  /*32x32native text-BG entries */
    const uint32_t *obj_tiles;   /*128font+11sparkle4bpp tiles */
    const uint16_t *palette;     /*256 source CGRAM colors */
    uint16_t planet_tile_count, obj_tile_count;
} CtEntry7DisplayAssets;

extern const CtEntry7DisplayAssets ct_entry7_display;

typedef struct CtSequencePacket {
    const uint8_t *bytes;
    uint32_t size;
    uint16_t selector;
    uint8_t compressed, pad; /* original packet kind; bytes decoded */
} CtSequencePacket;

extern const CtSequencePacket ct_sequence_packets[];
extern const uint16_t ct_sequence_packet_count;
const CtSequencePacket *ct_sequence_packet(unsigned selector);

#endif
