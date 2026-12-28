"""The shared map of the small domes of 1999 A.D.

The ROM has no small dome interior. data/dome-interiors.json lays eight rooms
out on one 64x64 map: the outer wall, back wall and floor are cells of the
large domes' own map, and the furniture is cut from the ROM's houses. This
module redraws the chosen cells as one tileset, palette and map packet and
adds them to a copy of the ROM image under a location, map, tileset and
palette number that the ROM leaves empty. The scene, event and animation
extractors then read the map like any other. See docs/world-1999.md.
"""

from __future__ import annotations

import functools
import json
from collections import Counter
from dataclasses import dataclass, field

import field_maps
import maps
from extract_assets import ROOT, bgr555

DATA_PATH = ROOT / "data/dome-interiors.json"

# Numbers no location of the ROM uses, and runs of zeros in its bank DB.
SCENE, MAP, TILESET, PALETTE = 463, 31, 62, 90
CHIP_PACKETS = tuple(range(204, 210))
FREE_SPACE = ((0x1B7FF2, 0x1BC000), (0x1BC001, 0x1C0000))

SIZE, CELL = 64, 16
SCREEN_X, SCREEN_Y = 24, 48  # the lit picture of a wall screen, from the piece's corner
# A lift's cover: its shaft and the three rows of floor below, drawn before the party
# that rides it down. The covers lie side by side in the corner that no room's picture
# reaches.
COVER_WIDTH, COVER_HEIGHT, COVER_LEFT, COVER_TOP = 3, 4, 47, 60
ROWS, ROW_COLOURS = 7, 15
CHIPS_PER_PACKET = 128
SHELL = 0x8000  # marks a colour of the dome itself, apart from the furniture's
BACK, FRONT = 1, 0  # the SNES's BG2 and BG1
SOLID = 1
DISPLAY_GLASS = 4 | 6 << 5 | 5 << 10
MIRRORED_SLOPES = {3: 2, 5: 4}
NOTHING = (None, False)  # a tile that shows nothing
FAR = 1 << 20
FIT_ROUNDS = 12
LZ_LEAST, LZ_MOST, LZ_WINDOW, LZ_TRIES = 3, 18, 0xFFF, 64
SCREENS_BG12_OBJ = 0x0B
WHOLE_MAP_CAMERA = 0x80


@dataclass
class Source:
    """One ROM location's decoded map, read cell by cell."""

    map: field_maps.FieldMap
    colours: list
    props: tuple

    def tiles(self, layer, x, y):
        """The four 8x8 tiles of a cell: (64 colours or None, in front)."""
        width, height = self.map.widths[layer], self.map.heights[layer]
        meta = self.map.metas[self.map.layers[layer][y % height * width + x % width]]
        tiles = []
        for chip, row, flip_x, flip_y, front in meta:
            pixels = self.map.chips[chip] if chip < len(self.map.chips) else None
            if pixels is None:
                tiles.append(NOTHING)
                continue
            drawn = tuple(
                self.colours[row + pixels[(7 - v if flip_y else v) * 8 + (7 - u if flip_x else u)]]
                if pixels[(7 - v if flip_y else v) * 8 + (7 - u if flip_x else u)]
                else None
                for v in range(8)
                for u in range(8)
            )
            tiles.append((drawn, front) if any(c is not None for c in drawn) else NOTHING)
        return tiles

    def properties(self, x, y):
        width, _, *planes = self.props
        return [plane[y * width + x] for plane in planes]


@functools.lru_cache(maxsize=None)
def source(rom, scene):
    field_map = field_maps.decode(rom, scene)
    return Source(field_map, [bgr555(c) for c in field_map.palette], maps.scene_props(rom, scene))


def flipped(tiles):
    """A cell mirrored left to right."""
    return [
        (pixels and tuple(pixels[v * 8 + 7 - u] for v in range(8) for u in range(8)), front)
        for pixels, front in (tiles[1], tiles[0], tiles[3], tiles[2])
    ]


def over(top, below):
    """One layer's cell drawn on another's; the SNES shows a tile marked in front on top."""
    result = []
    for (pixels, front), (under, under_front) in zip(top, below):
        if pixels is None:
            result.append((under, under_front))
        elif under is None:
            result.append((pixels, front))
        else:
            if under_front and not front:
                pixels, under = under, pixels
            drawn = tuple(b if a is None else a for a, b in zip(pixels, under))
            result.append((drawn, front and under_front))
    return result


