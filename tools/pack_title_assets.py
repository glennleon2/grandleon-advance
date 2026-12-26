"""Store native title tiles and TRIGGER rows from the decoded title rasters."""

import struct

from extract_assets import ROOT, c_array
from gba_video import pack4
from c_source import byte_array

TILE_SIDE = 8
MAP_SIDE = 32
TRIGGER_COLUMNS = 64
TRIGGER_ROWS = 30
TILE_PIXELS = TILE_SIDE * TILE_SIDE


def words(pixels):
    packed = b"".join(
        pack4(pixels[at : at + TILE_PIXELS].ljust(TILE_PIXELS, b"\0"))
        for at in range(0, len(pixels), TILE_PIXELS)
    )
    return [word for (word,) in struct.iter_unpack("<I", packed)][: len(pixels) // TILE_SIDE]


def trigger_columns(pixels):
    stride = TRIGGER_COLUMNS * TILE_SIDE
    return [
        words(
            b"".join(
                pixels[y * stride + x : y * stride + x + TILE_SIDE] for y in range(TRIGGER_ROWS)
            )
        )
        for x in range(0, stride, TILE_SIDE)
    ]


def clock_rim(pixels):
    stride = MAP_SIDE * TILE_SIDE
    tiles = [0] * TILE_SIDE
    entries = []
    for y in range(0, stride, TILE_SIDE):
        for x in range(0, stride, TILE_SIDE):
            tile = b"".join(
                pixels[row * stride + x : row * stride + x + TILE_SIDE]
                for row in range(y, y + TILE_SIDE)
            )
            palettes = {(pixel >> 4) & 7 for pixel in tile if pixel}
            if not palettes:
                entries.append(0)
                continue
            if len(palettes) != 1 or len(tiles) // TILE_SIDE >= MAP_SIDE * TILE_SIDE:
                raise ValueError("Clock rim tile exceeds the native title format")
            entries.append(len(tiles) // TILE_SIDE | palettes.pop() << 12)
            tiles.extend(words(bytes(pixel & 15 for pixel in tile)))
    return tiles, entries


def pack(directory):
    source = (directory / "boot_assets.c").read_text()
    _, _, logo = byte_array(source, "ctTitleBg1")
    _, _, rim = byte_array(source, "ctTitleBg2")
    _, _, sprites = byte_array(source, "ctTitleObj")
    if (
        len(logo) != TRIGGER_COLUMNS * TILE_SIDE * MAP_SIDE * TILE_SIDE
        or len(rim) != (MAP_SIDE * TILE_SIDE) ** 2
        or len(sprites) != 512 * TILE_PIXELS
    ):
        raise ValueError("Unexpected title raster dimensions")
    columns = trigger_columns(bytes(pixel & 15 for pixel in logo))
    rim_tiles, rim_map = clock_rim(rim)
    arrays = (
        ("ct_title_trigger_columns", "uint32_t", [word for col in columns for word in col]),
        ("ct_title_rim_tiles", "uint32_t", rim_tiles),
        ("ct_title_rim_map", "uint16_t", rim_map),
        ("ct_title_obj_tiles", "uint32_t", words(sprites)),
    )
    guard = "CT_TITLE_RENDER_ASSETS_H"
    header = [f"#ifndef {guard}", f"#define {guard}", "#include <stdint.h>", ""]
    output = ['#include "title_render_assets.h"\n']
    for name, c_type, data in arrays:
        header.append(f"extern const {c_type} {name}[{len(data)}];")
        output.append(c_array(name, c_type, f"[{len(data)}]", data))
    header.append(f"enum {{ CT_TITLE_RIM_TILE_COUNT = {len(rim_tiles) // TILE_SIDE} }};")
    header.extend(["", "#endif", ""])
    (directory / "title_render_assets.h").write_text("\n".join(header), encoding="ascii")
    (directory / "title_render_assets.c").write_text("".join(output), encoding="ascii")


if __name__ == "__main__":
    pack(ROOT / "build/generated")
