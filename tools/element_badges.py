"""Element badges for the field menu and Status page.

The SNES status screen shows a 48x16 badge naming a character's magic
element. C2:A273 reads C2:A2C6[character] (0 Lightning, 2 Shadow, 4 Water,
6 Fire, 8 none). The port keeps the size and the place, and draws its own
badges, each word over its raw element:

  Light   golden rays; the DS name (DIV-003), in the pale colours of the
          SNES Lightning badge's palette (FF:CD64)
  Shadow  a violet vortex
  Water   rolling waves
  Fire    flames, with letters whose tips burn
  Mecha   a brushed teal plate and brass gears, for Robo, who has no badge
          on the SNES
  ???     a painted cave wall under Fire's letters, for Ayla, who has none
          either

Each sits in a bevelled one-pixel frame lit from the upper left, like the menu
windows, and its letters keep inside it. A badge is drawn in RGB5
colours, or None where the menu window shows through, and then indexed: at
most fifteen colours each.
"""

from __future__ import annotations
import argparse
import math
import random
from pathlib import Path
from roms import snes_rom

BADGE_W, BADGE_H = 48, 16
CENTRE_X, CENTRE_Y = 23.5, 7.5
BADGE_COLOURS = 15
LIGHTNING_PALETTE = 0x3FCD64  # FF:CD64
CHARACTER_BADGES = 0x02A2C6  # C2:A2C6, one byte per character (value / 2)
ROM_LIGHTNING, ROM_SHADOW, ROM_WATER, ROM_FIRE, ROM_NONE = range(5)

BADGE_LIGHT, BADGE_SHADOW, BADGE_WATER, BADGE_FIRE, BADGE_MECHA, BADGE_UNKNOWN = range(6)
BADGE_NONE = 255
ROBO, AYLA = 3, 5


def _rgb(colour):
    return tuple(colour >> shift & 31 for shift in (0, 5, 10))


def _rgb5(r, g, b):
    return r | g << 5 | b << 10


def _inside(x, y):
    return 0 <= x < BADGE_W and 0 <= y < BADGE_H


def _neighbours(x, y):
    for dy in (-1, 0, 1):
        for dx in (-1, 0, 1):
            if (dx or dy) and _inside(x + dx, y + dy):
                yield x + dx, y + dy


def _glyph_cells(word, glyphs, gap, round_up=0):
    """{(x, y): mark} for a word centred on the badge: '#' a body pixel, '+'
    a rounded corner. Each glyph is (top row, rows). `round_up` puts the odd
    spare column on the left."""
    widths = [max(len(row) for row in glyphs[c][1]) for c in word]
    x = (BADGE_W - (sum(widths) + gap * (len(word) - 1)) + round_up) // 2
    cells = {}
    for letter, width in zip(word, widths):
        top, rows = glyphs[letter]
        for r, row in enumerate(rows):
            for c, mark in enumerate(row):
                if mark in "#+":
                    cells[x + c, top + r] = mark
        x += width + gap
    return cells