@dataclass
class Canvas:
    """The map under construction."""

    layers: list = field(default_factory=lambda: [{}, {}])
    properties: dict = field(default_factory=dict)


def in_front(tiles, front):
    """Only the tiles the SNES draws before (or behind) the party."""
    return [tile if tile[0] is not None and bool(tile[1]) == front else NOTHING for tile in tiles]


def shell_cell(rom, data, name):
    """([front tiles, back tiles], properties) of a wall or floor cell; "-name" mirrors it."""
    dome = source(rom, data["shell_scene"])
    x, y = data["shell"][name.lstrip("-")]
    both = dome.tiles(FRONT, x, y), dome.tiles(BACK, x, y)
    layers = [over(*(in_front(tiles, front) for tiles in both)) for front in (True, False)]
    layers = [marked(tiles) for tiles in layers]
    properties = dome.properties(x, y)
    if name.startswith("-"):
        layers = [flipped(tiles) for tiles in layers]
        properties[0] = MIRRORED_SLOPES.get(properties[0], properties[0])
    return layers, properties


def marked(tiles):
    """The tiles in the dome's own colours, which take the domes' recolour."""
    return [(p and tuple(c if c is None else c | SHELL for c in p), front) for p, front in tiles]


def shell_rows(width, floor):
    """The outline of a dome room, a cell name each. `width` counts floor cells."""
    inner = width - 2

    def row(edge, first, middle):
        return [edge, first, *middle, "-" + first, "-" + edge]

    walls = [["wall%d%s" % (level, "abc"[k % 3]) for k in range(inner)] for level in range(4)]
    rows = [row("top_corner", "top_slope", ["top%s" % "ab"[k % 2] for k in range(inner)])]
    rows += [row("edge%d" % level, "slope%d" % level, walls[level]) for level in range(4)]
    rows.append(row("edge1", "slope4", ["floor"] * inner))
    rows += [row("edge%d" % (1 + k % 2), "floor", ["floor"] * inner) for k in range(floor)]
    rows.append(row("foot", "floor", ["floor"] * inner))
    rows.append(row("foot_end", "turn0", ["floor"] * inner))
    rows.append(row("void", "turn1", ["turn2", *["floor"] * (inner - 2), "-turn2"]))
    half = inner // 2 - 1
    rows.append(
        row(
            "void",
            "void",
            ["turn3", *["bottom"] * (half - 2), "door_side", "door"]
            + ["-door", "-door_side", *["-bottom"] * (half - 2), "-turn3"],
        )
    )
    rows.append(
        row(
            "void",
            "void",
            ["void"] * (half - 1)
            + ["sill_side", "sill", "-sill", "-sill_side"]
            + ["void"] * (half - 1),
        )
    )
    rows.append(row("void", "void", ["void"] * half + ["out", "-out"] + ["void"] * half))
    return rows


def build_shell(rom, data, canvas, room):
    left, top = room["at"]
    for dy, names in enumerate(shell_rows(room["width"], room["floor"])):
        for dx, name in enumerate(names):
            at = left + dx, top + dy
            (front, back), canvas.properties[at] = shell_cell(rom, data, name)
            canvas.layers[BACK][at] = back
            if any(pixels for pixels, _ in front):
                canvas.layers[FRONT][at] = front
            else:
                del canvas.layers[FRONT][at]


