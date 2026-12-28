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
BLOCKED = WALL | SEA
HIGH_PRIORITY, TILE_NUMBER = 0x2000, 0x3FF  # of a tile map word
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


def mark_trees(data, grids, table, closed):
    """Add to `closed` the trees that stand on ground marked open.

    Each is [left, top, width, height] in 8-pixel cells, of whole blocks. A door's
    mark keeps the Epoch from landing there (C2:4533 tests three bits) and lets the
    party walk (two bits) where the tree leaves it in view.
    """
    for left, top, width, height in data["trees"]:
        for y in range(top // 2, (top + height) // 2):
            for x in range(left // 2, (left + width) // 2):
                ground = closed.get((x, y), table[grids[LAYER + y * GRID_W + x]])
                closed[x, y] = tuple(value or DOOR for value in ground)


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


def tile_pixels(rom, data):
    """The era's 8x8 tiles, the added ones after the ROM's."""
    tiles = []
    for index in opening.world_descriptor(rom, ERA)[:7]:
        if not index & 0x80:
            packed = opening.packet(rom, 0x6FE20, index)
            tiles += [bytes(tile) for tile in opening.maps.decode_tiles(packed, 4)]
    return tiles + [bytes(tile) for tile in bridge_tiles(data)]


class Blocks:
    """The era's 16x16 blocks as pictures."""

    def __init__(self, defs, tiles):
        self.defs, self.tiles = defs, tiles
        self.pictures = {}

    def tile(self, word):
        """A tile map word's 64 pixels: zero where clear, else palette and colour."""
        pixels = (
            self.tiles[word & TILE_NUMBER] if word & TILE_NUMBER < len(self.tiles) else bytes(64)
        )
        rows = [pixels[at : at + 8] for at in range(0, 64, 8)]
        if word & 0x4000:
            rows = [row[::-1] for row in rows]
        if word & 0x8000:
            rows.reverse()
        palette = word >> 6 & 0x70
        return [value and palette | value for row in rows for value in row]

    def words(self, layer, block):
        at = (layer * BLOCKS + block) * 8
        return bytes(self.defs[at : at + 8])

    def front(self, cover):
        """A cover block's four tiles as rows of pixels that hide the party, or None."""
        words = self.words(0, cover)
        tiles = [int.from_bytes(words[at : at + 2], "little") for at in range(0, 8, 2)]
        return [
            [pixels[at : at + 8] for at in range(0, 64, 8)]
            if word & HIGH_PRIORITY and any(pixels := self.tile(word))
            else None
            for word in tiles
        ]

    def corners(self, cover):
        """A cover block's four tiles as rows of pixels."""
        pixels = self.picture(0, cover)
        return [
            [pixels[at : at + 8] for at in range(corner * 64, corner * 64 + 64, 8)]
            for corner in range(4)
        ]

    def fills(self, cover):
        """Which of a cover block's four tiles are at least half drawn."""
        return [sum(map(bool, sum(rows, []))) >= 32 for rows in self.corners(cover)]

    def shown(self, cover):
        """The corners of the ground that a cover block leaves in view."""
        pixels = self.picture(0, cover)
        return {corner for corner in range(4) if not all(pixels[corner * 64 :][:64])}

    def picture(self, layer, block):
        words = self.words(layer, block)
        if words not in self.pictures:
            self.pictures[words] = [
                pixel
                for corner in range(0, 8, 2)
                for pixel in self.tile(int.from_bytes(words[corner : corner + 2], "little"))
            ]
        return self.pictures[words]

    def seen(self, cover, ground):
        """What shows of a ground block below a cover block."""
        over, under = self.picture(0, cover), self.picture(1, ground)
        return bytes(0 if above else below for above, below in zip(over, under))


class HiddenGround:
    """Where the mountains and trees of the cover hide the party or lie under its feet.

    The party walks on the corners of 8-pixel cells, and the two cells above a
    corner must both be open (world_probe in src/world/world.c). On foot a member's
    picture is about 10 pixels wide and stands 14 above that corner.
    """

    LEFT, RIGHT, ABOVE, BELOW = 5, 5, 14, 2
    FEET = 8  # rows above the corner that the feet and legs take

    def __init__(self, grids, blocks, data):
        fronts = {cover: blocks.front(cover) for cover in set(grids[:LAYER])}
        self.tiles = {
            (cell % GRID_W * 2 + corner % 2, cell // GRID_W * 2 + corner // 2): rows
            for cell in range(LAYER)
            for corner, rows in enumerate(fronts[grids[cell]])
            if rows
        }
        built = ROADS | {int(block) for block in data["cover_blocks"]}
        domes = {cell for place in data["places"] for cell in dome_cells(place)}
        self.drawn = {
            (cell % GRID_W * 2 + corner % 2, cell // GRID_W * 2 + corner // 2): rows
            for cell in range(LAYER)
            if grids[cell] not in built and (cell % GRID_W, cell // GRID_W) not in domes
            for corner, rows in enumerate(blocks.corners(grids[cell]))
        }

    def share(self, tiles, x, y, above, below):
        """How much of the rows around a cell's corner the tiles fill."""
        filled = total = 0
        for row in range(y * 8 - above, y * 8 + below):
            for column in range(x * 8 - self.LEFT, x * 8 + self.RIGHT):
                tile = tiles.get((column // 8, row // 8))
                filled += bool(tile and tile[row % 8][column % 8])
                total += 1
        return filled / total

    def covers(self, x, y):
        """Whether at least half of a member standing at a cell's corner is hidden, or
        its feet are mostly on trees or a mountain that are drawn behind it."""
        return (
            self.share(self.tiles, x, y, self.ABOVE, self.BELOW) >= 0.5
            or self.share(self.drawn, x, y, self.FEET, 0) > 0.6
        )


def close_hidden_ground(grids, table, blocks, wanted, data):
    """{(x, y): nibbles} that keep the party from walking inside mountains and forests.

    Domes and roads keep the ground that `wanted` gives them.
    """
    hidden = HiddenGround(grids, blocks, data)
    closed = {}
    ground = {}
    for cell in range(LAYER):
        at = cell % GRID_W, cell // GRID_W
        for corner, value in enumerate(wanted.get(at, table[grids[LAYER + cell]])):
            ground[at[0] * 2 + corner % 2, at[1] * 2 + corner // 2] = value
    for y in range(1, GRID_H * 2):
        for x in range(1, GRID_W * 2):
            above = (x - 1, y - 1), (x, y - 1)
            if any(ground[cell] & BLOCKED for cell in above) or not hidden.covers(x, y):
                continue
            under_cover = [
                cell
                for cell in above
                if any(map(any, hidden.drawn.get(cell, ())))
                and (cell[0] // 2, cell[1] // 2) not in wanted
            ]
            if not under_cover:
                continue
            # A cell's wall also closes the corner on its other side.
            wall = max(
                under_cover,
                key=lambda cell: hidden.covers(cell[0], y) + hidden.covers(cell[0] + 1, y),
            )
            ground[wall] = WALL
            left, top = wall[0] // 2 * 2, wall[1] // 2 * 2
            closed[left // 2, top // 2] = tuple(
                ground[left + column, top + row] for row in (0, 1) for column in (0, 1)
            )
    return closed


def share_ground(grids, table, blocks):
    """Use one number for ground blocks that look and act alike, which frees the others."""
    first = {}
    for cell in range(LAYER, 2 * LAYER):
        block = grids[cell]
        grids[cell] = first.setdefault((blocks.words(1, block), table[block]), block)


def serves(ground, value, spare):
    """Whether a block's nibbles do for a cell, which may close its `spare` corners too."""
    if not any(spare):
        return ground == value
    return all(
        bool(have & BLOCKED) == bool(want & BLOCKED)
        and have & DOOR == want & DOOR
        or (extra and have & BLOCKED and want == OPEN)
        for have, want, extra in zip(ground, value, spare)
    )


class GroundCopy:
    """A ground block under a number the map leaves unused, settled as cells take it.

    A corner that no cell shows yet has no picture, and an open corner that every cell
    so far covers with trees or a mountain may still close.
    """

    def __init__(self, number, value, spare):
        self.number = number
        self.words = [None] * 4
        self.value = list(value)
        self.loose = list(spare)

    def takes(self, blocks, cover, words, value, spare):
        """Whether the copy does for a cell; settles what the cell needs if so."""
        shown = blocks.shown(cover)
        above = blocks.corners(cover)
        for corner in range(4):
            mine, wanted = self.value[corner], value[corner]
            closes = self.loose[corner] and mine == OPEN and wanted == WALL
            if not closes and not serves((mine,), (wanted,), (spare[corner],)):
                return False
            if corner not in shown or self.words[corner] is None:
                continue
            hidden = sum(above[corner], [])
            pictures = zip(hidden, blocks.tile(self.words[corner]), blocks.tile(words[corner]))
            if any(not over and one != other for over, one, other in pictures):
                return False
        for corner in range(4):
            if self.value[corner] == OPEN and value[corner] == WALL:
                self.value[corner] = WALL
            self.loose[corner] = self.loose[corner] and spare[corner]
            if corner in shown and self.words[corner] is None:
                self.words[corner] = words[corner]
        return True


def assign_ground(grids, table, blocks, wanted, closed):
    """Give the cells of `wanted` and `closed` ground blocks with their nibbles.

    The engine looks walkability up by ground block. A cell takes a block with its
    nibbles that shows the same below its cover, else a copy of its own block, which
    cells share where their covers allow it. Below a mountain or a forest a block may
    close more of what they cover. Returns the numbers left.
    """
    used = sorted(set(grids[LAYER:]))
    requests = []
    for (x, y), value in sorted(wanted.items()) + sorted(closed.items()):
        cell = LAYER + y * GRID_W + x
        cover, block = grids[cell - LAYER], grids[cell]
        if table[block] == value:
            continue
        spare = blocks.fills(cover) if (x, y) in closed else (False,) * 4
        seen = blocks.seen(cover, block)
        alike = (
            other
            for other in used
            if serves(table[other], value, spare) and blocks.seen(cover, other) == seen
        )
        match = next(alike, None)
        if match is None:
            requests.append((cell, cover, block, value, spare))
        else:
            grids[cell] = match
    # The cells that show most of their ground come first: the others can follow them.
    requests.sort(key=lambda request: -len(blocks.shown(request[1])))
    free = [block for block in range(1, BLOCKS) if block not in used]
    copies = []
    for cell, cover, block, value, spare in requests:
        packed = blocks.words(1, block)
        words = [int.from_bytes(packed[at : at + 2], "little") for at in range(0, 8, 2)]
        copy = next((c for c in copies if c.takes(blocks, cover, words, value, spare)), None)
        if copy is None:
            if not free:
                raise ValueError("1999 A.D. has no ground block numbers left")
            copy = GroundCopy(free.pop(), value, spare)
            copy.takes(blocks, cover, words, value, spare)
            copies.append(copy)
        grids[cell] = copy.number
    for copy in copies:
        at = (BLOCKS + copy.number) * 8
        packed = b"".join((word or 0).to_bytes(2, "little") for word in copy.words)
        blocks.defs[at : at + 8] = packed
        table[copy.number] = tuple(copy.value)
    return free


@functools.lru_cache(maxsize=1)
def build(rom):
    """The era's grid, block definitions, property table and entrances."""
    data = load()
    selectors = opening.world_descriptor(rom, ERA)
    defs = bytearray(opening.packet(rom, 0x6FF00, selectors[16]))
    add_cover_blocks(defs, data)
    grids = completed_grids(opening.packet(rom, 0x6FF20, selectors[17]), data)
    table = terrain_properties(rom, defs)
    blocks = Blocks(defs, tile_pixels(rom, data))
    share_ground(grids, table, blocks)
    wanted = {}
    for cell in range(LAYER):
        if grids[cell] in ROADS and any(value & BLOCKED for value in table[grids[LAYER + cell]]):
            wanted[cell % GRID_W, cell // GRID_W] = (OPEN,) * 4
    for place in data["places"]:
        wanted.update(dome_cells(place))
    closed = close_hidden_ground(grids, table, blocks, wanted, data)
    mark_trees(data, grids, table, closed)
    free = assign_ground(grids, table, blocks, wanted, closed)
    properties = bytes(v for a, b, c, d in table for v in (a << 4 | b, c << 4 | d))
    return dict(
        grids=bytes(grids),
        defs=bytes(defs),
        property_blocks=properties,
        extra_tiles=bridge_tiles(data),
        spare_blocks=len(free),
    )


def place_names():
    """Names of the 1999 A.D. rooms, starting with the overworld entrances."""
    return [
        room["place"]
        for room in json.loads((ROOT / "data/rooms-1999.json").read_text(encoding="utf-8"))["rooms"]
    ]


def entrance_records():
    """The entrances as ROM records."""
    return b"".join(
        entrance_record(place, FIRST_NAME + index) for index, place in enumerate(load()["places"])
    )
