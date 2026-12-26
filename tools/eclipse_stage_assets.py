"""Draw the Dream Devourer's stage (scene 592, src/battle/battle_stage.c).

The arena's front layer, the shell, is laid back in perspective about its feet; the row
where its source map ends lies above the screen. The floor is a whirlpool in the teal of
the arena's rays. The floor and the sky are original to the stage. Only finished tiles,
maps and colours reach the cartridge.
"""

import argparse
import math
from pathlib import Path
import re

from dream_room import extract
from extract_nds_assets import ROOT

SHELL_BANK, SKY_BANK = 7, 4  # palette rows: the shell's, and one the arena leaves unused
SCREEN_CELLS = 32 * 32
SWIRL_BANKS = (3, 5, 6)  # the flat arena's floor rows, by distance from the middle
FOOT = 160  # source row under the shell's claws
SOURCE_TOP = 16  # the first row the source map draws
HALF = 120  # screen columns to a side of the shell's middle
SKY_COLUMNS = 10  # cells before the sky repeats
SKY_PLAIN_ROWS, SKY_PLAIN_COLUMNS = 2, 4  # its lowest rows, which repeat sooner
MAP_CELLS = 256  # an affine map's cell is one byte

# BGR555 components: ten shades from the horizon up, then star halo, rose, pale and white.
SKY = [
    (0, 0, 0),
    (1, 3, 6),
    (1, 4, 8),
    (2, 4, 9),
    (3, 4, 11),
    (5, 4, 12),
    (7, 4, 13),
    (9, 5, 14),
    (12, 6, 15),
    (15, 8, 17),
    (19, 11, 19),
    (8, 11, 21),
    (22, 9, 18),
    (23, 23, 29),
    (31, 31, 31),
    (0, 0, 0),
]
SHADES, HALO, ROSE, PALE, WHITE = 10, 11, 12, 13, 14
# Density of the mist at the corners of the sky's cells, from the top row down.
MIST = [
    [3, 6, 9, 6, 3, 1, 0, 2, 5, 8, 6, 2],
    [5, 9, 7, 3, 1, 0, 2, 5, 7, 5, 3, 2],
    [2, 4, 3, 1, 0, 2, 6, 9, 6, 2, 0, 1],
    [0, 1, 0, 1, 3, 6, 7, 4, 1, 0, 1, 1],
    [1, 0, 0, 2, 4, 3, 1, 0, 0, 1, 2, 2],
    [0] * 12,
    [0] * 12,
    [0] * 12,
]
STAR_SHAPES = {
    "white": [(0, 0, WHITE), (1, 0, HALO), (-1, 0, HALO), (0, 1, HALO), (0, -1, HALO)],
    "rose": [(0, 0, ROSE), (1, 0, 8), (-1, 0, 8), (0, 1, 8), (0, -1, 8)],
    "faint": [(0, 0, HALO)],
    "galaxy": [
        (0, 0, WHITE),
        (1, 0, PALE),
        (-1, 0, PALE),
        (2, -1, ROSE),
        (-2, 1, ROSE),
        (1, -1, HALO),
        (-1, 1, HALO),
        (3, -1, 8),
        (-3, 1, 8),
    ],
}
STARS = [
    (6, 6, "white"),
    (31, 4, "faint"),
    (45, 11, "white"),
    (70, 3, "rose"),
    (88, 9, "white"),
    (17, 17, "faint"),
    (27, 21, "galaxy"),
    (59, 20, "faint"),
    (79, 24, "white"),
    (3, 27, "rose"),
    (41, 29, "faint"),
    (66, 33, "galaxy"),
    (12, 35, "white"),
    (92, 33, "faint"),
    (52, 37, "rose"),
    (34, 38, "faint"),
    (81, 38, "faint"),
    (22, 6, "faint"),
]
PLAIN_STARS = [(9, 44, "faint"), (25, 50, "faint")]
# The teal of the arena's rays, dark to light, and the stretch of it each swirl row spans.
TEALS = [(0, 4, 5), (1, 7, 8), (2, 10, 10), (5, 13, 13), (8, 17, 16), (11, 21, 20), (17, 27, 25)]
SWIRL_SPAN = [(1.2, 6), (0.8, 4.9), (0.2, 3.6)]
SWIRL_STEPS = 14  # colours of a row that turn; the last one stands still
SWIRL_STILL = [(0, 3, 4), (12, 22, 21), (12, 22, 21)]  # the hole under the shell, and the rim
SWIRL_ARMS, SWIRL_SPACING = 2, 54  # arms of the spiral, and floor units between two crests
SWIRL_HOLE, SWIRL_RIM = 26, 5  # floor units
SWIRL_BOUNDS, SWIRL_BLEND = (112, 206), 44  # where one row's colours give way to the next's


