"""Palette schedules that show the dialogue windows' whole brightness ramp.

A window is darker on every third line or so and holds fifty colours and more, but a line
needs at most seven. Its tiles use one palette for their upper rows and another for their
last eight, and src/core/window_shades.c writes new colours into entries that the current
line does not use while the screen is drawn. This module decides which colour is in which
entry on every line, so that a tile's pixels always find theirs.
"""

from __future__ import annotations

import functools
from dataclasses import dataclass

import gba_video

COLOURS = 16
LOWER_ROWS = 8  # The last tile row has the second palette.
FIRST_ENTRY = 3  # Entry 0 is transparent; the text has the next two.
WIDTHS = (gba_video.WINDOW_W, gba_video.WIDE_WINDOW_W)
# Colours are written this many lines before their first one at the latest, so an interrupt
# that comes a line late is still in time. Where every entry is in use it is one line.
SLACK = 2
AHEAD = 4  # A write also brings the colours of this many lines.


@dataclass
class Shades:
    """The two palettes on the first line, the later writes and every line's entries."""

    first: list[int]
    writes: list[tuple[int, int, int]]  # The line it is made on, the entry and the colour.
    entries: list[dict[int, int]]  # By line: a colour's entry in the line's palette.


def _line_colours(art, colour, height):
    images = [gba_video.shaded_window(art, colour, width, height) for width in WIDTHS]
    return [
        frozenset(pixel for image in images for pixel in image[line] if pixel is not None)
        for line in range(height)
    ]


def _nearest(colour, choices):
    return min(choices, key=lambda other: (gba_video._distance(colour, other), other))


class _Palette:
    """One palette's entries while the lines `first` to `last` - 1 are drawn."""

    def __init__(self, lines, first, last):
        self.lines, self.first, self.last = lines, first, last
        self.held = {}

    def next_use(self, colour, line):
        uses = (at for at in range(max(line, self.first), self.last) if colour in self.lines[at])
        return next(uses, self.last)

    def missing(self, line, until):
        """The colours of the lines after `line` up to `until` that no entry holds."""
        found = []
        for at in range(max(line + 1, self.first), min(until + 1, self.last)):
            found += sorted(self.lines[at] - self.held.keys() - set(found))
        return found

    def start(self):
        for colour in self.missing(self.first - 1, self.last)[: COLOURS - FIRST_ENTRY]:
            self.held[colour] = FIRST_ENTRY + len(self.held)
        return {entry: colour for colour, entry in self.held.items()}

    def shown(self, line):
        """The held colour that each colour of a line appears in: itself where all fit."""
        return {c: _nearest(c, self.held) for c in sorted(self.lines[line])}

    def write(self, line):
        """Bring colours into entries that `line` does not use and later lines need less."""
        writes = []
        if not self.missing(line, line + SLACK):
            return writes
        used = set(self.shown(line).values())
        for colour in self.missing(line, line + AHEAD):
            free = [held for held in self.held if held not in used]
            if not free:
                break
            victim = max(free, key=lambda held: (self.next_use(held, line + 1), held))
            if self.next_use(victim, line + 1) <= self.next_use(colour, line + 1):
                break
            entry = self.held[colour] = self.held.pop(victim)
            writes.append((line, entry, colour))
        return writes


@functools.lru_cache(maxsize=None)
def _plan(lines, height):
    first = [0] * (2 * COLOURS)
    for bank in (0, COLOURS):
        for index, rgb in gba_video.WINDOW_TEXT.values():
            first[bank + index] = gba_video._rgb5(*rgb)
    writes, entries = [], []
    split = height - LOWER_ROWS
    for bank, start, end in ((0, 0, split), (COLOURS, split, height)):
        palette = _Palette(lines, start, end)
        for entry, colour in palette.start().items():
            first[bank + entry] = colour
        for line in range(start, end):
            entries.append({c: palette.held[near] for c, near in palette.shown(line).items()})
            writes += [(at, bank + entry, c) for at, entry, c in palette.write(line)]
    return Shades(first, sorted(writes), entries)


def shades(art, colour, height):
    """The schedule of one window colour at one height."""
    return _plan(tuple(_line_colours(art, colour, height)), height)


def window_template(art, colour, width=gba_video.WINDOW_W):
    """4bpp tiles for the 256x64 window canvas (four 64x64 OBJ columns) and the two OBJ
    palettes, of its top 32 rows and its last eight, as the first line needs them. The
    tiles follow the palette writes of the plan."""
    plan = shades(art, colour, gba_video.WINDOW_H)
    image = gba_video.shaded_window(art, colour, width, gba_video.WINDOW_H)
    tiles = bytearray(256 * 32)
    for y, (line, entries) in enumerate(zip(image, plan.entries, strict=True)):
        for x, pixel in enumerate(line):
            if pixel is None:
                continue
            tile = (x >> 6) * 64 + (y >> 3) * 8 + ((x >> 3) & 7)
            offset = tile * 32 + (y & 7) * 4 + (x & 7) // 2
            tiles[offset] |= entries[pixel] << (4 * (x & 1))
    return bytes(tiles), plan.first
