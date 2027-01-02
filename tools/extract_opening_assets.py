"""Extract original opening geography, actors and font from the verified local ROM.

Scene and actor coordinates remain in the original full map coordinate space.
All output is local ignored build material.  No game data is embedded in this tool.
"""

from __future__ import annotations

import importlib
import argparse
import hashlib
import json
import sys
from collections import Counter
from concurrent.futures import ProcessPoolExecutor
from dataclasses import dataclass
from pathlib import Path

from extract_assets import ROOT, ROM_SHA256, read_rom, bgr555, c_array, preview_rgb
import cloud_seams
import field_maps
import hull_light
from dialogue_restoration import name_letters
from extras_text import c_string
import gba_video
from field_tiles import records as tile_records, tile_animations
from opening_content import (
    FIELD_SCENES as SCENES,
    SCENE_ORDER,
    NAMES,
    LEGACY_SCENE_ORDER,
    EARLY_FIELD_SCENES,
    CATHEDRAL_FIELD_SCENES,
    STORY_FIELD_SCENES,
    WORLD_ERAS,
    WORLD_BOUNDS,
    BAKED_SCENE_COUNT,
    EVENT_SCENES,
)

sys.path.insert(0, str(ROOT / "third_party" / "belthasar" / "assets"))
import maps
import sprites
import script
import text
import visit_maps
from palettes import write_png_rgb
import portrait_colours
from roms import snes_rom
import window_shades

CANYON_SCENES = (112, 113)
BEDROOM = 2
ROOM_COLOUR_LIMIT = 239
_worker_rom = b""
HEADER = (
    """/* Generated from the verified local USA ROM; local use only. */
#ifndef CT_OPENING_ASSETS_H
#define CT_OPENING_ASSETS_H
#include <stdint.h>
#define CT_OPENING_SCENE_COUNT @SCENE_COUNT@
#define CT_OPENING_ACTION_COUNT 64
typedef struct {
    uint16_t x,y,width,height,destination,dest_x,dest_y;
    uint8_t facing,world;
} CtOpeningExit;
typedef struct {
    uint16_t width,height,atlas_count;
    const uint16_t *tiles;
    /* Metatile images are 16x16, row major. Zero means transparent. */
    const uint8_t *atlas,*foreground_atlas;
} CtOpeningLayer;
typedef struct {
    uint8_t x,y;
    uint16_t payload,flag_index;
} CtOpeningTreasure;
typedef struct {
    uint16_t id,x,y,width,height,map_w,map_h,exit_count;
    const uint8_t *pixels,*foreground,*shape,*zplane,*zflags,*mover;
    /* Sixteen ct_palette_rows numbers (src/storage/palette_rows.h); 0 when absent. */
    const uint16_t *palette_rows;
    const CtOpeningExit *exits;
    CtOpeningLayer layers[3];
    /* sprite index in ct_opening_sprites, then 16 local color indices. */
    const uint8_t *actor_lut;
    const char *name;
    /* ct_world_map_marker for the eight world maps, 0 for field scenes.
       The ambient engine reads world terrain from its own property blocks. */
    const uint8_t *world_map;
    uint8_t main_layers,sub_layers,effect_flags,black_index;
    /* index=(mainColor<<8)|subColor, used when main coverage enables math. */
    const uint8_t *blend_lut;
    /* One bit per OBJ priority0..3: set when an opaque BG covers that depth. */
    const uint8_t *occlusion;
    /* Original decompressed map header bytes1..3: detach and base speeds. */
    uint8_t scroll[3];
    /* Interleaved native CollisionTile words; no runtime byte gathering. */
    const uint32_t *properties;
    /* Original F5:F000 records. flag_index is the shared opened-bit index. */
    const CtOpeningTreasure *treasures;
    uint16_t treasure_count;
    /* CT_SCENE_PACKED_* bits: those maps are stored as storage_packet.h
       packets and expand into WorldState's tile and property buffers. */
    uint8_t packed_maps;
} CtOpeningScene;
enum {
    CT_SCENE_PACKED_LAYER0 = 1,      /* layers[n].tiles: bit n */
    CT_SCENE_PACKED_PROPERTIES = 8
};

typedef struct {
    const uint8_t *pixels,*occlusion;
    /* FNV-1a of every little-endian uint16 map entry, one hash per BG. */
    uint32_t tile_hashes[3];
} CtOpeningBedroomState;
/* Index0 has closed curtains; index1 has open curtains. */
extern const CtOpeningBedroomState ct_opening_bedroom_states[2];
typedef struct {
    uint16_t count;
    /* Each step is four dense frame indices in up,down,left,right order. */
    const uint16_t *frames;
    const uint8_t *durations;
} CtOpeningAnim;
typedef struct {
    uint16_t id,width,height;
    /* Origin inside the frame. Negative when every pixel lies right of or
       below the object's position, as for the Tank Head (sprite 429). */
    int16_t anchor_x,anchor_y;
    uint16_t frame_count;
    /* Offline raster slot; null on cartridge. Exact dense rasters remain
       in generated source/manifest for native OBJ decoding validation. */
    const uint8_t *frames;
    /* Native offsets in ct_opening_sprites, raw steps in the DS source catalogue. */
    const void *animations;
    /* Original assembly frame -> dense frame index (256 entries). */
    const uint16_t *assembly_frames;
    /* Four bytes per dense frame: min_x,min_y,max_x_exclusive,max_y_exclusive. */
    const uint8_t *frame_bounds;
} CtOpeningSprite;
extern const CtOpeningScene ct_opening_scenes[CT_OPENING_SCENE_COUNT];
extern const CtOpeningSprite ct_opening_sprites[];
extern const uint16_t ct_opening_sprite_count;
extern const uint16_t ct_opening_sprite_indices[512];
/* ASCII32..127, 8x12 pixels (0 transparent,1/3 body,2 shade). */
/* The Blackbird room's hull on BG1: half the solid run of pixels around the
   centre column, for each line from CT_HULL_TOP (tools/hull_light.py). */
enum { CT_HULL_SCENE=366, CT_HULL_CENTRE=264, CT_HULL_TOP=32, CT_HULL_ROWS=200 };
extern const uint8_t ct_blackbird_hull_half_widths[CT_HULL_ROWS];
extern const uint8_t ct_opening_font[96][96];
extern const uint8_t ct_opening_font_width[96];
extern const uint8_t ct_opening_slope_bf5[22],ct_opening_slope_c0b[22],ct_opening_slope_c21[22];

/* Native GBA tile-mode data, tools/gba_video.py. Sub-layer id = bg*2+band
   (band1 = SNES high-priority chips); bg0..2 are SNES BG1..BG3. */
typedef struct {
    /* Front sub-layer, then 0xFF or a back sub-layer sharing this GBA BG. */
    uint8_t source[2],priority,pad;
} CtGbaBg;
typedef struct {
    const uint32_t *tiles;        /* Frame-major4bpp patches, eight words/tile. */
    const uint16_t *destinations,*durations;
    uint16_t tile_count,frame_count;
    uint8_t drivers[2],first_count; /* One-based source DMA slots; 0 is absent. */
} CtGbaAnim;
typedef struct {
    const uint32_t *tiles;        /* Shared4bpp pool; ct_bg_tile_indices remaps it. */
    /* 256 BG colors as sixteen ct_palette_rows numbers: CGRAM 0..127,
       composites 128.. */
    const uint16_t *palette_rows;
    /* Per sub-layer, as the extractors write it: metatile*4+corner (TL,TR,
       BL,BR) -> screen entry, 0 blank. The cartridge stores each distinct
       group of four once (tools/pack_scene_maps.py): entries[n][metatile]
       is then a group number and quads[group*4+corner] the screen entry. */
    const uint16_t *entries[6];
    /* Static metatile maps (overworld); 0 means the mutable WorldState map. */
    const uint16_t *maps[3];
    /* Merged layers: sorted front<<16|back screen entries -> composite entry. */
    const uint32_t *pair_keys;
    const uint16_t *pair_entries;
    uint16_t tile_count,pair_count,map_w[3],map_h[3];
    uint16_t bldcnt,bldalpha;
    uint8_t bg_count;
    uint8_t actor_light;          /* Background colour added to every actor; 0 for none. */
    CtGbaBg bg[4];
    const CtGbaAnim *animations;
    uint16_t animation_count;
    /* Precomposed8px map entries for initial source maps. */
    const uint16_t *screen_maps[4];
    uint16_t screen_w[4],screen_h[4];
    /* The shared entry groups; null while entries[] are unpooled. */
    const uint16_t *quads;
} CtGbaScene;
typedef struct {
    /* Raster position; attr: size | shape<<2 | fixed OBJ2<<6 |0C01 selector<<7.
       mask: its first row in CtGbaSprite.masks (two words a row, bit =
       column); pixels: how many of its pixels are opaque. Both are offline
       references: tools/pack_rom_assets.py proves the rows equal the tiles'
       nonzero pixels, the cartridge reads opacity from the tiles, and the
       packed table uses this slot for an opaque-bounds index and has no masks array. */
    uint8_t x,y,attr,tile;
    uint16_t mask,pixels;
} CtGbaPiece;
typedef struct {
    const uint32_t *tiles;        /* Shared4bpp pool; ct_obj_tile_indices remaps it. */
    const uint16_t *tile_start;   /* frame_count+1 tile offsets */
    const uint16_t *piece_start;  /* frame_count+1 piece offsets */
    const CtGbaPiece *pieces;
    const uint16_t *palette;      /* 16 OBJ colors, color0 transparent */
    const uint32_t *masks;        /* piece opacity rows; null once packed */
} CtGbaSprite;
/* Parallel to ct_opening_scenes and ct_opening_sprites. */
extern const CtGbaScene ct_gba_scenes[CT_OPENING_SCENE_COUNT];
extern const CtGbaSprite ct_gba_sprites[];
/* Lossless tile dictionaries: logical tile numbers map to shared 8x8 data.
   BG animation destinations and OBJ frame offsets retain their numbering. */
extern const uint32_t ct_bg_tile_pool[],ct_obj_tile_pool[];
/* The distinct 16-colour rows of every scene palette. */
extern const uint16_t ct_palette_rows[][16];
extern const uint16_t *const ct_bg_tile_indices[],*const ct_obj_tile_indices[];
/* Rows of each world's 240x160 Select preview hidden behind the title band,
   by era: enough to show its lowest land, never past its highest. */
extern const uint8_t ct_world_map_lift[8];
/* What the Select map shows of each metatile: [era][layer][metatile][pixel].
   The picture is one pixel to 6.4 of the map's, so its columns and rows meet a
   metatile at five places; the pixel is row place * 5 + column place. A pixel
   is a palette index, with the front bit where its tile is over the other
   layer's back tiles; 0 is a transparent pixel of layer 0. */
enum { CT_WORLD_MAP_PLACES = 5, CT_WORLD_MAP_PIXELS = 25, CT_WORLD_MAP_FRONT = 0x80 };
extern const uint8_t ct_world_map_pixels[8][2][256][CT_WORLD_MAP_PIXELS];
/* Empty dialogue window per window colour (window_shades.window_template): the
   original window tiles with the field's per-line brightness ramp baked in,
   as the 256x64 4bpp OBJ canvas (four 64x64 columns) and the OBJ palettes of
   its rows 0-31 and 32-63. Entries 1-3: text body, shadow, shadow corner.
   Sized for three lines of the message font. */
/* Original menu art (gba_video.menu_art): one palette index per pixel. */
/* The palettes hold the clear entry, 32 colours and one spare, so a word copy can
   start at the clear entry. */
enum { CT_MENU_PORTRAIT_TILES = 36, CT_MENU_PORTRAIT_COLOURS = 32, CT_MENU_PORTRAIT_PALETTE = 34 };
typedef struct {
    /* Crono, Marle, Lucca, Robo, Frog, Ayla, Magus, the Epoch: 48x48 pixels as 8x8
       tiles in the order of the naming screen's OBJs. */
    uint32_t portraits[8][CT_MENU_PORTRAIT_TILES * 16];
    uint16_t portrait_palettes[8][CT_MENU_PORTRAIT_PALETTE];
    uint8_t faces[7][16 * 16];        /* save-screen faces, same order */
    uint16_t face_palettes[7][16];
    uint8_t logo[24 * 96];            /* "Battle Mode" */
    uint16_t logo_palette[16];
    uint8_t hand[16 * 16];
    uint16_t obj_palette[16];
    char grid[81];                    /* name-entry keys, 8 rows x 10 */
} CtMenuArt;
extern const CtMenuArt ct_menu_art;
#define CT_WINDOW_W @WINDOW_W@
#define CT_WINDOW_H @WINDOW_H@
extern const uint32_t ct_window_tiles[8][2048];
extern const uint16_t ct_window_palette[8][32];
/* Battle HUD (gba_video.hud_template), per window colour: a 64x32 fill
   texture as 4bpp tiles (8 across, 4 down) and the OBJ palette of every HUD
   window (4-11 that colour's window colours, darkest first). */
extern const uint32_t ct_hud_texture[8][256];
extern const uint16_t ct_hud_palette[8][16];
#endif
""".replace("@SCENE_COUNT@", str(len(SCENE_ORDER)))
    .replace("@WINDOW_W@", str(gba_video.WINDOW_W))
    .replace("@WINDOW_H@", str(gba_video.WINDOW_H))
)


