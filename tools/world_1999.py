"""The completed 1999 A.D. overworld.

The ROM's 1999 A.D. grid (C6:FF20 packet 2) was abandoned part-way: it holds
Truce, northern Zenan and the western half of the middle landmass, flat grass
everywhere else, an unfinished property table and no entrances. The DS
release ships the same grid beside a finished overview of the whole world
(menu/bg/minimap_W-1999). data/world-1999.json completes the grid to that
overview from the block numbers of the ROM's own 1999 A.D. tileset, adds the few
tiles of its road bridges and piers, and places the domes. This module turns
it into the packets the world extractors read, so 1999 A.D. goes through the
same loader and renderer as every era.
See docs/world-1999.md.
"""

from __future__ import annotations

import functools
import json

import extract_opening_assets as opening
from extract_assets import ROOT

ERA = 7
PRESENT_ERA = 0  # 1000 A.D., whose walkability its terrain shares
DATA_PATH = ROOT / "data/world-1999.json"
GRID_W, GRID_H = 96, 64
LAYER = GRID_W * GRID_H
BLOCKS = 256
KEEP = ".."  # a cell that keeps the ROM's own block

# Nibbles of a block's two property bytes, in reading order.
OPEN, WALL, SEA, DOOR = 0, 1, 2, 4
ROADS = {
    13,
    14,
    15,
    29,
    30,
    31,
    45,
    46,
    47,
    62,
    63,
    120,
    121,
    122,
    123,
    124,
    125,
    158,
    159,
    160,
}  # the machine domes' road, three pixels right
ROM_TILES = 896  # 8x8 tiles of the era's seven graphics packets

# Each dome's footprint in blocks, and the block of its door. The door is the
# lower half of that block; the party enters from the block below it. The small
# domes are drawn half a block right of their footprint and the cities three
# pixels right of the ROM's picture, which centres their doors on the road.
DOMES = {
    "city": dict(size=(5, 4), door=(2, 3)),
    "small": dict(size=(2, 2), door=(1, 1)),
    "works": dict(size=(4, 2), door=(1, 1)),
}

ENTRANCE_ARMED = 0x80
ENTRANCE_ROOM = 0x2000  # destination bit no ROM record uses: a visit room
FIRST_NAME = 112  # the ROM's own location names end here


def load():
    return json.loads(DATA_PATH.read_text(encoding="utf-8"))


def completed_grids(rom_grids, data):
    """Both layers with the ROM's cells kept wherever the data says so."""
    grids = bytearray(rom_grids)
    for layer, key in enumerate(("cover", "ground")):
        rows = data[key]
        if len(rows) != GRID_H:
            raise ValueError(f"1999 A.D. {key} layer must have {GRID_H} rows")
        for y, row in enumerate(rows):
            if len(row) != GRID_W * 2:
                raise ValueError(f"1999 A.D. {key} row {y} must have {GRID_W} cells")
            for x in range(GRID_W):
                cell = row[x * 2 : x * 2 + 2]
                if cell != KEEP:
                    grids[layer * LAYER + y * GRID_W + x] = int(cell, 16)
    return grids


def bridge_tiles(data):
    """The drawn 8x8 tiles, one palette index a pixel: posts, pylons and pier ends."""
    return [
        bytes(int(pixel, 16) for row in tile.split() for pixel in row) for tile in data["chips"]
    ]


def add_cover_blocks(defs, data):
    """The bridge blocks, under cover numbers the era leaves unused."""
    for block, words in data["cover_blocks"].items():
        at = int(block) * 8
        defs[at : at + 8] = b"".join(int(word, 16).to_bytes(2, "little") for word in words.split())


def nibbles(blocks, block):
    first, second = blocks[block * 2], blocks[block * 2 + 1]
    # Entrance flags belong to the other era's doors.
    return tuple(
        WALL if value == DOOR else value
        for value in (first >> 4, first & 15, second >> 4, second & 15)
    )


def terrain_properties(rom, defs):
    """Walkability of each ground block.

    Most of the era's own property table was never filled in. Its ground
    blocks are 1000 A.D.'s, so each takes that era's nibbles; a block drawn
    exactly like an earlier one is a duplicate and shares its nibbles.
    """
    selectors = opening.world_descriptor(rom, PRESENT_ERA)
    present = opening.packet(rom, 0x6FF80, selectors[18])
    first_like = {}
    table = []
    for block in range(BLOCKS):
        words = bytes(defs[2048 + block * 8 : 2056 + block * 8])
        first_like.setdefault(words, block)
        table.append(nibbles(present, first_like[words]))
    return table


