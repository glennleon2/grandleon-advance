"""Read the port's 5x8 UI font out of src/render/ui_font.c."""

from pathlib import Path
import re

SOURCE = Path(__file__).resolve().parents[1] / "src/render/ui_font.c"
FIRST_CHARACTER = 32
GLYPHS = 97  # ASCII 32..127 and one accented letter
COLUMNS = 5


def glyphs():
    """Five column bytes per character; bit 0 is the top row, bit 7 the descender."""
    rows = re.findall(r"\{((?:\s*0x[0-9a-fA-F]{2}\s*,?)+)\}", SOURCE.read_text(encoding="ascii"))
    font = [bytes(int(value, 16) for value in re.findall(r"0x[0-9a-fA-F]+", row)) for row in rows]
    if len(font) != GLYPHS or any(len(row) != COLUMNS for row in font):
        raise ValueError(f"Unexpected font layout in {SOURCE}")
    return font