def words(rgb):
    return [bgr555(rgb[i : i + 3]) for i in range(0, len(rgb), 3)]


def blend_color(main_word, sub_word, effect):
    """SNES color math: add/subtract native RGB5, halve, then clamp to0..31.

    Pinned Belthasar src/scene.c CtComposeScene and snes/ppu.c agree on this
    order. Expanding to RGB8 first introduces rounding errors for half-add.
    """
    word = 0
    for shift in (0, 5, 10):
        main, sub = (main_word >> shift) & 31, (sub_word >> shift) & 31
        value = main - sub if effect & 128 else main + sub
        if effect & 64:
            value >>= 1
        value = max(0, min(31, value))
        word |= value << shift
    return word


def packet(rom, table, index):
    p = table + index * 3
    return maps.lz_decompress(rom, int.from_bytes(rom[p : p + 3], "little") & 0x3FFFFF)


def tile_hash(layer):
    """The complete mutable map signature, independent of host byte order."""
    value = 2166136261
    for tile in layer:
        for byte in (tile & 255, tile >> 8):
            value = ((value ^ byte) * 16777619) & 0xFFFFFFFF
    return value


def copy_scene_tiles(scene, layers, args):
    """Original E4/E5 graphic planes, including the live overlapping walk."""
    sx, sy, right, bottom, dx, dy, mask = args
    for k, layer in enumerate(layers):
        low, high = bool(mask & (1 << k)), k < 2 and bool(mask & (8 | (64 << k)))
        if not layer or not (low or high):
            continue
        width, height = scene["widths"][k], scene["heights"][k]
        for y in range(bottom - sy + 1):
            for x in range(right - sx + 1):
                if sx + x >= width or dx + x >= width or sy + y >= height or dy + y >= height:
                    continue
                source, dest = (sy + y) * width + sx + x, (dy + y) * width + dx + x
                value, old = layer[source], layer[dest]
                if low:
                    old = (old & 256) | (value & 255)
                if high:
                    old = (old & 255) | (value & 256)
                layer[dest] = old


def bedroom_states(scene):
    """Apply the original curtain save/close/restore commands.

    Signatures include the offscreen save buffer. The runtime selects a prebaked
    image only when all three complete mutable maps agree with it.
    """
    layers = [list(layer) for layer in scene["layers"]]
    for mask in (0x3B, 0x3C):
        copy_scene_tiles(scene, layers, (0x13, 0x02, 0x1B, 0x0C, 0x13, 0x12, mask))
    states = []
    for name, source in (("closed", (0x13, 0x12, 0x1B, 0x1C)), ("open", (0x33, 0x32, 0x3B, 0x3C))):
        for mask in (0x3B, 0x3C):
            copy_scene_tiles(scene, layers, (*source, 0x13, 0x02, mask))
        states.append((name, [list(layer) for layer in layers]))
    return states