def tree_blocks(data, grids, table):
    """{(x, y): nibbles} of the trees that stand on ground marked open.

    Each is [left, top, width, height] in 8-pixel cells, of whole blocks. A door's
    mark keeps the Epoch from landing there (C2:4533 tests three bits) and lets the
    party walk (two bits), so a save made on a tree is never walled in.
    """

    def marked(x, y):
        values = table[grids[LAYER + y * GRID_W + x]]
        return tuple(value or DOOR for value in values)

    return {
        (x // 2, y // 2): marked(x // 2, y // 2)
        for left, top, width, height in data["trees"]
        for y in range(top, top + height, 2)
        for x in range(left, left + width, 2)
    }


def dome_cells(place):
    """{(x, y): nibbles} that a dome puts on the ground below it."""
    shape = DOMES[place["dome"]]
    left, top = place["at"]
    width, height = shape["size"]
    cells = {}
    for row in range(height):
        for column in range(width):
            corner = column in (0, width - 1) and width > 2
            if row == 0:
                cells[left + column, top] = (
                    (OPEN, OPEN, OPEN, OPEN) if corner else (OPEN, OPEN, WALL, WALL)
                )
            else:
                cells[left + column, top + row] = (WALL,) * 4
    door_x, door_y = left + shape["door"][0], top + shape["door"][1]
    cells[door_x, door_y + 1] = (OPEN,) * 4
    cells[door_x, door_y] = (WALL, WALL, DOOR, DOOR)
    return cells


def door_foot(place):
    """Where the lead's feet stand at the door, in 8-pixel cells."""
    shape = DOMES[place["dome"]]
    x, y = place["at"][0] + shape["door"][0], place["at"][1] + shape["door"][1] + 1
    return x * 2 + 1, y * 2


def door_step(place):
    """The block of the lead's feet at the door, which the entrance record covers."""
    x, y = door_foot(place)
    return x // 2, y // 2


def entrance_record(place, name_index):
    """A C6:FFC0 entrance: cell, name and destination; the room table of
    src/field/visit_rooms.h holds the arrival tile."""
    x, y = door_step(place)
    destination = place["room"] | ENTRANCE_ROOM
    return bytes((x | ENTRANCE_ARMED, y, name_index, destination & 255, destination >> 8, 0, 0))


@functools.lru_cache(maxsize=1)
def build(rom):
    """The era's grid, block definitions, property table and entrances."""
    data = load()
    selectors = opening.world_descriptor(rom, ERA)
    defs = bytearray(opening.packet(rom, 0x6FF00, selectors[16]))
    add_cover_blocks(defs, data)
    grids = completed_grids(opening.packet(rom, 0x6FF20, selectors[17]), data)
    table = terrain_properties(rom, defs)
    wanted = tree_blocks(data, grids, table)
    for cell in range(LAYER):
        if grids[cell] in ROADS and any(value & 3 for value in table[grids[LAYER + cell]]):
            wanted[cell % GRID_W, cell // GRID_W] = (OPEN,) * 4
    for place in data["places"]:
        wanted.update(dome_cells(place))
    # The engine looks walkability up by ground block, so a cell that needs
    # its own takes a copy of its block under a number the map leaves unused.
    used = set(grids[LAYER:])
    free = [block for block in range(1, BLOCKS) if block not in used]
    copies = {}
    for (x, y), value in sorted(wanted.items()):
        cell = LAYER + y * GRID_W + x
        block = grids[cell]
        if table[block] == value:
            continue
        if (block, value) not in copies:
            if not free:
                raise ValueError("1999 A.D. has no ground block numbers left")
            copy = free.pop()
            defs[2048 + copy * 8 : 2056 + copy * 8] = defs[2048 + block * 8 : 2056 + block * 8]
            table[copy] = value
            copies[block, value] = copy
        grids[cell] = copies[block, value]
    blocks = bytes(v for a, b, c, d in table for v in (a << 4 | b, c << 4 | d))
    return dict(
        grids=bytes(grids),
        defs=bytes(defs),
        property_blocks=blocks,
        extra_tiles=bridge_tiles(data),
        spare_blocks=len(free),
    )


def place_names():
    """Names of the 1999 A.D. locations, in entrance order."""
    return [place["name"] for place in load()["places"]]


def entrance_records():
    """The entrances as ROM records."""
    return b"".join(
        entrance_record(place, FIRST_NAME + index) for index, place in enumerate(load()["places"])
    )
