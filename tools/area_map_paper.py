"""Generate the field area map's paper from the DS bottom-screen map.

The DS draws every location map on one background, menu/bg/minimap_000 (a
256x192 4bpp tile screen: olive paper with burnt edges inside a rounded black
frame). The paper is 26x18 tiles, 204x140 pixels inside the frame. To fill
the 240x144 map rows at 1:1 without scaling its dither, the paper is widened
along the DS tile grid: five tile columns and one tile row from its middle
are repeated once each (PAPER_COLUMNS, PAPER_ROWS), making 31x19 tiles, and
the 248x152 result is trimmed by 4 pixels on every side, the frame's 2 black
pixels and 2 of the rim. The page stores those pixels as palette indices
PAPER_0..PAPER_0+colours-1, one packet, with the DS colours and the paper's
bounds, and expands the packet into the map page's existing buffer when the
page opens (src/render/render_area_map.inc).

    python tools/area_map_paper.py --out build/generated
    python tools/area_map_paper.py --png build/previews/area-map-paper.png
"""

from __future__ import annotations

import argparse
import hashlib
import json
import struct
from pathlib import Path

from nds_runtime_assets import unpack_lz10
from pack_scene_maps import packet

ROOT = Path(__file__).resolve().parents[1]
NDS = ROOT / "build/generated/nds"
SOURCE = "menu/bg/minimap_000"
SCREEN_W, SCREEN_H = 256, 192
WIDTH, ROWS = 240, 144
TILE = 8
# The paper's tile columns 3..28 and rows 3..20, with the repeated middle
# tiles listed twice.
REPEATED_COLUMNS, REPEATED_ROWS = (7, 11, 15, 19, 23), (11,)
PAPER_COLUMNS = [c for c in range(3, 29) for _ in range(2 if c in REPEATED_COLUMNS else 1)]
PAPER_ROWS = [r for r in range(3, 21) for _ in range(2 if r in REPEATED_ROWS else 1)]
TRIM = 4
PAPER_0 = 1
BLACK = 0


def source_file(inventory, suffix):
    """A verified DS file: its bytes must match the extraction inventory."""
    name = f"{SOURCE}_{suffix}.bin"
    data = (NDS / "nitrofs" / name).read_bytes()
    if hashlib.sha256(data).hexdigest() != inventory[name]["sha256"]:
        raise ValueError(f"{name} does not match the DS filesystem inventory")
    return unpack_lz10(data)