def compose_field_copy(scene, layers, blend_lut, black_index):
    """Raster the native scene from altered maps with the original PPU order."""
    pixels, occlusion = bytearray(), bytearray()
    order = ((2, 0), (1, 0), (0, 0), (1, 1), (0, 1), (2, 1))
    for y in range(scene["y"], scene["y"] + scene["height"]):
        for x in range(scene["x"], scene["x"] + scene["width"]):
            main = sub = coverage = mask = 0
            for k, priority in order:
                if not layers[k]:
                    continue
                width, height = scene["widths"][k], scene["heights"][k]
                tile = layers[k][((y // 16) % height) * width + (x // 16) % width]
                color = scene["atlases"][k][priority][tile * 256 + (y & 15) * 16 + (x & 15)]
                if not color:
                    continue
                if scene["main_layers"] & (1 << k):
                    main, coverage = color, 1 << k
                    mask |= (15 if priority else 0) if k == 2 else (7 if priority else 3)
                if scene["sub_layers"] & (1 << k):
                    sub = color
            if main and sub and coverage & scene["effect_flags"] & 7:
                color = blend_lut[(main << 8) | sub]
            else:
                color = main or sub or black_index
            pixels.append(color)
            occlusion.append(mask)
    return bytes(pixels), bytes(occlusion)


def render_meta(metas, chips, colors):
    """Produce exact independent low/high-priority 16px metatile atlases.

    Unlike the first prototype, chip0 after rebasing is a real tile. Only the
    source words below0x100 mean no field graphic; those use sentinel0xFFFF.
    """
    low, high = bytearray(len(metas) * 256), bytearray(len(metas) * 256)
    for mi, corners in enumerate(metas):
        for corner, (ci, pb, fx, fy, priority) in enumerate(corners):
            if ci == 0xFFFF or ci >= len(chips) or chips[ci] is None:
                continue
            tile = chips[ci]
            dest = high if priority else low
            for y in range(8):
                for x in range(8):
                    v = tile[(7 - y if fy else y) * 8 + (7 - x if fx else x)]
                    if v:
                        dest[mi * 256 + (corner // 2 * 8 + y) * 16 + corner % 2 * 8 + x] = colors[
                            pb + v
                        ]
    return bytes(low), bytes(high)


def field_tile_animations(rom, tileset):
    """Original four-chip DMA tracks and their hardware slot identities."""
    pointers = sprites.get_entries_3byte(rom, maps.TS_PTRS, 204)
    packet_id = rom[maps.SCENE_TS + tileset * 8 + 6]
    if packet_id == 255 or packet_id >= len(pointers):
        return {}
    chips = list(maps.decode_tiles(maps.lz_decompress(rom, pointers[packet_id]), 4))
    return tile_animations(chips, tile_records(rom, tileset), 768)


def scene_treasures(rom, sid):
    """C0:A742's bounded F5:F000 list, including source alias resolution.

    Record identity stays relative to ptr[0], independent of the selected room;
    it is the bit persisted in 7F:0001+(index>>3), not a per-map index.
    """
    if not 0 <= sid < 512:
        return []
    table, bank = 0x35F000, 0x350000

    def pointer(scene):
        return int.from_bytes(rom[table + scene * 2 : table + scene * 2 + 2], "little")

    base = pointer(0)
    seen = set()
    while True:
        if sid in seen:
            raise ValueError("Cyclic treasure alias")
        seen.add(sid)
        begin, end = pointer(sid), pointer(sid + 1)
        if begin == end:
            return []
        if not base <= begin < end <= 0x10000 or (end - begin) % 4:
            raise ValueError("Invalid treasure table bounds")
        first = bank + begin
        if int.from_bytes(rom[first : first + 2], "little"):
            break
        sid = int.from_bytes(rom[first + 2 : first + 4], "little")
        if sid >= 512:
            raise ValueError("Invalid treasure alias")
    records = []
    for offset in range(begin, end, 4):
        at = bank + offset
        tile = int.from_bytes(rom[at : at + 2], "little")
        payload = int.from_bytes(rom[at + 2 : at + 4], "little")
        index = (offset - base) // 4
        if index < 0 or 1 + index // 8 >= 0x200:
            raise ValueError("Treasure opened bit exceeds event globals")
        records.append(dict(x=tile & 255, y=tile >> 8, payload=payload, flag_index=index))
    return records


def _heckran_rocks(layers, width, high, chips, metas):
    # BG1 and BG2 share a high band. Only BG2 takes the BG3 waterfall
    # light, so mask it at the two exposed BG1 rocks in the lower cavern.
    water = layers[2]
    water[46 * width + 30] = 0
    pos = 50 * width + 25
    rock = layers[0][pos] * 256
    slot = 255  # The masked BG3 tile selected at field entry.
    assert slot not in water
    corners = []
    chips, metas = list(chips), list(metas)
    for corner, (tile, base, hf, vf, priority) in enumerate(metas[water[pos]]):
        offset = rock + (corner // 2) * 128 + (corner % 2) * 8
        pixels = gba_video.flipped(chips[tile], hf, vf)
        masked = [
            0 if high[offset + i // 8 * 16 + i % 8] else value for i, value in enumerate(pixels)
        ]
        corners.append((len(chips), base, False, False, priority))
        chips.append(masked)
    metas[slot] = corners
    water[pos] = slot
    return chips, metas


def field_data(rom, sid, compact=False):
    from field_palette import dynamic_indices

    field_map = field_maps.decode(rom, sid)
    h, md = field_map.header, field_map.packet
    ts, t3, pi = h[1:4]
    chips, metas, palette = field_map.chips, field_map.metas, field_map.palette
    widths, heights, layers = field_map.widths, field_map.heights, field_map.layers
    has3 = field_map.has_third
    if sid == cloud_seams.BLACKBIRD_SCENE:
        chips = cloud_seams.repair_chips(chips, metas, layers[1], widths[1])
    ch3, me3 = (
        maps.load_tileset_l3(
            rom,
            t3,
            sprites.get_entries_3byte(rom, maps.TS_PTRS, 204),
            sprites.get_entries_3byte(rom, maps.ASM3_PTRS, 19),
        )
        if has3
        else ([], [])
    )
    # A map packet can retain a BG3 grid while the scene's graphics selector
    # is FF (e.g. the prison bridge). The source decoder skips that absent
    # graphics bank. Keep its grid/command addresses, with transparent chips.
    if has3 and not me3:
        me3 = [[(0xFFFF, 0, False, False, False)] * 4 for _ in range(256)]
    # As in the source compositor, BG3 chip0 means transparent.
    me3 = [[(c if c else 0xFFFF, pb, fx, fy, p) for c, pb, fx, fy, p in m] for m in me3]
    scene_words = sorted(set(bgr555(c) for c in palette))
    if len(scene_words) > 127:
        raise ValueError(f"Scene{sid} requires more than127 exact colors")
    word_to_index = {w: i + 1 for i, w in enumerate(scene_words)}
    scene_palette = [0] * 256
    scene_palette[1 : 1 + len(scene_words)] = scene_words
    colors = [word_to_index[bgr555(c)] for c in palette]
    atlases = [render_meta(metas, chips, colors)] * 2 + [render_meta(me3, ch3, colors)]
    light_window = (
        hull_light.half_widths(layers[0], atlases[0], widths[0])
        if sid == cloud_seams.BLACKBIRD_SCENE
        else None
    )
    W, H = (
        max(widths[k] for k in range(3) if k < 2 or has3) * 16,
        max(heights[k] for k in range(3) if k < 2 or has3) * 16,
    )
    # C0:7477 copies the four authored camera edges. Bit 7 selects BG1's
    # full map instead. Camera coordinates may extend beyond a layer's grid.
    if h[10] & 128:
        x0, y0, x1, y1 = 0, 0, widths[0] * 16, heights[0] * 16
    else:
        x0, y0, x1, y1 = h[10] * 16, h[11] * 16, (h[12] + 1) * 16, (h[13] + 1) * 16
    if x0 >= x1 or y0 >= y1:
        raise ValueError("Empty original camera extent")
    # Native-only fields need the original full tile/collision grids, but
    # only a 240x160 software raster for Select. Sample the same source
    # coordinates before composition; do not rasterize up to a million
    # discarded pixels for every appended location.
    rw, rh = (240, 160) if compact else (max(W, x1), max(H, y1))
    xs = [x0 + x * (x1 - x0) // rw for x in range(rw)] if compact else range(rw)
    ys = [y0 + y * (y1 - y0) // rh for y in range(rh)] if compact else range(rh)
    main, sub = bytearray(rw * rh), bytearray(rw * rh)
    main_cov, sub_cov = bytearray(rw * rh), bytearray(rw * rh)
    priority_mask = bytearray(rw * rh)
    occlusion = bytearray(rw * rh)
    enabled = (md[4] & 7) | ((md[4] >> 4) & 7)
    # SNES mode1 order: BG3 low, BG2 low, BG1 low, BG2 high, BG1 high, BG3 high.
    for k, priority in [(2, 0), (1, 0), (0, 0), (1, 1), (0, 1), (2, 1)]:
        if not (enabled & (1 << k)) or not layers[k]:
            continue
        atlas = atlases[k][priority]
        for dy, y in enumerate(ys):
            tile_row, ly = (y // 16) % heights[k], y % 16
            for dx, x in enumerate(xs):
                ti = layers[k][tile_row * widths[k] + (x // 16) % widths[k]]
                v = atlas[ti * 256 + ly * 16 + x % 16]
                if v:
                    i = dy * rw + dx
                    # Original FIELD BGMODE09 has BG3.high above OBJ3;
                    # BG1/2.high above OBJ2, and BG1/2.low above OBJ0/1.
                    # All eight opening fields place BG1/2 on the main screen.
                    # The bit is kept independently of color math/upper layer
                    # coverage because any opaque layer above an OBJ blocks it.
                    if md[4] & (1 << k):
                        occlusion[i] |= (
                            (15 if priority else 0) if k == 2 else (7 if priority else 3)
                        )
                    if md[4] & (1 << k):
                        main[i], main_cov[i] = v, 1 << k
                        priority_mask[i] = priority
                    if (md[4] >> 4) & (1 << k):
                        sub[i], sub_cov[i] = v, 1 << k
    # Compact Select rasters can contain more RGB5 blend results than an8-bit
    # preview palette can hold. Keep host indices wide until that preview is
    # adapted; native tile groups/CGRAM above never pass through this palette.
    pixels, foreground = [0] * (rw * rh), [0] * (rw * rh)
    # Do the PPU arithmetic in native5-bit channels. Color math happens before
    # the optional8-bit preview conversion, with halving BEFORE clamping.
    blend_cache = {}
    for i, (ma, su) in enumerate(zip(main, sub)):
        pair = (ma, su, bool(main_cov[i] & (md[5] & 7)))
        if pair not in blend_cache:
            word = scene_palette[ma]
            if sub_cov[i] and pair[2]:
                word = blend_color(word, scene_palette[su], md[5])
            elif not main_cov[i] and sub_cov[i]:
                word = scene_palette[su]
            if word not in word_to_index:
                index = len(word_to_index) + 1
                if index >= 240 and not compact:
                    raise ValueError(f"Scene{sid} exceeds239 exact colors with SNES color math")
                word_to_index[word] = index
                if index >= len(scene_palette):
                    scene_palette.append(word)
                else:
                    scene_palette[index] = word
            blend_cache[pair] = word_to_index[word]
        pixels[i] = blend_cache[pair]
        if priority_mask[i]:
            foreground[i] = pixels[i]
    preview_adaptation = None
    if compact and len(word_to_index) > 239:
        # Protect every unblended source shade so atlas indices stay exact.
        # Only Select's extra color-math results are merged. Actual hardware
        # backgrounds retain their original source palette and blend operands.
        original_palette = scene_palette
        protected = set(scene_words)
        kept = set(word_to_index)
        weights = Counter(original_palette[i] for i in pixels)
        for word in kept:
            weights[word] += 1

        def error(a, b):
            return sum((((a >> shift) & 31) - ((b >> shift) & 31)) ** 2 for shift in (0, 5, 10))

        while len(kept) > 239:
            choices = []
            for word in sorted(kept - protected):
                nearest = min(kept - {word}, key=lambda value: (error(word, value), value))
                choices.append((error(word, nearest) * weights[word], word, nearest))
            _, word, nearest = min(choices)
            weights[nearest] += weights[word]
            kept.remove(word)
        lookup = {word: index + 1 for index, word in enumerate(scene_words)}
        scene_palette = [0] * 256
        scene_palette[1 : len(scene_words) + 1] = scene_words
        for word in sorted(kept - protected):
            lookup[word] = len(lookup) + 1
            scene_palette[lookup[word]] = word
        nearest = {
            word: (
                word if word in kept else min(kept, key=lambda value: (error(word, value), value))
            )
            for word in word_to_index
        }
        remap = [0] + [
            lookup[nearest[word]] for word in original_palette[1 : len(word_to_index) + 1]
        ]
        changed = {word for word in word_to_index if word not in kept}
        preview_adaptation = dict(
            original_colors=len(word_to_index),
            retained_colors=len(kept),
            merged_colors=len(changed),
            changed_pixels=sum(original_palette[index] in changed for index in pixels),
            max_rgb5_squared_error=max(error(word, nearest[word]) for word in changed),
            scope="Select preview only; native tiles/CGRAM unchanged",
        )
        pixels = [remap[index] for index in pixels]
        foreground = [remap[index] for index in foreground]

    def crop(data):
        if compact:
            return bytes(data)
        return b"".join(bytes(data[y * rw + x0 : y * rw + x1]) for y in range(y0, y1))

    # Keep the imported maps intact. The preview follows the two BG3
    # substitutions made to the writable layer on entry to Heckran Cave.
    source_layers = layers
    if sid == 49:
        layers = [layers[0], layers[1], layers[2].copy()]
        ch3, me3 = _heckran_rocks(layers, widths[2], atlases[0][1], ch3, me3)
        atlases[2] = render_meta(me3, ch3, colors)
    mw, mh, shape, zp, zf, mv = maps.scene_props(rom, sid)
    return dict(
        id=sid,
        x=x0,
        y=y0,
        width=x1 - x0,
        height=y1 - y0,
        map_w=mw,
        map_h=mh,
        gba_groups=[(chips, metas, False), (ch3, me3, True)],
        gba_group_of=[0, 0, 1],
        tile_animations=field_tile_animations(rom, ts),
        palette_selector=pi,
        dynamic_palette=dynamic_indices(rom, pi),
        cgram=[bgr555(c) for c in palette] + [0] * (128 - len(palette)),
        pixels=crop(pixels),
        foreground=crop(foreground),
        palette=scene_palette,
        layers=layers,
        source_layers=source_layers,
        widths=widths,
        heights=heights,
        atlases=atlases,
        shape=shape,
        zplane=zp,
        zflags=zf,
        mover=mv,
        exits=maps.scene_exits(rom, sid),
        world_props=None,
        occlusion=crop(occlusion),
        main_layers=md[4] & 7,
        sub_layers=(md[4] >> 4) & 7,
        effect_flags=md[5],
        light_window=light_window,
        obj_screens=(md[4] >> 3 & 1) | (md[4] >> 6 & 2),
        scroll=list(md[1:4]),
        treasures=scene_treasures(rom, sid),
        compact_raster=compact,
        preview_color_adaptation=preview_adaptation,
    )


def world_property_cells(grids, prop_table):
    """Expand C2:29BA's two-byte block properties into192x128cell nibbles."""
    if len(grids) != 12288 or len(prop_table) != 512:
        raise ValueError("Original world grid/property packet bounds changed")
    props = bytearray(192 * 128)
    for y in range(128):
        for x in range(192):
            block = grids[6144 + (y // 2) * 96 + x // 2]
            value = prop_table[block * 2 + y % 2]
            props[y * 192 + x] = (value & 15) if x & 1 else value >> 4
    return bytes(props)


def world_descriptor(rom, era):
    """The era's 23 packet selectors, C6:FD00."""
    at = 0x60000 + int.from_bytes(rom[0x6FD00 + era * 2 : 0x6FD02 + era * 2], "little")
    return rom[at : at + 23]


def completed_world(rom, era):
    """The completed 1999 A.D. packets, or None for an era the ROM finished."""
    import world_1999

    return world_1999.build(bytes(rom)) if era == world_1999.ERA else None


def world_property_data(rom, era, grids=None):
    """Original C2:29BA reads descriptor+12h, independently of BG3's+14h."""
    if era not in WORLD_ERAS:
        raise ValueError("World property era is outside the catalog")
    h = 0x60000 + int.from_bytes(rom[0x6FD00 + era * 2 : 0x6FD02 + era * 2], "little")
    d = rom[h : h + 23]
    completed = completed_world(rom, era)
    if grids is None:
        grids = completed["grids"] if completed else packet(rom, 0x6FF20, d[17])
    blocks = completed["property_blocks"] if completed else packet(rom, 0x6FF80, d[18])
    props = world_property_cells(grids, blocks)
    pointer = 0x6FF80 + d[18] * 3
    metadata = dict(
        descriptor_file_offset=h,
        selector_offset=18,
        selector=d[18],
        pointer_file_offset=pointer,
        compressed_file_offset=int.from_bytes(rom[pointer : pointer + 3], "little") & 0x3FFFFF,
        block_bytes=len(blocks),
        block_sha256=hashlib.sha256(blocks).hexdigest(),
        cell_bytes=len(props),
        cell_sha256=hashlib.sha256(props).hexdigest(),
    )
    return props, metadata


# The Select map shows a world's 240x160 preview in the 144 rows below a
# 16-row title band. Rows whose pixels all use the sea colours of the first
# five rows are open sea; the lift hides as many top rows as the lowest land
# needs, without hiding the highest.
WORLD_MAP_LIFT = 6
MAP_TITLE_ROWS = 16


def world_map_lift(raster):
    from collections import Counter

    counts = Counter(raster[: 240 * 5])
    sea = {colour for colour, n in counts.items() if n > 20}
    land = [r for r in range(160) if any(v not in sea for v in raster[r * 240 : (r + 1) * 240])]
    if not land:
        return WORLD_MAP_LIFT
    return max(WORLD_MAP_LIFT, min(land[-1] - (159 - MAP_TITLE_ROWS), land[0] + 1))


# Offsets inside a metatile that the Select map's columns and rows sample, in
# the order of five neighbouring pixels: 32 map pixels to five.
MAP_PLACES = [x * 32 // 5 % 16 for x in range(5)]
FRONT_BIT, COLOUR_BITS = 0x80, 0x7F  # CT_WORLD_MAP_FRONT


def world_map_pixels(defs, chips, colors):
    """Each layer's 256 metatiles as the Select map samples them (ct_world_map_pixels)."""
    layers = []
    for bg in (0, 1):
        blocks = []
        for block in range(256):
            pixels = []
            for y in MAP_PLACES:
                for x in MAP_PLACES:
                    off = bg * 2048 + block * 8 + (y // 8 * 2 + x // 8) * 2
                    chip = int.from_bytes(defs[off : off + 2], "little")
                    tx, ty = x % 8, y % 8
                    v = chips[chip & 1023][
                        (7 - ty if chip & 0x8000 else ty) * 8 + (7 - tx if chip & 0x4000 else tx)
                    ]
                    front = FRONT_BIT if v and chip & 0x2000 else 0
                    pixels.append(
                        0 if bg == 0 and not v else colors[((chip >> 10) & 7) * 16 + v] | front
                    )
            blocks.append(pixels)
        layers.append(blocks)
    return layers


# 600 A.D.'s sea colours in the map's own palette are a greyer set than any step of
# their cycle. The SNES loads the map in the dark and the cycle has replaced them before
# it can be seen; the GBA shows the map sooner, so the map starts on the first step.
CYCLED_FROM_START = {1: 2}  # era: palette row
PALETTE_ROW_BYTES = 32


def world_palette(rom, era, descriptor):
    """The map's CGRAM image, with the colours it first shows."""
    palette = bytearray(packet(rom, 0x6FEA0, descriptor[10]))
    if era in CYCLED_FROM_START:
        at = CYCLED_FROM_START[era] * PALETTE_ROW_BYTES
        palette[at : at + PALETTE_ROW_BYTES] = packet(rom, 0x6FEA0, descriptor[11])[
            :PALETTE_ROW_BYTES
        ]
    return bytes(palette)


def world_data(rom, era=0, compact=False):
    """An era's two original BG layers and world entrances, directly from ROM.

    ROM C6:FF20 decompresses to two96x64 grids. C6:FF00 has two256-metatile
    definition banks. FE20's seven graphics packets are the common BG chars.
    FF80 is the two-byte-per-BG2-metatile8px-cell property table.
    """
    if era not in WORLD_ERAS:
        raise ValueError(f"World era{era} is outside the cartridge content catalogue")
    h = 0x60000 + int.from_bytes(rom[0x6FD00 + era * 2 : 0x6FD02 + era * 2], "little")
    d = rom[h : h + 23]
    completed = completed_world(rom, era)
    if completed:
        defs, grids = completed["defs"], completed["grids"]
    else:
        defs, grids = packet(rom, 0x6FF00, d[16]), packet(rom, 0x6FF20, d[17])
    pal = world_palette(rom, era, d)
    chips = []
    for index in d[:7]:
        if index & 128:
            continue
        chips += list(maps.decode_tiles(packet(rom, 0x6FE20, index), 4))
    if completed:
        import world_1999

        if len(chips) != world_1999.ROM_TILES:
            raise ValueError("1999 A.D. tile count changed")
        chips += completed["extra_tiles"]
    chips += [bytes(64)] * (1024 - len(chips))
    palette_words = [
        int.from_bytes(pal[i : i + 2], "little") & 32767 for i in range(0, len(pal), 2)
    ]
    unique = sorted(set(palette_words[:128]))
    if len(unique) > 127:
        raise ValueError(f"World{era} exceeds exact background color budget")
    lookup = {v: i + 1 for i, v in enumerate(unique)}
    colors = [lookup[v] for v in palette_words[:128]]
    palette = [0] * 256
    palette[1 : len(unique) + 1] = unique
    # Native layers retain both complete original maps; only the camera/preview
    # range is limited to the connected early locations in this cartridge.
    x0, y0, W, H = WORLD_BOUNDS[era]
    rw, rh = (240, 160) if compact else (W, H)
    pixels = bytearray(rw * rh)
    foreground = bytearray(rw * rh)
    occlusion = bytearray(rw * rh)
    # BG2's front tiles lie over BG1's back ones: 12000 B.C.'s land over its clouds.
    land_front = bytearray(rw * rh)
    for bg in (1, 0):
        for py in range(rh):
            y = y0 + py * H // rh
            for px in range(rw):
                x = x0 + px * W // rw
                block = grids[bg * 6144 + (y // 16) * 96 + x // 16]
                ci = (y % 16 // 8) * 2 + x % 16 // 8
                off = bg * 2048 + block * 8 + ci * 2
                chip = int.from_bytes(defs[off : off + 2], "little")
                tile = chips[chip & 1023]
                tx, ty = x % 8, y % 8
                v = tile[(7 - ty if chip & 0x8000 else ty) * 8 + (7 - tx if chip & 0x4000 else tx)]
                if bg == 0 and not v:
                    continue
                color = colors[((chip >> 10) & 7) * 16 + v]
                if bg == 1:
                    land_front[py * rw + px] = bool(v and chip & 0x2000)
                if bg == 1 or chip & 0x2000 or not land_front[py * rw + px]:
                    pixels[py * rw + px] = color
                # C2/0147 sets BGMODE09 on the overworld too, confirmed against
                # original WRAM's mode shadow. Color0 remains transparent to
                # OBJ priority even though the base renderer fills its color.
                if v:
                    occlusion[py * rw + px] |= 7 if chip & 0x2000 else 3
                if bg == 0:
                    foreground[py * rw + px] = color if chip & 0x2000 else 0
    # C2:29BA selects property blocks through descriptor+12h. +14h selects
    # BG3; the two happen to match in the opening eras, concealing a later
    # world collision error when that unrelated selector was reused here.
    props, property_source = world_property_data(rom, era, grids)
    # Original entrances. Bit7 arms the cell; destination flags use the same bits
    # as field exits. Keep every record; runtime may limit destinations to assets.
    records = packet(rom, 0x6FFC0, d[21])
    exits = []
    for i in range(records[0]):
        q = records[1 + i * 7 : 8 + i * 7]
        cell, destination = int.from_bytes(q[:2], "little"), int.from_bytes(q[3:5], "little")
        if not cell & 128:
            continue
        dx = q[5] * 16 + 8 - (8 if destination & 0x800 else 0)
        dy = q[6] * 16 + 15 - (8 if destination & 0x1000 else 0)
        exits.append(
            dict(
                pos=((cell & 127) * 16, ((cell >> 8) & 63) * 16),
                size=(16, 16),
                kind="scene",
                dest=destination & 511,
                dpos=(dx, dy),
                facing=(destination >> 9) & 3,
            )
        )
    # The same two BGs as GBA metatiles: 16x16 blocks of four SNES map words.
    world_metas = []
    for bg in (0, 1):
        blocks = []
        for block in range(256):
            corners = []
            for ci in range(4):
                off = bg * 2048 + block * 8 + ci * 2
                chip = int.from_bytes(defs[off : off + 2], "little")
                corners.append(
                    (
                        chip & 1023,
                        ((chip >> 10) & 7) * 16,
                        bool(chip & 0x4000),
                        bool(chip & 0x8000),
                        bool(chip & 0x2000),
                    )
                )
            blocks.append(corners)
        world_metas.append(blocks)
    world_maps = [list(grids[bg * 6144 : (bg + 1) * 6144]) for bg in (0, 1)] + [[]]
    # Bridges, castles and craters that only the era's script places need their tiles too.
    import world_script_walk

    map_states = world_script_walk.era_map_states(rom, era, grids)
    return dict(
        id=496 + era,
        x=x0,
        y=y0,
        width=W,
        height=H,
        map_w=96,
        map_h=64,
        gba_groups=[(chips, world_metas[0], False), (chips, world_metas[1], False)],
        gba_group_of=[0, 1, 0],
        gba_maps=world_maps,
        gba_sizes=[(96, 64), (96, 64), (0, 0)],
        map_states=map_states,
        cgram=list(palette_words[:128]),
        pixels=bytes(pixels),
        foreground=bytes(foreground),
        palette=palette,
        layers=[[], [], []],
        widths=[0, 0, 0],
        heights=[0, 0, 0],
        atlases=[(b"", b"")] * 3,
        shape=bytes(96 * 64),
        zplane=bytes([1]) * (96 * 64),
        zflags=bytes(96 * 64),
        mover=bytes(96 * 64),
        exits=exits,
        world_props=props,
        world_property_source=property_source,
        main_layers=3,
        sub_layers=0,
        effect_flags=0,
        occlusion=bytes(occlusion),
        compact_raster=compact,
        map_pixels=world_map_pixels(defs, chips, colors),
    )


def sprite_priority_frame(rom, sid, frame):
    """Original assembly-unit ownership, before cropping or GBA repacking.

    C0:CD4F/CD6B/CD87/CDA3 select the class0 unit's priority using its
    unsigned Y byte (<E8 ->0C00, >=E8 ->0C01). Classes1/2 select by unit
    index (first4 ->0C00; remaining ->0C01), C0:D4BE/DA1B. A pixel-row
    split would bisect units such as a head whose origin is -24.
    Values:0=0C00,1=0C01,2=class3 fixed OBJ2; transparent pixels are255.
    """
    _, gfx, _, assembly = sprites.parse_tables(rom)
    header = sprites.read_header(rom, sid)
    tiles = list(maps.decode_tiles(sprites.read_sprite_graphics(rom, gfx, header["bitmap"]), 4))
    chips, offsets, units = sprites.assembly_frame(rom, assembly, header, frame)
    # Assembly offsets are signed source coordinates, not a promise that an
    # actor fits the old 96px preview canvas. Large actors (including Gato)
    # place head units above -40. Bound the complete 16px units before
    # composing; sprite_data crops only after their opaque pixels survive.
    origin = max(0, -min(min(x, y) for x, y in offsets))
    size = origin + max(max(x, y) + 16 for x, y in offsets)
    pixels, selectors = bytearray(size * size), bytearray([255]) * (size * size)
    cls = header["size"] & 3
    for unit in range(units):
        ox, oy = offsets[unit]
        selector = int((oy & 255) >= 0xE8) if cls == 0 else int(unit >= 4) if cls < 3 else 2
        for corner, (lx, ly) in sprites.CHIP_LOCAL.items():
            word = chips[unit * 4 + corner]
            tile_index = word & 0x7FF  # 11 bits: Ayla's chips reach tiles 1024-1119
            if tile_index >= len(tiles):
                continue
            tile = tiles[tile_index]
            for y in range(8):
                for x in range(8):
                    value = tile[
                        (7 - y if word & 0x8000 else y) * 8 + (7 - x if word & 0x4000 else x)
                    ]
                    px, py = origin + ox + lx + x, origin + oy + ly + y
                    if not value or not (0 <= px < size and 0 <= py < size):
                        continue
                    position = py * size + px
                    if pixels[position]:
                        continue  # The first original OAM unit owns overlaps.
                    pixels[position], selectors[position] = value, selector
    return pixels, selectors, size, origin


# Field opcodes that load an object's sprite: PC loads name a fixed character.
PC_SPRITE_LOADS = {0x57: 0, 0x5C: 1, 0x62: 2, 0x6A: 3, 0x68: 4, 0x6C: 5, 0x6D: 6}


def sprite_load(body, position):
    """The sprite an instruction loads into its object, or None."""
    op = body[position]
    if op in PC_SPRITE_LOADS:
        return PC_SPRITE_LOADS[op]
    if op in (0x80, 0x81, 0x82, 0x83):
        return body[position + 1] + (7 if op == 0x82 else 256 if op == 0x83 else 0)
    return None


def scene_static_poses(rom, sid):
    """{sprite: assemblies} that AC (C0:2F45) holds on an object of this scene.

    AC names an assembly directly, outside the sprite's action table, so the
    action-table walk in sprite_data alone misses poses such as the knocked-down
    executioners (scene 30, AC 19). An object's code runs from its first
    function to the next object's; its sprite is the last load before the AC.
    """
    header = rom[0x360000 + sid * 14 : 0x360000 + sid * 14 + 14]
    _, body = script.load_script(rom, int.from_bytes(header[8:10], "little"))
    count = (int.from_bytes(body[0:2], "little")) // 32
    starts = sorted({int.from_bytes(body[o * 32 : o * 32 + 2], "little") for o in range(count)})
    poses, position, sprite, owner = {}, starts[0] if starts else len(body), None, None
    while position < len(body):
        op, length = body[position], script.op_len(body, position)
        if length <= 0 or position + length > len(body):
            break
        current = max((start for start in starts if start <= position), default=None)
        if current != owner:
            owner, sprite = current, None
        loaded = sprite_load(body, position)
        if loaded is not None:
            sprite = loaded
        elif op == 0xAC and sprite is not None and body[position + 1] < 0x80:
            poses.setdefault(sprite, set()).add(body[position + 1])
        position += length
    return poses


# Sprites a battle stage draws scaled: Magus in his fight (docs/battle-stage.md).
# Sprite 506 has the same art, and the cartridge stores the two as one.
STAGE_SCALED_SPRITES = (505, 506)
BATTLE_IDLE_WINDOW, BATTLE_WINDOW_ENTRIES = 0x0C, 4


def battle_idle_poses(rom, sid):
    """An enemy's idle assemblies, one list per facing (src/battle/battle_anim.c battle_anim_entry)."""
    bank = rom[0x240000:0x250000]

    def word(address):
        return int.from_bytes(bank[address : address + 2], "little")

    animation = bank[0xF600 + (sid - 256) * 10 + 3]
    poses, dwells = word(0x2600 + animation * 2), word(0x2800 + animation * 2)
    stride = ((word(0x2600 + (animation + 1) * 2) - poses) & 0xFFFF) // 4
    result = []
    for facing in range(4):
        window = []
        for entry in range(BATTLE_IDLE_WINDOW, BATTLE_IDLE_WINDOW + BATTLE_WINDOW_ENTRIES):
            pose = bank[poses + facing * stride + entry]
            if pose == 255 or not bank[dwells + entry]:
                break
            window.append(pose)
        result.append(window)
    return result


def pack_sprite(sprite):
    """OBJ tiles and pieces of a sprite_data record, as the cartridge draws it."""
    return gba_video.build_sprite(
        sprite["frames"],
        sprite["width"],
        sprite["height"],
        sprite["anchor_y"],
        sprite.get("priority_frames"),
        sprite.get("shared_cuts", ()),
    )


# Frog's sideways hurt poses (6A, and 6B mirrored) reach the edge of their 16-pixel units
# with the cape unoutlined on eight rows: the only battle poses of a party member whose
# drawing is cut off. Each pose's last cape column, and the column its outline belongs in.
FROG = 4
FROG_HURT_POSES = {0x6A: (15, 16), 0x6B: (-16, -17)}
FROG_HURT_ROWS = range(-12, -4)
OUTLINE_COLOUR = 1


def close_cut_outline(frame, edge, outline):
    """The composed pose with the outline its units had no room for."""
    pixels, selectors, size, origin = frame
    wider = size + 2
    closed, owners = bytearray(wider * wider), bytearray([255]) * (wider * wider)
    for y in range(size):
        start = (y + 1) * wider + 1
        closed[start : start + size] = pixels[y * size : (y + 1) * size]
        owners[start : start + size] = selectors[y * size : (y + 1) * size]
    for row in FROG_HURT_ROWS:
        centre = (origin + 1 + row) * wider + origin + 1
        closed[centre + outline] = OUTLINE_COLOUR
        owners[centre + outline] = owners[centre + edge]
    return closed, owners, wider, origin + 1


def sprite_data(rom, sid, static_poses=()):
    # All original animation actions used by the opening VM, including Crono's
    # sleeping/waking poses and Marle's collision poses. Preserve original assembly
    # numbers for static-frame event commands; deduplicate the actual raster frames.
    # static_poses adds the AC assemblies that event programs hold directly.
    # PC action tables have128 entries: Ayla's Fair drinking loop is51 hex.
    # NPC tables retain their supported64 rows; unused high rows are empty,
    # rather than interpreting the following sprite's table as animation data.
    animations = [sprites.build_anim(rom, sid, action) for action in range(128 if sid < 7 else 64)]
    animations += [[] for _ in range(128 - len(animations))]
    assembly_ids = {frame for anim in animations for frames, _ in anim for frame in frames} | {0}
    # Size class 3 (header size & 3): C0:47E9 calls C0:E12A once when the
    # sprite loads, which composes assembly 0 into VRAM and fixes its OAM.
    # The per-frame drawer C0:CAD9 skips class 3, so these objects show
    # assembly 0 whatever their action steps select (the Dragon Tank's
    # rolling body steps to an all-zero assembly 1 and still shows 0).
    if (sprites.read_header(rom, sid)["size"] & 3) == 3:
        animations = [[([0] * 4, delay) for _, delay in anim] for anim in animations]
        assembly_ids, static_poses = {0}, ()
    for frame in sorted(set(static_poses) - assembly_ids):
        try:
            if any(sprite_priority_frame(rom, sid, frame)[0]):
                assembly_ids.add(frame)
        except (IndexError, ValueError):
            continue  # An AC beyond this sprite's assembly table draws nothing.
    # Lavos shares assembly 155 across its shell sprites. The Ocean Palace
    # event uses AC 05/06 directly for the open eye, outside the action table.
    if sprites.read_header(rom, sid)["assembly"] == 155:
        assembly_ids.update((5, 6))
    composed = {f: sprite_priority_frame(rom, sid, f) for f in sorted(assembly_ids)}
    if sid == FROG:
        for pose, (edge, outline) in FROG_HURT_POSES.items():
            composed[pose] = close_cut_outline(composed[pose], edge, outline)
    coords = [
        (i % size - origin, i // size - origin)
        for pixels, _, size, origin in composed.values()
        for i, value in enumerate(pixels)
        if value
    ]
    # Four shipped resources used by later fields have no opaque assembly
    # pixels in any pose. Preserve their transparent frame/animation identity
    # without inventing visible graphics or calling min() on an empty set.
    x0, x1 = (min(x for x, _ in coords), max(x for x, _ in coords)) if coords else (0, 0)
    y0, y1 = (min(y for _, y in coords), max(y for _, y in coords)) if coords else (0, 0)
    W, H = x1 - x0 + 1, y1 - y0 + 1
    frames, priority_frames, mapping, dedup = [], [], [0] * 256, {}
    for f, (pixels, selectors, size, origin) in composed.items():
        # Every pose has its own source-unit bounds. Pad into the common
        # sprite bounds without allowing negative Python slices to wrap.
        raster, ownership = bytearray(W * H), bytearray([255]) * (W * H)
        sx, dx = max(0, origin + x0), max(0, -origin - x0)
        span = min(size, origin + x1 + 1) - sx
        for y in range(y0, y1 + 1):
            sy = origin + y
            if not 0 <= sy < size or span <= 0:
                continue
            start, dest = sy * size + sx, (y - y0) * W + dx
            raster[dest : dest + span] = pixels[start : start + span]
            ownership[dest : dest + span] = selectors[start : start + span]
        raster, ownership = bytes(raster), bytes(ownership)
        key = (raster, ownership)
        if key not in dedup:
            dedup[key] = len(frames)
            frames.append(raster)
            priority_frames.append(ownership)
        mapping[f] = dedup[key]
    shared_cuts = []
    if sid in STAGE_SCALED_SPRITES:
        shared_cuts = [
            sorted({mapping[pose] for pose in poses}) for poses in battle_idle_poses(rom, sid)
        ]
    return dict(
        id=sid,
        width=W,
        height=H,
        anchor_x=-x0,
        anchor_y=-y0,
        frames=frames,
        priority_frames=priority_frames,
        animations=animations,
        assembly_frames=mapping,
        shared_cuts=shared_cuts,
    )


def miniature_crono(rom):
    """Original world PC graphics and C3:E000 animation/assembly descriptors.

    C6:FDF0[0], ROM059A56, is Crono's8192-byte packet. It replaces the OBJ high
    name table at VRAM2000; the original game selects the per-character graphics
    at world entry. The first1024 bytes used by all stand/walk frames were checked
    byte-for-byte against original-core live VRAM2000..23FF.
    """
    chips = list(maps.decode_tiles(packet(rom, 0x6FDF0, 0), 4))

    def vram_tile(index):
        # The packet holds every PC's stand/walk band (Crono 00-1F, Robo
        # 60-7F) plus extra poses in its bottom band. World entry loads
        # Crono's E0,E1/F0,F1 into OBJ tiles 60,61/70,71 (original VRAM
        # 2C00), which the long idle (A2) draws: not Robo's packet tiles.
        if 0x60 <= index < 0x80:
            index += 0x80
        return chips[index]

    def animation(index):
        p = 0x30000 + int.from_bytes(rom[0x3E000 + index * 2 : 0x3E002 + index * 2], "little")
        frames = []
        for _ in range(32):
            op = rom[p]
            if op in (0, 1):
                p += 2  # zero / increment the walk-leg counter
            elif op == 4:
                frames.append((0x30000 + int.from_bytes(rom[p + 1 : p + 3], "little"), rom[p + 3]))
                p += 4
                if frames[-1][1] == 0:
                    break
            else:
                break  # backward loop: retain exactly one cycle
        return frames

    idle = [animation(index) for index in (3, 0, 6, 9)]
    walk = [animation(index) for index in (4, 1, 7, 10)]
    # C2:35BD-35D5: after 240 still frames the miniature plays animation A2
    # (C3:E1B8), facing the camera with its arms raised, whatever its facing.
    long_idle = animation(0xA2)
    descriptors = sorted({address for anim in idle + walk + [long_idle] for address, _ in anim})
    placements = {}
    for address in descriptors:
        if rom[address] != 1:
            raise ValueError("Unexpected miniature Crono multi-piece descriptor")
        dx = int.from_bytes(rom[address + 1 : address + 2], "little", signed=True)
        dy = int.from_bytes(rom[address + 2 : address + 3], "little", signed=True) + 1
        chip = int.from_bytes(rom[address + 3 : address + 5], "little")
        placements[address] = dx, dy, chip
    x0, y0 = min(p[0] for p in placements.values()), min(p[1] for p in placements.values())
    x1, y1 = (
        max(p[0] + 16 for p in placements.values()),
        max(p[1] + 16 for p in placements.values()),
    )
    W, H = x1 - x0, y1 - y0
    frames = []
    for address in descriptors:
        dx, dy, chip = placements[address]
        frame = bytearray(W * H)
        for y in range(16):
            for x in range(16):
                sx, sy = (15 - x if chip & 0x4000 else x), (15 - y if chip & 0x8000 else y)
                tile = vram_tile((chip & 255) + sx // 8 + (sy // 8) * 16)
                frame[(dy - y0 + y) * W + dx - x0 + x] = tile[(sy % 8) * 8 + sx % 8]
        frames.append(bytes(frame))
    lookup = {address: i for i, address in enumerate(descriptors)}
    idle_anim = [([lookup[a[0][0]] for a in idle], 1)]
    walk_anim = [
        ([lookup[walk[facing][i][0]] for facing in range(4)], max(1, walk[0][i][1]))
        for i in range(4)
    ]
    long_idle_anim = [([lookup[address]] * 4, duration) for address, duration in long_idle]
    return dict(
        id=0x8000,
        width=W,
        height=H,
        anchor_x=-x0,
        anchor_y=-y0,
        frames=frames,
        animations=[idle_anim, walk_anim, long_idle_anim] + [idle_anim] * 61,
        assembly_frames=list(range(len(frames))) + [0] * (256 - len(frames)),
    )


def scene_instructions(rom, sid):
    """Every instruction of a room's event script, as bytes.

    Walks instruction boundaries so inline palette blobs cannot pass for opcodes.
    """
    header = rom[0x360000 + sid * 14 : 0x360000 + sid * 14 + 14]
    _, body = script.load_script(rom, int.from_bytes(header[8:10], "little"))
    position = 0
    while position < len(body):
        length = script.op_len(body, position)
        if length <= 0 or position + length > len(body):
            raise ValueError(f"Scene{sid} instruction overruns its body at{position:04X}")
        yield body[position : position + length]
        position += length


def scene_sprite_ids(rom, sid):
    """Every original sprite load, including branches absent from a new game.

    Party slots may use any of the seven PCs. The zeroed-memory init interpreter
    cannot enumerate later-story branches or the alternate enemies in scene112.
    """
    result = set(range(7))
    for instruction in scene_instructions(rom, sid):
        op = instruction[0]
        if op in (0x80, 0x81, 0x82, 0x83):
            result.add(instruction[1] + (7 if op == 0x82 else 256 if op == 0x83 else 0))
    return result


def script_map_states(rom, scene):
    """Map states the room's tile copies (E4/E5) reach, for merged-layer composites.

    The courtroom (scene 27) copies its spectators in from rows below the room.
    Each copy is applied to the stored map alone, for a branch that skips the
    others, and on top of the copies before it in the script.
    """
    states, together = [], [list(layer) for layer in scene["layers"]]
    for instruction in scene_instructions(rom, scene["id"]):
        if instruction[0] not in (0xE4, 0xE5):
            continue
        alone = [list(layer) for layer in scene["layers"]]
        copy_scene_tiles(scene, alone, instruction[1:8])
        copy_scene_tiles(scene, together, instruction[1:8])
        states += [alone, [list(layer) for layer in together]]
    return states


def native_screen_maps(video):
    """Bake initial merged screen entries, keeping dynamic source maps separate."""
    pairs = dict(zip(video["pair_keys"], video["pair_entries"]))
    result = []
    for _, sources in video["plan"]:
        width = max(video["sizes"][s >> 1][0] for s in sources) * 2
        height = max(video["sizes"][s >> 1][1] for s in sources) * 2
        entries = []
        for y in range(height):
            for x in range(width):
                values = []
                for sub in sources:
                    bg = sub >> 1
                    w, h = video["sizes"][bg]
                    meta = video["maps"][bg][((y >> 1) % h) * w + ((x >> 1) % w)]
                    values.append(video["entries"][sub][meta * 4 + (y & 1) * 2 + (x & 1)])
                front = values[0]
                if len(values) > 1:
                    back = values[1]
                    front = (
                        pairs.get(front << 16 | back, front) if front and back else front or back
                    )
                entries.append(front)
        result.append(dict(width=width, height=height, entries=entries))
    return result


def colour_distance(a, b):
    """Squared distance between two RGB5 words."""
    return sum((((a >> shift) & 31) - ((b >> shift) & 31)) ** 2 for shift in (0, 5, 10))


def merge_nearest_colours(colours, weights, protected, limit):
    """Drop the least noticeable colours from a set until it holds `limit` of them.

    A colour costs its distance to the nearest other one times the pixels that
    show it, and those pixels join that neighbour. Protected colours stay.
    """

    def nearest(word):
        return min(colours - {word}, key=lambda other: (colour_distance(word, other), other))

    if len(colours) <= limit:
        return
    neighbour = {word: nearest(word) for word in colours - protected}
    while len(colours) > limit:
        _, word, target = min(
            (colour_distance(word, other) * weights[word], word, other)
            for word, other in neighbour.items()
        )
        weights[target] += weights[word]
        colours.remove(word)
        del neighbour[word]
        for orphan in [other for other, near in neighbour.items() if near == word]:
            neighbour[orphan] = nearest(orphan)


@dataclass
class RoomColours:
    """The software raster's palette after merging, and what the merge changed."""

    words: list
    lookup: dict
    actor_lookup: dict
    merged: int = 0
    changed_pixels: int = 0
    largest_error: int = 0

    def nearest(self, word):
        if word not in self.lookup:
            word = min(self.words, key=lambda other: (colour_distance(word, other), other))
        return self.lookup[word]


def used_room_colours(scene):
    """Palette indices the room can show.

    The shared tileset holds graphics for other locations, so only the metatiles
    in this scene's maps count, plus the next metatile for the engine's
    door-opening increment. E4/E5 copy from those same maps.
    """
    indices = set(scene["pixels"]) | set(scene["foreground"])
    for layer, pair in zip(scene["layers"], scene["atlases"]):
        count = len(pair[0]) // 256
        metatiles = set(layer) | {v + 1 for v in layer if v + 1 < count}
        for atlas in pair:
            for metatile in metatiles:
                indices.update(atlas[metatile * 256 : (metatile + 1) * 256])
    if scene.get("map_pixels"):
        for grids in (scene["gba_maps"], *scene["map_states"]):
            for blocks, grid in zip(scene["map_pixels"], grids):
                indices.update(v & COLOUR_BITS for block in set(grid) for v in blocks[block])
    return indices


def adapt_palette(scene, actor_words):
    """Fit the room's and actors' colours into one palette with 16 left for the UI.

    Every actor colour is kept. Background shades are merged only when room and
    actors need more than 239 colours together.
    """
    original = scene["palette"]
    before = {original[i] for i in used_room_colours(scene) if i}
    kept = before | set(actor_words)
    weights = Counter(original[i] for i in scene["pixels"])
    weights.update({word: weights.get(word, 0) + 1 for word in kept})
    merge_nearest_colours(kept, weights, set(actor_words), ROOM_COLOUR_LIMIT)
    words = sorted(kept)
    lookup = {word: i + 1 for i, word in enumerate(words)}
    scene["palette"] = [0, *words] + [0] * (255 - len(words))
    room = RoomColours(words, lookup, dict(lookup))
    changed = before - kept
    if changed:
        room.merged = len(changed)
        room.changed_pixels = sum(original[i] in changed for i in scene["pixels"])
        room.largest_error = max(
            colour_distance(word, words[room.nearest(word) - 1]) for word in changed
        )
    remap = bytes([0] + [room.nearest(word) for word in original[1:]])
    scene["pixels"] = scene["pixels"].translate(remap)
    scene["foreground"] = scene["foreground"].translate(remap)
    scene["atlases"] = [(lo.translate(remap), hi.translate(remap)) for lo, hi in scene["atlases"]]
    if scene.get("map_pixels"):
        if len(words) > COLOUR_BITS:
            raise ValueError(
                f"Scene {scene['id']}'s Select map has more colours than its pixels can name"
            )
        scene["map_pixels"] = [
            [[remap[v & COLOUR_BITS] | v & FRONT_BIT for v in block] for block in layer]
            for layer in scene["map_pixels"]
        ]
    return room


def native_video(scene, script_states=()):
    """The scene's GBA layers, tiles and palette, built from the exact original chips.

    script_states are the map states its script's tile copies reach.
    """
    world = scene["world_props"] is not None
    if world:
        grids, sizes = scene["gba_maps"], scene["gba_sizes"]
        # The overworld leaves GBA BG3 to its cloud layer and merges the sparse
        # BG1/BG2 high band, found across the whole 96x64 map.
        limits = dict(max_layers=3, composite_crop=(0, 0, 96 * 16, 64 * 16))
        states = scene["map_states"]
        # Its engine may write any palette row: the travel flash turns them all white.
        dynamic = [colour for colour in range(128) if colour % 16]
    else:
        grids, sizes = scene["layers"], list(zip(scene["widths"], scene["heights"]))
        limits = {}
        dynamic = scene.get("dynamic_palette", ())
        states = (
            [layers for _, layers in bedroom_states(scene)]
            if scene["id"] == BEDROOM
            else script_states
        )
    # Actors on a screen (header nibble bit 3) take bit 4 of its mask.
    screens = scene.get("obj_screens", 0)
    main = scene["main_layers"] | (screens & 1) << 4
    sub = scene["sub_layers"] | (screens >> 1 & 1) << 4
    effect = scene["effect_flags"]
    # Hunting Range adds BG3 rain to the top visible ground or actor pixel.
    # Put the rain first so a second opaque terrain band cannot block the sum.
    if scene["id"] == 291 and (main, sub, effect) == (0x13, 4, 0x13):
        main, sub, effect = sub, main, sub
    video = gba_video.build_scene(
        scene["gba_groups"],
        scene["gba_group_of"],
        scene["cgram"],
        grids,
        sizes,
        main,
        sub,
        effect,
        (scene["x"], scene["y"], scene["width"], scene["height"]),
        states,
        scene.get("tile_animations"),
        dynamic_palette=dynamic,
        light_window=scene.get("light_window"),
        **limits,
    )
    video["maps"], video["sizes"] = grids, sizes
    return video


def _start_worker(rom):
    global _worker_rom
    _worker_rom = rom


def _note_worker_files():
    """Read here what the workers read: tools/run_step.py sees only this process."""
    for name in ("field_palette", "world_script_walk", "world_1999"):
        importlib.import_module(name)
    sys.modules["world_1999"].load()


def _worker_sprite(sid, poses):
    return sprite_data(_worker_rom, sid, poses)


def _prepared_scene(sid):
    """One decoded scene with its native video, for a worker process."""
    script_states = ()
    if sid >= 496:
        scene = world_data(_worker_rom, sid - 496, compact=True)
    else:
        scene = field_data(_worker_rom, sid, sid not in LEGACY_SCENE_ORDER)
        script_states = script_map_states(_worker_rom, scene)
    video = native_video(scene, script_states)
    # The software raster is only a reference: count the pixels where the
    # hardware layers differ from it before its palette is adapted.
    preview = gba_video.compose_preview(
        video,
        video["maps"],
        video["sizes"],
        scene["x"],
        scene["y"],
        scene["width"],
        scene["height"],
        (240, 160) if scene.get("compact_raster") else None,
    )
    video["mismatch"] = sum(a != scene["palette"][i] for a, i in zip(preview, scene["pixels"]))
    scene["gba"] = video
    if sid not in LEGACY_SCENE_ORDER or sid >= 496:
        scene["room_colours"] = adapt_palette(scene, ())
    return scene


def extract(rom, output, previews):
    output.mkdir(parents=True, exist_ok=True)
    previews.mkdir(parents=True, exist_ok=True)
    (output / "opening_assets.h").write_text(HEADER, encoding="utf-8")
    _note_worker_files()
    rom = visit_maps.image(rom)
    with ProcessPoolExecutor(initializer=_start_worker, initargs=(rom,)) as pool:
        waiting_scenes = pool.map(_prepared_scene, SCENE_ORDER, chunksize=4)
        actors = {
            sid: [
                a
                for a in script.extract_actors(rom, sid)[0]
                if a["sprite"] is not None and a["sprite"] not in (3, 4, 5, 6)
            ]
            for sid in SCENES
        }
        actor_sprites = {
            sid: {a["sprite"] for a in group} | {0, 1, 2} for sid, group in actors.items()
        }
        # Expand the new canyon scenes without changing existing fields' Mode4
        # palette adaptations. Native OBJ palettes remain independent and exact.
        for sid in CANYON_SCENES + EARLY_FIELD_SCENES + CATHEDRAL_FIELD_SCENES + STORY_FIELD_SCENES:
            actor_sprites[sid] = scene_sprite_ids(rom, sid)
        # Script-only packets can still name actors. Collect their dependencies
        # through the same opcode walk; no separate sprite whitelist is needed.
        script_sprites = set().union(*(scene_sprite_ids(rom, sid) for sid in EVENT_SCENES))
        sprite_ids = sorted(set().union(*actor_sprites.values()) | script_sprites)
        static_poses = {}
        for sid in EVENT_SCENES:
            for sprite, frames in scene_static_poses(rom, sid).items():
                static_poses.setdefault(sprite, set()).update(frames)
        poses = [static_poses.get(sid, ()) for sid in sprite_ids]
        all_sprites = list(pool.map(_worker_sprite, sprite_ids, poses, chunksize=4))
        scenes = list(waiting_scenes)
    all_sprites.append(miniature_crono(rom))
    _, _, palette_ptrs, _ = sprites.parse_tables(rom)
    sprite_palettes = {
        sid: [
            bgr555(c)
            for c in sprites.read_sprite_palette(
                rom, palette_ptrs, sprites.read_header(rom, sid)["palette"]
            )
        ]
        for sid in sprite_ids
    }
    # C2:2882..28EA loads the era's environmental palette into7F:8C00,
    # then packet0 into7F:8E00 and copies character_id*32 into OBJ rows
    # 7F:8D80/8DA0/8DC0. The environmental row at offset384 is unrelated.
    # Use Crono's character0 row in both eras, just as that loader does.
    character_palettes = packet(rom, 0x6FEA0, 0)
    sprite_palettes[0x8000] = [
        int.from_bytes(character_palettes[i * 2 : i * 2 + 2], "little") & 32767 for i in range(16)
    ]
    sprite_ids.append(0x8000)
    source = [
        "/* Generated locally from verified USA ROM; do not redistribute. */\n"
        '#include "opening_assets.h"\n'
    ]
    scene_initializers, sprite_initializers, manifest_scenes = [], [], []
    gba_scene_initializers, gba_sprite_initializers = [], []
    bedroom_initializers, bedroom_manifest = [], []
    dedup_arrays = {}

    def array(name, typ, data):
        key = (typ, bytes(data) if typ == "uint8_t" else tuple(data))
        if key in dedup_arrays:
            return dedup_arrays[key]
        dedup_arrays[key] = name
        source.append(c_array(name, typ, f"[{len(data)}]", data))
        return name

    for scene in scenes:
        sid, pre = scene["id"], f"ct_scene_{scene['id']}"
        legacy = sid in LEGACY_SCENE_ORDER and sid < 496
        used_sprites = set(actor_sprites.get(sid, {0, 1, 2}))
        if scene["world_props"] is not None:
            used_sprites.add(0x8000)
        actor_words = sorted({color for sp in used_sprites for color in sprite_palettes[sp][1:]})
        # Appended locations use native 4bpp BG/OBJ data and independent OBJ
        # palettes. Their Mode4 map preview has no actors, so it needs neither
        # actor palette reservations nor redundant software compositing caches.
        raster_actor_words = actor_words if legacy else []
        room = scene.get("room_colours") or adapt_palette(scene, raster_actor_words)
        room_words, room_lookup = room.words, room.lookup
        actor_lookup = room.actor_lookup

        # Unused scene actors use nearest original color only as an explicit fallback
        # for an unforeseen script-spawn; every original opening actor is exact.
        def color_index(word):
            if word in actor_lookup:
                return actor_lookup[word]

            return actor_lookup[min(actor_words, key=lambda other: colour_distance(word, other))]

        lut = (
            [
                0 if i == 0 else color_index(color)
                for sp in sprite_ids
                for i, color in enumerate(sprite_palettes[sp])
            ]
            if legacy
            else []
        )
        compact = not legacy
        if compact and not scene["gba"]["plan"]:
            raise ValueError(f"Scene{sid} has no native BG plan")
        refs = {
            k: (
                "0"
                if ((k == "foreground" and not legacy) or (k == "pixels" and compact))
                else array(pre + "_" + k, "uint8_t", scene[k])
            )
            for k in ("pixels", "foreground", "shape", "zplane", "zflags", "mover")
        }
        properties_ref = "0"
        if not scene["world_props"]:
            properties_ref = array(
                pre + "_properties",
                "uint32_t",
                [
                    shape | (plane << 8) | (flags << 16) | (mover << 24)
                    for shape, plane, flags, mover in zip(
                        scene["shape"], scene["zplane"], scene["zflags"], scene["mover"]
                    )
                ],
            )
        occlusion_ref = array(pre + "_occlusion", "uint8_t", scene["occlusion"]) if legacy else "0"
        pal_name = array(pre + "_palette", "uint16_t", scene["palette"])
        lut_name = array(pre + "_actor_lut", "uint8_t", lut) if legacy else "0"
        world_name = (
            array(pre + "_world_props", "uint8_t", scene["world_props"])
            if scene["world_props"]
            else "0"
        )
        blend_name = "0"
        if legacy and scene["world_props"] is None:
            nearest_cache = dict(room_lookup)

            def nearest_merged(word):
                if word not in nearest_cache:
                    nearest_cache[word] = room_lookup[
                        min(room_words, key=lambda value: (colour_distance(word, value), value))
                    ]
                return nearest_cache[word]

            table = bytearray(65536)
            active = set(v for pair in scene["atlases"] for atlas in pair for v in atlas if v)
            for ma in active | {0}:
                for su in active | {0}:
                    if not ma:
                        value = su
                    elif not su:
                        value = ma
                    else:
                        word = blend_color(
                            scene["palette"][ma], scene["palette"][su], scene["effect_flags"]
                        )
                        value = nearest_merged(word)
                    table[(ma << 8) | su] = value
            blend_name = array(pre + "_blend_lut", "uint8_t", table)
        if sid == BEDROOM:
            for name, layers in bedroom_states(scene):
                pixels, occlusion = compose_field_copy(scene, layers, table, room.nearest(0))
                pixel_ref = array(f"ct_bedroom_{name}_pixels", "uint8_t", pixels)
                occlusion_state_ref = array(f"ct_bedroom_{name}_occlusion", "uint8_t", occlusion)
                hashes = [tile_hash(layer) for layer in layers]
                bedroom_initializers.append(
                    "    {%s,%s,{%s}},"
                    % (pixel_ref, occlusion_state_ref, ",".join(str(v) + "u" for v in hashes))
                )
                bedroom_manifest.append(
                    dict(
                        name=name,
                        tile_hashes=hashes,
                        pixel_array=pixel_ref,
                        occlusion_array=occlusion_state_ref,
                        pixel_sha256=hashlib.sha256(pixels).hexdigest(),
                        occlusion_sha256=hashlib.sha256(occlusion).hexdigest(),
                    )
                )
                write_png_rgb(
                    str(previews / f"bedroom-curtains-{name}.png"),
                    preview_rgb(pixels, scene["palette"]),
                    scene["width"],
                    scene["height"],
                )
        exit_name = pre + "_exits"
        source.append(f"static const CtOpeningExit {exit_name}[{len(scene['exits'])}] = {{\n")
        for ex in scene["exits"]:
            source.append(
                "    {%s},\n"
                % ",".join(
                    map(
                        str,
                        [
                            *ex["pos"],
                            *ex["size"],
                            ex["dest"],
                            *ex["dpos"],
                            ex["facing"],
                            int(ex["kind"] == "world"),
                        ],
                    )
                )
            )
        source.append("};\n")
        layer_initializers = []
        for k in range(3):
            if not scene["layers"][k]:
                layer_initializers.append("{0,0,0,0,0,0}")
                continue
            original = scene.get("source_layers", scene["layers"])
            tp = array(pre + f"_layer{k}", "uint16_t", original[k])
            lo = array(pre + f"_atlas{k}", "uint8_t", scene["atlases"][k][0]) if legacy else "0"
            hi = (
                array(pre + f"_fore_atlas{k}", "uint8_t", scene["atlases"][k][1]) if legacy else "0"
            )
            layer_initializers.append(
                "{%d,%d,%d,%s,0,0}"
                % (scene["widths"][k], scene["heights"][k], len(scene["atlases"][k][0]) // 256, tp)
            )
        video, gpre = scene["gba"], f"ct_gba_{sid}"
        tiles_ref = array(
            gpre + "_tiles",
            "uint32_t",
            [
                int.from_bytes(video["tiles"][i : i + 4], "little")
                for i in range(0, len(video["tiles"]), 4)
            ],
        )
        gba_palette_ref = array(gpre + "_palette", "uint16_t", video["palette"])
        entry_refs = [
            array(gpre + f"_entries{s}", "uint16_t", e) if any(e) else "0"
            for s, e in enumerate(video["entries"])
        ]
        map_refs = [
            array(gpre + f"_map{k}", "uint16_t", m)
            if scene["world_props"] is not None and m
            else "0"
            for k, m in enumerate(video["maps"])
        ]
        pair_count = len(video["pair_keys"])
        key_ref = array(gpre + "_pair_keys", "uint32_t", video["pair_keys"]) if pair_count else "0"
        value_ref = (
            array(gpre + "_pair_entries", "uint16_t", video["pair_entries"]) if pair_count else "0"
        )
        bgs = [
            "{{%d,%d},%d,0}" % (ids[0], ids[1] if len(ids) > 1 else 255, priority)
            for priority, ids in video["plan"]
        ]
        bgs += ["{{255,255},0,0}"] * (4 - len(bgs))
        sizes = video["sizes"]
        anim_rows = []
        for ai, anim in enumerate(video["animations"]):
            ap = gpre + f"_animation{ai}"
            ar = array(
                ap + "_tiles",
                "uint32_t",
                [
                    int.from_bytes(anim["tiles"][i : i + 4], "little")
                    for i in range(0, len(anim["tiles"]), 4)
                ],
            )
            ad = array(ap + "_destinations", "uint16_t", anim["destinations"])
            at = array(ap + "_durations", "uint16_t", anim["durations"])
            first, second = (anim["drivers"] + (0, 0))[:2]
            anim_rows.append(
                "{%s,%s,%s,%d,%d,{%d,%d},%d}"
                % (
                    ar,
                    ad,
                    at,
                    len(anim["destinations"]),
                    len(anim["durations"]),
                    first,
                    second,
                    anim["first_count"],
                )
            )
        anim_ref = gpre + "_animations" if anim_rows else "0"
        if anim_rows:
            source.append(
                "static const CtGbaAnim " + anim_ref + "[] = {" + ",".join(anim_rows) + "};\n"
            )
        screen_maps = native_screen_maps(video)
        keep_baked = sid in SCENE_ORDER[:BAKED_SCENE_COUNT]
        screen_refs = [
            array(gpre + f"_screen{i}", "uint16_t", m["entries"]) if keep_baked else "0"
            for i, m in enumerate(screen_maps)
        ]
        screen_refs += ["0"] * (4 - len(screen_refs))
        screen_w = [m["width"] for m in screen_maps] + [0] * (4 - len(screen_maps))
        screen_h = [m["height"] for m in screen_maps] + [0] * (4 - len(screen_maps))
        gba_scene_initializers.append(
            "    {%s,%s,{%s},{%s},%s,%s,%d,%d,{%s},{%s},%d,%d,%d,%d,{%s},%s,%d,{%s},{%s},{%s}},"
            % (
                tiles_ref,
                gba_palette_ref,
                ",".join(entry_refs),
                ",".join(map_refs),
                key_ref,
                value_ref,
                video["tile_count"],
                pair_count,
                ",".join(str(w) for w, _ in sizes),
                ",".join(str(h) for _, h in sizes),
                video["bldcnt"],
                video["bldalpha"],
                len(video["plan"]),
                video["actor_light"],
                ",".join(bgs),
                anim_ref,
                len(anim_rows),
                ",".join(screen_refs),
                ",".join(map(str, screen_w)),
                ",".join(map(str, screen_h)),
            )
        )
        dimensions = ",".join(
            map(
                str,
                [
                    sid,
                    scene["x"],
                    scene["y"],
                    scene["width"],
                    scene["height"],
                    scene["map_w"],
                    scene["map_h"],
                    len(scene["exits"]),
                ],
            )
        )
        treasures = scene.get("treasures", [])
        treasure_ref = pre + "_treasures" if treasures else "0"
        if treasures:
            source.append(
                f"static const CtOpeningTreasure {treasure_ref}[] = {{"
                + ",".join(
                    "{%d,%d,%d,%d}" % (t["x"], t["y"], t["payload"], t["flag_index"])
                    for t in treasures
                )
                + "};\n"
            )
        runtime_refs = dict(refs, pixels="0", foreground="0")
        scene_initializers.append(
            "    {"
            + dimensions
            + ","
            + ",".join(runtime_refs.values())
            + f",{pal_name},{exit_name},{{"
            + ",".join(layer_initializers)
            + f"}},0,{c_string(name_letters(NAMES.get(sid, 'Truce - 1000 AD')))},{world_name},"
            + ",".join(
                map(
                    str,
                    [
                        scene["main_layers"],
                        scene["sub_layers"],
                        scene["effect_flags"],
                        room.nearest(0),
                    ],
                )
            )
            + ",0,0,{"
            + ",".join(map(str, scene.get("scroll", [0, 0, 0])))
            + f"}},{properties_ref},{treasure_ref},{len(treasures)}}},"
        )
        raster_width, raster_height = (
            (240, 160) if scene.get("compact_raster") else (scene["width"], scene["height"])
        )
        write_png_rgb(
            str(previews / f"opening-scene-{sid}.png"),
            preview_rgb(scene["pixels"], scene["palette"]),
            raster_width,
            raster_height,
        )
        manifest_scenes.append(
            dict(
                id=sid,
                name=NAMES.get(sid, "Truce - 1000 AD"),
                bounds=[scene["x"], scene["y"], scene["width"], scene["height"]],
                software_reference=legacy,
                pixel_array=refs["pixels"],
                palette_array=pal_name,
                preview_color_adaptation=scene.get("preview_color_adaptation"),
                world_property_source=scene.get("world_property_source"),
                palette_animation=dict(
                    selector=scene.get("palette_selector"),
                    bindings=video.get("palette_bindings", []),
                ),
                runtime_software_rasters=False,
                baked_screen_maps=keep_baked,
                raster_size=[raster_width, raster_height],
                map_size=[scene["map_w"], scene["map_h"]],
                background_colors=len(set(scene["pixels"])),
                actor_colors=len(actor_words),
                actor_sprites=sorted(used_sprites),
                exits=scene["exits"],
                treasures=treasures,
                shape_counts=dict(Counter(scene["shape"])),
                pixel_sha256=hashlib.sha256(scene["pixels"]).hexdigest(),
                occlusion_sha256=hashlib.sha256(scene["occlusion"]).hexdigest(),
                gba=dict(
                    layers=[dict(priority=p, sources=ids) for p, ids in video["plan"]],
                    tiles=video["tile_count"],
                    composites=pair_count,
                    composite_palettes=video["composite_palettes"],
                    composite_max_squared_error=video["composite_error"],
                    bldcnt=video["bldcnt"],
                    bldalpha=video["bldalpha"],
                    actor_light=video["actor_light"],
                    background_mismatch_pixels=video["mismatch"],
                ),
                palette_adaptation=dict(
                    merged_colors=len(room_words),
                    background_colors_merged=room.merged,
                    pixels_changed=room.changed_pixels,
                    max_squared_rgb5_error=room.largest_error,
                ),
            )
        )
    for sp in all_sprites:
        pre = f"ct_opening_sprite_{sp['id']}"
        raster = array(pre + "_frames", "uint8_t", b"".join(sp["frames"]))
        sp["raster_array"] = raster
        mapping = array(pre + "_assembly", "uint16_t", sp["assembly_frames"])
        bounds = []
        for frame in sp["frames"]:
            occupied = [i for i, value in enumerate(frame) if value]
            if not occupied:
                bounds += [0, 0, 0, 0]
            else:
                bounds += [
                    min(i % sp["width"] for i in occupied),
                    min(i // sp["width"] for i in occupied),
                    max(i % sp["width"] for i in occupied) + 1,
                    max(i // sp["width"] for i in occupied) + 1,
                ]
        bound_ref = array(pre + "_bounds", "uint8_t", bounds)
        obj = pack_sprite(sp)
        obj_tiles = array(
            pre + "_obj_tiles",
            "uint32_t",
            [
                int.from_bytes(obj["tiles"][i : i + 4], "little")
                for i in range(0, len(obj["tiles"]), 4)
            ],
        )
        obj_tile_start = array(pre + "_obj_tile_start", "uint16_t", obj["tile_start"])
        obj_piece_start = array(pre + "_obj_piece_start", "uint16_t", obj["piece_start"])
        pieces = obj["pieces"]
        source.append(
            f"static const CtGbaPiece {pre}_pieces[{len(pieces)}] = {{"
            + ",".join("{%d,%d,%d,%d,%d,%d}" % piece for piece in pieces)
            + "};\n"
        )
        obj_palette = array(pre + "_obj_palette", "uint16_t", [0] + sprite_palettes[sp["id"]][1:16])
        obj_masks = array(pre + "_obj_masks", "uint32_t", obj["masks"])
        gba_sprite_initializers.append(
            "    {%s,%s,%s,%s_pieces,%s,%s},"
            % (obj_tiles, obj_tile_start, obj_piece_start, pre, obj_palette, obj_masks)
        )
        initializers = []
        for action, anim in enumerate(sp["animations"]):
            if not anim:
                initializers.append("{0,0,0}")
                continue
            af = array(
                pre + f"_a{action}",
                "uint16_t",
                [sp["assembly_frames"][f] for frames, _ in anim for f in frames],
            )
            ad = array(pre + f"_d{action}", "uint8_t", [dur for _, dur in anim])
            initializers.append(f"{{{len(anim)},{af},{ad}}}")
        source.append(
            f"static const CtOpeningAnim {pre}_animations[128] = {{"
            + ",".join(initializers)
            + "};\n"
        )
        # The native renderer consumes CtGbaSprite tiles, never these dense
        # reference rasters. Leave the ABI slot null so section GC can omit
        # redundant pixels from ROM while the generated source keeps them.
        sprite_initializers.append(
            "    {%d,%d,%d,%d,%d,%d,0,%s_animations,%s,%s},"
            % (
                sp["id"],
                sp["width"],
                sp["height"],
                sp["anchor_x"],
                sp["anchor_y"],
                len(sp["frames"]),
                pre,
                mapping,
                bound_ref,
            )
        )
    font, widths = [], []
    chars = {text.parse_character(b): b - 160 for b in range(160, 244)}
    for ascii_code in range(32, 128):
        gi = chars.get(chr(ascii_code), chars["?"])
        if ascii_code == 32:
            pixels = bytes(96)
            width = 4
        else:
            off = 0x3F2F60 + gi * 24
            pixels = bytes(
                ((rom[off + y * 2] >> (7 - x)) & 1) | (((rom[off + y * 2 + 1] >> (7 - x)) & 1) << 1)
                for y in range(12)
                for x in range(8)
            )
            width = max([i % 8 + 1 for i, v in enumerate(pixels) if v] + [0]) or 4
        font.append(pixels)
        widths.append(width)
    hull = next(scene for scene in scenes if scene["id"] == cloud_seams.BLACKBIRD_SCENE)[
        "light_window"
    ]
    source.append(c_array("ct_blackbird_hull_half_widths", "uint8_t", "[CT_HULL_ROWS]", hull))
    source.append(
        "const uint8_t ct_opening_font[96][96] = {\n"
        + ",\n".join("    {" + ",".join(map(str, row)) + "}" for row in font)
        + "\n};\n"
    )
    source.append(c_array("ct_opening_font_width", "uint8_t", "[96]", widths))
    for name, offset in [("bf5", 0x9BF5), ("c0b", 0x9C0B), ("c21", 0x9C21)]:
        source.append(
            c_array("ct_opening_slope_" + name, "uint8_t", "[22]", rom[offset : offset + 22])
        )
    source.append(
        "const CtOpeningBedroomState ct_opening_bedroom_states[2] = {\n"
        + "\n".join(bedroom_initializers)
        + "\n};\n"
    )
    source.append(
        "const CtOpeningScene ct_opening_scenes[CT_OPENING_SCENE_COUNT] = {\n"
        + "\n".join(scene_initializers)
        + "\n};\n"
    )
    source.append(
        "const CtOpeningSprite ct_opening_sprites[] = {\n"
        + "\n".join(sprite_initializers)
        + "\n};\n"
    )
    source.append(f"const uint16_t ct_opening_sprite_count = {len(all_sprites)};\n")
    sprite_indices = [65535] * 512
    for i, sp in enumerate(all_sprites):
        if sp["id"] < 512:
            sprite_indices[sp["id"]] = i
    source.append(c_array("ct_opening_sprite_indices", "uint16_t", "[512]", sprite_indices))
    source.append(
        "const CtGbaScene ct_gba_scenes[CT_OPENING_SCENE_COUNT] = {\n"
        + "\n".join(gba_scene_initializers)
        + "\n};\n"
    )
    art = portrait_colours.menu_art(rom)

    def rows(values):
        return "{" + ",".join(map(str, values)) + "}"

    # The window tiles are composed into port windows and the dialogue
    # template at extraction; the cartridge keeps only the pictures.
    parts = [
        "{"
        + ",".join(rows(memoryview(portrait_colours.tiles(p)).cast("I")) for p in art["portraits"])
        + "}",
        "{" + ",".join(rows([0, *p[1:], 0]) for p in art["portrait_palettes"]) + "}",
        "{" + ",".join(rows(p) for p in art["faces"]) + "}",
        "{" + ",".join(rows(p) for p in art["face_palettes"]) + "}",
        rows(art["logo"]),
        rows(art["logo_palette"]),
        rows(art["hand"]),
        rows(art["obj_palette"]),
        json.dumps(art["grid"]),
    ]
    source.append("const CtMenuArt ct_menu_art = {\n    " + ("," + "\n    ").join(parts) + "\n};\n")
    templates = [window_shades.window_template(art, n) for n in range(gba_video.WINDOW_COLOURS)]
    source.append(
        "const uint32_t ct_window_tiles[8][2048] = {\n"
        + ",\n".join(
            rows([int.from_bytes(tiles[i : i + 4], "little") for i in range(0, len(tiles), 4)])
            for tiles, _ in templates
        )
        + "\n};\n"
    )
    source.append(
        "const uint16_t ct_window_palette[8][32] = {\n"
        + ",\n".join(rows(pal) for _, pal in templates)
        + "\n};\n"
    )
    huds = [gba_video.hud_template(art, n) for n in range(gba_video.WINDOW_COLOURS)]
    source.append(
        "const uint32_t ct_hud_texture[8][256] = {\n"
        + ",\n".join(rows(tex) for tex, _ in huds)
        + "\n};\n"
    )
    source.append(
        "const uint16_t ct_hud_palette[8][16] = {\n"
        + ",\n".join(rows(pal) for _, pal in huds)
        + "\n};\n"
    )
    source.append(
        "const CtGbaSprite ct_gba_sprites[] = {\n" + "\n".join(gba_sprite_initializers) + "\n};\n"
    )
    lifts = [WORLD_MAP_LIFT] * 8
    map_pixels = [[]] * 8
    for scene in scenes:
        if (
            scene.get("world_props") is not None
            and scene.get("compact_raster")
            and 496 <= scene["id"] < 504
        ):
            lifts[scene["id"] - 496] = world_map_lift(scene["pixels"])
            map_pixels[scene["id"] - 496] = scene["map_pixels"]
    source.append("const uint8_t ct_world_map_lift[8] = {" + ",".join(map(str, lifts)) + "};\n")
    source.append(
        "const uint8_t ct_world_map_pixels[8][2][256][CT_WORLD_MAP_PIXELS] = {\n"
        + ",\n".join(
            "{"
            + ",\n".join("{" + ",\n".join(rows(block) for block in layer) + "}" for layer in era)
            + "}"
            for era in map_pixels
        )
        + "\n};\n"
    )
    generated = "".join(source)
    (output / "opening_assets.c").write_text(generated, encoding="utf-8")
    manifest = dict(
        rom_sha256=ROM_SHA256,
        source_commit="9dcdf6261fa1b85ad282bfa82222350008633032",
        notes=[
            "All opening actor colors are exact. Background shades merge only when the shared Mode4 palette exceeds239 colors; each scene reports errors.",
            "World0 and World1 use complete original two-layer geography and ROM entrance/terrain records.",
            "Appended fields keep native GBA data without unused software atlas/blend/occlusion caches.",
            "Sprite canvases retain complete signed assembly-unit offsets before cropping and native OBJ packing.",
            "Dense sprite raster references remain in generated source/manifest; null runtime pointers let the linker omit redundant pixels.",
            "Field chip0 after rebasing is preserved; source chip words<0x100 are transparent.",
        ],
        scenes=manifest_scenes,
        bedroom_states=bedroom_manifest,
        sprites=[
            dict(
                id=sp["id"],
                width=sp["width"],
                height=sp["height"],
                anchor=[sp["anchor_x"], sp["anchor_y"]],
                frames=len(sp["frames"]),
                raster_array=sp["raster_array"],
                priority_sha256=hashlib.sha256(b"".join(sp["priority_frames"])).hexdigest()
                if sp.get("priority_frames")
                else None,
            )
            for sp in all_sprites
        ],
        generated_bytes=len(generated),
    )
    (output / "opening-assets-manifest.json").write_text(
        json.dumps(manifest, indent=2) + "\n", encoding="utf-8"
    )
    return manifest


def world_grid_current(rom, output):
    """Both completed 1999 grids must match the map data and its freshly generated properties."""
    from c_source import word_array
    import world_1999

    grids = world_1999.build(bytes(rom))["grids"]
    layers = {
        "ct_gba_503_map0": grids[: world_1999.LAYER],
        "ct_gba_503_map1": grids[world_1999.LAYER :],
    }
    for name in ("opening_assets.c", "opening_runtime.c"):
        path = output / name
        if not path.exists():
            return False
        source = path.read_text()
        for array, expected in layers.items():
            try:
                _, _, actual = word_array(source, array)
            except ValueError:
                return False
            if actual != tuple(expected):
                return False
    return True


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=snes_rom())
    parser.add_argument("--out", type=Path, default=ROOT / "build" / "generated")
    parser.add_argument("--previews", type=Path, default=ROOT / "build" / "previews")
    parser.add_argument(
        "--check-world-grid",
        action="store_true",
        help="Exit 2 when reused 1999 map grids need extraction",
    )
    args = parser.parse_args()
    rom = read_rom(args.rom)
    if args.check_world_grid:
        current = world_grid_current(rom, args.out)
        print(json.dumps(dict(world_grid_current=current)))
        return 0 if current else 2
    manifest = extract(rom, args.out, args.previews)
    print(
        f"Extracted {len(manifest['scenes'])} original opening maps, {len(manifest['sprites'])} actor sets; actor colors exact, background adaptations in manifest"
    )


if __name__ == "__main__":
    raise SystemExit(main())
