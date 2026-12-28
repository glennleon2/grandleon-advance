"""Read the port's two fixed-width fonts out of their C tables.

The menus' is src/render/ui_font.c. The Adafruit letters set what is drawn when the
assets are built: the damage numbers, the place captions and the staff's names.
"""

from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]
CAPTION_SOURCE = ROOT / "third_party/adafruit-gfx/caption_font.c"
MENU_SOURCE = ROOT / "src/render/ui_font.c"
FIRST_CHARACTER = 32
GLYPHS = 97  # ASCII 32..127 and one accented letter
COLUMNS = 5
MENU_ROWS = 10
MENU_ABOVE = 1  # rows of a menu glyph above its text's y


def table(source):
    rows = re.findall(
        r"\{((?:\s*0x[0-9a-fA-F]{2,3}\s*,?)+)\}", source.read_text(encoding="ascii")
    )
    font = [[int(value, 16) for value in re.findall(r"0x[0-9a-fA-F]+", row)] for row in rows]
    if len(font) != GLYPHS or any(len(row) != COLUMNS for row in font):
        raise ValueError(f"Unexpected font layout in {source}")
    return font


def glyphs():
    """Five column bytes per character; bit 0 is the top row, bit 7 the descender."""
    return [bytes(columns) for columns in table(CAPTION_SOURCE)]


def menu_pixels():
    """The (column, row) pixels of each menu character, from its text's x and y."""
    return [
        [
            (column, row - MENU_ABOVE)
            for column, bits in enumerate(columns)
            for row in range(MENU_ROWS)
            if bits >> row & 1
        ]
        for columns in table(MENU_SOURCE)
    ]