def place(rom, data, canvas, room, name, dx, dy):
    """Stamp one piece of furniture, or a fitting of the dome, into a room.

    A piece's `base` cells also bring the layer behind, which holds table tops,
    shelves and counters; without its `front` a piece is that layer alone.
    A `lower` piece shows the lower half of its cells twice, past their end.
    Furniture is solid wherever the ROM's is, over the whole cell, so the party never
    overlaps it and is always drawn before it.
    """
    piece = data["pieces"][name]
    origin = source(rom, piece["scene"])
    from_x, from_y, width, height = piece["at"]
    base = [[0, 0, width, height]] if piece.get("base") == "all" else piece.get("base", [])
    trim = piece.get("trim", [0, 0, 0])
    for y in range(height):
        for x in range(width):
            at = room["at"][0] + dx + x, room["at"][1] + dy + y
            front = cut(origin.tiles(FRONT, from_x + x, from_y + y), x, y, width, trim)
            if not piece.get("front", True):
                front = [NOTHING] * 4
            back = [NOTHING] * 4
            if any(bx <= x < bx + bw and by <= y < by + bh for bx, by, bw, bh in base):
                back = cut(origin.tiles(BACK, from_x + x, from_y + y), x, y, width, trim)
            if piece.get("lower"):
                front, back = front[2:] * 2, back[2:] * 2
            if piece.get("dome"):
                front, back = [NOTHING] * 4, marked(over(front, back))
            if not any(pixels for pixels, _ in front + back):
                continue
            canvas.layers[BACK][at] = over(back, canvas.layers[BACK][at])
            if any(pixels for pixels, _ in front):
                below = canvas.layers[FRONT].get(at, [NOTHING] * 4)
                canvas.layers[FRONT][at] = [(p, False) for p, _ in over(front, below)]
            canvas.layers[BACK][at] = [(p, False) for p, _ in canvas.layers[BACK][at]]
            solid = piece.get("solid", origin.properties(from_x + x, from_y + y)[0] != 0)
            if solid and not piece.get("walk"):
                canvas.properties[at] = [SOLID, 1, 0, 0]


def lifts(data):
    """{(place, dx, dy): the corner of its cover}, the lifts of every room in order."""
    pads = [
        (room["place"], dx, dy)
        for room in data["rooms"]
        for name, *places in room["pieces"]
        if name == "lift"
        for dx, dy in places
    ]
    if COVER_LEFT + len(pads) * COVER_WIDTH > SIZE:
        raise ValueError("The dome interiors have more lifts than room for their covers")
    return {pad: (COVER_LEFT + k * COVER_WIDTH, COVER_TOP) for k, pad in enumerate(pads)}


def build_lift_covers(data, canvas):
    """Each lift's surroundings again, as they look while the lift is down."""
    corners = {room["place"]: room["at"] for room in data["rooms"]}
    void = canvas.layers[BACK][0, SIZE - 1]
    for (place_name, dx, dy), (to_x, to_y) in lifts(data).items():
        left, top = corners[place_name][0] + dx - 1, corners[place_name][1] + dy
        for y in range(COVER_HEIGHT):
            for x in range(COVER_WIDTH):
                shaft = (x, y) == (1, 0)
                for layer in canvas.layers:
                    tiles = layer.get((left + x, top + y), [NOTHING] * 4)
                    if y:
                        tiles = [(pixels, True) for pixels, _ in tiles]
                    layer[to_x + x, to_y + y] = [NOTHING] * 4 if shaft else tiles
                if shaft:
                    canvas.layers[BACK][to_x + x, to_y + y] = void


def cut(tiles, x, y, width, trim):
    """Drop the piece's outer `trim` tiles of 8 pixels: from its left, right and top."""
    left, right, top = trim
    kept = []
    for corner, tile in enumerate(tiles):
        across, down = x * 2 + corner % 2, y * 2 + corner // 2
        inside = left <= across < width * 2 - right and down >= top
        kept.append(tile if inside else NOTHING)
    return kept


def colour_distance(a, b):
    """Squared RGB5 distance; a colour of the dome never stands in for furniture."""
    if (a ^ b) & SHELL:
        return FAR
    return sum(((a >> s & 31) - (b >> s & 31)) ** 2 for s in (0, 5, 10))


def fit_error(counts, row):
    return sum(
        n * min((colour_distance(c, r) ** 2 for r in row), default=FAR * FAR)
        for c, n in counts.items()
    )


def reduced(counts, limit):
    """The `limit` colours that replace a histogram's at the least change."""
    kept = dict(counts)
    while len(kept) > limit:
        ordered = sorted(kept)
        _, a, b = min(
            (min(kept[a], kept[b]) * colour_distance(a, b) ** 2, a, b)
            for i, a in enumerate(ordered)
            for b in ordered[i + 1 :]
        )
        if kept[a] < kept[b]:
            a, b = b, a
        kept[a] += kept.pop(b)
    return set(kept)


