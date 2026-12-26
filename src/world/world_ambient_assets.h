#ifndef CTA_WORLD_AMBIENT_ASSETS_H
#define CTA_WORLD_AMBIENT_ASSETS_H
#include <stdint.h>

/* Original overworld object data per era, tools/extract_world_ambient.py. */
enum { CT_WORLD_AMBIENT_ERAS = 8 };

typedef struct CtWorldAmbientEra {
    const uint8_t *script;          /* C6:FFE0 packet, runs at $7F:0400 */
    const uint32_t *cloud_tiles;    /* BG3 chars as GBA 4bpp, tile 0 blank */
    const uint16_t *cloud_map;      /* BG3 64x32 map as GBA screen entries */
    const uint32_t *obj_tiles;      /* OBJ VRAM $0000-$3FFF, 512 GBA tiles */
    const uint16_t *obj_palette;    /* CGRAM 128..255 */
    const uint8_t *property_blocks; /* C6:FF80[descriptor12], original512 bytes */
    const uint8_t *regions;         /* C6:FFA0[descriptor13],96x64 packed nibbles */
    const uint8_t *cycle;           /* palette-cycle rows loaded at $7E:C000 */
    uint16_t script_size, cloud_tile_count, cycle_size;
} CtWorldAmbientEra;

extern const CtWorldAmbientEra ct_world_ambient[CT_WORLD_AMBIENT_ERAS];

/* C2:2E00-754F: the vehicle and time gauge scripts and the tables the
   engine reads. The rest of the bank is 65816 code
   (tools/world_script_walk.py). */
enum { CT_WORLD_NATIVE_FIRST = 0x2E00, CT_WORLD_NATIVE_BYTES = 0x4750 };

extern const uint8_t ct_world_native_bank[CT_WORLD_NATIVE_BYTES];
extern const uint8_t ct_world_anim_bank[0x2000];    /* C3:E000-FFFF */
extern const uint8_t ct_world_random[256];          /* C0:FE00 */
extern const uint8_t ct_world_bird_velocity[128];   /* C6:F640 */
extern const uint8_t ct_world_sine[1024];           /* C0:F900, C2:225E */
extern const uint8_t ct_world_vehicle_tables[1536]; /* C0:F300-F8FF heading/facing/trig */
extern const uint32_t ct_world_party_tiles[2048];   /* C6:FDF0 packet0, native4bpp */
extern const uint16_t ct_world_party_palette[56];   /* C6:FEA0 packet0, seven8-color sets */

enum { CT_WORLD_OBJ_ANIM_BYTES = 4096 };

/* C2:27BC loads C6:FDF0 packet 1 at $7E:C800 for animation DMA. */
extern const uint32_t ct_world_obj_anim_tiles[CT_WORLD_OBJ_ANIM_BYTES / 4];

typedef struct CtWorldRecordingAssets {
    const uint32_t *cloud_tiles; /* FE20 packet22, original 2bpp converted */
    const uint16_t *cloud_map;   /* FF40 packet2, original64x32 map */
    const uint32_t *obj_tiles;   /* FDF0 packet2, first8192 OBJ bytes */
    const uint16_t *obj_palette; /* FEA0 packet1, original80 colors */
    uint16_t cloud_tile_count, obj_word_count;
} CtWorldRecordingAssets;

extern const CtWorldRecordingAssets ct_world_recording;
extern const uint8_t ct_world_shake_bytes[448]; /* C0:0000, C2:7A56 MVN */

/* C2:2D91: the Black Omen's 64 OBJ tiles, its palette row and the glow rows
   C2:7B9F loads at $7E:C600 (C6:FDF0 packet 3, C6:FEA0 packets 3 and 18). */
enum {
    CT_WORLD_OMEN_TILES = 64,
    CT_WORLD_OMEN_TILE_WORDS = CT_WORLD_OMEN_TILES * 8,
    CT_WORLD_OMEN_CYCLE_BYTES = 224
};

extern const uint32_t ct_world_omen_tiles[CT_WORLD_OMEN_TILE_WORDS];
extern const uint16_t ct_world_omen_palette[16];
extern const uint8_t ct_world_omen_cycle[CT_WORLD_OMEN_CYCLE_BYTES];

/* The era scripts' own story graphics: the Black Dream's wreckage (C6:E64A,
   C6:FDF0 packet 13, OBJ tiles 256-447) with its four palette rows (C6:E66F,
   C6:FEA0 packet 2), the dither that sinks the Black Omen (C2:7BD8's pattern
   from C2:7C28, tiles $E0-$E5 then $F0-$F5) and the storm over the Last
   Village's sea (C6:FE20 packet 36, C6:FF40 packet 5). */
enum {
    CT_WORLD_WRECK_TILE_WORDS = 192 * 8,
    CT_WORLD_WRECK_COLOURS = 64,
    CT_WORLD_DITHER_COLUMNS = 6,
    CT_WORLD_DITHER_WORDS = 2 * CT_WORLD_DITHER_COLUMNS * 8
};

extern const uint32_t ct_world_wreck_tiles[CT_WORLD_WRECK_TILE_WORDS];
extern const uint16_t ct_world_wreck_palette[CT_WORLD_WRECK_COLOURS];
extern const uint32_t ct_world_dither_tiles[CT_WORLD_DITHER_WORDS];
extern const uint32_t ct_world_storm_tiles[];
extern const uint16_t ct_world_storm_map[2048];
extern const uint16_t ct_world_storm_outline[256]; /* first << 8 | end column, 0 when none */
extern const uint16_t ct_world_storm_tile_count;
extern const uint8_t ct_world_color_steps[64]; /* C2:2062, palette interpolation */

/* C2:7389, the Epoch's time gauge: its OBJ tiles (C3:8000 decompressed,
   tiles 0-63 ordered by C2:7321), its CGRAM (C6:FB00), and its Mode 7
   plane: 32 8bpp characters (C6:F700, C2:7361) and the 32x32 cells of the
   pattern C2:7254 repeats over the 128x128 map (C6:2000). */
enum { CT_WORLD_GAUGE_OBJ_TILES = 114 };

extern const uint32_t ct_world_gauge_obj_tiles[CT_WORLD_GAUGE_OBJ_TILES * 8];
extern const uint16_t ct_world_gauge_palette[256];
extern const uint32_t ct_world_gauge_plane_chars[512];
extern const uint32_t ct_world_gauge_plane_map[256];
#endif
