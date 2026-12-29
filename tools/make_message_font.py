"""Generate build/generated/message_font.c, the letters of the message window.

The window holds three lines, so its letters are taller than the window font of
tools/make_small_font.py: capitals and digits are eight pixels tall, lower case
has a six-pixel x-height and two descender rows, and most letters are four pixels
wide. They are drawn for this port. The acute accent ends level with the capitals'
tops, inside the window's border on the first line, so it stands on its letter.

Run: python tools/make_message_font.py
"""

from __future__ import annotations

import functools
from pathlib import Path

from make_small_font import CODES, Glyph, packed

ROOT = Path(__file__).resolve().parents[1]
ROWS = 10  # cap rows 0..7, descender rows 8..9
LOWER = "/ /"  # The two blank rows above a lower-case letter.
NAMES = {" ": "space", "\\": "backslash", "`": "note", "\x7f": "heart", "é": "e with acute accent"}

# Rows from the capitals' top, separated by spaces; '/' is a blank row.
ART = {
    "!": "# # # # # # / #",
    '"': "#.# #.#",
    "#": "/ .#.#. ##### .#.#. .#.#. ##### .#.#.",
    "$": "..#. .### #.#. .##. ..## ..## ###. ..#.",
    "%": "#..# #..# ...# ..#. .#.. #... #..# #..#",
    "&": ".#... #.#.. #.#.. .#... #.#.# #..#. #..#. .##.#",
    "'": "# #",
    "(": ".# #. #. #. #. #. #. .#",
    ")": "#. .# .# .# .# .# .# #.",
    "*": "/ #.# .#. #.#",
    "+": "/ / / / .#. ### .#.",
    ",": "/ / / / / / / .# #.",
    "-": "/ / / / / ###",
    ".": "/ / / / / / / #",
    "/": "..# ..# ..# .#. .#. #.. #.. #..",
    "0": ".##. #..# #..# #..# #..# #..# #..# .##.",
    "1": ".#.. ##.. .#.. .#.. .#.. .#.. .#.. ###.",
    "2": ".##. #..# ...# ...# ..#. .#.. #... ####",
    "3": "###. ...# ...# .##. ...# ...# ...# ###.",
    "4": "..#. .##. .##. #.#. #.#. #### ..#. ..#.",
    "5": "#### #... #... ###. ...# ...# ...# ###.",
    "6": ".##. #... #... ###. #..# #..# #..# .##.",
    "7": "#### ...# ...# ..#. ..#. .#.. .#.. .#..",
    "8": ".##. #..# #..# .##. #..# #..# #..# .##.",
    "9": ".##. #..# #..# #..# .### ...# ...# .##.",
    ":": "/ / / / # / / #",
    ";": "/ / / / .# / / .# #.",
    "<": "/ / / ..# .#. #.. .#. ..#",
    "=": "/ / / / ### / ###",
    ">": "/ / / #.. .#. ..# .#. #..",
    "?": ".##. #..# ...# ...# ..#. .#.. / .#..",
    "@": ".###. #...# #.### #.#.# #.#.# #.### #.... .###.",
    "A": ".##. #..# #..# #..# #### #..# #..# #..#",
    "B": "###. #..# #..# ###. #..# #..# #..# ###.",
    "C": ".##. #..# #... #... #... #... #..# .##.",
    "D": "###. #..# #..# #..# #..# #..# #..# ###.",
    "E": "#### #... #... ###. #... #... #... ####",
    "F": "#### #... #... ###. #... #... #... #...",
    "G": ".##. #..# #... #... #.## #..# #..# .###",
    "H": "#..# #..# #..# #### #..# #..# #..# #..#",
    "I": "### .#. .#. .#. .#. .#. .#. ###",
    "J": "...# ...# ...# ...# ...# ...# #..# .##.",
    "K": "#..# #..# #.#. ##.. ##.. #.#. #..# #..#",
    "L": "#... #... #... #... #... #... #... ####",
    "M": "#...# ##.## ##.## #.#.# #.#.# #...# #...# #...#",
    "N": "#..# #..# ##.# ##.# #.## #.## #..# #..#",
    "O": ".##. #..# #..# #..# #..# #..# #..# .##.",
    "P": "###. #..# #..# #..# ###. #... #... #...",
    "Q": ".##. #..# #..# #..# #..# #..# #.#. .#.#",
    "R": "###. #..# #..# #..# ###. #.#. #..# #..#",
    "S": ".### #... #... .#.. ..#. ...# ...# ###.",
    "T": "##### ..#.. ..#.. ..#.. ..#.. ..#.. ..#.. ..#..",
    "U": "#..# #..# #..# #..# #..# #..# #..# .##.",
    "V": "#...# #...# #...# #...# .#.#. .#.#. .#.#. ..#..",
    "W": "#...# #...# #...# #.#.# #.#.# #.#.# ##.## #...#",
    "X": "#..# #..# #..# .##. .##. #..# #..# #..#",
    "Y": "#...# #...# .#.#. .#.#. ..#.. ..#.. ..#.. ..#..",
    "Z": "#### ...# ...# ..#. .#.. #... #... ####",
    "[": "## #. #. #. #. #. #. ##",
    "\\": "#.. #.. #.. .#. .#. ..# ..# ..#",
    "]": "## .# .# .# .# .# .# ##",
    "^": ".#. #.#",
    "_": "/ / / / / / / / ####",
    "`": "/ .#### .#..# .#..# .#..# .#..# ##.## ##.##",
    "a": LOWER + " .### #..# #..# #..# #.## .#.#",
    "b": "#... #... ###. #..# #..# #..# #..# ###.",
    "c": LOWER + " .## #.. #.. #.. #.. .##",
    "d": "...# ...# .### #..# #..# #..# #..# .###",
    "e": LOWER + " .##. #..# #### #... #..# .##.",
    "f": "..# .#. ### .#. .#. .#. .#. .#.",
    "g": LOWER + " .### #..# #..# #..# #..# .### ...# .##.",
    "h": "#... #... #.#. ##.# #..# #..# #..# #..#",
    "i": "# / # # # # # #",
    "j": "..# / ..# ..# ..# ..# ..# ..# ..# ##.",
    "k": "#... #... #..# #.#. ##.. ##.. #.#. #..#",
    "l": "# # # # # # # #",
    "m": LOWER + " ####. #.#.# #.#.# #.#.# #.#.# #.#.#",
    "n": LOWER + " #.#. ##.# #..# #..# #..# #..#",
    "o": LOWER + " .##. #..# #..# #..# #..# .##.",
    "p": LOWER + " ###. #..# #..# #..# #..# ###. #... #...",
    "q": LOWER + " .### #..# #..# #..# #..# .### ...# ...#",
    "r": LOWER + " #.# ##. #.. #.. #.. #..",
    "s": LOWER + " .### #... .#.. ..#. ...# ###.",
    "t": ".#. .#. ### .#. .#. .#. .#. ..#",
    "u": LOWER + " #..# #..# #..# #..# #.## .#.#",
    "v": LOWER + " #.# #.# #.# #.# .#. .#.",
    "w": LOWER + " #...# #...# #.#.# #.#.# #.#.# .#.#.",
    "x": LOWER + " #...# .#.#. ..#.. ..#.. .#.#. #...#",
    "y": LOWER + " #..# #..# #..# #..# #..# .### ...# .##.",
    "z": LOWER + " #### ...# ..#. .#.. #... ####",
    "{": ".## .#. .#. #.. #.. .#. .#. .##",
    "|": "# # # # # # # # #",
    "}": "##. .#. .#. ..# ..# .#. .#. ##.",
    "~": "/ / / / .#.# #.#.",
    "é": "...# ..#. .##. #..# #### #... #..# .##.",
    "\x7f": "/ / .#.#. ##### ##### .###. ..#..",
}
SPACE_WIDTH = 2


