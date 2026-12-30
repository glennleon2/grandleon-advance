"""Draw the stages of the fight in 1999 A.D. (scenes 467, 475 and 479, src/battle/lavos_stage.h).

The shell and the inner body are the rooms' own front layers, reduced and set back on a
floor in perspective. The shell stands on water under a storm sky; the inner body stands on
its pit's own floor. The last room keeps its own vortex, over which the five era pictures of
the original (D1:ECDB, F6:2220, D0:E000, D0:FA00) stand at the depths of its floor. Only
finished tiles, maps and colours reach the cartridge.
"""

import argparse
import math
from pathlib import Path

import numpy as np

import extract_opening_assets as opening
from eclipse_stage_assets import constants
from extract_assets import ROOT, read_rom
from field_palette import source_palette
from pack_scene_maps import packet

SHELL_SCENE, INNER_SCENE, CORE_SCENE = 467, 475, 479
FRONT_ROW = 7  # the palette row of both front layers
WIDTH = 256  # pictures are a map wide, their middle at 128
LUMA = np.array([0.3, 0.59, 0.11])
TILE_BYTES, WIDE_TILE_BYTES = 32, 64
BAYER = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]) / 16


# ------------------------------------------------------------- pictures --
def channels(words):
    words = np.asarray(words, int)
    return np.stack([words & 31, words >> 5 & 31, words >> 10 & 31], -1)


def words(rgb):
    rgb = np.clip(np.rint(np.asarray(rgb, float)), 0, 31).astype(int)
    return (rgb[..., 0] | rgb[..., 1] << 5 | rgb[..., 2] << 10).tolist()


def nearest(rgb, colours):
    """The index of the closest of `colours` for every pixel."""
    distance = ((rgb[..., None, :] - colours) ** 2 * LUMA).sum(-1)
    return distance.argmin(-1)


def layer_picture(field, layer):
    """A room layer as (palette row * 16 + colour), 0 where it is transparent."""
    chips, metas, _ = field["gba_groups"][0]
    wide, high = field["widths"][layer], field["heights"][layer]
    picture = np.zeros((high * 16, wide * 16), int)
    for index, meta in enumerate(field["layers"][layer]):
        top, left = index // wide * 16, index % wide * 16
        for corner, (chip, base, flip_x, flip_y, _) in enumerate(metas[meta]):
            if chip == 0xFFFF or chip >= len(chips) or chips[chip] is None:
                continue
            tile = np.array(chips[chip]).reshape(8, 8)
            tile = tile[:: -1 if flip_y else 1, :: -1 if flip_x else 1]
            y, x = top + (corner >> 1) * 8, left + (corner & 1) * 8
            picture[y : y + 8, x : x + 8] = np.where(tile, base + tile, 0)
    return picture


def average(rgb, solid, top, bottom, left, right):
    """The mean colour and the covered part of a rectangle of source pixels."""
    y0, y1 = max(math.floor(top), 0), min(math.ceil(bottom), len(rgb))
    x0, x1 = max(math.floor(left), 0), min(math.ceil(right), rgb.shape[1])
    if y0 >= y1 or x0 >= x1:
        return np.zeros(3), 0
    ys, xs = np.arange(y0, y1), np.arange(x0, x1)
    tall = np.minimum(ys + 1, bottom) - np.maximum(ys, top)
    broad = np.minimum(xs + 1, right) - np.maximum(xs, left)
    area = tall[:, None] * broad * solid[y0:y1, x0:x1]
    total = area.sum()
    whole = (bottom - top) * (right - left)
    if not total:
        return np.zeros(3), 0
    return (rgb[y0:y1, x0:x1] * area[..., None]).sum((0, 1)) / total, total / whole


def tiles_of(picture, wide):
    """The 8x8 cells of a picture as tile bytes, row by row."""
    cells = []
    for y in range(0, picture.shape[0], 8):
        for x in range(0, picture.shape[1], 8):
            cell = picture[y : y + 8, x : x + 8].ravel()
            if wide:
                cells.append(bytes(cell.tolist()))
            else:
                inks = cell & 15
                cells.append(bytes((inks[::2] | inks[1::2] << 4).tolist()))
    return cells


class Bank:
    """Distinct tiles, the first of them blank unless the picture fills its map."""

    def __init__(self, wide, limit, blank=True):
        self.limit = limit
        self.tiles, self.places = [], {}
        if blank:
            self.store(bytes(WIDE_TILE_BYTES if wide else TILE_BYTES))

    def store(self, tile):
        if tile not in self.places:
            self.places[tile] = len(self.tiles)
            self.tiles.append(tile)
            if len(self.tiles) > self.limit:
                raise ValueError(f"More than {self.limit} tiles")
        return self.places[tile]

    def store_flipped(self, tile):
        """A 4bpp tile's screen entry bits: its number, or an equal tile's mirrored."""
        rows = [tile[k : k + 4] for k in range(0, 32, 4)]
        across = [bytes((v >> 4 | v << 4) & 255 for v in row[::-1]) for row in rows]
        for flips, turned in (
            (0, rows),
            (0x400, across),
            (0x800, rows[::-1]),
            (0xC00, across[::-1]),
        ):
            if b"".join(turned) in self.places:
                return self.places[b"".join(turned)] | flips
        return self.store(tile)

    def data(self):
        return b"".join(self.tiles)


def text_map(bank, picture, row):
    """Screen entries of a picture whose pixels are colours of one palette row."""
    return [
        entry | (row << 12 if entry else 0)
        for entry in (bank.store_flipped(tile) for tile in tiles_of(picture, False))
    ]


# ---------------------------------------------------------------- noise --
def lattice(x, y, seed):
    """A repeatable value in 0..1 for every pair of whole numbers."""
    value = (x * 374761393 + y * 668265263 + seed * 2246822519) & 0xFFFFFFFF
    value = (value ^ value >> 13) * 1274126177 & 0xFFFFFFFF
    return (value ^ value >> 16) / 2**32


def clouds(width, height, across, down, seed):
    """Five octaves of value noise; columns wrap."""
    total, weight, amplitude = np.zeros((height, width)), 0, 1
    for octave in range(5):
        cells_x, cells_y = across << octave, down << octave
        x, y = np.arange(width) * cells_x / width, np.arange(height) * cells_y / height
        column, row = x.astype(int), y.astype(int)
        fx, fy = x - column, y - row
        fx, fy = fx * fx * (3 - 2 * fx), (fy * fy * (3 - 2 * fy))[:, None]
        corner = [
            [lattice((column + i) % cells_x, (row + j)[:, None], seed + octave) for i in (0, 1)]
            for j in (0, 1)
        ]
        upper = corner[0][0] * (1 - fx) + corner[0][1] * fx
        lower = corner[1][0] * (1 - fx) + corner[1][1] * fx
        total += amplitude * (upper * (1 - fy) + lower * fy)
        weight += amplitude
        amplitude *= 0.55
    return total / weight


