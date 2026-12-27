"""New colours for the ROM's 48x48 character portraits (data/portrait-colours.json).

The ROM draws every portrait in 15 colours chosen for its own menu. The data file
holds a new set of up to 32 for each, and for every pixel which of the new colours takes the
place of its old one. The pictures themselves still come from the ROM.

The Epoch has no portrait in the ROM. Its own comes from the DS menu, whose eighth face
it is, in the DS colours.
"""

import json
import struct
from pathlib import Path

import gba_video
from nds_runtime_assets import nitro_block, sprite_preview, unpack_lz10

ROOT = Path(__file__).resolve().parents[1]
DATA = ROOT / "data/portrait-colours.json"
DS_MENU = ROOT / "build/generated/nds/nitrofs/menu/obj"
EPOCH_FACE = 7
# The colours of its orange backdrop: dark and light streaks, and the field.
EPOCH_BACKDROP = (13, 14, 15)
SIZE = 48
COLOURS = 32
# The OBJs of the naming screen, left, top, width and height: the order of the tiles.
PIECES = ((0, 0, 32, 32), (32, 0, 16, 32), (0, 32, 32, 16), (32, 32, 16, 16))


def bgr555(colour):
    """A "#RRGGBB" colour as the console's 15-bit word."""
    red, green, blue = (int(colour[at : at + 2], 16) >> 3 for at in (1, 3, 5))
    return red | green << 5 | blue << 10


def recolour(portraits, palettes):
    """The seven portraits and their palettes in the new colours, which start at 1.

    Colour 0 is the backdrop, which neither the menu nor the naming screen draws.
    """
    rows = json.loads(DATA.read_text(encoding="utf-8"))["portraits"]
    pictures, colours = [], []
    for row, pixels, palette in zip(rows, portraits, palettes, strict=True):
        picks = "".join(row["picks"])
        if len(picks) != SIZE * SIZE or len(pixels) != SIZE * SIZE:
            raise ValueError(f"{row['name']}: a portrait is {SIZE}x{SIZE} pixels")
        words = [bgr555(colour) for colour in row["colours"]]
        if len(words) > COLOURS:
            raise ValueError(f"{row['name']}: more than {COLOURS} colours")
        pictures.append(
            [
                row["choices"][old][int(pick, COLOURS)]
                for old, pick in zip(pixels, picks, strict=True)
            ]
        )
        colours.append(([palette[0]] + words + [0] * COLOURS)[: COLOURS + 1])
    return pictures, colours


def ds_epoch():
    """The DS menu's picture of the Epoch and its 16 colours."""
    graphics, cells, palette = (
        unpack_lz10((DS_MENU / name).read_bytes())
        for name in (f"face_{EPOCH_FACE:02}.NCGR", f"face_{EPOCH_FACE:02}.NCER", "face.NCLR")
    )
    face = sprite_preview(graphics, cells, palette)
    if (face["width"], face["height"]) != (SIZE, SIZE):
        raise ValueError(f"The DS Epoch portrait is not {SIZE}x{SIZE} pixels")
    block = nitro_block(palette, b"RLCN", b"TTLP")
    offset = struct.unpack_from("<I", block, 20)[0]
    return list(face["pixels"]), struct.unpack_from("<16H", block, 8 + offset + EPOCH_FACE * 32)


def epoch_portrait():
    """The ship alone, centred from top to bottom, and its palette in the others' form."""
    picture, palette = ds_epoch()
    ship = [0 if pixel in EPOCH_BACKDROP else pixel for pixel in picture]
    rows = [ship[at : at + SIZE] for at in range(0, len(ship), SIZE)]
    filled = [index for index, row in enumerate(rows) if any(row)]
    rows = rows[filled[0] : filled[-1] + 1]
    above = (SIZE - len(rows)) // 2
    blank = [0] * SIZE
    rows = [blank] * above + rows + [blank] * (SIZE - len(rows) - above)
    return sum(rows, []), (list(palette) + [0] * COLOURS)[: COLOURS + 1]


def tiles(picture):
    """A portrait's 36 tiles, a byte to a pixel, in the order of the naming screen's OBJs."""
    return b"".join(
        bytes(picture[row * SIZE + x : row * SIZE + x + 8])
        for left, top, width, height in PIECES
        for y in range(top, top + height, 8)
        for x in range(left, left + width, 8)
        for row in range(y, y + 8)
    )


def menu_art(rom):
    """The ROM's menu art with the portraits in the new colours and the Epoch's after them."""
    art = gba_video.menu_art(rom)
    art["portraits"], art["portrait_palettes"] = recolour(
        art["portraits"], art["portrait_palettes"]
    )
    picture, palette = epoch_portrait()
    art["portraits"].append(picture)
    art["portrait_palettes"].append(palette)
    return art
