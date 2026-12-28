"""Lay out the DS guide texts for the native Extras pages.

A page is a list of lines, already wrapped to its column. A line may start with
HEADING, DANGER (a foe's harm), GAIN (a benefit, or a tech's kind), MUTED (nothing there) or COST
(a tech's MP), which choose its colour, and may hold a tab, which sends the rest of it to the column's right edge. A character's name is one byte, expanded
to the file's own name when it is drawn. A DS picture letter is one byte
followed by the space its picture covers (src/menu/extras_viewer_assets.h).
"""

from __future__ import annotations

import re
import unicodedata

import ds_names
from dialogue_restoration import name_letters

MAGIC, FIRE, LIGHT, WATER, SHADOW, HEART, MUSIC = (chr(code) for code in range(1, 8))
HEADING, DANGER, GAIN, MUTED, COST = "\x0e", "\x0f", "\x10", "\x11", "\x12"
COLOURS = (HEADING, DANGER, GAIN, MUTED, COST)
# Items won or charmed from an enemy, not bought or found.
FROM_ENEMIES = ("Won", "Charm", "Drop")
FIRST_NAME, NAMES, NAME_LETTERS = 0x13, 8, 6
PAGE_BREAK = "\f"
SYMBOL_GLYPHS = {
    MAGIC: 0x6A,
    FIRE: 0x53,
    LIGHT: 0x5D,
    WATER: 0x5E,
    SHADOW: 0x58,
    HEART: 0x6B,
    MUSIC: 0x62,
}
GLYPH_TEXT = {f"{glyph:02X}": symbol + " " for symbol, glyph in SYMBOL_GLYPHS.items()}
GLYPH_TEXT["72"] = "x"
# The empty picture before an item's name takes no room; the others are blanks
# the DS spaces its lines with.
GLYPH_TEXT["3E"] = ""
BLANKS = ("38", "70", "75", "76", "7A", "7E", "7F", "8D")
PLAYER_NAME = re.compile(r"<BYTE_C5><GLYPH_(B[7-9A-D])>")
TAG = re.compile(r"<(GLYPH|BYTE)_([0-9A-F]{2})>")
# The full-width pages and the column beside a picture, in letters.
WIDE, COLUMN = 33, 16
# An enemy's item is set in by one letter, unless its name needs the room. Its
# page never scrolls, so the name may reach into the scroll bar's room.
ENEMY_ITEM = COLUMN + 1


def guide_text(text):
    """A DS string with its names, pictures and blanks as the native pages draw them."""

    def tag(match):
        kind, code = match.groups()
        if kind == "GLYPH" and code in GLYPH_TEXT:
            return GLYPH_TEXT[code]
        if kind == "GLYPH" and code in BLANKS:
            return " "
        raise ValueError(f"No native form for {match.group()} in {text!r}")

    text = PLAYER_NAME.sub(lambda match: chr(FIRST_NAME + int(match[1], 16) - 0xB7), text)
    text = ds_names.rename_ds_text(TAG.sub(tag, text))
    text = "".join(c if c == "é" else unicodedata.normalize("NFKD", c) for c in text)
    return name_letters(text.encode("latin-1").decode("latin-1"))


def clean(text):
    """A DS string in the latin-1 letters, each picture as a question mark."""
    text = ds_names.rename_ds_text(re.sub(r"<[^>]+>", "?", text))
    text = "".join(c if c == "é" else unicodedata.normalize("NFKD", c) for c in text)
    return text.encode("latin-1", "replace").decode("latin-1")


def label(text):
    """A list row: no picture letters, which would push its name out of the column."""
    text = guide_text(text)
    for symbol in SYMBOL_GLYPHS:
        text = text.replace(symbol + " ", "")
    return text.strip()


def width(text):
    """The most letters a line can take once its names are in it."""
    return sum(
        NAME_LETTERS if FIRST_NAME <= ord(c) < FIRST_NAME + NAMES else c not in COLOURS
        for c in text.rstrip()
    )


# A space that never ends a line.
KEPT_SPACE = "\0"


def wrap(text, limit, first="", rest=""):
    """Words in lines of `limit` letters; `first` and `rest` begin the first and later lines."""
    # A picture letter stays with the space it covers and the word before it.
    words = re.sub(
        r" ([\x01-\x07])[ \0]?", lambda match: KEPT_SPACE + match[1] + KEPT_SPACE, text
    ).split()
    words = [
        word.replace(KEPT_SPACE, " ").rstrip() + (" " if word.endswith(KEPT_SPACE) else "")
        for word in words
    ]
    lines, line, empty = [], first, True
    for word in words:
        if not empty and width(line + " " + word) > limit:
            lines.append(line)
            line, empty = rest, True
        line += word if empty else " " + word
        empty = False
    return [*lines, line]


