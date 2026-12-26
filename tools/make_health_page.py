"""Draw the health and safety page shown at power on, and emit it as C.

The page is drawn for this port: its text is set in the port's UI font and its
warning triangle is the picture below. The cartridge stores the inked rows as
1bpp (bit 0 the left pixel) in bands that share one ink, as a deflate packet;
src/core/health_warning.c expands it into BG0 tiles once, at power on.
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass
from pathlib import Path

import port_font
from extract_assets import ROOT, c_array
from storage_codec import deflate_packet

OUTPUT_C = "health_warning_assets.c"
OUTPUT_H = "health_warning_assets.h"
WIDTH = 240
HEIGHT = 160
ROW_BYTES = WIDTH // 8
FONT_ROWS = 8
WORD_SPACE = 3

PAPER, INK, BLUE = 0x7FFF, 0x0000, 0x6980
# Palette slots of the inked rows; the runtime pulses the prompt's.
BODY, NOTICE, PROMPT = 1, 2, 3
COLOURS = (PAPER, INK, BLUE, PAPER)


@dataclass(frozen=True)
class Line:
    top: int
    text: str
    slot: int = BODY
    scale: int = 1
    shift: int = 0


LINES = (
    Line(14, "HEALTH AND SAFETY", scale=2, shift=10),
    Line(42, "A few people can have seizures or"),
    Line(52, "blackouts from flashing lights or"),
    Line(62, "patterns, even with no known history."),
    Line(77, "Stop playing and see a doctor if you"),
    Line(87, "feel dizzy or unwell. Rest for fifteen"),
    Line(97, "minutes after every hour of play."),
    Line(116, "A free, fan-made port. Not for sale.", NOTICE),
    Line(140, "Press any button to continue.", PROMPT),
)

# Left half of the 16x16 warning triangle; the right half is its mirror image.
TRIANGLE = (
    "........",
    ".......#",
    "......##",
    "......#o",
    ".....##o",
    ".....#oo",
    "....##o#",
    "....#oo#",
    "...##oo#",
    "...#ooo#",
    "..##ooo#",
    "..#ooooo",
    ".##oooo#",
    ".#ooooo#",
    "##oooooo",
    "########",
)
TRIANGLE_PIXELS = {".": 0, "#": 1, "o": 2}
TRIANGLE_COLOURS = (0x7FFF, 0x0000, 0x035F, 0x0000)
TRIANGLE_LEFT, TRIANGLE_TOP = 10, 13
OAM_FLIP_X = 0x1000


def glyph_columns(character):
    """The inked columns of a glyph, so the text is spaced proportionally."""
    if character == " ":
        return bytes(WORD_SPACE)
    return port_font.glyphs()[ord(character) - port_font.FIRST_CHARACTER].strip(b"\0")


def text_columns(text):
    return b"\0".join(glyph_columns(character) for character in text)


def draw_line(page, line):
    columns = text_columns(line.text)
    left = (WIDTH - len(columns) * line.scale) // 2 + line.shift
    if left < 0 or left + len(columns) * line.scale > WIDTH:
        raise ValueError(f"Too wide for the page: {line.text}")
    for x in range(len(columns) * line.scale):
        for y in range(FONT_ROWS * line.scale):
            if columns[x // line.scale] >> (y // line.scale) & 1:
                page[line.top + y][left + x] = line.slot


def draw_page():
    """The page as rows of palette slots; 0 is paper."""
    page = [bytearray(WIDTH) for _ in range(HEIGHT)]
    for line in LINES:
        draw_line(page, line)
    return page


def inked_bands(page):
    """[first row, row count, slot] of each run of inked rows, and their 1bpp rows."""
    bands, rows = [], bytearray()
    for y, row in enumerate(page):
        slots = set(row) - {0}
        if not slots:
            continue
        if len(slots) != 1:
            raise ValueError(f"Row {y} mixes ink colours")
        slot = slots.pop()
        if bands and bands[-1][0] + bands[-1][1] == y and bands[-1][2] == slot:
            bands[-1][1] += 1
        else:
            bands.append([y, 1, slot])
        for x in range(0, WIDTH, 8):
            rows.append(sum(1 << bit for bit in range(8) if row[x + bit]))
    return bands, bytes(rows)


def triangle_words():
    """The two 4bpp OBJ tiles of the triangle's left half."""
    return [sum(TRIANGLE_PIXELS[pixel] << 4 * x for x, pixel in enumerate(row)) for row in TRIANGLE]


def triangle_objects():
    """OAM attributes 0-2 of the four 8x8 OBJs."""
    return [
        [TRIANGLE_TOP + 8 * tile, TRIANGLE_LEFT + 8 * right | OAM_FLIP_X * right, tile]
        for tile in range(2)
        for right in range(2)
    ]


def header_text(bands, rows, objects):
    return f"""\
#ifndef CTA_HEALTH_WARNING_ASSETS_H
#define CTA_HEALTH_WARNING_ASSETS_H
#include <stdint.h>

#define CT_HEALTH_WARNING_BANDS {len(bands)}
#define CT_HEALTH_WARNING_ROWS {len(rows) // ROW_BYTES}
#define CT_HEALTH_WARNING_ROW_BYTES {ROW_BYTES}
#define CT_HEALTH_WARNING_OBJS {len(objects)}

/* Inked rows: first line, line count, ink slot (1 body, 2 notice, 3 prompt). */
extern const uint8_t ct_health_warning_bands[CT_HEALTH_WARNING_BANDS * 3];
/* Deflate packet of the inked rows, 1bpp, bit 0 the left pixel. */
extern const uint8_t ct_health_warning_rows[];
/* BG slots 0-3: paper, body, notice, prompt (starts as paper). */
extern const uint16_t ct_health_warning_colours[4];
/* The warning triangle: two 4bpp OBJ tiles, OBJ palette 0, OAM attributes 0-2. */
extern const uint32_t ct_health_warning_triangle[16];
extern const uint16_t ct_health_warning_triangle_colours[4];
extern const uint16_t ct_health_warning_oam[CT_HEALTH_WARNING_OBJS * 3];

#endif
"""


def body_text(bands, rows, objects):
    arrays = (
        ("bands", "uint8_t", "[CT_HEALTH_WARNING_BANDS * 3]", sum(bands, [])),
        ("rows", "uint8_t", "[]", deflate_packet(rows)),
        ("colours", "uint16_t", "[4]", COLOURS),
        ("triangle", "uint32_t", "[16]", triangle_words()),
        ("triangle_colours", "uint16_t", "[4]", TRIANGLE_COLOURS),
        ("oam", "uint16_t", "[CT_HEALTH_WARNING_OBJS * 3]", sum(objects, [])),
    )
    return (
        "/* Generated by tools/make_health_page.py. */\n"
        '#include "health_warning_assets.h"\n\n'
        + "".join(
            c_array("ct_health_warning_" + name, kind, size, values)
            for name, kind, size, values in arrays
        )
    )


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=ROOT / "build/generated")
    out = parser.parse_args().out
    bands, rows = inked_bands(draw_page())
    objects = triangle_objects()
    out.mkdir(parents=True, exist_ok=True)
    (out / OUTPUT_H).write_text(header_text(bands, rows, objects), newline="\n")
    (out / OUTPUT_C).write_text(body_text(bands, rows, objects), newline="\n")
    print(f"Health and safety page: {len(rows) // ROW_BYTES} inked rows")


if __name__ == "__main__":
    main()
