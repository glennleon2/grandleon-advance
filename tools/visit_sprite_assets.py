"""Build the civilian clothes that people wear in the 1999 A.D. rooms.

data/npc-outfits-1999.json holds the pixels that differ from the person's own sprite in the
ROM, standing and facing up, down, left and right, in that sprite's colour numbers.
Someone drawn anew has four whole canvases instead. The records join the original
actors' in tools/pack_rom_assets.py.
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path

import extract_opening_assets as opening
from dream_sprite_assets import write_native_rows
from extract_assets import ROOT, bgr555, c_array, read_rom

DATA = ROOT / "data/npc-outfits-1999.json"
OUTPUT = "visit_sprite_native.json"
# CT_VISIT_SPRITE_OFFSET in src/field/visit_rooms.h.
SPRITE_OFFSET = 768
# An NPC's sprite follows the seven party members'.
FIRST_NPC_SPRITE = 7
WIDTH, HEIGHT = 32, 40
ANCHOR_X, ANCHOR_Y = 16, 39
FACINGS = 4
LAST_COLOUR = 12
# Marks a pixel of a changed row that stays the sprite's.
KEPT = "."
ASSEMBLIES, ACTIONS = 256, 128


def outfits(rom):
    """Every outfit's source sprite and its four canvases of colour numbers."""
    rows = json.loads(DATA.read_text(encoding="utf-8"))["sprites"]
    return {source_sprite(row): canvases(rom, row) for row in rows}


def source_sprite(row):
    return int(row["npc"], 16) + FIRST_NPC_SPRITE


def standing(rom, source, facing):
    """The ROM sprite's standing pose on an outfit's canvas."""
    pixels, _, size, origin = opening.sprite_priority_frame(rom, source, facing)
    canvas = bytearray(WIDTH * HEIGHT)
    for at, colour in enumerate(pixels):
        if colour:
            x, y = at % size - origin + ANCHOR_X, at // size - origin + ANCHOR_Y
            if not (0 <= x < WIDTH and 0 <= y < HEIGHT):
                raise ValueError(f"Sprite {source} does not fit an outfit's canvas")
            canvas[y * WIDTH + x] = colour
    return canvas


def canvases(rom, row):
    if "frames" in row:
        frames = [whole(lines) for lines in row["frames"]]
    else:
        source = source_sprite(row)
        frames = [
            patched(standing(rom, source, facing), lines)
            for facing, lines in enumerate(row["changes"])
        ]
    if len(frames) != FACINGS:
        raise ValueError(f"{row['npc']}: an outfit needs {FACINGS} canvases")
    if any(max(frame) > LAST_COLOUR for frame in frames):
        raise ValueError(f"{row['npc']}: a colour is outside the sprite's palette")
    return frames


def whole(lines):
    if len(lines) != HEIGHT or any(len(line) != WIDTH for line in lines):
        raise ValueError(f"A whole canvas is {HEIGHT} rows of {WIDTH} pixels")
    return bytes(int(colour, 16) for line in lines for colour in line)


def patched(canvas, lines):
    """A canvas with its changed rows drawn over it; a dot keeps the pixel."""
    for row, line in lines.items():
        if len(line) > WIDTH or not 0 <= int(row) < HEIGHT:
            raise ValueError(f"Row {row} does not fit an outfit's canvas")
        for x, colour in enumerate(line):
            if colour != KEPT:
                canvas[int(row) * WIDTH + x] = int(colour, 16)
    return bytes(canvas)


def drawn_bounds(frame):
    """The left, top, right and bottom of a canvas's drawn pixels."""
    drawn = [divmod(at, WIDTH) for at, colour in enumerate(frame) if colour]
    rows, columns = zip(*drawn)
    return min(columns), min(rows), max(columns) + 1, max(rows) + 1


def actor(rom, palettes, source, frames):
    """One outfit's arrays, actor record and graphics record."""
    prefix = f"visit_sprite_{source}"
    definitions = []

    def array(suffix, kind, values):
        definitions.append("static " + c_array(f"{prefix}_{suffix}", kind, "[]", values))
        return f"{prefix}_{suffix}"

    def records(suffix, kind, rows, length=""):
        name = f"{prefix}_{suffix}"
        definitions.append(f"static const {kind} {name}[{length}] = {{" + ",".join(rows) + "};\n")
        return name

    video = opening.gba_video.build_sprite(frames, WIDTH, HEIGHT, ANCHOR_Y)
    header = opening.sprites.read_header(rom, source)
    colours = opening.sprites.read_sprite_palette(rom, palettes, header["palette"])
    tiles = [
        int.from_bytes(video["tiles"][at : at + 4], "little")
        for at in range(0, len(video["tiles"]), 4)
    ]
    tiles_ref = array("tiles", "uint32_t", tiles)
    starts = array("tile_starts", "uint16_t", video["tile_start"])
    piece_starts = array("piece_starts", "uint16_t", video["piece_start"])
    masks = array("masks", "uint32_t", video["masks"])
    palette = array("palette", "uint16_t", map(bgr555, colours))
    bounds = array("bounds", "uint8_t", [edge for frame in frames for edge in drawn_bounds(frame)])
    poses = [*range(FACINGS), *[0] * (ASSEMBLIES - FACINGS)]
    assemblies = array("assemblies", "uint16_t", poses)
    facings = array("facings", "uint16_t", range(FACINGS))
    duration = array("duration", "uint8_t", [1])
    actions = [f"{{1,{facings},{duration}}}"] + ["{0,0,0}"] * (ACTIONS - 1)
    animations = records("animations", "CtOpeningAnim", actions, ACTIONS)
    pieces = records(
        "pieces", "CtGbaPiece", ["{" + ",".join(map(str, piece)) + "}" for piece in video["pieces"]]
    )
    opening_row = (
        f"{{{source + SPRITE_OFFSET},{WIDTH},{HEIGHT},{ANCHOR_X},{ANCHOR_Y},{FACINGS},0,"
        f"{animations},{assemblies},{bounds}}}"
    )
    graphics_row = f"{{{tiles_ref},{starts},{piece_starts},{pieces},{palette},{masks}}}"
    return definitions, opening_row, graphics_row


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=ROOT / "build/generated")
    out = parser.parse_args().out
    rom = bytes(read_rom())
    palettes = opening.sprites.parse_tables(rom)[2]
    built = [actor(rom, palettes, source, frames) for source, frames in outfits(rom).items()]
    out.mkdir(parents=True, exist_ok=True)
    write_native_rows(
        out / OUTPUT,
        [line for definitions, _, _ in built for line in definitions],
        [row for _, row, _ in built],
        [row for _, _, row in built],
    )
    print(f"1999 A.D. outfits: {len(built)}")


if __name__ == "__main__":
    main()