def constants(header, prefix="STAGE_"):
    """The numbers a tool shares with the stage's C code, from its header."""
    text = (ROOT / header).read_text()
    names = rf"\b({prefix}\w+)\s*=\s*(-?\d+)\b"
    return {name: int(value) for name, value in re.findall(names, text)}
    text = (ROOT / header).read_text()
    return {
        name: int(value) for name, value in re.findall(rf"\b({prefix}\w+)\s*=\s*(-?\d+)\b", text)
    }


def pixels(room, layer):
    """A layer as (palette row, colour) by row."""
    rows = [[(0, 0)] * 256 for _ in range(256)]
    for y in range(256):
        for x in range(256):
            entry = room["maps"][layer][(y >> 3) * 32 + (x >> 3)]
            px, py = x & 7 ^ (7 if entry & 0x400 else 0), y & 7 ^ (7 if entry & 0x800 else 0)
            ink = room["tiles"][entry & 1023][py * 4 + (px >> 1)] >> ((px & 1) * 4) & 15
            rows[y][x] = (entry >> 12, ink)
    return rows


class Shell:
    """The shell, by source column and by rows above its feet."""

    def __init__(self, room):
        source = pixels(room, 0)
        self.rgb = [
            [(colour >> shift) & 31 for shift in (0, 5, 10)]
            for colour in room["colors"][SHELL_BANK * 16 : SHELL_BANK * 16 + 16]
        ]
        self.rows = [[0] * 256 for _ in range(FOOT - SOURCE_TOP)]
        for y in range(SOURCE_TOP, FOOT):
            for x in range(256):
                row, ink = source[y][x]
                if ink and row != SHELL_BANK:
                    raise ValueError("The shell uses another palette row")
                self.rows[FOOT - 1 - y][x] = ink

    def nearest(self, colour):
        weights = (0.3, 0.59, 0.11)
        return min(
            range(1, 16),
            key=lambda ink: sum(
                weight * (a - b) ** 2
                for weight, a, b in zip(weights, self.rgb[ink], colour, strict=True)
            ),
        )


def lay_back(shell, lean):
    """The shell's picture, top row first: a row `up` source rows above the feet lies as far
    into the floor as it is high, so it shows at up * lean / (lean + up) and as much smaller."""
    height = len(shell.rows) * lean // (lean + len(shell.rows))
    picture = [[0] * (HALF * 2) for _ in range(height)]
    for y in range(height):
        low, high = (r * lean / (lean - r) for r in (y, y + 1))
        scale = lean / (lean + (low + high) / 2)
        for x in range(HALF):
            first, last = (128 + (column - HALF) / scale for column in (x, x + 1))
            total, covered, colour = 0, 0, [0, 0, 0]
            for up in range(int(low), min(math.ceil(high), len(shell.rows))):
                tall = min(high, up + 1) - max(low, up)
                for column in range(math.floor(first), math.ceil(last)):
                    area = tall * (min(last, column + 1) - max(first, column))
                    ink = shell.rows[up][column] if 0 <= column < 256 else 0
                    total += area
                    if ink:
                        covered += area
                        colour = [a + area * b for a, b in zip(colour, shell.rgb[ink], strict=True)]
            if covered * 2 >= total:
                ink = shell.nearest([part / covered for part in colour])
                picture[height - 1 - y][x] = picture[height - 1 - y][HALF * 2 - 1 - x] = ink
    return picture


