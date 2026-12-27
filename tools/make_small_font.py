"""Generate build/generated/ui_font_small.c, the proportional window font.

Text windows, the battle HUD and the menus' small text use the dialogue font
of Chrono Trigger DS (msg/big/msgcmn.fnt): capitals and digits are six pixels
tall, lower case has a five-pixel x-height and one descender row, and the drop
shadow is part of each glyph. The file is a table of code-to-glyph numbers and
2bpp glyphs, each behind its advance and its bytes per row; value 1 is the
letter, 2 and 3 its shadow. Glyphs keep their pixels and advances, except:

- brackets, quotes and the few other marks that rise a row above the capitals
  stand one row lower, so that the font fits rows 0..6;
- the digit 1 takes the advance of the other digits, so numbers align;
- the e with acute accent, the at sign and the heart are drawn here: the
  first is too tall, the second too wide, and the font has no heart.

Run: python tools/make_small_font.py
"""

from __future__ import annotations

import functools
import hashlib
import json
import struct
from pathlib import Path
from typing import NamedTuple

ROOT = Path(__file__).resolve().parents[1]
NDS = ROOT / "build/generated/nds"
SOURCE = "msg/big/msgcmn.fnt"

ROWS = 7  # cap rows 0..5, descender row 6
SHADOW_ROWS = ROWS + 1
MAX_INK_WIDTH = 6
CODES = (*range(32, 128), 0xE9)

# The source file's header and the row its capitals stand on.
HEIGHT_OFFSET, CODE_TABLE, GLYPH_OFFSETS, BASELINE = 8, 12, 0x10C, 7
NO_GLYPH = 0xFFFF
BODY = 1
# The backquote is the musical note of the songs' lines.
SOURCE_GLYPHS = {"`": 0x62}

# '#' is ink; the shadow falls right, below and between.
DRAWN = {
    "@": [".###.", "#...#", "#.###", "#.#.#", "#.###", ".#..."],
    "\x7f": [".....", ".#.#.", "#####", "#####", ".###.", "..#.."],
    "é": ["....#", ".##.#", "#..#.", "####.", "#....", ".###."],
}


class Glyph(NamedTuple):
    """Ink width (the advance adds one column) and rows, bit 0 leftmost."""

    width: int
    rows: tuple
    shadow: tuple


def packed(pixels, count):
    """Rows of bits from a set of (column, row) pixels."""
    return tuple(sum(1 << x for x, y in pixels if y == row) for row in range(count))


def drawn_glyph(art):
    body = {(x, y) for y, line in enumerate(art) for x, c in enumerate(line) if c == "#"}
    shadow = {(x + dx, y + dy) for x, y in body for dx, dy in ((1, 0), (0, 1), (1, 1))} - body
    return Glyph(len(art[0]), packed(body, ROWS), packed(shadow, SHADOW_ROWS))


def source_font():
    """The DS font file; its bytes must match the extraction inventory."""
    data = (NDS / "nitrofs" / SOURCE).read_bytes()
    inventory = {r["path"]: r for r in json.loads((NDS / "filesystem.json").read_text())}
    if hashlib.sha256(data).hexdigest() != inventory[SOURCE]["sha256"]:
        raise ValueError(f"{SOURCE} does not match the DS filesystem inventory")
    return data


def source_glyph(data, char):
    index = SOURCE_GLYPHS.get(char)
    if index is None:
        index = struct.unpack_from("<H", data, CODE_TABLE + ord(char) * 2)[0]
    if index == NO_GLYPH:
        raise ValueError(f"The DS font has no {char!r}")
    at = struct.unpack_from("<I", data, GLYPH_OFFSETS + index * 4)[0]
    advance, stride = data[at], data[at + 1]
    top = BASELINE - 5
    body, shadow = set(), set()
    for y in range(data[HEIGHT_OFFSET]):
        for x in range(advance):
            value = data[at + 2 + y * stride + x // 4] >> x % 4 * 2 & 3
            if value:
                (body if value == BODY else shadow).add((x, y - top))
    if any(y < 0 for _, y in body):
        body, shadow = ({(x, y + 1) for x, y in part} for part in (body, shadow))
    return advance - 1, body, shadow


@functools.lru_cache(maxsize=1)
def glyphs():
    """Every character of the font by its text."""
    data = source_font()
    digit_width = source_glyph(data, "0")[0]
    result = {}
    for char in map(chr, CODES):
        if char in DRAWN:
            result[char] = drawn_glyph(DRAWN[char])
            continue
        width, body, shadow = source_glyph(data, char)
        if char.isdigit() and width < digit_width:
            pad = digit_width - width
            body, shadow = ({(x + pad, y) for x, y in part} for part in (body, shadow))
            width = digit_width
        if any(not 0 <= y < ROWS or x >= width for x, y in body):
            raise ValueError(f"{char!r} leaves the letter cell")
        if any(not 0 <= y < SHADOW_ROWS or x > width for x, y in shadow):
            raise ValueError(f"The shadow of {char!r} leaves the letter cell")
        result[char] = Glyph(width, packed(body, ROWS), packed(shadow, SHADOW_ROWS))
    if any(glyph.width > MAX_INK_WIDTH for glyph in result.values()):
        raise ValueError("A glyph is wider than the letter cell")
    return result


def pixel_width(text):
    """The width small_text_width gives, plus the last letter's spacing."""
    font = glyphs()
    return sum(font[char].width + 1 for char in text)


def main():
    lines = [
        "/* The proportional window font, generated by tools/make_small_font.py from",
        " * the dialogue font of Chrono Trigger DS. Rows run top to bottom; bit 0 is",
        " * the leftmost pixel. Digits share one width for aligned numbers.",
        " */",
        '#include "ui_font_small.h"',
        "",
        "const CtSmallGlyph ct_ui_font_small[CT_SMALL_FONT_COUNT] = {",
    ]
    names = {
        " ": "space",
        "\\": "backslash",
        "`": "note",
        "\x7f": "heart",
        "é": "e with acute accent",
    }
    for char, glyph in glyphs().items():
        body, shadow = (
            ",".join(f"0x{row:02x}" for row in part) for part in (glyph.rows, glyph.shadow)
        )
        lines.append(
            f"    {{{glyph.width},{{{body}}},{{{shadow}}}}}, /* {ord(char)}: {names.get(char, char)} */"
        )
    lines.append("};")
    destination = ROOT / "build/generated/ui_font_small.c"
    destination.parent.mkdir(parents=True, exist_ok=True)
    destination.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\r\n")


if __name__ == "__main__":
    main()