def fit_rows(tiles):
    """Seven palette rows of 15 colours for the tiles: (rows, each tile's row).

    The rooms draw on several of the ROM's palettes, a few dozen colours more
    than one map's rows hold. Tiles are grouped by the colours they share, and
    each group keeps its most used ones; the rest take the nearest kept colour.
    """
    counts = [Counter(c for c in tile if c is not None) for tile in tiles]
    exact = []
    for colours in sorted({frozenset(c) for c in counts}, key=lambda s: (-len(s), sorted(s))):
        fitting = [row for row in exact if len(row | colours) <= ROW_COLOURS]
        if fitting:
            max(fitting, key=lambda row: len(row & colours)).update(colours)
        elif len(colours) <= ROW_COLOURS:
            exact.append(set(colours))
    held = [sum(sum(c.values()) for c in counts if set(c) <= row) for row in exact]
    order = sorted(range(len(exact)), key=lambda k: (-held[k], k))
    rows = [exact[k] for k in order[:ROWS]]
    chosen, before = [], None
    for _ in range(FIT_ROUNDS):
        costs = [[fit_error(c, row) for row in rows] for c in counts]
        chosen = [min(range(len(rows)), key=lambda k: cost[k]) for cost in costs]
        total = sum(cost[k] for cost, k in zip(costs, chosen))
        if total == before:
            break
        before = total
        for k in range(len(rows)):
            group = sum((c for c, row in zip(counts, chosen) if row == k), Counter())
            if group:
                rows[k] = reduced(group, ROW_COLOURS)
    return [sorted(row) for row in rows], chosen


def turned(tile, flip_x, flip_y):
    """An 8x8 tile mirrored across, down or both."""
    return tuple(
        tile[(7 - v if flip_y else v) * 8 + (7 - u if flip_x else u)]
        for v in range(8)
        for u in range(8)
    )


def turns(tile):
    """(tile, flip across, flip down) for the four ways hardware can show it."""
    return [(turned(tile, x, y), x, y) for y in (False, True) for x in (False, True)]