def screen_colours():
    """The DS screen as rows of BGR555 colours."""
    inventory = {r["path"]: r for r in json.loads((NDS / "filesystem.json").read_text())}
    graphic, palette, screen = (source_file(inventory, s) for s in ("ncg", "ncl", "nsc"))
    if graphic[:4] != b"NCG\0" or palette[:4] != b"NCL\0" or screen[:4] != b"NSC\0":
        raise ValueError("Unsupported DS screen headers")
    tile_count, depth_mode = struct.unpack_from("<HH", graphic, 4)
    tiles_w, tiles_h = screen[8], screen[9]
    if depth_mode != 0 or (tiles_w, tiles_h) != (SCREEN_W // 8, SCREEN_H // 8):
        raise ValueError("Expected a 4bpp 32x24 tile screen")
    colours = struct.unpack_from(f"<{(len(palette) - 8) // 2}H", palette, 8)
    entries = struct.unpack_from(
        f"<{tiles_w * tiles_h}H", screen, len(screen) - tiles_w * tiles_h * 2
    )
    rows = [[0] * SCREEN_W for _ in range(SCREEN_H)]
    for index, entry in enumerate(entries):
        tile, flip_x, flip_y, bank = entry & 1023, entry >> 10 & 1, entry >> 11 & 1, entry >> 12
        if tile >= tile_count:
            raise ValueError("Screen entry outside the tile set")
        for y in range(8):
            for x in range(8):
                sx, sy = 7 - x if flip_x else x, 7 - y if flip_y else y
                byte = graphic[8 + tile * 32 + sy * 4 + sx // 2]
                value = byte >> (4 * (sx & 1)) & 15
                rows[(index // tiles_w) * 8 + y][(index % tiles_w) * 8 + x] = (
                    colours[bank * 16 + value] & 0x7FFF
                )
    return rows


def widened(rows):
    """The paper laid out on PAPER_COLUMNS x PAPER_ROWS tiles, trimmed."""
    pixel_rows = [r * TILE + y for r in PAPER_ROWS for y in range(TILE)]
    pixel_columns = [c * TILE + x for c in PAPER_COLUMNS for x in range(TILE)]
    out = [[rows[y][x] for x in pixel_columns] for y in pixel_rows]
    out = [row[TRIM : len(row) - TRIM] for row in out[TRIM : len(out) - TRIM]]
    if len(out) != ROWS or len(out[0]) != WIDTH:
        raise ValueError("The widened paper does not fill the 240x144 map rows")
    return out


def paper():
    """Indices, the colour list and the paper's bounds within the crop."""
    crop = widened(screen_colours())
    counts = {}
    for row in crop:
        for colour in row:
            counts[colour] = counts.get(colour, 0) + 1
    order = sorted(counts, key=lambda c: (-counts[c], c))
    index = {colour: PAPER_0 + i for i, colour in enumerate(order)}
    raw = bytes(index[c] for row in crop for c in row)
    paper_rows = [y for y, row in enumerate(crop) if any(c != BLACK for c in row)]
    paper_cols = [x for x in range(WIDTH) if any(row[x] != BLACK for row in crop)]
    middle = crop[ROWS // 2][WIDTH // 2]
    bounds = (paper_cols[0], paper_rows[0], paper_cols[-1] + 1, paper_rows[-1] + 1)
    return raw, order, bounds, index[middle]


def header(order, bounds, middle):
    left, top, right, bottom = bounds
    return (
        "/* Generated by tools/area_map_paper.py; do not edit. */\n"
        "#ifndef CTA_AREA_MAP_PAPER_H\n#define CTA_AREA_MAP_PAPER_H\n#include <stdint.h>\n\n"
        f"/* The field area map's paper: the middle 240x144 of the DS screen {SOURCE},\n"
        "   palette indices CT_AREA_MAP_PAPER_FIRST.. as a storage_packet.h packet,\n"
        "   its DS colours, and the paper's bounds in those rows (right and bottom\n"
        "   exclusive); outside them the DS frame is black. */\n"
        "enum {\n"
        f"    CT_AREA_MAP_PAPER_W = {WIDTH}, CT_AREA_MAP_PAPER_H = {ROWS},\n"
        f"    CT_AREA_MAP_PAPER_FIRST = {PAPER_0}, CT_AREA_MAP_PAPER_COLOURS = {len(order)},\n"
        f"    CT_AREA_MAP_PAPER_MIDDLE = {middle},\n"
        f"    CT_AREA_MAP_PAPER_LEFT = {left}, CT_AREA_MAP_PAPER_TOP = {top},\n"
        f"    CT_AREA_MAP_PAPER_RIGHT = {right}, CT_AREA_MAP_PAPER_BOTTOM = {bottom}\n"
        "};\n"
        "extern const uint32_t ct_area_map_paper[];\n"
        "extern const uint16_t ct_area_map_paper_palette[CT_AREA_MAP_PAPER_COLOURS];\n\n"
        "#endif\n"
    )


def c_source(raw, order):
    stored = packet(raw)
    padded = stored + b"\0" * (-len(stored) % 4)
    words = struct.unpack(f"<{len(padded) // 4}I", padded)
    lines = [", ".join(f"0x{w:08x}u" for w in words[i : i + 8]) for i in range(0, len(words), 8)]
    colours = ", ".join(f"0x{c:04x}" for c in order)
    return (
        "/* Generated by tools/area_map_paper.py; do not edit. */\n"
        '#include "area_map_paper.h"\n'
        f"const uint32_t ct_area_map_paper[{len(words)}] = {{\n    "
        + ",\n    ".join(lines)
        + "\n};\n"
        f"const uint16_t ct_area_map_paper_palette[CT_AREA_MAP_PAPER_COLOURS] = {{ {colours} }};\n",
        len(stored),
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path)
    parser.add_argument("--png", type=Path)
    args = parser.parse_args()
    raw, order, bounds, middle = paper()
    if args.out:
        source, stored = c_source(raw, order)
        args.out.mkdir(parents=True, exist_ok=True)
        (args.out / "area_map_paper.c").write_text(source, newline="\n")
        (args.out / "area_map_paper.h").write_text(header(order, bounds, middle), newline="\n")
        print(
            {"raw_bytes": len(raw), "stored_bytes": stored, "colours": len(order), "bounds": bounds}
        )
    if args.png:
        from PIL import Image

        rgb = [
            ((c & 31) * 255 // 31, (c >> 5 & 31) * 255 // 31, (c >> 10 & 31) * 255 // 31)
            for c in order
        ]
        image = Image.new("RGB", (WIDTH, ROWS))
        image.putdata([rgb[v - PAPER_0] for v in raw])
        args.png.parent.mkdir(parents=True, exist_ok=True)
        image.save(args.png)


if __name__ == "__main__":
    main()