def ink(char):
    """The letter's pixels, from the capitals' top, and its width."""
    if char == " ":
        return set(), SPACE_WIDTH
    rows = ART[char].split()
    width = max(len(row) for row in rows if row != "/")
    if any(row != "/" and len(row) != width for row in rows):
        raise ValueError(f"{char!r} has rows of different widths")
    pixels = {(x, y) for y, row in enumerate(rows) for x, c in enumerate(row) if c == "#"}
    return pixels, width


@functools.lru_cache(maxsize=1)
def glyphs():
    """Every character of the font by its text."""
    result = {}
    for char in map(chr, CODES):
        body, width = ink(char)
        if any(not 0 <= y < ROWS for _, y in body):
            raise ValueError(f"{char!r} leaves the letter cell")
        shadow = {(x + dx, y + dy) for x, y in body for dx, dy in ((1, 0), (0, 1), (1, 1))} - body
        result[char] = Glyph(width, packed(body, ROWS), packed(shadow, ROWS + 1))
    return result


def table():
    lines = ["const CtMessageGlyph ct_message_font[CT_UI_FONT_COUNT] = {"]
    for char, glyph in glyphs().items():
        body, shadow = (
            ",".join(f"0x{row:02x}" for row in part) for part in (glyph.rows, glyph.shadow)
        )
        name = NAMES.get(char, char)
        lines.append(f"    {{{glyph.width},{{{body}}},{{{shadow}}}}}, /* {ord(char)}: {name} */")
    return [*lines, "};"]


def main():
    lines = [
        "/* The message window's letters, generated by tools/make_message_font.py. Rows",
        " * run top to bottom; bit 0 is the leftmost pixel.",
        " */",
        '#include "message_font.h"',
        "",
        *table(),
    ]
    destination = ROOT / "build/generated/message_font.c"
    destination.parent.mkdir(parents=True, exist_ok=True)
    destination.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")


if __name__ == "__main__":
    main()