# ------------------------------------------------------------ the shell --
# BGR555 components, dark to light: the storm's teal and the water's blue.
SKY_RAMP = np.array(
    [
        (0, 1, 2),
        (1, 2, 4),
        (1, 3, 5),
        (2, 5, 6),
        (2, 6, 8),
        (3, 8, 9),
        (4, 9, 11),
        (6, 11, 13),
        (8, 14, 15),
        (11, 16, 17),
        (14, 19, 19),
        (17, 22, 22),
        (22, 25, 25),
        (26, 28, 28),
        (30, 31, 31),
    ]
)
WATER_RAMP = np.array(
    [
        (0, 2, 5),
        (1, 3, 8),
        (1, 5, 11),
        (2, 8, 14),
        (3, 11, 18),
        (5, 14, 22),
        (8, 18, 25),
        (14, 23, 28),
        (22, 28, 31),
    ]
)
SKY_ROWS = (2, 3, 4)  # palette rows whose brightness rises and falls in turn
SKY_LEVELS = 8  # steps of that rise
SKY_RISE = 1.1  # shades between the lowest and the highest, in the light
LOOM_GROWTH, LOOM_ROW = 2, 8  # the shell's shape above its edge: how much larger, and its first row
LOOM_JOIN = 10  # rows over which that shape turns into the shell itself
LOOM_DARK, LOOM_LIGHT = 0.23, 0.6  # sky level of the shape's hollows, and what its lit edges add
LOOM_THICK = 0.97  # how much of the sky it covers where no cloud passes before it
BLEND_ROW, BLEND_ROWS = 9, 5  # palette rows between the sky's colours and the shell's
FADE_FIRST, FADE_STEP = 5, 3  # the shell's row where they begin, and the rows each lasts
FADE_RAGGED, FADE_BEND = 8, 3  # how far drifts move that row, and how much higher it is outside
HAZE_ACROSS, HAZE_DOWN = 88, 46  # a side enemy's middle: from the shell's middle and its top
HAZE_WIDE, HAZE_HIGH = 46, 58  # how far from there the haze reaches
HAZE_STEPS, HAZE_CORE = 3, 1.7  # rows of colours it goes through, and how soon it is thickest
MIST_END = 16  # the last row of the shell the storm's own picture of it reaches
LIGHT_TOP, LIGHT_ROWS = 5, 20  # the row from which the light goes out, and over how many
GAP_WIDE, GAP_HIGH = 46, 14  # the gap in the clouds, where the light comes through
MIST_ROWS, MIST_CLEAR_ROWS, MIST_FADE_ROWS = 24, 2, 9  # the drifting strip, its clear end, its fade
MIST_BODY, MIST_FOLDS = (2, 5, 214), (3, 2, 31)  # clouds() of its drifts and of their folds
MIST_LIFT, MIST_PULL = 14, 40  # rows and columns a fold moves a drift by
MIST_SMOOTHINGS = 4  # passes that soften it along the wind
MIST_THIN, MIST_FULL = 0.4, 0.75  # noise at which it begins and is thickest
MIST_ROW, MIST_SHADES = 8, 7  # its palette row, whose other half is an effect's, and its colours
MIST_LIGHT = np.array([6, 8, 8])  # what it adds to the sky where it is thickest
SHADOW_BEHIND = 8  # rows of the shadow behind the feet, seen between them
SHADOW_INK, SHADOW_INK_IS = 14, 13  # a shell colour given to the shadow, and its nearest other
SHADOW_TONE = (1, 2, 6)  # the shadow in the shell's own row of colours
SHADOW_ROW, SHADOW_LEVELS, SHADOW_PHASES = 14, 3, 5  # palette rows: one a row of the water's
SHADOW_WIDE, SHADOW_WIDE_BEHIND = 92, 78  # half its width before the feet, and behind them
SHADOW_REACH = 3  # rows it may go up under the body to meet the shell
SHADOW_SQUARE, SHADOW_FRONT = 4, 8  # how straight its front runs at the feet, and its rows
SHADOW_SWELL_WIDE = 82  # half the width of the curve before the body
SHADOW_WAVES, SHADOW_RAGGED = (6, 5, 330), 0.3  # clouds() of its rim, and how far they pull it
FOCAL = 280  # of the stage's cameras
PLAIN_TOP, PLAIN_WIDTH = 24, 64  # the sky's first repeating row, and how soon it repeats
WATER_ROWS = (5, 6)  # palette rows: the open water, and the light on it
WATER_STEPS = 14  # colours of a row that turn
WATER_SPAN = [(1.5, 2.7), (1.9, 5.4)]  # shade of a trough, and shades from there to a crest
RING = 16  # texture pixels between two crests
SHELL_FLESH_COLOURS = (4, 6, 8)  # the source palette's red highlights, midtone and dark outline
FLESH_COVERAGE = 0.25  # retain a thin red line across a reduced pixel
GREEN = 0.62  # how far the shell's greys go to green
MOUTH_LEFT, MOUTH_TOP, MOUTH_WIDE, MOUTH_HIGH = (
    96,
    96,
    64,
    48,
)  # the opened mouth (E4/E5 in script 286)
MOUTH_SOURCE = 256


def green_shades(colours):
    """The shell's colours in the light of the storm: greys and browns turn green, the red
    of its flesh stays."""
    rgb = channels(colours) * 255 / 31
    flesh = np.isin(np.arange(len(rgb)), SHELL_FLESH_COLOURS)
    light = rgb @ LUMA
    amount = np.where(flesh, 0, GREEN * np.clip(1.15 - light / 235, 0.15, 1))[:, None]
    tone = np.stack([light * 0.55, light * 1.12 + 6, light * 0.72 + 4], -1)
    return np.clip(np.rint((rgb * (1 - amount) + tone * amount) * 1.12 * 31 / 255), 0, 31)


def set_back(ink, colours, scale, lean, rows, extra, detail_inks=()):
    """A front layer reduced by `scale` and leaning away: `up` reduced pixels above its feet
    show at up * lean / (lean + up), and as much smaller. Its feet are `extra` rows above the
    picture's end; every pixel keeps one of the layer's own colours."""
    rgb, solid = colours[ink & 15].astype(float), ink > 0
    detail = solid & np.isin(ink & 15, detail_inks)
    detail_inks = np.asarray(detail_inks, int)
    picture = np.zeros((rows + extra, WIDTH), int)
    for up in range(rows):
        low, high = (row * lean / (lean - row) / scale for row in (up, up + 1))
        size = scale * (lean - up - 0.5) / lean
        for x in range(WIDTH):
            left, right = (WIDTH / 2 + (column - WIDTH / 2) / size for column in (x, x + 1))
            colour, covered = average(rgb, solid, len(ink) - high, len(ink) - low, left, right)
            if covered >= 0.5:
                chosen = 1 + int(nearest(colour, colours[1:]))
                if detail_inks.size:
                    # Average flesh separately so a fine red line cannot become green.
                    detail_colour, detail_covered = average(
                        rgb, detail, len(ink) - high, len(ink) - low, left, right
                    )
                    if detail_covered >= covered * FLESH_COVERAGE:
                        chosen = int(detail_inks[nearest(detail_colour, colours[detail_inks])])
                picture[rows - 1 - up, x] = chosen
    return picture


