"""The ending's staff text in the port's menu font (DIV-009).

FF2A, FF2B, FF2E and FF2F show staff pages as large sprite letters
($7E:64CA). FF2A, FF2D, FF2E and FF2F show a rolling list on a background
($7E:9E7B). Both texts are decoded from the C3 overlay and matched against
each captured frame, then set with the staff pages' name font and gaps. A
frame whose letters are not a known line is an error.
"""

from __future__ import annotations

import re

from snes_frame_converter import CREDITS_ENGINE, CROP_X, gba4, place, sprite_list
from extract_credits_assets import (
    NAME_LETTER_GAP,
    NAME_WORD_GAP,
    OVERLAY_BASE,
    OVERLAY_OFFSET,
    place_letters,
    staff_letters,
)
from lz import lz_decompress

PAGE_TEXT, PAGE_TEXT_END = 0xA651, 0xAB19  # `/` ends a line, `@` a page
PAGE_END, ROLL_END = b"@", b"\\"
PEN_MOVE = re.compile(rb"\0..", re.DOTALL)
ROLL_TEXTS = 0xAB1A, 0xB099  # `/` ends a line
LETTER_TILES = 0x664F  # $7E:64CA's sprite tile for each character
LETTER_ATTRIBUTE = 0x3F  # OBJ palette 7, priority 3, name table 1
LETTER_TABLE = 0x100
# Joined letters: `HI` is one drawing, and TAKAHASHI's middle is three.
JOINED = {b"]^_": b"AHAS", b"`": b"HI"}
ROLL_LAYERS = {
    (0x2A, 4): 1,
    (0x2D, 1): 2,
    (0, 1): 2,
    (0x2E, 4): 1,
    (0x2F, 4): 1,
}  # (selector, BG mode): layer
ROLL_SCREEN = 0x9000  # the ending card reuses the layer from another screen
SELECTOR = 0x384
ROLL_FIRST = 64  # the roll's tile n is character 64 + n
ROLL_TILES = 28
ROLL_PERIOD = "["  # a period and a space in one cell
FACE, SHADOW = 1, 3  # both source fonts' brightest and darkest inks
PAGE_LETTER_DROP = 4  # a 7-line letter centred on the source's 16
MAP_COLUMNS = 32
TILE = 8


def spelled(raw):
    """A source line with its joined letters written out."""
    for joined, letters in JOINED.items():
        raw = raw.replace(joined, letters)
    return raw.decode("ascii")