def planar(indices):
    """A 4bpp SNES tile."""
    data = bytearray(32)
    for at, index in enumerate(indices):
        for plane in range(4):
            data[plane // 2 * 16 + at // 8 * 2 + plane % 2] |= (index >> plane & 1) << (7 - at % 8)
    return bytes(data)


def compress(data):
    """A packet in the ROM's LZ format, with the short 12-bit reference form."""
    body, seen, at = bytearray(), {}, 0
    tokens = []
    while at < len(data):
        best = (0, 0)
        for start in reversed(seen.get(data[at : at + LZ_LEAST], ())[-LZ_TRIES:]):
            if at - start > LZ_WINDOW:
                break
            length = LZ_LEAST
            while (
                length < LZ_MOST
                and at + length < len(data)
                and data[start + length] == data[at + length]
            ):
                length += 1
            best = max(best, (length, start - at))
        length = best[0] or 1
        tokens.append((length, -best[1]) if best[0] else data[at : at + 1])
        for k in range(at, at + length):
            seen.setdefault(data[k : k + LZ_LEAST], []).append(k)
        at += length
    left = tokens[len(tokens) // 8 * 8 :]
    if left and not any(isinstance(token, tuple) for token in left):
        # A group of literals alone always holds eight; the readers ignore the padding.
        tokens += [b"\0"] * (8 - len(left))
    for group in range(0, len(tokens) // 8 * 8, 8):
        body += lz_group(tokens[group : group + 8])
    left = tokens[len(tokens) // 8 * 8 :]
    packet = len(body).to_bytes(2, "little") + body
    if not left:
        return packet + b"\0"
    tail = lz_group(left)
    end = len(packet) + 3 + len(tail)
    return packet + bytes([len(left)]) + end.to_bytes(2, "little") + tail + b"\0"


def lz_group(tokens):
    flags, body = 0, bytearray()
    for bit, token in enumerate(tokens):
        if isinstance(token, tuple):
            length, distance = token
            flags |= 1 << bit
            body += (distance | (length - LZ_LEAST) << 12).to_bytes(2, "little")
        else:
            body += token
    return bytes([flags]) + body


@functools.lru_cache(maxsize=1)
def load():
    return json.loads(DATA_PATH.read_text(encoding="utf-8"))


def interiors():
    """{place: its room on the shared map}, with the way out and the wall screens."""
    data = load()
    covers = lifts(data)
    rooms = {}
    for room in data["rooms"]:
        door = room["width"] // 2
        screens = [
            [dx * CELL + SCREEN_X, dy * CELL + SCREEN_Y]
            for name, *places in room["pieces"]
            if name == "wall_screen"
            for dx, dy in places
        ]
        rooms[room["place"]] = dict(
            at=room["at"],
            size=[room["width"] + 2, len(shell_rows(room["width"], room["floor"]))],
            exit=[door, room["floor"] + 11, 2],
            arrival=[door, room["floor"] + 10],
            screens=screens,
            lifts={
                (dx, dy): corner
                for (place_name, dx, dy), corner in covers.items()
                if place_name == room["place"]
            },
        )
    return rooms


@functools.lru_cache(maxsize=1)
def compose(rom):
    """Every room on one canvas."""
    data = load()
    canvas = Canvas()
    (surround, void), closed = shell_cell(rom, data, "void")
    for y in range(SIZE):
        for x in range(SIZE):
            canvas.layers[FRONT][x, y] = surround
            canvas.layers[BACK][x, y] = void
            canvas.properties[x, y] = closed
    for room in data["rooms"]:
        build_shell(rom, data, canvas, room)
        for name, *places in room["pieces"]:
            for dx, dy in places:
                place(rom, data, canvas, room, name, dx, dy)
    build_lift_covers(data, canvas)
    # What a room's script draws later, beside the covers.
    for name, x, y in data["spare"]:
        canvas.layers[FRONT][x, y] = [NOTHING] * 4
        place(rom, data, canvas, {"at": [0, 0]}, name, x, y)
    return canvas


@dataclass
class Tileset:
    """The canvas as the ROM stores a map."""

    chips: list
    metas: list
    layers: list
    rows: list


@functools.lru_cache(maxsize=1)
def encoded(rom):
    return encode(compose(bytes(rom)))


def encode(canvas):
    """The canvas's tiles, blocks and palette rows in the ROM's numbering."""
    keyed = {}
    for cells in canvas.layers:
        for tiles in cells.values():
            for pixels, _ in tiles:
                if pixels is not None and pixels not in keyed:
                    keyed[pixels] = min(
                        turns(pixels), key=lambda t: [-1 if c is None else c for c in t[0]]
                    )
    drawn = sorted(
        {turn[0] for turn in keyed.values()}, key=lambda t: [-1 if c is None else c for c in t]
    )
    rows, chosen = fit_rows(drawn)
    chips, words = [(0,) * 64], {}
    numbers = {chips[0]: 0}
    for tile, row in zip(drawn, chosen):
        index = {
            c: 1 + min(range(len(rows[row])), key=lambda k: colour_distance(c, rows[row][k]))
            for c in set(tile) - {None}
        }
        shown = tuple(0 if c is None else index[c] for c in tile)
        for pattern, flip_x, flip_y in turns(shown):
            if pattern in numbers:
                break
        else:
            pattern, flip_x, flip_y = shown, False, False
            numbers[pattern] = len(chips)
            chips.append(pattern)
        words[tile] = numbers[pattern], row + 1, flip_x, flip_y
    if len(chips) > len(CHIP_PACKETS) * CHIPS_PER_PACKET:
        raise ValueError(f"The dome interiors need {len(chips)} tiles")

    def word(pixels, front):
        if pixels is None:
            return 0
        tile, turn_x, turn_y = keyed[pixels]
        chip, row, flip_x, flip_y = words[tile]
        return (
            chip + field_maps.FIRST_TILE
            | row << 10
            | front << 13
            | (flip_x != turn_x) << 14
            | (flip_y != turn_y) << 15
        )

    metas, layers = {(0, 0, 0, 0): 0}, []
    for cells in canvas.layers:
        layer = []
        for y in range(SIZE):
            for x in range(SIZE):
                block = (
                    tuple(word(p, bool(f)) for p, f in cells[x, y]) if (x, y) in cells else (0,) * 4
                )
                layer.append(metas.setdefault(block, len(metas)))
        layers.append(layer)
    if len(metas) > 512:
        raise ValueError(f"The dome interiors need {len(metas)} blocks")
    return Tileset(chips, list(metas), layers, rows)


def map_packet(tileset, properties):
    """A 64x64 two-layer map packet: header, block numbers, cell properties."""
    packet = bytearray([0xFF, 0, 0, 0, SCREENS_BG12_OBJ, 0])
    for layer in tileset.layers:
        packet += bytes(block & 255 for block in layer)
    for y in range(SIZE):
        for x in range(SIZE):
            shape, plane, flags, mover = properties[x, y]
            high = [layer[y * SIZE + x] >> 8 for layer in tileset.layers]
            packet += bytes(
                (
                    high[0] | high[1] << 1 | shape << 2,
                    (flags >> 3 & 1) << 4
                    | (flags >> 5 & 1) << 6
                    | (mover >> 2 & 1) << 7
                    | mover >> 3,
                    plane
                    | (flags & 3) << 2
                    | (flags >> 2 & 1) << 5
                    | (flags >> 4 & 1) << 6
                    | (mover & 1) << 7
                    | (mover >> 1 & 1) << 4,
                )
            )
    return bytes(packet)


@functools.lru_cache(maxsize=1)
def image(rom):
    """The ROM image with the dome interiors added; one that has them comes back as it is."""
    rom = bytes(rom)
    if rom[maps.SCENE_HDR + SCENE * 14 + 1] == TILESET:
        return rom
    canvas = compose(rom)
    tileset = encoded(rom)
    result = bytearray(rom)
    used = [start for start, _ in FREE_SPACE]

    def put(address, data):
        result[address : address + len(data)] = data

    def packet(table, index, data):
        packed = compress(data)
        for space, (_, end) in enumerate(FREE_SPACE):
            at = used[space]
            if at + len(packed) <= end and not any(result[at : at + len(packed)]):
                put(at, packed)
                put(table + index * 3, (at + 0xC00000).to_bytes(3, "little"))
                used[space] = at + len(packed)
                return
        raise ValueError("The dome interiors exceed the ROM image's free space")

    for k, number in enumerate(CHIP_PACKETS):
        group = tileset.chips[k * CHIPS_PER_PACKET : (k + 1) * CHIPS_PER_PACKET]
        group += [(0,) * 64] * (CHIPS_PER_PACKET - len(group))
        packet(maps.TS_PTRS, number, b"".join(map(planar, group)))
    blocks = tileset.metas + [(0,) * 4] * (512 - len(tileset.metas))
    packet(maps.ASM_PTRS, TILESET, b"".join(w.to_bytes(2, "little") for m in blocks for w in m))
    packet(maps.MAP_PTRS, MAP, map_packet(tileset, canvas.properties))
    put(maps.SCENE_TS + TILESET * 8, bytes([*CHIP_PACKETS, 0xFF, 0xFF]))
    for k in range(ROWS):
        row = [c & 0x7FFF for c in tileset.rows[k]] + [0] * (ROW_COLOURS - len(tileset.rows[k]))
        put(maps.SCENE_PAL + PALETTE * 210 + k * 30, b"".join(c.to_bytes(2, "little") for c in row))
    header = maps.SCENE_HDR + SCENE * 14
    put(header + 1, bytes([TILESET, 0xFF, PALETTE]) + MAP.to_bytes(2, "little"))
    put(header + 8, rom[maps.SCENE_HDR + 8 : maps.SCENE_HDR + 10])  # location 0's: it loads no one
    put(header + 10, bytes([WHOLE_MAP_CAMERA, 0, 0, 0]))
    return bytes(result)


def shell_colours(rom):
    """The map colours that belong to the dome itself, by CGRAM index."""
    return [
        (k + 1) * 16 + 1 + at
        for k, row in enumerate(encoded(rom).rows)
        for at, colour in enumerate(row)
        if colour & SHELL
    ]


def display_colour(rom, scene):
    """The CGRAM index of the round displays' dark glass on a dome's map, or 0."""
    if scene == SCENE:
        words = [0] * 16 + [
            c for row in encoded(rom).rows for c in [0, *row, *[0] * (15 - len(row))]
        ]
        glass = DISPLAY_GLASS | SHELL
    else:
        words = [bgr555(colour) for colour in field_maps.decode(rom, scene).palette]
        glass = DISPLAY_GLASS
    found = [index for index, word in enumerate(words) if word == glass]
    if len(found) > 1:
        raise ValueError(f"Scene {scene} has several colours for its displays' glass")
    return found[0] if found else 0