def _ramp_step(y, top, bottom):
    return min(3, (y - top) * 4 // (bottom - top + 1))


# Backgrounds: a scalar field cut into a short colour ramp, with an ordered
# dither at the band edges.
BAYER = ((0, 8, 2, 10), (12, 4, 14, 6), (3, 11, 1, 9), (15, 7, 13, 5))


def _band(value, ramp, x, y, dither):
    """The ramp colour for `value` (0..1); `dither` is in ramp steps."""
    threshold = (BAYER[y & 3][x & 3] + 0.5) / 16 - 0.5
    step = math.floor(value * len(ramp) + threshold * dither)
    return ramp[max(0, min(len(ramp) - 1, step))]


def _field_image(field, ramp, dither):
    return [
        [_band(field(x, y), ramp, x, y, dither) for x in range(BADGE_W)] for y in range(BADGE_H)
    ]


NOISE_SIZE = 64


def _noise(seed):
    """Smooth value noise, 0..1, on an integer lattice."""
    rng = random.Random(seed)
    lattice = [[rng.random() for _ in range(NOISE_SIZE)] for _ in range(NOISE_SIZE)]

    def sample(x, y):
        column, row = math.floor(x), math.floor(y)
        u, v = x - column, y - row
        u, v = u * u * (3 - 2 * u), v * v * (3 - 2 * v)
        corner = [
            [lattice[(row + j) % NOISE_SIZE][(column + i) % NOISE_SIZE] for i in (0, 1)]
            for j in (0, 1)
        ]
        upper = corner[0][0] * (1 - u) + corner[0][1] * u
        lower = corner[1][0] * (1 - u) + corner[1][1] * u
        return upper * (1 - v) + lower * v

    return sample


def _draw_letters(image, cells, ramp, outline):
    """Letters shaded down `ramp`, inside a one-pixel outline."""
    body = set(cells)
    for x, y in {n for p in body for n in _neighbours(*p)} - body:
        image[y][x] = outline
    top = min(y for _, y in body)
    bottom = max(y for _, y in body)
    for x, y in body:
        image[y][x] = ramp[_ramp_step(y, top, bottom)]


def _frame(image, lit, shaded, corner=None):
    """A bevelled edge, lit along the top and left, with clipped corners."""
    right, bottom = BADGE_W - 1, BADGE_H - 1
    for x in range(BADGE_W):
        image[0][x], image[bottom][x] = lit, shaded
    for y in range(BADGE_H):
        image[y][0], image[y][right] = lit, shaded
    for x, y in ((0, 0), (right, 0), (0, bottom), (right, bottom)):
        image[y][x] = corner


# Light. The letters use entries 3-5, 7 and 13 of the Lightning palette.
L_TAN, L_PALE, L_SHADOW, L_CREAM, L_GLOW = 3, 4, 5, 7, 13
LIGHT_RAMP = (L_GLOW, L_CREAM, L_CREAM, L_PALE)  # top to bottom
LIGHT_GAP = 3  # one background pixel between neighboring outlines
LIGHT_RAYS = 14
LIGHT_FRAME = ((31, 27, 12), (13, 6, 1))  # lit, shaded
LIGHT_SKY = ((9, 3, 1), (13, 5, 1), (18, 9, 1), (25, 16, 2), (31, 24, 6))
# Two-pixel strokes: capitals rows 2-12, lowercase rows 5-12, g to row 13.
LIGHT_GLYPHS = {
    "L": (
        2,
        (
            "+#...",
            "##...",
            "##...",
            "##...",
            "##...",
            "##...",
            "##...",
            "##...",
            "##...",
            "####+",
            "+###+",
        ),
    ),
    "i": (2, ("+#", "#+", "..", "+#", "##", "##", "##", "##", "##", "##", "+#")),
    "g": (5, (".+##+", "##.##", "##.##", "##.##", ".####", "...##", "..##+", "####.", "+##..")),
    "h": (
        2,
        (
            "+#...",
            "##...",
            "##...",
            "##+#+",
            "###.#",
            "##.##",
            "##.##",
            "##.##",
            "##.##",
            "##.##",
            "+#.#+",
        ),
    ),
    # Shorter than the h, with a two-row bar: over the rays a thin one reads as an l.
    "t": (
        3,
        (
            ".+#..",
            ".##..",
            "#####",
            "#####",
            ".##..",
            ".##..",
            ".##..",
            ".##..",
            ".##.#",
            "..##+",
        ),
    ),
}


def _light_rays(x, y):
    dx, dy = x - CENTRE_X, (y - CENTRE_Y) * 1.5
    distance = math.hypot(dx, dy) / 27
    ray = 0.5 + 0.5 * math.sin(math.atan2(dy, dx) * LIGHT_RAYS + 0.6)
    return 0.12 + 0.55 * ray * min(1, distance * 2.2) + 0.22 * distance


def _light_outline(body, x, y):
    """Outline lit from the upper left: brown on the top and left of a letter,
    dark only on its shadow side, and open diagonal corners (None) there."""
    if (x - 1, y) in body or (x, y - 1) in body or (x - 1, y - 1) in body:
        return L_SHADOW
    return L_TAN if (x + 1, y) in body or (x, y + 1) in body else None


def light_badge(palette):
    """Pale rounded letters with a soft brown outline over golden rays."""
    image = _field_image(_light_rays, LIGHT_SKY, 0.5)
    cells = _glyph_cells("Light", LIGHT_GLYPHS, LIGHT_GAP)
    body = set(cells)
    for x, y in {n for p in body for n in _neighbours(*p)} - body:
        entry = _light_outline(body, x, y)
        if entry is not None:
            image[y][x] = _rgb(palette[entry])
    top = min(y for _, y in body)
    bottom = max(y for _, y in body)
    for (x, y), mark in cells.items():
        step = _ramp_step(y, top, bottom)
        if mark == "+":
            entry = L_PALE  # rounded corner
        elif (x - 1, y) not in body:
            entry = LIGHT_RAMP[max(0, step - 1)]  # lit left edge
        else:
            entry = LIGHT_RAMP[step]
        image[y][x] = _rgb(palette[entry])
    _frame(image, *LIGHT_FRAME)
    return image


# Shadow and Water: two-pixel strokes, capitals rows 3-12, lowercase from 6.
ROUND_GLYPHS = {
    "S": (
        3,
        (
            ".####.",
            "##..##",
            "##...#",
            "###...",
            ".####.",
            "..####",
            "...###",
            "#...##",
            "##..##",
            ".####.",
        ),
    ),
    "h": (
        3,
        (
            "##....",
            "##....",
            "##....",
            "##.##.",
            "###.##",
            "##..##",
            "##..##",
            "##..##",
            "##..##",
            "##..##",
        ),
    ),
    "a": (6, (".####.", "##..##", "...###", ".#####", "##..##", "##..##", ".###.#")),
    "d": (
        3,
        (
            "....##",
            "....##",
            "....##",
            ".##.##",
            "##.###",
            "##..##",
            "##..##",
            "##..##",
            "##.###",
            ".##.##",
        ),
    ),
    "o": (6, (".####.", "##..##", "##..##", "##..##", "##..##", "##..##", ".####.")),
    "w": (6, ("##...##", "##.#.##", "##.#.##", "##.#.##", "#######", "#######", ".##.##.")),
    "W": (
        3,
        (
            "##..##..##",
            "##..##..##",
            "##..##..##",
            "##..##..##",
            "##..##..##",
            "##.####.##",
            "##.####.##",
            "####..####",
            ".###..###.",
            ".##....##.",
        ),
    ),
    "t": (4, (".##..", ".##..", "#####", ".##..", ".##..", ".##..", ".##..", ".##.#", "..##.")),
    "e": (6, (".####.", "##..##", "##..##", "######", "##....", "##..##", ".####.")),
    "r": (6, ("##.##", "#####", "##...", "##...", "##...", "##...", "##...")),
}
SHADOW_FRAME = ((23, 15, 31), (8, 3, 15))
SHADOW_VORTEX = ((1, 0, 3), (4, 1, 8), (8, 2, 14), (13, 4, 20), (19, 8, 26))
SHADOW_ARMS = 3
SHADOW_RAMP = ((31, 29, 31), (27, 22, 31), (22, 16, 31), (17, 11, 27))
SHADOW_OUTLINE = (1, 0, 3)


def _shadow_vortex(x, y):
    dx, dy = x - CENTRE_X, (y - CENTRE_Y) * 2.3
    radius = math.hypot(dx, dy)
    spiral = 0.5 + 0.5 * math.sin(math.atan2(dy, dx) * SHADOW_ARMS + radius * 0.42)
    return spiral * (0.25 + 0.75 * min(1, radius / 20)) * 0.95


def shadow_badge():
    image = _field_image(_shadow_vortex, SHADOW_VORTEX, 0.4)
    _draw_letters(image, _glyph_cells("Shadow", ROUND_GLYPHS, 1), SHADOW_RAMP, SHADOW_OUTLINE)
    _frame(image, *SHADOW_FRAME)
    return image


WATER_FRAME = ((17, 27, 31), (1, 7, 18))
WATER_DEEP = ((0, 3, 12), (0, 6, 17), (1, 10, 22), (3, 15, 27))
WATER_FOAM, WATER_CREST = (17, 27, 31), (6, 18, 28)
# Waves, back to front: crest row, height, turns per pixel and phase in radians.
WATER_WAVES = ((2, 1.6, 0.30, 0.4), (7, 1.8, 0.26, 2.6), (12, 1.6, 0.32, 4.4))
WATER_RAMP = ((31, 31, 31), (28, 31, 31), (21, 29, 31), (14, 25, 31))
WATER_OUTLINE = (0, 2, 10)


def _wave_colour(depth, layer):
    """A wave's colour `depth` rows under its crest."""
    if depth < 1:
        return WATER_FOAM
    if depth < 2:
        return WATER_CREST
    return WATER_DEEP[layer + 1] if depth < 4 else WATER_DEEP[layer]


def water_badge():
    image = [[WATER_DEEP[0]] * BADGE_W for _ in range(BADGE_H)]
    for layer, (row, height, turn, phase) in enumerate(WATER_WAVES):
        for x in range(BADGE_W):
            crest = row + height * math.sin(x * turn + phase)
            for y in range(max(0, math.ceil(crest)), BADGE_H):
                image[y][x] = _wave_colour(y - crest, layer)
    _draw_letters(
        image, _glyph_cells("Water", ROUND_GLYPHS, 2, round_up=1), WATER_RAMP, WATER_OUTLINE
    )
    _frame(image, *WATER_FRAME)
    return image


# Fire and "???": three-pixel strokes whose tips burn.
FLAME_GLYPHS = {
    "F": (
        3,
        (
            "#......#.",
            "##.#..##.",
            "#########",
            "########.",
            "###......",
            "######...",
            "######...",
            "###......",
            "###......",
            ".##......",
        ),
    ),
    "i": (3, (".#.", "###", ".#.", "...", ".##", "###", "###", "###", "###", ".##")),
    "r": (5, (".....#", "##..##", "######", "####.#", "###...", "###...", "###...", ".##...")),
    "e": (
        5,
        ("....#..", ".####..", "##..###", "#######", "###....", "###...#", "######.", ".####.."),
    ),
    "?": (
        3,
        (
            "..#..#..",
            ".######.",
            "###..###",
            "###..###",
            "....###.",
            "...###..",
            "...##...",
            "........",
            "...##...",
            "...##...",
        ),
    ),
}
FLAME_GAP = 2
FLAME_RAMP = ((31, 31, 24), (31, 29, 13), (31, 24, 6), (31, 18, 3))
FLAME_OUTLINE = (6, 0, 1)
FIRE_FRAME = ((31, 18, 6), (12, 3, 1))
FIRE_FLAMES = ((4, 1, 2), (9, 1, 1), (16, 3, 1), (23, 7, 1), (29, 14, 2), (31, 22, 5))


def fire_badge():
    noise = _noise(5)

    def flames(x, y):
        tongue = 9 * noise(x * 0.27, 3) + 5 * noise(x * 0.6, 9)
        return (y - 13 + tongue + 3 * noise(x * 0.4, y * 0.3)) / 17

    image = _field_image(flames, FIRE_FLAMES, 0.25)
    _draw_letters(
        image, _glyph_cells("Fire", FLAME_GLYPHS, FLAME_GAP, round_up=1), FLAME_RAMP, FLAME_OUTLINE
    )
    _frame(image, *FIRE_FRAME)
    return image


CAVE_WALL = ((12, 7, 4), (16, 10, 5), (20, 13, 7), (23, 16, 9))
CAVE_FRAME = ((29, 22, 13), (9, 5, 3))
CAVE_PAINT = (17, 3, 2)
# Left, top and rows of each cave painting: a dinosaur and a hand.
CAVE_PAINTINGS = (
    (
        1,
        5,
        (
            "......##",
            "......###",
            ".....##..",
            "#...###..",
            ".#######.",
            "..####...",
            "..#..#...",
            ".##.##...",
        ),
    ),
    (39, 2, ("..#.#...", ".##.#.#.", ".##.###.", "#.#####.", "######..", ".#####..", "..###...")),
)


def unknown_badge():
    """ "???" in Fire's burning letters over a painted cave wall."""
    noise = _noise(11)

    def wall(x, y):
        return 0.5 * noise(x * 0.22, y * 0.35) + 0.5 * noise(x * 0.6 + 9, y * 0.7)

    image = _field_image(wall, CAVE_WALL, 0.4)
    for left, top, rows in CAVE_PAINTINGS:
        for y, row in enumerate(rows, top):
            for x, mark in enumerate(row, left):
                if mark == "#" and _inside(x, y):
                    image[y][x] = CAVE_PAINT
    _draw_letters(image, _glyph_cells("???", FLAME_GLYPHS, FLAME_GAP), FLAME_RAMP, FLAME_OUTLINE)
    _frame(image, *CAVE_FRAME)
    return image


# Mecha: brushed oxidised-teal plate, brass gears, silver letters.
MECHA_PALETTE = [0] + [
    _rgb5(*c)
    for c in (
        (2, 2, 3),  # 1 unused
        (2, 6, 6),  # 2 plate, dark teal
        (4, 9, 9),  # 3 plate, teal
        (6, 12, 11),  # 4 plate, light teal
        (6, 4, 2),  # 5 gear shade
        (13, 8, 3),  # 6 bronze
        (20, 14, 5),  # 7 brass
        (26, 20, 9),  # 8 brass highlight
        (30, 27, 16),  # 9 brass shine
        (17, 18, 21),  # 10 silver, dark
        (22, 23, 26),  # 11 silver
        (27, 27, 29),  # 12 silver, light
        (31, 31, 31),  # 13 white
        (3, 3, 5),  # 14 letter shadow
        (1, 1, 2),  # 15 gear hole
    )
]
(
    M_UNUSED,
    M_PLATE_DARK,
    M_PLATE,
    M_PLATE_LIGHT,
    M_GEAR_SHADE,
    M_BRONZE,
    M_BRASS,
    M_BRASS_HIGH,
    M_BRASS_SHINE,
    M_SILVER_DARK,
    M_SILVER,
    M_SILVER_LIGHT,
    M_WHITE,
    M_SHADOW,
    M_HOLE,
) = range(1, 16)
MECHA_RAMP = (M_WHITE, M_SILVER_LIGHT, M_SILVER, M_SILVER_DARK)  # top to bottom
MECHA_GAP = 2
# 2px strokes with rounded corners: capitals rows 2-12, lowercase from row 6.
MECHA_GLYPHS = {
    "M": (
        2,
        (
            "+#+....+#+",
            "###+..+###",
            "##+#++#+##",
            "##.+##+.##",
            "##..++..##",
            "##......##",
            "##......##",
            "##......##",
            "##......##",
            "##......##",
            "##......##",
        ),
    ),
    "e": (6, ("+####+", "##..##", "##..##", "######", "##....", "##..+#", "+####+")),
    "c": (6, ("+####+", "##..##", "##....", "##....", "##....", "##..##", "+####+")),
    "h": (
        2,
        (
            "##....",
            "##....",
            "##....",
            "##....",
            "##+##+",
            "###+##",
            "##..##",
            "##..##",
            "##..##",
            "##..##",
            "##..##",
        ),
    ),
    "a": (6, ("+####+", "....##", "+#####", "##..##", "##..##", "##..##", "+###+#")),
}
# Gears: centre x, centre y, outer radius, tooth count, phase (turns).
MECHA_GEARS = (
    (5, 12, 8.5, 10, 0.0),
    (24, 1, 7.0, 8, 0.06),
    (42, 11, 9.0, 11, 0.02),
    (33, 16, 5.0, 6, 0.1),
    (14, 0, 5.0, 6, 0.0),
)


def _gear_pixel(x, y, gear):
    cx, cy, radius, teeth, phase = gear
    dx, dy = x + 0.5 - cx, y + 0.5 - cy
    distance = math.hypot(dx, dy)
    tooth = (math.atan2(dy, dx) / (2 * math.pi) + phase) * teeth % 1.0
    outer = radius if tooth < 0.5 else radius - 1.6
    if distance >= outer:
        return None
    if distance < radius * 0.22:
        return M_HOLE
    if distance < radius * 0.34:
        return M_BRASS_SHINE
    if distance >= outer - 1.0 or radius * 0.5 < distance < radius * 0.62:
        return M_BRONZE if dy < 0 else M_GEAR_SHADE
    light = -(dx + dy) / max(distance, 1.0)
    return M_BRASS_HIGH if light > 0.45 else M_BRASS if light > -0.35 else M_BRONZE


def mecha_badge():
    rng = random.Random(0x4D45)
    # Brushed plate: diagonal streaks.
    image = [
        [
            (M_PLATE, M_PLATE, M_PLATE_DARK, M_PLATE_LIGHT)[(x + 2 * y + rng.randrange(3)) // 3 % 4]
            for x in range(BADGE_W)
        ]
        for y in range(BADGE_H)
    ]
    for y in range(BADGE_H):
        for x in range(BADGE_W):
            for gear in MECHA_GEARS:
                value = _gear_pixel(x, y, gear)
                if value is not None:
                    image[y][x] = value
    cells = _glyph_cells("Mecha", MECHA_GLYPHS, MECHA_GAP)
    body = set(cells)
    # A soft shadow below and right, darkest where it touches a letter.
    below_right = {(x + 1, y + 1) for x, y in body if x + 1 < BADGE_W and y + 1 < BADGE_H} - body
    touching = {(x + dx, y + dy) for x, y in body for dx, dy in ((1, 0), (0, 1))}
    for x, y in below_right:
        image[y][x] = M_SHADOW if (x, y) in touching else M_PLATE_DARK
    top = min(y for _, y in body)
    bottom = max(y for _, y in body)
    for (x, y), mark in cells.items():
        step = _ramp_step(y, top, bottom)
        if mark == "+":
            step = min(3, step + 2)  # rounded corner: two shades darker
        image[y][x] = MECHA_RAMP[step]
    _frame(image, M_BRASS_HIGH, M_GEAR_SHADE, corner=0)
    return image


def _indexed(image):
    """An RGB5 drawing as palette indices (0 transparent) and its palette."""
    colours = sorted({colour for row in image for colour in row if colour is not None})
    if len(colours) > BADGE_COLOURS:
        raise ValueError(
            f"Element badge has {len(colours)} colours; the menu has room for {BADGE_COLOURS}"
        )
    entry = {colour: i for i, colour in enumerate(colours, 1)}
    entry[None] = 0
    palette = [0] + [_rgb5(*colour) for colour in colours]
    palette += [0] * (BADGE_COLOURS + 1 - len(palette))
    return [[entry[colour] for colour in row] for row in image], palette


def badges(rom):
    """The six port badges (BADGE_NAMES order) and their palettes."""
    lightning = [
        int.from_bytes(rom[LIGHTNING_PALETTE + 2 * i : LIGHTNING_PALETTE + 2 * i + 2], "little")
        & 0x7FFF
        for i in range(16)
    ]
    drawn = [
        _indexed(image)
        for image in (light_badge(lightning), shadow_badge(), water_badge(), fire_badge())
    ]
    drawn += [(mecha_badge(), MECHA_PALETTE), _indexed(unknown_badge())]
    return [image for image, _ in drawn], [palette for _, palette in drawn]


def character_badges(rom):
    """Badge per character (Crono .. Magus) from C2:A2C6; Robo's "none"
    becomes Mecha and Ayla's becomes "???"."""
    rom_to_port = {
        ROM_LIGHTNING: BADGE_LIGHT,
        ROM_SHADOW: BADGE_SHADOW,
        ROM_WATER: BADGE_WATER,
        ROM_FIRE: BADGE_FIRE,
        ROM_NONE: BADGE_NONE,
    }
    table = [rom_to_port[rom[CHARACTER_BADGES + pc] // 2] for pc in range(7)]
    table[ROBO] = BADGE_MECHA
    table[AYLA] = BADGE_UNKNOWN
    return table


def c_source(rom):
    images, palettes = badges(rom)
    rows = ",\n".join(
        "{" + ",".join(str(v) for row in image for v in row) + "}" for image in images
    )
    source = (
        "const uint8_t ct_element_badges[CT_ELEMENT_BADGE_COUNT][CT_ELEMENT_BADGE_W * "
        "CT_ELEMENT_BADGE_H] __attribute__((aligned(4))) = {\n" + rows + "\n};\n"
    )
    source += (
        "const uint16_t ct_element_badge_palettes[CT_ELEMENT_BADGE_COUNT][16] = {"
        + ",".join("{" + ",".join(map(str, p)) + "}" for p in palettes)
        + "};\n"
    )
    source += (
        "const uint8_t ct_character_badges[7] = {"
        + ",".join(map(str, character_badges(rom)))
        + "};\n"
    )
    return source, sum(len(i) * BADGE_W for i in images) + 32 * len(palettes) + 7


def preview(rom, path, scale=6):
    from PIL import Image

    images, palettes = badges(rom)
    sheet = Image.new("RGB", (BADGE_W * scale, (BADGE_H * scale + scale) * len(images)), (0, 0, 0))
    for k, (image, palette) in enumerate(zip(images, palettes)):
        for y in range(BADGE_H):
            for x in range(BADGE_W):
                c = palette[image[y][x]]
                rgb = tuple((v & 31) * 255 // 31 for v in (c, c >> 5, c >> 10))
                top = k * (BADGE_H * scale + scale)
                sheet.paste(
                    rgb, (x * scale, top + y * scale, x * scale + scale, top + y * scale + scale)
                )
    sheet.save(path)


if __name__ == "__main__":
    from extract_assets import read_rom

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=snes_rom())
    parser.add_argument("--preview", type=Path, required=True)
    args = parser.parse_args()
    preview(read_rom(args.rom), args.preview)
