"""A field location's map as the ROM stores it: tiles, blocks, palette and grids."""

from __future__ import annotations

from dataclasses import dataclass

import extract_assets  # noqa: F401  puts the ROM codecs on the path
import maps
import sprites

# The pointer table names 204 packets of 8x8 tiles; the ones after it are
# tools/visit_maps.py's and stay unnamed in the ROM.
TILE_PACKETS = 224
FIRST_TILE = 256
NO_TILE = 0xFFFF


@dataclass
class FieldMap:
    header: bytes
    chips: list
    metas: list
    palette: list  # 128 RGB colours, the first step of any palette program applied
    packet: bytes
    widths: list
    heights: list
    has_third: bool
    layers: list  # block numbers of BG1, BG2 and BG3


def layer_tiles(metas):
    """BG1/BG2 blocks with the ROM's tile numbers counted from their first tile."""
    return [
        [(c - FIRST_TILE if c >= FIRST_TILE else NO_TILE, pb, fx, fy, p) for c, pb, fx, fy, p in m]
        for m in metas
    ]


def decode(rom, scene):
    header = bytes(rom[maps.SCENE_HDR + scene * 14 : maps.SCENE_HDR + scene * 14 + 14])
    pointers = sprites.get_entries_3byte
    assembly = pointers(rom, maps.ASM_PTRS, 64)
    chips, _ = maps.load_tileset_l12(
        rom, header[1], pointers(rom, maps.TS_PTRS, TILE_PACKETS), assembly
    )
    blocks = maps.lz_decompress(rom, assembly[header[1] % len(assembly)])
    palette = maps.scene_palette(rom, header[3])
    maps.apply_palette_anims(palette, maps.read_palette_anims(rom, header[3]), 0)
    packet = maps.lz_decompress(
        rom, pointers(rom, maps.MAP_PTRS, 202)[int.from_bytes(header[4:6], "little")]
    )
    size, bits = packet[:2]
    widths = [(field & 3) * 16 + 16 for field in (size, size >> 4, bits)]
    heights = [(field & 3) * 16 + 16 for field in (size >> 2, size >> 6, bits >> 2)]
    has_third = bool(bits & 128)
    at, layers = 6, []
    for layer, (width, height) in enumerate(zip(widths, heights)):
        cells = width * height if layer < 2 or has_third else 0
        layers.append(list(packet[at : at + cells]))
        at += cells
    across, down = max(widths[:2]), max(heights[:2])
    high = maps.parse_props(packet, at, across * down)
    for layer in range(2):
        for y in range(heights[layer]):
            for x in range(widths[layer]):
                if high[layer][y * across + x]:
                    layers[layer][y * widths[layer] + x] |= 256
    return FieldMap(
        header,
        chips,
        layer_tiles(maps._metatiles(blocks, 512, 16, False)),
        palette,
        packet,
        widths,
        heights,
        has_third,
        layers,
    )