class EndingText:
    def __init__(self, rom):
        overlay = lz_decompress(rom, OVERLAY_OFFSET)
        self.letters, _ = staff_letters()
        self.pages = {}
        text = PEN_MOVE.sub(b"", overlay[PAGE_TEXT - OVERLAY_BASE : PAGE_TEXT_END - OVERLAY_BASE])
        for page in text.split(PAGE_END):
            key = tuple(c for c in page if c not in b"/ ")
            self.pages[key] = [spelled(line) for line in page.split(b"/")]
        self.roll_lines = set()
        for address in ROLL_TEXTS:
            start = address - OVERLAY_BASE
            roll = overlay[start : overlay.index(ROLL_END, start)].decode("ascii")
            self.roll_lines |= {line.strip() for line in roll.split("/")}
        self.glyphs = {}

    def line(self, text, x):
        """(x, ink) of each letter of a line that starts at column x."""
        return place_letters(text, x, self.letters, NAME_LETTER_GAP, NAME_WORD_GAP)

    def glyph(self, ink):
        """A letter and its shadow, down and to the right, as one 8x8 GBA tile."""
        key = tuple(map(tuple, ink))
        if key not in self.glyphs:
            cells = [[0] * TILE for _ in range(TILE)]
            draw(cells, 0, ink)
            self.glyphs[key] = gba4([value for row in cells for value in row])
        return self.glyphs[key]

    def sprites(self, frame, obsel, source):
        """The page's source sprite numbers, and its letters as GBA sprites."""
        if frame.engine != CREDITS_ENGINE:
            return set(), []
        raw = frame.oam
        letters = [
            (index, s)
            for index, s in enumerate(sprite_list(raw, obsel))
            if raw[index * 4 + 3] == LETTER_ATTRIBUTE and s["y"] < 224
        ]
        if not letters:
            return set(), []
        tiles = frame.state.wram[LETTER_TILES : LETTER_TILES + 128]
        characters = {
            tiles[c]: c for c in range(ord("A"), ord("`") + 1) if c != ord("[") and c != ord("\\")
        }
        drawn = [
            (index, s, characters[s["tile"] - LETTER_TABLE])
            for index, s in letters
            if s["tile"] - LETTER_TABLE in characters
        ]
        lines = self.pages.get(tuple(c for _, _, c in drawn))
        if lines is None:
            raise ValueError(
                "Unknown staff page: " + bytes(c for _, _, c in drawn).decode("ascii", "replace")
            )
        tops = sorted({s["y"] for _, s, _ in drawn})
        if len(tops) != len(lines):
            raise ValueError("Staff page lines differ from the source text")
        result = []
        # A page that ends below the GBA's part of the screen moves up into it.
        cut = max(0, tops[-1] + PAGE_LETTER_DROP + TILE - 1 - source[-1])
        for y, text in zip(tops, lines):
            left = min(s["x"] for _, s, _ in drawn if s["y"] == y)
            top, hits = place(source, y - cut + PAGE_LETTER_DROP, TILE)
            if hits:
                result += [
                    (x, top, TILE, TILE, 7, self.glyph(ink))
                    for x, ink in self.line(text, left - CROP_X)
                ]
        return {index for index, _ in letters}, result

    @staticmethod
    def roll_layer(frame, mode):
        """The background that holds the rolling list, or None."""
        if frame.engine != CREDITS_ENGINE:
            return None
        layer = ROLL_LAYERS.get((frame.state.wram[SELECTOR], mode))
        if layer is None or frame.state.ppu[f"BG{layer}.SCBase"] * 2 != ROLL_SCREEN:
            return None
        return layer

    def roll(self, frame):
        """The rolling list's inked map cells as 64 colour indices each."""
        cells = {}
        for row in range(MAP_COLUMNS):
            at = ROLL_SCREEN + row * MAP_COLUMNS * 2
            tiles = [
                frame.vram[at + column * 2] | (frame.vram[at + column * 2 + 1] & 3) << 8
                for column in range(MAP_COLUMNS)
            ]
            if max(tiles) >= ROLL_TILES:
                raise ValueError("The rolling list shows an unknown tile")
            text = "".join(chr(ROLL_FIRST + tile) if tile else " " for tile in tiles)
            line = text.strip()
            if not line:
                continue
            if line not in self.roll_lines:
                raise ValueError(f"Unknown rolling line {line!r}")
            pixels = [[0] * (MAP_COLUMNS * TILE) for _ in range(TILE)]
            left = (len(text) - len(text.lstrip())) * TILE
            for x, ink in self.line(line.replace(ROLL_PERIOD, ". "), left):
                draw(pixels, x, ink)
            for column in range(MAP_COLUMNS):
                tile = [
                    value
                    for row_pixels in pixels
                    for value in row_pixels[column * TILE : column * TILE + TILE]
                ]
                if any(tile):
                    cells[row * MAP_COLUMNS + column] = tile
        return cells


def draw(pixels, x, ink):
    """Set a letter's face, and its shadow where no face is."""
    for y, row in enumerate(ink):
        for dx, value in enumerate(row):
            if value:
                pixels[y][x + dx] = FACE
                if y + 1 < TILE and not pixels[y + 1][x + dx + 1]:
                    pixels[y + 1][x + dx + 1] = SHADOW
