"""New colours for the ROM's 48x48 character portraits (data/portrait-colours.json).

The ROM draws every portrait in 15 colours chosen for its own menu. The data file
holds a new set of up to 32 for each, and for every pixel which of the new colours takes the
place of its old one. The pictures themselves still come from the ROM.
"""

import json
from pathlib import Path

import gba_video

DATA = Path(__file__).resolve().parents[1] / "data/portrait-colours.json"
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
    """The ROM's menu art with the portraits in the new colours."""
    art = gba_video.menu_art(rom)
    art["portraits"], art["portrait_palettes"] = recolour(
        art["portraits"], art["portrait_palettes"]
    )
    return art