def paragraphs(text, limit):
    """Text whose source line breaks only fit the DS screen."""
    blocks = [" ".join(block.split("\n")) for block in guide_text(text).strip().split("\n\n")]
    lines = []
    for block in blocks:
        if block.strip():
            lines += [*([""] if lines else []), *wrap(block, limit)]
    return lines


def places(text, limit):
    """`Era - Place` rows, later places of the same era on rows of their own."""
    lines, era = [], None
    for row in guide_text(text).split("\n"):
        head, dash, place = row.partition("- ")
        if not dash:
            lines += wrap(row, limit)
            continue
        if head.strip() and head.strip() != era:
            era = head.strip()
            lines += [*([""] if lines else []), HEADING + era]
        lines += wrap(place, limit, " ", "  ")
    return lines


def techs(text, limit):
    """Bulleted techs under their headings. A hyphen leads from a tech to its effect on the line below."""
    rows = []
    for row in guide_text(text).split("\n"):
        if rows and row.startswith(" ") and not row.lstrip().startswith("- "):
            rows[-1] += " " + row.strip()
        elif row.strip():
            rows.append(row.strip())
    lines = []
    if rows and not rows[0].endswith(":"):
        lines.append(HEADING + "Techs")
    for row in rows:
        if row.endswith(":"):
            lines += [*([""] if lines else []), *wrap(row[:-1], limit, HEADING, HEADING)]
            continue
        name, slash, effect = row.removeprefix("- ").partition(" / ")
        lines += wrap(name.rstrip() + KEPT_SPACE + "-" if slash else name, limit, "", " ")
        if slash:
            lines += wrap(effect, limit, DANGER + " ", DANGER + " ")
    return lines or ["None"]


def sources(text, limit):
    """Where an item comes from: headings with their places below."""
    lines = []
    for row in guide_text(text).split("\n"):
        if row.startswith(" ") and row.strip().startswith("(") and lines:
            lines[-1] += " " + row.strip()
        elif row.startswith(" "):
            lines += wrap(row, limit, " ", "  ")
        elif row.strip():
            heading = row.strip().removesuffix(":")
            lines.append((DANGER if heading in FROM_ENEMIES else HEADING) + heading)
    return lines or ["Unknown"]


def page_text(pages):
    """The stored form of an entry's pages."""
    return PAGE_BREAK.join("\n".join(lines) for lines in pages)


def c_string(text):
    """A C literal of latin-1 bytes. Octal escapes always take three digits."""
    out = []
    for byte in text.encode("latin-1"):
        char = chr(byte)
        out.append(
            f"\\{byte:03o}" if byte < 32 or byte > 126 else "\\" + char if char in '"\\?' else char
        )
    return '"' + "".join(out) + '"'


# The DS pictures are taller than the menu font's capitals, so these are drawn
# on the capitals' own seven rows.
SYMBOL_SIZE = 7
SYMBOL_ART = {
    MAGIC: ("...#...", "...#...", "#######", ".#####.", "..###..", ".##.##.", ".#...#."),
    FIRE: ("...#...", "..##...", ".###.#.", ".#####.", "###.###", "##...##", ".##.##."),
    LIGHT: ("...#...", ".#.#.#.", "..###..", "#######", "..###..", ".#.#.#.", "...#..."),
    WATER: ("...#...", "..###..", "..###..", ".#####.", ".#####.", ".#####.", "..###.."),
    SHADOW: ("#.....#", ".#.#.#.", "..###..", ".#####.", "..###..", ".#.#.#.", "#.....#"),
    HEART: (".##.##.", "#######", "#######", "#######", ".#####.", "..###..", "...#..."),
    MUSIC: ("...##..", "...###.", "...#.#.", "...#...", ".###...", "####...", ".##...."),
}


def symbol_rows():
    """The picture letters' rows, two bits per pixel from the left: 1 ink, 2 its drop shadow."""
    drawn = []
    for symbol in sorted(SYMBOL_ART):
        ink = {
            (x, y)
            for y, row in enumerate(SYMBOL_ART[symbol])
            for x, dot in enumerate(row)
            if dot == "#"
        }
        shadow = {(x + 1, y + 1) for x, y in ink} - ink
        drawn.append(
            [
                sum(1 << 2 * x for x, at in ink if at == y)
                + sum(2 << 2 * x for x, at in shadow if at == y)
                for y in range(SYMBOL_SIZE + 1)
            ]
        )
    return drawn