def storm(numbers):
    """The sky's shade (0 to 14) and its place in the turn of the light, by pixel."""
    high = numbers["LAVOS_SKY_CELL_ROWS"] * 8
    coarse, fine = clouds(WIDTH, 80, 4, 3, 3), clouds(WIDTH, 80, 7, 4, 40)
    y, x = np.mgrid[0:high, 0:WIDTH]
    coarse, fine = coarse[:high], fine[:high]
    away = np.hypot((x - WIDTH / 2) / 78, (y + 2) / 27)
    light = np.exp(-(away**2) * 0.9) * 1.25 + 0.3 * np.exp(-away * 0.8)
    # Drifts of cloud end the light, each at its own height, before the shell's edge.
    ended = np.clip((y + 26 * (coarse - 0.5) + 10 * (fine - 0.5) - LIGHT_TOP) / LIGHT_ROWS, 0, 1)
    light *= 1 - ended * ended * (3 - 2 * ended)
    ridge = 1 - np.abs(coarse * 2 - 1) * 1.6
    level = 0.1 + 0.3 * fine + 0.22 * ridge * coarse + light * (0.35 + 0.95 * fine) - 0.0022 * y
    # Past the light the rows near the water repeat, so few tiles draw them.
    plain, plain_fine = (
        np.tile(clouds(PLAIN_WIDTH, 80, across, down, seed)[:high], WIDTH // PLAIN_WIDTH)
        for across, down, seed in ((1, 3, 60), (2, 5, 77))
    )
    part = np.clip((y - PLAIN_TOP + 8) / 8, 0, 1)
    level += (0.06 + 0.3 * plain_fine + 0.2 * plain - 0.0022 * y - level) * part
    coarse, fine = coarse + (plain - coarse) * part, fine + (plain_fine - fine) * part
    level += 0.1 * np.exp(-(((y - numbers["LAVOS_SHELL_WATER_ROW"]) / 9) ** 2))
    return np.clip(level * 12, 0, 13.9), (coarse * 5 + fine * 3) % 1


def looming(level, numbers, shell, colours):
    """The storm with the shell in it. Below the shell's edge its own shading lies behind it, in
    the sky's colours, so that it fades into itself; above, the same shading goes on, larger and
    dimmer, to the top of the screen. Clouds pass before both."""
    first = numbers["LAVOS_SHELL_WATER_ROW"] - numbers["LAVOS_SKY_CELL_ROWS"] * 8
    edge = numbers["LAVOS_SHELL_FOOT_ROW"] - numbers["LAVOS_SHELL_ROWS"] - first
    y, x = np.mgrid[0 : level.shape[0], 0:WIDTH]
    lit = np.clip(colours @ LUMA / 24, 0, 1)

    def shape(row, column):
        ink = shell[
            np.clip(row, 0, len(shell) - 1).astype(int), np.clip(column, 0, WIDTH - 1).astype(int)
        ]
        return LOOM_DARK + LOOM_LIGHT * lit[ink], ink > 0

    above, above_solid = shape(
        LOOM_ROW + y / LOOM_GROWTH, WIDTH / 2 + (x - WIDTH / 2) / LOOM_GROWTH
    )
    behind, behind_solid = shape(y - edge, x)
    join = np.clip((y - edge) / LOOM_JOIN, 0, 1)
    cloud = np.clip(clouds(WIDTH, 80, 6, 4, 120)[: len(level)] * 2.6 - 0.8, 0, 1)
    sides = np.clip((WIDTH * 0.42 - np.abs(x + 0.5 - WIDTH / 2)) / 24, 0, 1)
    ragged = 0.45 + 1.1 * clouds(WIDTH, 80, 5, 4, 150)[: len(level)]
    gap = np.clip(
        np.exp(-(((x + 0.5 - WIDTH / 2) / GAP_WIDE) ** 2) - ((y + 2) / GAP_HIGH) ** 2) * ragged,
        0,
        1,
    )
    upper = (1 - gap) * LOOM_THICK * (1 - 0.6 * cloud) * sides * above_solid * (1 - join)
    lower = (1 - 0.5 * cloud * (1 - join)) * behind_solid * join
    ends = np.clip((edge + MIST_END + 5 - y) / 6, 0, 1)
    return level + ((above * 12 - level) * upper + (behind * 12 - level) * lower) * ends


def sky_picture(numbers, shell, colours):
    level, turn = storm(numbers)
    level = looming(level, numbers, shell, colours)
    shade = np.clip(np.rint(level), 0, 14).astype(int)
    group = (turn * len(SKY_ROWS)).astype(int) % len(SKY_ROWS)
    return np.array(SKY_ROWS)[group] * 16 + 1 + shade


def sky_colours():
    """The sky's fifteen shades at every step of the light's rise."""
    rows = []
    for step in range(SKY_LEVELS):
        rise = (step / (SKY_LEVELS - 1) - 0.5) * SKY_RISE
        for shade in range(15):
            place = min(max(shade + rise * min(1, 0.25 + shade / 8), 0), 14)
            low = min(int(place), 13)
            rows.append(SKY_RAMP[low] + (SKY_RAMP[low + 1] - SKY_RAMP[low]) * (place - low))
    return words(rows)


def into_the_storm(numbers):
    """How far each pixel of the shell's top rows has come out of the storm: 0 where only the
    sky's own picture of the shell shows, `BLEND_ROWS` + 1 where the shell itself does, and
    between them the rows of colours that lie between the two. Lowest in the middle."""
    y, x = np.mgrid[0 : numbers["LAVOS_SHELL_ROWS"], 0:WIDTH]
    across = np.clip(np.abs(x + 0.5 - WIDTH / 2) / 100, 0, 1)
    drifts = clouds(WIDTH, len(y), 6, 4, 90)
    first = FADE_FIRST + (drifts - 0.5) * FADE_RAGGED - FADE_BEND * across**2
    return np.clip(np.ceil((y - first) / FADE_STEP), 0, BLEND_ROWS + 1).astype(int)


def shades_behind(colours):
    """The sky shade in which the storm shows each of the shell's colours."""
    lit = np.clip(colours @ LUMA / 24, 0, 1)
    return np.clip(np.rint((LOOM_DARK + LOOM_LIGHT * lit) * 12), 0, 14).astype(int)


def blended_edge(sky, whole, numbers):
    """The sky with the shell's top edge in it, in the rows of colours between the two."""
    top = (
        numbers["LAVOS_SHELL_FOOT_ROW"]
        - numbers["LAVOS_SHELL_ROWS"]
        - (numbers["LAVOS_SHELL_WATER_ROW"] - numbers["LAVOS_SKY_CELL_ROWS"] * 8)
    )
    high = len(sky) - top
    steps, ink = into_the_storm(numbers)[:high], whole[:high]
    blended = (steps > 0) & (steps <= BLEND_ROWS) & (ink > 0)
    result = sky.copy()
    result[top:] = np.where(blended, (BLEND_ROW - 1 + steps) * 16 + ink, result[top:])
    return result


def shadow_on_water(water, numbers):
    """The shell's shadow, from `SHADOW_BEHIND` rows behind its feet to the rows before them:
    the water of the resting camera's view, in darker copies of its colours that turn with it.
    It is as wide as the feet and deepest under the body; the few rows before them let more of
    the water through toward a rim that the ripples pull about. Its right half is mirrored."""
    rows, side = numbers["LAVOS_SHELL_SHADOW_ROWS"], numbers["LAVOS_WATER_SIDE"]
    horizon, texel = numbers["LAVOS_SHELL_HORIZON"], numbers["LAVOS_WATER_TEXEL"] / 256
    distance = numbers["LAVOS_SHELL_DISTANCE"]
    y, x = np.mgrid[-SHADOW_BEHIND:rows, 0 : WIDTH // 2] + 0.5
    depth = (numbers["LAVOS_SHELL_CENTRE"] - horizon) * distance
    depth = depth / (y + numbers["LAVOS_SHELL_FOOT_ROW"] - horizon)
    across = side / 2 + (x - WIDTH / 2) * depth / FOCAL * texel
    down = numbers["LAVOS_WATER_NEARER"] + (distance - depth) * texel
    seen = water[down.astype(int) % side, across.astype(int) % side]
    phase = ((seen & 15) - 1) * SHADOW_PHASES // WATER_STEPS

    waves = clouds(WIDTH, len(y), *SHADOW_WAVES)[:, : WIDTH // 2]
    wide = np.where(y < 0, SHADOW_WIDE_BEHIND, SHADOW_WIDE)
    away = np.hypot(((WIDTH / 2 - x) / wide) ** SHADOW_SQUARE, np.maximum(y, 0) / SHADOW_FRONT)
    # Before the body it swells into an even curve, past the innermost ring of the water.
    swell = np.hypot((WIDTH / 2 - x) / SHADOW_SWELL_WIDE, np.maximum(y, 0) / rows)
    away = np.where(y < 0, away, np.minimum(away, swell))
    level = np.floor((away + (waves - 0.5) * SHADOW_RAGGED) * SHADOW_LEVELS).astype(int)
    # Behind the feet it is all of the deepest, like the cells it shares with the shell.
    level = np.where((y < 0) & (away < 1), 0, level)
    ink = np.maximum(level, 0) * SHADOW_PHASES + phase + 1
    half = np.where(level < SHADOW_LEVELS, (seen >> 4) * 16 + ink, 0)
    return np.concatenate([half, half[:, ::-1]], 1)


def shadow_seen_under(picture, shadow):
    """The shell with its shadow in the gaps between its feet. A cell they share has the
    shell's colours, one of which is the shadow's."""
    gaps = np.zeros_like(picture)
    gaps[-SHADOW_BEHIND:] = shadow[:SHADOW_BEHIND]
    # Under the body the shadow goes on up to the shell itself, a few rows at most.
    top = len(picture) - SHADOW_BEHIND
    under = (picture[top - SHADOW_REACH : top] != 0).any(axis=0)
    for row in range(top - 1, top - SHADOW_REACH, -1):
        gaps[row] = np.where(under & (picture[row] == 0), gaps[row + 1], 0)
    return np.where((picture == 0) & (gaps > 0), SHADOW_INK, picture)


def hazed(entries):
    """The shell's entries with the storm's haze over its flanks: cells there take the rows
    that mix its colours with the sky's, the more the nearer to a side enemy's middle, so that
    the enemies stand out before it."""
    result = list(entries)
    for cell, entry in enumerate(entries):
        away = np.hypot(
            (abs(cell % 32 * 8 + 4 - WIDTH / 2) - HAZE_ACROSS) / HAZE_WIDE,
            (cell // 32 * 8 + 4 - HAZE_DOWN) / HAZE_HIGH,
        )
        steps = min(math.ceil((1 - away) * HAZE_STEPS * HAZE_CORE), HAZE_STEPS)
        if entry >> 12 == FRONT_ROW and steps > 0:
            result[cell] = entry & 0xFFF | (BLEND_ROW + BLEND_ROWS - steps) << 12
    return result


def front_map(bank, picture, shadow):
    """The shell's screen entries. A cell with nothing of the shell shows the shadow itself."""
    entries = hazed(text_map(bank, shadow_seen_under(picture, shadow), FRONT_ROW))
    whole = np.zeros_like(picture)
    whole[-SHADOW_BEHIND:] = shadow[:SHADOW_BEHIND]
    first = len(picture) - SHADOW_BEHIND
    under = shadow_map(bank, whole[first:])
    for cell, entry in enumerate(under):
        top, left = first + cell // 32 * 8, cell % 32 * 8
        if not picture[top : top + 8, left : left + 8].any():
            entries[first // 8 * 32 + cell] = entry
    return entries


def shadow_map(bank, picture):
    """The shadow's screen entries: each cell takes the row most of its water has."""
    entries = []
    for top in range(0, len(picture), 8):
        for left in range(0, WIDTH, 8):
            cell = picture[top : top + 8, left : left + 8]
            lit = np.count_nonzero(cell >> 4 == WATER_ROWS[1]) * 2 > np.count_nonzero(cell)
            entries += text_map(bank, cell, SHADOW_ROW + int(lit))
    return entries


def mist_picture():
    """The mist that passes before the spines: how much light it adds, 0 to `MIST_SHADES`, by
    pixel. Drifts pulled out along the wind and folded by a second noise, which thin out above
    the shell's edge. It repeats every half map, so half the tiles draw it."""
    half = WIDTH // 2
    y, x = np.mgrid[0:MIST_ROWS, 0:half]
    fold = clouds(half, MIST_ROWS, *MIST_FOLDS)
    body = clouds(half, MIST_ROWS * 2, *MIST_BODY)
    row = np.clip(y + (fold - 0.5) * MIST_LIFT, 0, MIST_ROWS * 2 - 1).astype(int)
    body = body[row, (x + (fold - 0.5) * MIST_PULL).astype(int) % half]
    for _ in range(MIST_SMOOTHINGS):
        body = (np.roll(body, 1, 1) + body * 2 + np.roll(body, -1, 1)) / 4
    ends = np.clip((MIST_ROWS - MIST_CLEAR_ROWS - y) / MIST_FADE_ROWS, 0, 1)
    thick = np.clip((body - MIST_THIN) / (MIST_FULL - MIST_THIN), 0, 1) * ends
    drawn = np.rint(thick * MIST_SHADES).astype(int)
    # The first cells are above the screen but for a line, and share the next ones' tiles.
    drawn[:8] = drawn[8:16]
    return np.tile(drawn, (1, 2))


def mist_colours():
    """The light each step of the mist adds to the sky."""
    steps = np.arange(1, MIST_SHADES + 1)[:, None] / MIST_SHADES
    return [0] + words(steps * MIST_LIGHT)


def hidden_cells(pictures, numbers):
    """The sky's cells the shell covers wherever the camera looks."""
    sideways, updown = numbers["LAVOS_SKY_SLACK"], 4
    top = numbers["LAVOS_SHELL_FOOT_ROW"] - numbers["LAVOS_SHELL_ROWS"]
    first = numbers["LAVOS_SHELL_WATER_ROW"] - numbers["LAVOS_SKY_CELL_ROWS"] * 8
    solid = (pictures[0] > 0) & (pictures[1] > 0)
    hidden = set()
    for row in range(numbers["LAVOS_SKY_CELL_ROWS"]):
        upper = first + row * 8 - top
        for column in range(WIDTH // 8):
            part = solid[
                max(upper - updown, 0) : upper + 8 + updown,
                max(column * 8 - sideways, 0) : column * 8 + 8 + sideways,
            ]
            if upper >= updown and part.all():
                hidden.add(row * (WIDTH // 8) + column)
    return hidden


def water_picture(numbers):
    side = numbers["LAVOS_WATER_SIDE"]
    y, x = np.mgrid[0:side, 0:side] - (side - 1) / 2
    radius, angle = np.hypot(x, y), np.arctan2(y, x)
    ragged = 2.2 * np.sin(angle * 14 + radius * 0.35) + 1.4 * np.sin(angle * 23 - radius * 0.2)
    phase = (radius + ragged * np.clip(radius / 40, 0, 1)) / RING
    column, row = np.mgrid[0:side, 0:side]
    light = np.clip(-np.cos(angle * 2), 0, 1) ** 0.8 + (BAYER[row % 4, column % 4] - 0.5) * 0.7
    return (
        np.where(light > 0.5, WATER_ROWS[1], WATER_ROWS[0]) * 16
        + 1
        + (phase % 1 * WATER_STEPS).astype(int)
    )


def water_colours():
    rows = []
    for low, span in WATER_SPAN:
        for step in range(WATER_STEPS):
            place = (
                low + span * (0.5 + 0.5 * math.cos(math.tau * (step + 0.5) / WATER_STEPS)) ** 1.5
            )
            shade = min(int(place), len(WATER_RAMP) - 2)
            rows.append(
                WATER_RAMP[shade] + (WATER_RAMP[shade + 1] - WATER_RAMP[shade]) * (place - shade)
            )
        rows.append(WATER_RAMP[0])
    return words(rows)


def stage_colours(shell):
    """Every colour the sky's picture uses, by number, in the middle of the light's rise."""
    colours = np.zeros((256, 3))
    for row in SKY_ROWS:
        colours[row * 16 + 1 : row * 16 + 16] = SKY_RAMP
    behind = SKY_RAMP[shades_behind(shell)]
    for step in range(BLEND_ROWS):
        part = (step + 1) / (BLEND_ROWS + 1)
        row = (BLEND_ROW + step) * 16
        colours[row : row + 16] = behind * (1 - part) + shell * part
    return colours


def build_shell(rom, numbers):
    front = layer_picture(opening.field_data(rom, SHELL_SCENE, True), 0)
    opened = front.copy()
    opened[MOUTH_TOP : MOUTH_TOP + MOUTH_HIGH, MOUTH_LEFT : MOUTH_LEFT + MOUTH_WIDE] = front[
        MOUTH_SOURCE : MOUTH_SOURCE + MOUTH_HIGH, MOUTH_SOURCE : MOUTH_SOURCE + MOUTH_WIDE
    ]
    colours = green_shades(
        source_palette(rom, rom[0x360003 + SHELL_SCENE * 14])[FRONT_ROW * 16 :][:16]
    )
    colours[SHADOW_INK] = SHADOW_TONE
    bank, maps, pictures = Bank(False, 512), [], []
    water = water_picture(numbers)
    shadow = shadow_on_water(water, numbers)
    for source in (front, opened):
        source = source[
            numbers["LAVOS_SHELL_FIELD_TOP"] : numbers["LAVOS_SHELL_FIELD_FOOT"], :WIDTH
        ]
        picture = set_back(
            source,
            colours,
            numbers["LAVOS_SHELL_SCALE"] / 256,
            numbers["LAVOS_SHELL_LEAN"],
            numbers["LAVOS_SHELL_ROWS"],
            0,
            SHELL_FLESH_COLOURS,
        )
        picture[picture == SHADOW_INK] = SHADOW_INK_IS
        whole = picture.copy()
        picture[into_the_storm(numbers) <= BLEND_ROWS] = 0
        pictures.append(picture)
        maps.append(front_map(bank, picture, shadow))
    mist = mist_picture()
    before = shadow_map(bank, shadow[SHADOW_BEHIND:])
    maps = [shown + before for shown in maps]
    mist_map = text_map(bank, mist, MIST_ROW)
    sky = blended_edge(sky_picture(numbers, whole, colours), whole, numbers)
    sky_bank, water_bank = Bank(True, 256), Bank(True, 256, blank=False)
    hidden = hidden_cells(pictures, numbers)
    seen = {cell: tile for cell, tile in enumerate(tiles_of(sky, True)) if cell not in hidden}
    # Only cloud is joined: a joined cell of the shell would break its lines.
    shelled = {cell for cell, tile in seen.items() if max(tile) >= BLEND_ROW * 16}
    clouded = {cell: tile for cell, tile in seen.items() if cell not in shelled}
    room = 256 - (len(bank.tiles) + 1) // 2 - len({seen[cell] for cell in shelled})
    clouded, _ = join_alike(clouded, stage_colours(colours), room)
    seen |= clouded
    sky_map = [
        sky_bank.store(seen[cell]) if cell in seen else 0
        for cell in range(sky.size // WIDE_TILE_BYTES)
    ]
    water_map = [water_bank.store(tile) for tile in tiles_of(water, True)]
    return dict(
        front=bank,
        maps=maps,
        mist=mist,
        mist_colours=mist_colours(),
        shadow=shadow,
        mist_map=mist_map,
        pictures=pictures,
        colours=words(colours),
        sky=sky,
        sky_bank=sky_bank,
        sky_map=sky_map,
        water=water,
        water_bank=water_bank,
        water_map=water_map,
        sky_colours=sky_colours(),
        shades_behind=[0] + shades_behind(colours)[1:].tolist(),
        water_colours=water_colours(),
    )


# ------------------------------------------------------- the inner body --
SHADE_ROW = 3  # a palette row neither map uses: the floor in shadow. Rows 6 and 7 are
# the body's, which flashes leave alone (CD:0B1E)
PIT_MIDDLE_X, PIT_MIDDLE_Y = 128, 142  # the disc's middle in the room's back layer
PIT_FLATNESS = 75 / 58  # its breadth over its depth there
PIT_RADIUS, PIT_EDGE = 80, 92  # floor units: the disc, and the dark ring past it
PIT_SHADE, PIT_EDGE_SHADE, PIT_SHADOW = (
    0.55,
    0.3,
    0.5,
)  # brightness past the disc, at its edge, and in the body's shadow
PIPE_PHASES = 12  # pictures of the pipes in one sway
PIPE_FIRST = 58  # source pixels from the middle where the pipes part from the body
PIPE_CELLS = 8  # the picture's outer columns of cells, which the pipes move in
WALL_LEFT, WALL_TOP = 0, 16  # the pixel of the back layer at the wall picture's corner


def swaying(ink, colours, phase):
    """The body with its pipes at one moment: they sway in a wave that runs along them, and a
    pulse of light runs down them into the body. The body itself holds still."""
    high, wide = ink.shape
    picture = np.zeros_like(ink)
    turn = phase / PIPE_PHASES
    rows = np.arange(high)
    for x in range(wide):
        away = abs(x + 0.5 - wide / 2)
        reach = min(max((away - 62) / 58, 0), 1) ** 1.2
        upper = round(3.2 * reach * math.sin(math.tau * (turn + away / 170) + 2.2))
        lower = round(4.2 * reach * math.sin(math.tau * (turn + away / 150)))
        split = 62 if away > 92 else 58
        shift = np.where(rows < split, upper, lower) if away > 70 else np.full(high, lower)
        source = rows - shift
        column = np.where((source >= 0) & (source < high), ink[np.clip(source, 0, high - 1), x], 0)
        glow = max(0, 1 - abs((away / 64 + turn) % 1 - 0.5) / 0.16) if away > PIPE_FIRST else 0
        if glow > 0.05:
            rgb = colours[column]
            lit = rgb + np.array([8.5, 10.7, 4.9]) * glow * np.clip(
                rgb.max(-1, keepdims=True) / 14.6, 0, 1
            )
            column = np.where(column > 0, 1 + nearest(lit, colours[1:]), 0)
        picture[:, x] = column
    return picture


def reduced(ink, colours, scale, first_row, rows):
    """A picture a map wide of the layer reduced evenly about its middle column."""
    rgb, solid = colours[ink].astype(float), ink > 0
    picture = np.zeros((rows, WIDTH), int)
    for y in range(rows):
        top, bottom = (y + first_row) / scale, (y + first_row + 1) / scale
        for x in range(WIDTH // 2):
            left, right = (ink.shape[1] / 2 + (column - WIDTH / 2) / scale for column in (x, x + 1))
            colour, covered = average(rgb, solid, top, bottom, left, right)
            if covered >= 0.5:
                picture[y, x] = 1 + int(nearest(colour, colours[1:]))
    picture[:, WIDTH // 2 :] = picture[:, : WIDTH // 2][:, ::-1]
    return picture


def body_tiles(pictures, limit):
    """The body's tiles, its map, and the tiles of every picture of the pipes. The right half
    is the left half's tiles mirrored; the cells the pipes move in have tiles of their own,
    one after another, which each picture replaces together."""
    half = WIDTH // 16
    rows = pictures[0].shape[0] // 8
    cells = [tiles_of(picture, False) for picture in pictures]
    bank = Bank(False, limit)
    entries, moving = [0] * (rows * half * 2), []
    for row in range(rows):
        for column in range(half):
            places = [cell[row * half * 2 + column] for cell in cells]
            if column < PIPE_CELLS and len(set(places)) > 1:
                moving.append((row, column, places))
                continue
            entry = bank.store(places[0])
            entries[row * half * 2 + column] = entry
    first = len(bank.tiles)
    for number, (row, column, _) in enumerate(moving):
        entries[row * half * 2 + column] = first + number
    for row in range(rows):
        for column in range(half):
            entry = entries[row * half * 2 + column]
            if entry:
                entries[row * half * 2 + column] = entry | FRONT_ROW << 12
                entries[row * half * 2 + half * 2 - 1 - column] = entry | FRONT_ROW << 12 | 0x400
    phases = [b"".join(places[phase] for _, _, places in moving) for phase in range(len(pictures))]
    return bank, entries, first, phases


def few_colours(rgb, count):
    """At most `count` colours for a list of pixels: the two closest join until they are."""
    colours, weights = np.unique(np.rint(rgb).astype(int), axis=0, return_counts=True)
    colours, weights = [c.astype(float) for c in colours], weights.astype(float).tolist()
    while len(colours) > count:
        table = np.array(colours)
        distance = ((table[:, None] - table[None]) ** 2 * LUMA).sum(-1) * np.minimum.outer(
            weights, weights
        )
        distance[np.tril_indices(len(colours))] = np.inf
        a, b = np.unravel_index(distance.argmin(), distance.shape)
        total = weights[a] + weights[b]
        colours[a] = (colours[a] * weights[a] + colours[b] * weights[b]) / total
        weights[a] = total
        del colours[b], weights[b]
    return np.rint(np.array(colours))


def pit_floor(cave, colours, numbers):
    """The pit's floor from straight above, `(texture side)` a side: its disc in the room's own
    colours, and past the disc and in the body's shadow the same art in the shade."""
    side = WIDTH
    unit = 256 / numbers["LAVOS_INNER_TEXEL"]
    y, x = np.mgrid[0:side, 0:side]
    across, behind = (x + 0.5 - side / 2) * unit, (side / 2 - y - 0.5) * unit
    radius = np.hypot(across, behind)
    column = np.clip(np.rint(PIT_MIDDLE_X + across), 0, cave.shape[1] - 1).astype(int)
    row = np.clip(np.rint(PIT_MIDDLE_Y - behind / PIT_FLATNESS), 0, cave.shape[0] - 1).astype(int)
    art = cave[row, column]
    shade = np.where(radius < PIT_RADIUS, 1, np.where(radius < PIT_EDGE, PIT_EDGE_SHADE, PIT_SHADE))
    under = (across / 47) ** 2 + ((behind + 18) / 24) ** 2 < 1
    shade = np.where(under & (radius < PIT_RADIUS), PIT_SHADOW, shade)
    dark = shade < 1
    wanted = colours[art] * shade[..., None]
    return art, dark, wanted


def seen_floor(numbers, solid):
    """Cells of the floor's texture that a camera of the stage can show past the body."""
    distance, centre, horizon = (
        numbers["LAVOS_INNER_" + name] for name in ("DISTANCE", "CENTRE", "HORIZON")
    )
    texel, slack = numbers["LAVOS_INNER_TEXEL"] / 256, 3
    seen = set()
    for near in (0, numbers["LAVOS_NEARER"]):
        for pan in (-numbers["LAVOS_PAN"], 0, numbers["LAVOS_PAN"]):
            for yaw in (-numbers["LAVOS_TURN"], 0, numbers["LAVOS_TURN"]):
                k = (centre - horizon) * (distance - near)
                for y in range(numbers["LAVOS_INNER_FLOOR_ROW"], 161):
                    z = k / (y - horizon)
                    x = np.arange(-slack, 240 + slack, 2)
                    shown = np.array(
                        [not (y < solid.shape[0] and solid[y, min(max(c + 8, 0), 255)]) for c in x]
                    )
                    across, nearer = pan + (x[shown] - 120) * z / 280, distance - near - z
                    u = WIDTH / 2 + (across + nearer * yaw / 256) * texel
                    v = WIDTH / 2 + (nearer - across * yaw / 256) * texel
                    inside = (u >= 0) & (u < WIDTH) & (v >= 0) & (v < WIDTH)
                    seen.update(
                        zip(
                            (u[inside] // 8).astype(int).tolist(),
                            (v[inside] // 8).astype(int).tolist(),
                        )
                    )
    return seen


def join_alike(cells, colours, limit):
    """Cells of a picture (pixels of the whole palette) with the most alike made equal, until
    at most `limit` are left. Dark rock joins first: its cells barely differ on the screen."""
    order = sorted(cells)
    places = {}
    for key in order:
        places.setdefault(cells[key], []).append(key)
    tiles = list(places)
    pixels = np.array([colours[np.frombuffer(tile, np.uint8)] for tile in tiles])
    count = np.array([len(places[tile]) for tile in tiles], float)
    flat = (pixels * np.sqrt(LUMA)).reshape(len(tiles), -1)
    squares = (flat**2).sum(-1)
    distance = squares[:, None] + squares[None] - 2 * flat @ flat.T
    cost = distance * np.minimum.outer(count, count)
    cost[np.tril_indices(len(tiles))] = np.inf
    joined = {}
    left, worst = len(tiles), 0
    while left > limit:
        a, b = np.unravel_index(cost.argmin(), cost.shape)
        worst = max(worst, float(distance[a, b]) / 64)
        keep, drop = (a, b) if count[a] >= count[b] else (b, a)
        joined[drop] = keep
        count[keep] += count[drop]
        cost[drop, :] = cost[:, drop] = np.inf
        for other in range(len(tiles)):
            if other != keep and other not in joined:
                low, high = min(other, keep), max(other, keep)
                cost[low, high] = distance[low, high] * min(count[other], count[keep])
        left -= 1

    def final(index):
        while index in joined:
            index = joined[index]
        return index

    result = {}
    for index, tile in enumerate(tiles):
        for key in places[tile]:
            result[key] = tiles[final(index)]
    return result, worst


def wall_cells(cave, numbers, solid):
    """The pit's wall upright behind the body: the cells some camera shows."""
    rows = numbers["LAVOS_INNER_FLOOR_ROW"] // 8
    sideways, updown = numbers["LAVOS_SKY_SLACK"], 4
    cells = {}
    for row in range(rows):
        for column in range(WIDTH // 8):
            part = solid[
                max(row * 8 - updown, 0) : row * 8 + 8 + updown,
                max(column * 8 - sideways, 0) : column * 8 + 8 + sideways,
            ]
            if not part.all():
                y, x = WALL_TOP + row * 8, WALL_LEFT + column * 8
                cells[row, column] = bytes(cave[y : y + 8, x : x + 8].ravel().tolist())
    return cells


def build_inner(rom, numbers):
    field = opening.field_data(rom, INNER_SCENE, True)
    cgram = channels(source_palette(rom, rom[0x360003 + INNER_SCENE * 14])).astype(float)
    front_colours = cgram[FRONT_ROW * 16 :]
    body = layer_picture(field, 0)[: numbers["LAVOS_INNER_FIELD_ROWS"], :WIDTH] & 15
    body = np.pad(body, ((0, 0), (16, 16)), mode="edge")
    rows, above = numbers["LAVOS_INNER_ROWS"], numbers["LAVOS_INNER_ROWS_ABOVE"]
    pictures = [
        reduced(
            swaying(body, front_colours, phase),
            front_colours,
            numbers["LAVOS_INNER_SCALE"] / 256,
            -numbers["LAVOS_INNER_TOP_ROW"] - above,
            rows,
        )
        for phase in range(PIPE_PHASES)
    ]
    bank, entries, first, phases = body_tiles(pictures, 256)
    solid = np.zeros((160, WIDTH), bool)
    solid[: rows - above] = np.all([picture[above:] > 0 for picture in pictures], 0)

    cave = layer_picture(field, 1)[:232, :WIDTH]
    art, dark, wanted = pit_floor(cave, cgram, numbers)
    seen = seen_floor(numbers, solid)
    shown = np.zeros(dark.shape, bool)
    for column, row in seen:
        shown[row * 8 : row * 8 + 8, column * 8 : column * 8 + 8] = True
    shades = few_colours(wanted[dark & shown], 15)
    cgram[SHADE_ROW * 16 + 1 : SHADE_ROW * 16 + 1 + len(shades)] = shades
    floor = np.where(dark, SHADE_ROW * 16 + 1 + nearest(wanted, shades), art)
    cells = {
        (row, column): bytes(
            floor[row * 8 : row * 8 + 8, column * 8 : column * 8 + 8].ravel().tolist()
        )
        for column, row in seen
    }
    floor_cells, floor_error = join_alike(cells, cgram, 255)
    body_cells = (first + len(phases[0]) // TILE_BYTES + 1) // 2
    wall, wall_error = join_alike(wall_cells(cave, numbers, solid), cgram, 256 - body_cells)
    return dict(
        pictures=pictures,
        front=bank,
        map=entries,
        first_moving=first,
        phases=phases,
        floor=floor_cells,
        wall=wall,
        colours=words(cgram),
        shades=words(cgram[SHADE_ROW * 16 : SHADE_ROW * 16 + 16]),
        errors=(floor_error, wall_error),
    )


# ----------------------------------------------------------- the eras --
ERA_COUNT, ERA_PACKETS, ERA_TILES, ERA_FIRST_TILE = 5, 4, 512, 256
ERA_PARTS, ERA_PART_BYTES = 4, 128 * 32  # CT_LAVOS_ERA_PARTS, CT_LAVOS_ERA_PART_TILES
ERA_IDS, ERA_POINTERS = 0x11ECDB, 0x362220  # D1:ECDB, F6:2220
VORTEX_LEVELS, VORTEX_COLOURS = 0x11E9EF, 0x10FBE2  # D1:E9EF, D0:FBE2
ERA_MAP_POINTERS, ERA_COLOURS = 0x10E000, 0x10FA00  # D0:E000, D0:FA00
ERA_ROWS = (2, 3, 4)
ERA_HIGH = 160
ZEAL, CASTLE, RUINS, FAIR, FOREST = range(ERA_COUNT)
# What stands in each picture, back to front: the source rectangle (left, top, right, bottom)
# and the screen column of its middle and row of its foot. The pieces keep their own size.
ERA_PIECES = {
    ZEAL: [
        ((26, 28, 72, 100), 40, 66),
        ((186, 28, 230, 100), 200, 66),
        ((88, 34, 170, 148), 120, 101),
        ((44, 130, 86, 198), 72, 104),
        ((172, 130, 214, 198), 168, 104),
    ],
    CASTLE: [
        ((0, 0, 80, 160), 38, 96),
        ((176, 0, 256, 160), 202, 96),
        ((76, 72, 180, 166), 120, 90),
    ],
    RUINS: [((0, 0, 256, 76), 120, 72), ((0, 76, 52, 172), 26, 100), ((62, 74, 100, 132), 82, 92)],
    FAIR: [
        ((52, 28, 92, 92), 60, 66),
        ((166, 74, 220, 110), 184, 54),
        ((86, 44, 172, 140), 120, 99),
        ((20, 140, 92, 220), 36, 100),
        ((184, 172, 250, 244), 206, 100),
    ],
    FOREST: [
        ((0, 0, 256, 128), 120, 84),
        ((40, 120, 140, 176), 54, 104),
        ((140, 120, 256, 200), 192, 104),
    ],
}
# What lies on the ground lies on the floor: source middle, source pixels a floor unit across
# and into the picture, the floor units past the middle, and the source rectangle.
ERA_GROUND = {
    CASTLE: ((128, 216), (0.62, 0.56), 0, (80, 174, 177, 256)),
    RUINS: ((150, 172), (0.72, 0.62), 0, (52, 72, 256, 224)),
    FOREST: ((128, 224), (0.9, 0.5), 0, (0, 180, 256, 256)),
}


def era_picture(rom, era):
    """One picture as the original's layer shows it: colours of rows 2 to 4."""

    def pointer(at):
        return int.from_bytes(rom[at : at + 3], "little") & 0x3FFFFF

    tiles = b"".join(
        bytes(
            opening.maps.lz_decompress(rom, pointer(ERA_POINTERS + 3 * rom[ERA_IDS + 4 * era + k]))
        )
        for k in range(ERA_PACKETS)
    )
    screen = np.frombuffer(
        bytes(opening.maps.lz_decompress(rom, pointer(ERA_MAP_POINTERS + 3 * era)))[:2048], "<u2"
    )
    picture = np.zeros((256, 256), int)
    for cell, entry in enumerate(screen.tolist()):
        at = ((entry & 1023) - ERA_FIRST_TILE) * TILE_BYTES
        if at < 0 or at >= len(tiles):
            continue
        planes = np.frombuffer(tiles[at : at + TILE_BYTES], np.uint8)
        bits = np.unpackbits(planes).reshape(32, 8)
        tile = bits[0:16:2] + bits[1:16:2] * 2 + bits[16:32:2] * 4 + bits[17:32:2] * 8
        tile = tile[:: -1 if entry & 0x8000 else 1, :: -1 if entry & 0x4000 else 1].astype(int)
        y, x = cell // 32 * 8, cell % 32 * 8
        picture[y : y + 8, x : x + 8] = np.where(tile, (entry >> 10 & 7) * 16 + tile, 0)
    colours = np.frombuffer(
        rom[ERA_COLOURS + 96 * era : ERA_COLOURS + 96 * era + 96], "<u2"
    ).tolist()
    return picture, colours


def era_scene(picture, colours, era, numbers):
    """The picture's pieces standing on the last room's floor, a map wide."""
    cgram = np.zeros((128, 3))
    cgram[ERA_ROWS[0] * 16 : ERA_ROWS[0] * 16 + 48] = channels(colours)
    seen = (cgram[picture].max(-1) > 1) & (picture > 0)  # black adds nothing to the vortex
    source = np.where(seen, picture, 0)
    scene = np.zeros((ERA_HIGH, WIDTH), int)
    if era in ERA_GROUND:
        middle, spread, past, (left, top, right, bottom) = ERA_GROUND[era]
        distance, centre, horizon = (
            numbers["LAVOS_CORE_" + name] for name in ("DISTANCE", "CENTRE", "HORIZON")
        )
        for y in range(horizon + 36, ERA_HIGH):
            z = (centre - horizon) * distance / (y - horizon)
            column = np.floor(
                middle[0] + (np.arange(WIDTH) + 0.5 - WIDTH / 2) * z / 280 * spread[0]
            ).astype(int)
            row = math.floor(middle[1] - (z - distance + past) * spread[1])
            inside = (column >= left) & (column < right) & (top <= row < bottom)
            scene[y] = np.where(inside, source[min(max(row, 0), 255), np.clip(column, 0, 255)], 0)
    if era in (RUINS, FOREST):
        # The ground goes on under the windows, in the same tiles turned over.
        filled = np.flatnonzero((scene > 0).mean(1) > 0.4)
        end = (int(filled.max()) + 1) // 8 * 8
        scene[end:] = scene[2 * end - ERA_HIGH : end][::-1]
    for (left, top, right, bottom), across, foot in ERA_PIECES[era]:
        piece = source[top:bottom, left:right]
        ys, xs = np.nonzero(piece)
        piece = piece[ys.min() : ys.max() + 1, xs.min() : xs.max() + 1]
        y, x = foot - piece.shape[0], WIDTH // 2 - 120 + across - piece.shape[1] // 2
        above, before = max(-y, 0), max(-x, 0)
        piece = piece[above:, before : before + WIDTH - max(x, 0)]
        y, x = max(y, 0), max(x, 0)
        place = scene[y : y + piece.shape[0], x : x + piece.shape[1]]
        scene[y : y + piece.shape[0], x : x + piece.shape[1]] = np.where(piece, piece, place)
    return scene, cgram


def one_row_a_tile(scene, cgram):
    """Every 8x8 cell in the colours of a single palette row, the one that changes it least."""
    result = scene.copy()
    for y in range(0, scene.shape[0], 8):
        for x in range(0, WIDTH, 8):
            cell = scene[y : y + 8, x : x + 8]
            used = set((cell[cell > 0] >> 4).tolist())
            if len(used) < 2:
                continue
            wanted, best = cgram[cell], None
            for row in used:
                inks = 1 + nearest(wanted, cgram[row * 16 + 1 : row * 16 + 16])
                error = (((cgram[row * 16 + inks] - wanted) ** 2 * LUMA).sum(-1) * (cell > 0)).sum()
                if best is None or error < best[0]:
                    best = error, np.where(cell > 0, row * 16 + inks, 0)
            result[y : y + 8, x : x + 8] = best[1]
    return result


def build_eras(rom, numbers):
    eras = []
    for era in range(ERA_COUNT):
        picture, colours = era_picture(rom, era)
        scene, cgram = era_scene(picture, colours, era, numbers)
        scene = one_row_a_tile(scene, cgram)
        bank, entries = Bank(False, ERA_TILES), []
        for cell, tile in enumerate(tiles_of(scene, False)):
            y, x = cell // 32 * 8, cell % 32 * 8
            row = int(scene[y : y + 8, x : x + 8].max()) >> 4
            entry = bank.store_flipped(tile)
            entries.append(entry | row << 12 if entry else 0)
        eras.append(dict(scene=scene, cgram=cgram, bank=bank, map=entries, colours=colours))
    return eras


# ----------------------------------------------------------- the output --
MAP_SIDE = 32
SKY_MAP_ROW = 8  # the first map row of a picture upright behind the front layer


def block_with_front(front, moving, wide_tiles):
    """A 16 KiB character block: the front layer's 4bpp tiles, and after them the 8bpp tiles
    of the picture behind it. Returns the block and the first 8bpp tile's number."""
    data = front.data() + moving
    first = (len(data) + WIDE_TILE_BYTES - 1) // WIDE_TILE_BYTES
    if first + len(wide_tiles) > 256:
        raise ValueError(f"{first + len(wide_tiles)} tiles share a block of 256")
    return data.ljust(first * WIDE_TILE_BYTES, b"\0") + b"".join(wide_tiles), first


def upright_map(cells, rows, first):
    """An affine map with the upright picture in its rows from SKY_MAP_ROW, its first and last
    rows repeated past them. A cell no camera shows takes the nearest one of its row."""
    screen = []
    for row in range(MAP_SIDE):
        source = min(max(row - SKY_MAP_ROW, 0), rows - 1)
        known = [column for column in range(MAP_SIDE) if (source, column) in cells]
        screen += [
            first + cells[source, min(known, key=lambda other, column=column: abs(other - column))]
            for column in range(MAP_SIDE)
        ]
    return bytes(screen)


def numbered(cells):
    """Distinct tiles in their cells' order, and each cell's number."""
    tiles, places, numbers = [], {}, {}
    for key in sorted(cells):
        if cells[key] not in places:
            places[cells[key]] = len(tiles)
            tiles.append(cells[key])
        numbers[key] = places[cells[key]]
    return tiles, numbers


def floor_map(cells, first):
    """The floor's map; past the cells a camera shows, the nearest one of the row."""
    screen = [0] * (MAP_SIDE * MAP_SIDE)
    for row in range(MAP_SIDE):
        known = [column for column in range(MAP_SIDE) if (row, column) in cells]
        for column in range(MAP_SIDE) if known else ():
            near = min(known, key=lambda other, column=column: abs(other - column))
            screen[row * MAP_SIDE + column] = first + cells[row, near]
    return bytes(screen)


def shell_arrays(shell, numbers):
    wide = MAP_SIDE
    cells = {
        (cell // wide, cell % wide): tile for cell, tile in enumerate(shell["sky_map"]) if tile
    }
    block, first = block_with_front(shell["front"], b"", shell["sky_bank"].tiles[1:])
    return dict(
        shell_block=packet(block),
        shell_floor=packet(shell["water_bank"].data()),
        shell_back_map=upright_map(cells, numbers["LAVOS_SKY_CELL_ROWS"], first - 1),
        shell_floor_map=bytes(shell["water_map"]),
        shell_map=shell["maps"][0],
        shell_opened_map=shell["maps"][1],
        shell_mist_map=shell["mist_map"],
        shell_mist_colours=shell["mist_colours"],
        shell_colours=shell["colours"],
        shell_sky_colours=shell["sky_colours"],
        shell_shades_behind=shell["shades_behind"],
        shell_water_colours=shell["water_colours"],
    )


def inner_arrays(inner, numbers):
    wall_tiles, wall = numbered(inner["wall"])
    floor_tiles, floor = numbered(inner["floor"])
    block, first = block_with_front(inner["front"], inner["phases"][0], wall_tiles)
    return dict(
        inner_block=packet(block),
        inner_floor=packet(b"\0" * WIDE_TILE_BYTES + b"".join(floor_tiles)),
        inner_back_map=upright_map(wall, numbers["LAVOS_INNER_FLOOR_ROW"] // 8, first),
        inner_floor_map=floor_map(floor, 1),
        inner_map=inner["map"],
        inner_shade_colours=inner["shades"],
        inner_pipes=b"".join(inner["phases"]),
    )


def era_arrays(eras):
    arrays = {}
    for number, era in enumerate(eras):
        tiles = era["bank"].data()
        for part in range(0, len(tiles), ERA_PART_BYTES):
            arrays[f"era{number}_tiles{part // ERA_PART_BYTES}"] = packet(
                tiles[part : part + ERA_PART_BYTES]
            )
        arrays[f"era{number}_map"] = packet(np.array(era["map"], "<u2").tobytes())
        arrays[f"era{number}_colours"] = era["colours"]
    return arrays


def vortex_colours(rom):
    """The vortex's fourteen shades for each level of the core's HP."""
    levels = []
    for level in range(9):
        at = VORTEX_COLOURS + int.from_bytes(
            rom[VORTEX_LEVELS + level * 2 : VORTEX_LEVELS + level * 2 + 2], "little"
        )
        levels.append(np.frombuffer(rom[at : at + 28], "<u2").tolist())
    return levels


def write(arrays, vortex, inner, path):
    lines = [
        "/* The stages of the fight in 1999 A.D., drawn from its rooms (tools/lavos_stage_assets.py). */",
        '#include "lavos_stage_assets.h"',
    ]
    for name, data in arrays.items():
        kind = "uint16_t"
        if isinstance(data, bytes):
            kind = "uint32_t"
            data = data.ljust((len(data) + 3) & ~3, b"\0")
            data = np.frombuffer(data, "<u4").tolist()
        scope = "static const" if name.startswith("era") else "const"
        lines.append(
            f"{scope} {kind} ct_lavos_{name}[{len(data)}] = {{{','.join(map(str, data))}}};"
        )
    lines.append(
        "const uint16_t ct_lavos_vortex_colours[CT_LAVOS_VORTEX_LEVELS][CT_LAVOS_VORTEX_SHADES] = {"
    )
    lines += [f"    {{{', '.join(map(str, shades))}}}," for shades in vortex]
    lines.append("};")
    lines.append("const CtLavosEra ct_lavos_eras[CT_LAVOS_ERAS] = {")
    for era in range(ERA_COUNT):
        parts = [f"ct_lavos_era{era}_tiles{part}" for part in range(ERA_PARTS)]
        parts = ", ".join(part if part[len("ct_lavos_") :] in arrays else "0" for part in parts)
        lines.append(f"    {{{{{parts}}}, ct_lavos_era{era}_map, ct_lavos_era{era}_colours}},")
    words_a_phase = len(inner["phases"][0]) // 4
    lines += [
        "};",
        f"const uint16_t ct_lavos_pipes_first_tile = {inner['first_moving']};",
        f"const uint16_t ct_lavos_pipes_words = {words_a_phase};",
    ]
    path.write_text("\n".join(lines) + "\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, help="the .sfc dump, found by its hash if left out")
    parser.add_argument("--out", type=Path, default=ROOT / "build/generated/lavos_stage_assets.c")
    args = parser.parse_args()
    rom, numbers = read_rom(args.rom), constants("src/battle/lavos_stage.h", "LAVOS_")
    shell, inner, eras = (
        build_shell(rom, numbers),
        build_inner(rom, numbers),
        build_eras(rom, numbers),
    )
    arrays = shell_arrays(shell, numbers) | inner_arrays(inner, numbers) | era_arrays(eras)
    write(arrays, vortex_colours(rom), inner, args.out)
    size = sum(len(data) if isinstance(data, bytes) else len(data) * 2 for data in arrays.values())
    print(
        f"{size} bytes; joined cells differ by {inner['errors'][0]:.2f} (floor) and {inner['errors'][1]:.2f} (wall)"
    )


if __name__ == "__main__":
    main()
