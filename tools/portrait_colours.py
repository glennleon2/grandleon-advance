"""New colours for the ROM's 48x48 character portraits (data/portrait-colours.json).

The ROM draws every portrait in 15 colours chosen for its own menu. The data file
holds a new set for each, and for every pixel which of the new colours takes the
place of its old one. The pictures themselves still come from the ROM.
"""

import json
from pathlib import Path

import gba_video

DATA = Path(__file__).resolve().parents[1] / "data/portrait-colours.json"
SIZE = 48


def bgr555(colour):
    """A "#RRGGBB" colour as the console's 15-bit word."""
    red, green, blue = (int(colour[at : at + 2], 16) >> 3 for at in (1, 3, 5))
    return red | green << 5 | blue << 10


def recolour(portraits, palettes):
    """The seven portraits and their 16-colour palettes in the new colours.

    Colour 0 stays unused, because the naming screen draws the portraits as OBJs.
    """
    rows = json.loads(DATA.read_text(encoding="utf-8"))["portraits"]
    pictures, colours = [], []
    for row, pixels, palette in zip(rows, portraits, palettes, strict=True):
        picks = "".join(row["picks"])
        if len(picks) != SIZE * SIZE or len(pixels) != SIZE * SIZE:
            raise ValueError(f"{row['name']}: a portrait is {SIZE}x{SIZE} pixels")
        words = [bgr555(colour) for colour in row["colours"]]
        if "ground" in row:
            words.append(palette[row["ground"]])
        if len(words) > 15:
            raise ValueError(f"{row['name']}: more than 15 colours")
        pictures.append(
            [row["choices"][old][int(pick, 16)] for old, pick in zip(pixels, picks, strict=True)]
        )
        colours.append(([palette[0]] + words + [0] * 15)[:16])
    return pictures, colours


def menu_art(rom):
    """The ROM's menu art with the portraits in the new colours."""
    art = gba_video.menu_art(rom)
    art["portraits"], art["portrait_palettes"] = recolour(
        art["portraits"], art["portrait_palettes"]
    )
    return art