def shell_tiles(picture):
    """4bpp tiles and 32-cell map rows; the right half is the left half's tiles flipped."""
    blank = bytes(32)
    tiles, cells = [blank], {blank: 0}
    rows = (len(picture) + 7) // 8
    screen = [0] * (rows * 32)
    for row in range(rows):
        for column in range(HALF // 8):
            tile = bytearray()
            for y in range(row * 8, row * 8 + 8):
                line = picture[y] if y < len(picture) else [0] * (HALF * 2)
                inks = line[column * 8 : column * 8 + 8]
                tile += bytes(inks[k] | inks[k + 1] << 4 for k in range(0, 8, 2))
            tile = bytes(tile)
            if tile not in cells:
                cells[tile] = len(tiles)
                tiles.append(tile)
            entry = cells[tile] | (SHELL_BANK << 12 if any(tile) else 0)
            screen[row * 32 + 1 + column] = entry
            screen[row * 32 + 30 - column] = entry | 0x400
    return tiles, screen


def floor_pixel(numbers, u, v):
    """The disc: an even spiral about the rays' centre, and outside the rim the sky's lowest
    shade. A colour is a step of the spiral's turn, so turning the colours turns the water."""
    scale = 256 / numbers["STAGE_ECLIPSE_TEXEL"]
    across = (u + 0.5 - numbers["STAGE_RAYS_X"]) * scale
    behind = (numbers["STAGE_RAYS_Y"] - v - 0.5) * scale  # floor units past the room's centre
    bend = numbers["STAGE_ECLIPSE_BEND"]
    inside = bend - math.hypot(across, behind - numbers["STAGE_ECLIPSE_RIM"] + bend)
    if inside < 0:
        return SKY_BANK << 4 | 1
    if inside < SWIRL_RIM:
        return SWIRL_BANKS[2] << 4 | 15
    behind -= numbers["STAGE_RAYS_DEPTH"]
    radius = math.hypot(across, behind)
    if radius < SWIRL_HOLE:
        return SWIRL_BANKS[0] << 4 | 15
    row = sum(radius + (noise(u, v) - 0.5) * SWIRL_BLEND > bound for bound in SWIRL_BOUNDS)
    turn = radius / SWIRL_SPACING + SWIRL_ARMS * math.atan2(behind, across) / math.tau
    return SWIRL_BANKS[row] << 4 | 1 + int(turn % 1 * SWIRL_STEPS)


def swirl_colours():
    """Each swirl row's colours: a crest and a trough in SWIRL_STEPS, then the still one."""
    rows = []
    for (low, high), still in zip(SWIRL_SPAN, SWIRL_STILL, strict=True):
        for step in range(SWIRL_STEPS):
            crest = (0.5 + 0.5 * math.cos(math.tau * (step + 0.5) / SWIRL_STEPS)) ** 1.25
            level = low + (high - low) * crest
            index = min(int(level), len(TEALS) - 2)
            rows.append(
                tuple(
                    round(a + (b - a) * (level - index))
                    for a, b in zip(TEALS[index], TEALS[index + 1], strict=True)
                )
            )
        rows.append(still)
    return rows


def noise(x, y):
    value = (x * 37 + y * 101 + x * y * 13) & 255
    return ((value ^ value >> 3) * 29 & 63) / 64


def sky_picture(rows):
    """Mist over a climb of shades, dithered, with its stars; columns wrap."""
    width, height = SKY_COLUMNS * 8, rows * 8
    plain_top, plain_width = height - SKY_PLAIN_ROWS * 8, SKY_PLAIN_COLUMNS * 8
    picture = [[0] * width for _ in range(height)]
    for y in range(height):
        for x in range(width):
            column, row, fx, fy = x >> 3, y >> 3, (x & 7) / 8, (y & 7) / 8
            corners = [
                [MIST[r][c % SKY_COLUMNS] for c in (column, column + 1)] for r in (row, row + 1)
            ]
            top, bottom = (a + (b - a) * fx for a, b in corners)
            grain = noise(x % plain_width if y >= plain_top else x, y)
            level = (height - 1 - y) * 0.075 + (top + (bottom - top) * fy) * 0.62 + grain * 0.9
            picture[y][x] = 1 + min(int(level), SHADES - 1)
    for x, y, kind in STARS:
        for dx, dy, ink in STAR_SHAPES[kind]:
            picture[(y + dy) % height][(x + dx) % width] = ink
    for x, y, kind in PLAIN_STARS:
        for start in range(0, width, plain_width):
            picture[y][(x + start) % width] = STAR_SHAPES[kind][0][2]
    return picture


def seen_cells(numbers, picture):
    """Texture cells a camera of the stage can show past the shell (src/battle/battle_stage.c)."""
    horizon, centre, wide = (
        numbers["STAGE_ECLIPSE_" + name] for name in ("HORIZON", "CENTRE", "DISTANCE")
    )
    near, pan_most, turn = (numbers["STAGE_ECLIPSE_" + name] for name in ("NEARER", "PAN", "TURN"))
    rim, foot = numbers["STAGE_ECLIPSE_RIM"], numbers["STAGE_ECLIPSE_FOOT"]
    texel, slack = numbers["STAGE_ECLIPSE_TEXEL"] / 256, 2
    solid = [
        [all(line[max(x - slack, 0) : x + slack + 1]) for x in range(HALF * 2)] for line in picture
    ]
    seen = set()
    for distance in {wide, (wide + near) // 2, near}:
        k = (centre - horizon) * distance
        for pan in (0, pan_most / 2, pan_most):
            for yaw in range(-turn, turn + 1, 5):
                bottom, shift = horizon + k // (distance + foot), pan * 1.2 - yaw * 0.3
                for y in range(horizon + k // (distance + rim), 160 + slack):
                    z = k / (y - horizon)
                    line = (
                        solid[y - bottom + len(picture)]
                        if 0 <= y - bottom + len(picture) < len(picture)
                        else None
                    )
                    for x in range(-slack, 240 + slack, 3):
                        column = round(x + shift)
                        if line and 0 <= column < len(line) and line[column]:
                            continue
                        across, nearer = pan + (x - 120) * z / 280, distance - z
                        u = numbers["STAGE_RAYS_X"] + (across + nearer * yaw / 256) * texel
                        v = numbers["STAGE_RAYS_Y"] + (nearer - across * yaw / 256) * texel
                        column, row = int(u) >> 3, int(v) >> 3
                        seen.update(((column, row), (31 - column, row)))
    return seen


def floor_tiles(numbers, picture):
    """8bpp cells and the affine map of the floor and, below it in the map, the sky."""
    first, sky_rows = numbers["STAGE_SKY_FIRST"], numbers["STAGE_SKY_ROWS"]
    sky = sky_picture(sky_rows)
    seen = seen_cells(numbers, picture)
    tiles, cells = [bytes(64)], {bytes(64): 0}
    screen = [0] * 1024

    def store(tile):
        if tile not in cells:
            cells[tile] = len(tiles)
            tiles.append(tile)
        return cells[tile]

    for row in range(first):
        columns = [column for column in range(32) if (column, row) in seen]
        for column in columns:
            screen[row * 32 + column] = store(
                bytes(
                    floor_pixel(numbers, column * 8 + x, row * 8 + y)
                    for y in range(8)
                    for x in range(8)
                )
            )
        for column in range(32):
            # A cell no camera needs repeats its row's nearest, so a hard shake finds no hole.
            if columns and column not in columns:
                near = min(columns, key=lambda other: abs(other - column))
                screen[row * 32 + column] = screen[row * 32 + near]
    for row in range(32 - first):
        source = min(row, sky_rows - 1)
        for column in range(32):
            left = column % SKY_COLUMNS * 8
            screen[(first + row) * 32 + column] = store(
                bytes(
                    SKY_BANK << 4 | sky[source * 8 + y][left + x]
                    for y in range(8)
                    for x in range(8)
                )
            )
    for row in range(first - 1, -1, -1):
        if not any((column, row) in seen for column in range(32)):
            screen[row * 32 : row * 32 + 32] = screen[first * 32 : first * 32 + 32]
    if len(tiles) > MAP_CELLS:
        raise ValueError(f"The floor and sky need {len(tiles)} cells of {MAP_CELLS}")
    return tiles, screen


def build(room=None):
    room = room or extract()
    numbers = constants("src/battle/battle_stage.h")
    picture = lay_back(Shell(room), numbers["STAGE_SHELL_LEAN"])
    if len(picture) != numbers["STAGE_SHELL_ROWS"]:
        raise ValueError(
            f"The shell is {len(picture)} rows high; src/battle/battle_stage.h has another height"
        )
    shell, shell_map = shell_tiles(picture)
    # A whole screen: the rows past the picture are blank.
    shell_map = list(shell_map) + [0] * (SCREEN_CELLS - len(shell_map))
    floor, floor_map = floor_tiles(numbers, picture)

    def packed(colours):
        return [red | green << 5 | blue << 10 for red, green, blue in colours]

    return dict(
        numbers=numbers,
        picture=picture,
        shell=shell,
        shell_map=shell_map,
        floor=floor,
        floor_map=floor_map,
        sky=packed(SKY),
        swirl=packed(swirl_colours()),
    )


def write(stage, path):
    def words(tiles):
        data = b"".join(tiles)
        return [int.from_bytes(data[k : k + 4], "little") for k in range(0, len(data), 4)]

    pairs = stage["floor_map"]
    arrays = [
        ("uint32_t", "ct_eclipse_shell_tiles", words(stage["shell"])),
        ("uint16_t", "ct_eclipse_shell_map", stage["shell_map"]),
        ("uint32_t", "ct_eclipse_floor_tiles", words(stage["floor"])),
        (
            "uint16_t",
            "ct_eclipse_floor_map",
            [pairs[k] | pairs[k + 1] << 8 for k in range(0, 1024, 2)],
        ),
        ("uint16_t", "ct_eclipse_sky_colours", stage["sky"]),
        ("uint16_t", "ct_eclipse_swirl_colours", stage["swirl"]),
    ]
    lines = [
        "/* The Dream Devourer's stage, drawn from the DS arena. */",
        '#include "eclipse_stage_assets.h"',
    ]
    lines += [
        f"const {kind} {name}[]={{{','.join(map(str, data))}}};" for kind, name, data in arrays
    ]
    lines += [
        f"const uint16_t ct_eclipse_shell_tile_count={len(stage['shell'])};",
        f"const uint16_t ct_eclipse_shell_map_cells={len(stage['shell_map'])};",
        f"const uint16_t ct_eclipse_floor_tile_count={len(stage['floor'])};",
    ]
    path.write_text("\n".join(lines) + "\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=ROOT / "build/generated/eclipse_stage_assets.c")
    args = parser.parse_args()
    stage = build()
    write(stage, args.out)
    print(
        f"shell {len(stage['shell'])} tiles, {len(stage['picture'])} rows; floor and sky {len(stage['floor'])} cells"
    )


if __name__ == "__main__":
    main()
