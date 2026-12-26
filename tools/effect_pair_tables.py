"""Prepare the palette row of every tile an effect's layer loan may compose.

A battle effect can borrow a field layer, whose cells then move into another
layer (docs/color-tint.md). Where both layers fill a cell, the cartridge draws a
composite tile, which needs one palette row for the colours of both cells. The
two layers scroll together, so the pairs of screen entries a room can overlap are
fixed, and this tool settles for each pair what the cartridge would otherwise
search for:

  * colours to add in the palette entries the room leaves unused, chosen to leave
    the least colour error, the views its fights open on counting most;
  * the palette row: the first that holds every colour the composite shows, or
    else the row nearest to those colours, each weighted by its pixels;
  * whether that row is exact;
  * where each source row's colours lie in the rows chosen, as nibble maps;
  * the pair's rank by how much light its back cell shows, which decides who
    keeps a tile when a view needs more composites than there are spare tiles.

It reads the packed tables in opening_runtime.c, so the entries equal those the
renderer finds in VRAM, and writes effect_pair_assets.c. Runs after
pack_scene_maps.py. Rooms without a fight, or with a
hardware layer free for each thing an effect shows, get no table.
"""

from __future__ import annotations

import argparse
import hashlib
from multiprocessing import Pool
import os
from pathlib import Path
import re
import struct
import sys

import numpy as np

from extract_assets import ROOT
from c_source import fields
import storage_codec

sys.path.insert(0, str(ROOT / "third_party/belthasar/assets"))
import script  # noqa: E402  (the path above holds it)
from roms import snes_rom

ROM = snes_rom()
SCENE_HEADERS = 0x360000
SCENE_HEADER_BYTES = 14
FIELD_SCENES = 0x1F0
BATTLE_OPCODE = 0xD8
ENEMY_OPCODE, PLACE_TILE_OPCODE, PLACE_PIXEL_OPCODE = 0x83, 0x8B, 0x8D
NO_SOURCE = 0xFF
SNES_BG3 = 2
TILE_MASK = 0x3FF
HFLIP, VFLIP = 0x400, 0x800
ROW_COLOURS = 16
PALETTE_ROWS = 16
# Scanline effects own the upper half of row 8 (VIDEO_TINT_FIRST), and the tint and
# the effect's BG3 colours own row 1 from FX_TINT_COLOUR on.
SCANLINE_ROW, SCANLINE_LIMIT = 8, 8
TINT_ROW, TINT_LIMIT = 1, 7
# Rows 8 to 15 hold no CGRAM colours, so an entry no tile uses there is free.
FIRST_FREE_ROW = 8
LENDING_LAYERS = 3  # With fewer, an effect finds a hardware layer free for all it shows
VIEW_ROWS, VIEW_COLUMNS = 22, 32
SCREEN_WIDTH, SCREEN_HEIGHT = 240, 160
ENEMY_SCREEN_X, ENEMY_SCREEN_Y = (
    120,
    102,
)  # Where a fight's camera puts an enemy, map edges permitting
FIGHT_VIEW_WEIGHT = 8  # A pair in a fight's opening view, against one anywhere in the room
ANIMATIONS, ANIMATION_COUNT = 15, 16  # Fields of a ct_gba_scenes row
FIXED_LAYER_ROWS, NARROW_WIDTH = 32, 16
WORD_BITS = 16  # Of a colour; the bits above tell cycling colours apart
FARTHEST = 3 * 31**2 + 1  # Past any distance between two colours
VALUE_EXACT = 16  # CT_EFFECT_PAIR_EXACT
VALUE_RANK_SHIFT = 5  # CT_EFFECT_PAIR_RANK_SHIFT
MAX_PAIRS = 1024  # CT_EFFECT_PAIR_LIMIT
SWAP_ROUNDS = 6
ARRAY = re.compile(r"^(?:static )?const (?:uint8_t|uint16_t|uint32_t) (\w+)\[[^\n=]*=\s*\{", re.M)


class Runtime:
    """The generated scene tables, with each numeric array parsed once."""

    def __init__(self, path: Path):
        self.text = path.read_text()
        self.spans = {match[1]: match.end() for match in ARRAY.finditer(self.text)}
        self.cache: dict[str, np.ndarray] = {}
        self.scenes = self.rows("const CtOpeningScene ct_opening_scenes[")
        self.graphics = self.rows("const CtGbaScene ct_gba_scenes[")
        self.colour_cycles = colour_cycles(
            path.with_name("field_animation_assets.c"), len(self.scenes)
        )
        self.tile_ids = re.findall(
            r"\w+", self.initializer("const uint16_t *const ct_bg_tile_indices[")
        )

    def initializer(self, declaration: str) -> str:
        start = self.text.index("{", self.text.index(declaration))
        return self.text[start : self.text.index("};", start)]

    def rows(self, declaration: str) -> list[list[str]]:
        start = self.text.index("\n", self.text.index(declaration))
        lines = self.text[start : self.text.index("\n};", start)].splitlines()
        return [fields(line) for line in lines if line.strip()]

    def animations(self, graphics) -> list[tuple[str, str, int]]:
        """(tile words, destination tiles, tile count) of each tile animation of a room."""
        name, count = graphics[ANIMATIONS], int(graphics[ANIMATION_COUNT])
        if not count:
            return []
        records = [
            fields(record) for record in fields(self.initializer(f"const CtGbaAnim {name}[") + "}")
        ]
        return [(record[0], record[1], int(record[3])) for record in records[:count]]

    def array(self, name: str) -> np.ndarray:
        if name not in self.cache:
            start = self.spans[name]
            values = re.findall(r"\d+", self.text[start : self.text.index("};", start)])
            self.cache[name] = np.array(values, dtype=np.int64)
        return self.cache[name]


def colour_cycles(path: Path, scenes: int) -> np.ndarray:
    """What to add to a room's colour words so that a colour its palette program changes
    equals only the entries that follow it, whatever value it starts from."""
    text = path.read_text()
    initializers = {
        match[1]: match[2]
        for match in re.finditer(r"const \w+ (\w+)\[[^\]]*\]=\{(.*?)\};", text, re.S)
    }
    numbers = {
        name: [int(value) for value in re.findall(r"\d+", body)]
        for name, body in initializers.items()
        if name.endswith("_bindings")
    }
    programs = [fields(row) for row in fields("{" + initializers["ct_field_palettes"] + "}") if row]
    cycles = np.zeros((scenes, PALETTE_ROWS * ROW_COLOURS), dtype=np.int64)
    for scene, row in enumerate(
        row for row in fields("{" + initializers["ct_map_palettes"] + "}") if row
    ):
        program, bindings, count = fields(row)
        if program == "0":
            continue
        tracks, _ = programs[int(program.split("+")[1]) if "+" in program else 0]
        for track in fields("{" + initializers[tracks] + "}") if tracks != "0" else ():
            first, colours = map(int, fields(track)[-2:])
            for entry in range(first, first + colours):
                cycles[scene, entry] = entry + 1 << WORD_BITS
        for at in range(int(count)):
            destination, source = numbers[bindings][at * 2 : at * 2 + 2]
            cycles[scene, destination] = cycles[scene, source]
    return cycles.reshape(scenes, PALETTE_ROWS, ROW_COLOURS)


def unpack_map(stored: np.ndarray) -> np.ndarray:
    raw = stored.astype("<u2").tobytes()
    length, tag = struct.unpack_from("<II", raw)
    return np.frombuffer(storage_codec.decode(raw[8 : 4 + length], tag >> 8), "<u2").astype(
        np.int64
    )


class Room:
    """One scene's GBA layers as whole screen-entry maps, with its tiles and colours."""

    def __init__(self, runtime: Runtime, index: int):
        scene, graphics = runtime.scenes[index], runtime.graphics[index]
        self.layers = [
            (int(source[0]), int(source[1]), int(priority) & 3)
            for source, priority in (
                (fields(bg)[0].strip("{}").split(","), fields(bg)[1])
                for bg in fields(graphics[14])[: int(graphics[12])]
            )
        ]
        rows = runtime.array(graphics[1])
        self.words = runtime.array("ct_palette_rows").reshape(-1, ROW_COLOURS)[rows]
        self.colours = np.stack(
            [self.words & 31, self.words >> 5 & 31, self.words >> 10 & 31], axis=2
        )
        self.words = self.words + runtime.colour_cycles[index]
        ids = runtime.array(runtime.tile_ids[index])[: int(graphics[6])]
        tiles = runtime.array("ct_bg_tile_pool").reshape(-1, 8)[ids]
        self.tiles = (tiles[:, :, None] >> (np.arange(8) * 4)) & 15
        self.free = self.free_entries(runtime, graphics)
        self.scroll = [int(value, 0) for value in fields(scene[26])]
        self.maps = [
            self.layer_map(runtime, scene, graphics, front, back) for front, back, _ in self.layers
        ]
        self.hidden = {
            k
            for k, (front, back, _) in enumerate(self.layers)
            if front >> 1 == SNES_BG3 and (back == NO_SOURCE or back >> 1 == SNES_BG3)
        }

    def free_entries(self, runtime: Runtime, graphics) -> dict[int, list[int]]:
        """The black palette entries of rows 8 to 15 that no tile of the room, still or animated, draws with."""
        groups = runtime.array(graphics[20]).reshape(-1, 4)
        tables = [table for table in fields(graphics[2]) if table != "0"]
        entries = [
            entry for table in tables for entry in np.unique(groups[runtime.array(table)]).tolist()
        ]
        if int(graphics[7]):
            entries += np.unique(runtime.array(graphics[5])).tolist()
        shown: dict[int, np.ndarray] = {}
        for name, destinations, count in runtime.animations(graphics):
            words = runtime.array(name).reshape(-1, count, 8)
            for at, tile in enumerate(runtime.array(destinations)[:count].tolist()):
                shown[tile] = np.unique((words[:, at, :, None] >> (np.arange(8) * 4)) & 15)
        used = np.zeros((PALETTE_ROWS, ROW_COLOURS), bool)
        for entry in entries:
            tile = entry & TILE_MASK
            if tile < len(self.tiles):
                used[entry >> 12, np.unique(self.tiles[tile])] = True
            if tile in shown:
                used[entry >> 12, shown[tile]] = True
        return {
            row: [
                index
                for index in range(1, steady_colours(row))
                if not used[row, index] and not self.words[row, index]
            ]
            for row in range(FIRST_FREE_ROW, PALETTE_ROWS)
        }

    def add_colour(self, row: int, word: int) -> int:
        """Put a colour in a free entry of the row; returns the entry."""
        index = self.free[row].pop(0)
        self.words[row, index] = word
        self.colours[row, index] = word & 31, word >> 5 & 31, word >> 10 & 31
        return row * ROW_COLOURS + index

    def own_scroll(self, bg: int) -> bool:
        return bool(bg and (self.scroll[0] & (16 << (bg - 1)) or self.scroll[bg]))

    def source_map(self, runtime: Runtime, scene, graphics, source: int) -> np.ndarray | None:
        bg = source >> 1
        layer = fields(fields(scene[16])[bg])
        table = fields(graphics[2])[source]
        if layer[3] == "0" or table == "0":
            return None
        width, height = int(layer[0]), int(layer[1])
        stored = runtime.array(layer[3])
        cells = unpack_map(stored) if int(scene[-1]) >> bg & 1 else stored
        cells = cells[: width * height].reshape(height, width)
        corners = runtime.array(graphics[20]).reshape(-1, 2, 2)[runtime.array(table)[cells]]
        entries = corners.transpose(0, 2, 1, 3).reshape(height * 2, width * 2)
        if self.own_scroll(bg) and width > NARROW_WIDTH:
            entries = entries[:FIXED_LAYER_ROWS]
        return entries

    def layer_map(
        self, runtime: Runtime, scene, graphics, front: int, back: int
    ) -> np.ndarray | None:
        top = self.source_map(runtime, scene, graphics, front)
        under = None if back == NO_SOURCE else self.source_map(runtime, scene, graphics, back)
        if top is None or under is None:
            return under if top is None else top
        merged = np.where(top == 0, under, top)
        both = (top != 0) & (under != 0)
        if both.any() and int(graphics[7]):
            composed = dict(
                zip(runtime.array(graphics[4]).tolist(), runtime.array(graphics[5]).tolist())
            )
            keys = (top[both] << 16 | under[both]).tolist()
            merged[both] = [composed.get(key, key >> 16) for key in keys]
        return merged

    def tile(self, entry: int) -> np.ndarray:
        pixels = self.tiles[entry & TILE_MASK]
        if entry & HFLIP:
            pixels = pixels[:, ::-1]
        return pixels[::-1] if entry & VFLIP else pixels

    def lending_pairs(self):
        """(front, back) layers of one priority, neither of them hidden in a fight."""
        for front in range(len(self.layers)):
            for back in range(front + 1, len(self.layers)):
                if {front, back} & self.hidden or self.layers[front][2] != self.layers[back][2]:
                    continue
                if (
                    self.maps[front] is None
                    or self.maps[back] is None
                    or self.maps[front].shape != self.maps[back].shape
                ):
                    continue
                yield self.maps[front], self.maps[back]


def steady_colours(row: int) -> int:
    """How many of a row's colours keep their value while an effect runs."""
    return {SCANLINE_ROW: SCANLINE_LIMIT, TINT_ROW: TINT_LIMIT}.get(row, ROW_COLOURS)


def own_colours(row: int) -> int:
    """How many of its own row's colours a cell can keep."""
    return SCANLINE_LIMIT if row == SCANLINE_ROW else ROW_COLOURS


def colour_gaps(room: Room, source: int, row: int) -> np.ndarray:
    """The squared distance from each colour of `source` to each steady one of `row`.

    Squared, one plainly wrong pixel counts more than several a shade off. Another colour that cycles is only near for a moment, so it counts as farthest."""
    end = steady_colours(row)
    gaps = ((room.colours[source][:, None] - room.colours[row][None, 1:end]) ** 2).sum(axis=2)
    words = room.words[row][None, 1:end]
    gaps[(words >> WORD_BITS != 0) & (room.words[source][:, None] != words)] = FARTHEST
    return gaps


def row_map(room: Room, source: int, row: int) -> tuple[int, ...]:
    """The index in `row` of each colour of `source`: itself, the same colour or the nearest."""
    gaps = colour_gaps(room, source, row)
    nearest = (gaps.argmin(axis=1) + 1).tolist()
    kept = own_colours(row) if row == source else 0
    return tuple(
        index if index < kept else nearest[index] if index else 0 for index in range(ROW_COLOURS)
    )


def exact_row(room: Room, cells) -> int | None:
    """The first row holding every colour shown, in the order fx_composite searches."""

    def holds(row: int) -> bool:
        targets = set(room.words[row, 1 : steady_colours(row)].tolist())
        for source, counts in cells:
            used = np.nonzero(counts)[0]
            if row == source:
                if (used >= own_colours(row)).any():
                    return False
            elif not {int(word) for word in room.words[source, used]} <= targets:
                return False
        return True

    order = [cells[0][0], cells[1][0], *range(PALETTE_ROWS)]
    return next((row for row in order if holds(row)), None)


def row_distance(room: Room, cells, row: int) -> int:
    """The summed squared distance of the composite's pixels when drawn in the row."""
    total = 0
    for source, counts in cells:
        nearest = colour_gaps(room, source, row).min(axis=1)
        if row == source:
            nearest[: own_colours(row)] = 0
        total += int((counts * nearest).sum())
    return total


def nearest_row(room: Room, cells) -> int:
    """The row with the least squared distance over the composite's pixels."""
    return min(
        [cells[0][0], cells[1][0], *range(PALETTE_ROWS)],
        key=lambda row: row_distance(room, cells, row),
    )


def pair_cells(room: Room, front: int, back: int):
    """((row, pixels of each colour) of the front cell and of what shows of the back), or None when nothing does."""
    top, under = room.tile(front), room.tile(back)
    shown = under * (top == 0)
    if not shown.any():
        return None
    counts = [np.bincount(pixels.ravel(), minlength=ROW_COLOURS) for pixels in (top, shown)]
    for count in counts:
        count[0] = 0
    return (front >> 12, counts[0]), (back >> 12, counts[1])


def live_source(room: Room, word: int) -> int | None:
    """A field colour of this value that keeps it while an effect runs."""
    for row in range(FIRST_FREE_ROW):
        for index in range(1, steady_colours(row)):
            if room.words[row, index] == word:
                return row * ROW_COLOURS + index
    return None


class ColourPlan:
    """Which colours to put in a room's free palette entries.

    `weights` says how much each pair counts. A pair costs its colour error in the row
    nearest to it, and the plan seeks the least total cost."""

    def __init__(self, room: Room, weights: dict[int, int]):
        cells = [
            (pair_cells(room, key >> 16, key & 0xFFFF), weight) for key, weight in weights.items()
        ]
        inexact = [
            (pair, weight) for pair, weight in cells if pair and exact_row(room, pair) is None
        ]
        self.words = sorted({word for pair, _ in inexact for word in shown_words(room, pair)})
        self.sources = [live_source(room, word) for word in self.words]
        self.pixels = np.zeros((len(inexact), len(self.words)))
        for number, (pair, weight) in enumerate(inexact):
            for source, counts in pair:
                for index in np.nonzero(counts)[0]:
                    self.pixels[number, self.words.index(int(room.words[source, index]))] += (
                        counts[index] * weight
                    )
        self.costs = np.array(
            [
                [weight * row_distance(room, pair, row) for row in range(PALETTE_ROWS)]
                for pair, weight in inexact
            ],
            dtype=float,
        ).reshape(-1, PALETTE_ROWS)
        self.gaps = self.word_gaps(self.words)
        self.held = {
            row: self.word_gaps(room.words[row, 1 : steady_colours(row)].tolist()).min(axis=1)
            for row in room.free
        }
        self.room_left = {row: len(entries) for row, entries in room.free.items()}
        self.chosen: dict[int, list[int]] = {row: [] for row in room.free}

    def word_gaps(self, targets: list[int]) -> np.ndarray:
        """Distances from the plan's colours to others. Equal words are 0 and all others more."""
        words, others = (
            np.array(self.words, dtype=np.int64)[:, None],
            np.array(targets, dtype=np.int64)[None],
        )
        gaps = (
            sum(((words >> shift & 31) - (others >> shift & 31)) ** 2 for shift in (0, 5, 10))
            + 0.25
        )
        gaps[np.broadcast_to(others >> WORD_BITS != 0, gaps.shape)] = FARTHEST
        gaps[words == others] = 0
        return gaps

    def nearest(self, row: int, colours: list[int]) -> np.ndarray:
        """Each colour's distance to the row once it holds `colours` too."""
        return (
            np.minimum(self.held[row], self.gaps[:, colours].min(axis=1))
            if colours
            else self.held[row]
        )

    def best_elsewhere(self, row: int) -> np.ndarray:
        return np.delete(self.costs, row, axis=1).min(axis=1)

    def totals_with_one_more(self, row: int, colours: list[int]) -> np.ndarray:
        """The total cost after adding each colour to a row holding `colours`."""
        costs = self.pixels @ np.minimum(self.nearest(row, colours)[:, None], self.gaps)
        totals = np.minimum(self.best_elsewhere(row)[:, None], costs).sum(axis=0)
        totals[[source is None for source in self.sources]] = np.inf
        return totals

    def best_addition(self, row: int) -> list[int]:
        """The colours whose addition saves most for each entry: one, or all that some pair misses."""
        chosen, elsewhere = self.chosen[row], self.best_elsewhere(row)
        gaps, room_left = self.nearest(row, chosen), self.room_left[row] - len(self.chosen[row])
        costs = np.minimum(elsewhere, self.pixels @ gaps)
        totals = self.totals_with_one_more(row, chosen)
        best, saved = [int(totals.argmin())], costs.sum() - totals.min()
        missing = {
            tuple(np.nonzero((pixels > 0) & (gaps > 0))[0].tolist())
            for pixels in self.pixels[costs > 0]
        }
        for colours in sorted(missing):
            if not 1 < len(colours) <= room_left or any(
                self.sources[colour] is None for colour in colours
            ):
                continue
            after = np.minimum(
                elsewhere, self.pixels @ self.nearest(row, chosen + list(colours))
            ).sum()
            if (costs.sum() - after) / len(colours) > saved:
                best, saved = list(colours), (costs.sum() - after) / len(colours)
        return best if saved > 0 else []

    def settle(self, row: int) -> None:
        self.costs[:, row] = self.pixels @ self.nearest(row, self.chosen[row])

    def fill(self, row: int) -> None:
        while len(self.chosen[row]) < self.room_left[row]:
            colours = self.best_addition(row)
            if not colours:
                break
            self.chosen[row] += colours
        self.settle(row)

    def swap(self, row: int) -> bool:
        """Trade each colour of the row for the best one in its place; returns whether any changed."""
        changed = False
        for at in range(len(self.chosen[row])):
            others = self.chosen[row][:at] + self.chosen[row][at + 1 :]
            totals = self.totals_with_one_more(row, others)
            if totals.min() < self.costs.min(axis=1).sum() - 1e-6:
                self.chosen[row] = others + [int(totals.argmin())]
                self.settle(row)
                changed = True
        return changed

    def solve(self) -> dict[int, list[int]]:
        """The colour words to add to each row."""
        rows = [row for row, count in self.room_left.items() if count]
        for row in rows:
            self.fill(row)
        for _ in range(SWAP_ROUNDS):
            if not any([self.swap(row) for row in rows]):
                break
        return {row: sorted({self.words[colour] for colour in self.chosen[row]}) for row in rows}


def shown_words(room: Room, cells) -> set[int]:
    return {int(room.words[row, index]) for row, counts in cells for index in np.nonzero(counts)[0]}


def add_colours(room: Room, weights: dict[int, int]) -> tuple:
    """Fill free palette entries; returns (entry, field colour it follows), sorted by that colour."""
    plan = ColourPlan(room, weights)
    if not plan.words:
        return ()
    added = [
        (room.add_colour(row, word), live_source(room, word))
        for row, words in plan.solve().items()
        for word in words
    ]
    return tuple(sorted(added, key=lambda colour: (colour[1], colour[0])))


def pair_weights(room: Room, fights) -> dict[int, int]:
    """How much each overlapping pair counts: its cells in the room, and more for those a fight opens on.

    `fights` holds the camera position of each."""
    weights: dict[int, int] = {}

    def count(keys: np.ndarray, weight: int) -> None:
        for key, cells in zip(*(part.tolist() for part in np.unique(keys, return_counts=True))):
            weights[key] = weights.get(key, 0) + cells * weight

    for front, back in room.lending_pairs():
        both = (front & TILE_MASK != 0) & (back & TILE_MASK != 0)
        keys = front << 16 | back
        count(keys[both], 1)
        for x, y in fights:
            view = np.ix_(
                np.arange(y // 8, y // 8 + VIEW_ROWS) % keys.shape[0],
                np.arange(x // 8, x // 8 + VIEW_COLUMNS) % keys.shape[1],
            )
            count(keys[view][both[view]], FIGHT_VIEW_WEIGHT)
    return weights


def pair_value(room: Room, front: int, back: int) -> tuple[int, bool, int] | None:
    """(row, exact, light of the back cell), or None when the back cell shows nothing."""
    cells = pair_cells(room, front, back)
    if cells is None:
        return None
    light = int((room.colours[back >> 12].sum(axis=1) * cells[1][1]).sum())
    row = exact_row(room, cells)
    return (nearest_row(room, cells), False, light) if row is None else (row, True, light)


def busiest_view(cells: np.ndarray) -> int:
    """The most distinct pairs any screen of the room can show at once."""
    if len(np.unique(cells)) <= 1:
        return 0
    most = 0
    for y in range(0, max(1, cells.shape[0] - VIEW_ROWS + 2), 2):
        for x in range(0, max(1, cells.shape[1] - VIEW_COLUMNS + 2), 2):
            most = max(
                most, np.count_nonzero(np.unique(cells[y : y + VIEW_ROWS, x : x + VIEW_COLUMNS]))
            )
    return most


def room_table(room: Room, fights=()):
    """Sorted keys, their values, the row maps and colours they need and the busiest view's pair count."""
    values, peak = {}, 0
    colours = add_colours(room, pair_weights(room, fights))
    for front, back in room.lending_pairs():
        both = (front & TILE_MASK != 0) & (back & TILE_MASK != 0)
        keys = np.where(both, front << 16 | back, 0)
        for key in np.unique(keys[both]).tolist():
            if key not in values:
                values[key] = pair_value(room, key >> 16, key & 0xFFFF)
        kept = np.array([key for key, value in values.items() if value], dtype=np.int64)
        peak = max(peak, busiest_view(np.where(np.isin(keys, kept), keys, 0)))
    pairs = {key: value for key, value in values.items() if value}
    if len(pairs) > MAX_PAIRS:
        raise ValueError("Too many overlapping pairs for the rank bitmap")
    order = sorted(pairs, key=lambda key: (pairs[key][2], key))
    rank = {key: position for position, key in enumerate(order)}
    keys = tuple(sorted(pairs))
    stored = tuple(
        pairs[key][0] | VALUE_EXACT * pairs[key][1] | rank[key] << VALUE_RANK_SHIFT for key in keys
    )
    moves = {(entry >> 12, pairs[key][0]) for key in keys for entry in (key >> 16, key & 0xFFFF)}
    maps = tuple(
        (source << 4 | row, row_map(room, source, row))
        for source, row in sorted(moves)
        if source != row or row == SCANLINE_ROW
    )
    return keys, stored, maps, colours, peak


def enemy_places(functions, operations) -> set[tuple[int, int]]:
    """Where a scene's program first puts each object that is an enemy, in pixels."""
    places = set()
    starts = sorted(entries[0] for entries in functions)
    for start, end in zip(starts, [*starts[1:], float("inf")]):
        body = [(opcode, operands) for at, opcode, operands in operations if start <= at < end]
        if not any(opcode == ENEMY_OPCODE for opcode, _ in body):
            continue
        for opcode, operands in body:
            if opcode == PLACE_TILE_OPCODE:
                places.add((operands[0] * 16 + 8, operands[1] * 16 + 16))
                break
            if opcode == PLACE_PIXEL_OPCODE:
                places.add(
                    tuple(int.from_bytes(operands[at : at + 2], "little") >> 4 for at in (0, 2))
                )
                break
    return places


def fight_scenes(rom: bytes) -> dict[int, set[tuple[int, int]]]:
    """The scenes whose event program can start a battle, each with where its enemies stand."""
    scenes = {}
    for scene in range(FIELD_SCENES):
        header = SCENE_HEADERS + scene * SCENE_HEADER_BYTES
        try:
            functions, body = script.load_script(
                rom, int.from_bytes(rom[header + 8 : header + 10], "little")
            )
            at, operations = 0, []
            while at < len(body):
                length = script.op_len(body, at)
                operations.append((at, body[at], body[at + 1 : at + length]))
                at += length
        except (ValueError, IndexError):
            continue
        if any(opcode == BATTLE_OPCODE for _, opcode, _ in operations):
            scenes[scene] = enemy_places(functions, operations)
    return scenes


def fight_views(scene, places) -> set[tuple[int, int]]:
    """The camera positions that show the enemies' places, kept inside the room."""
    right, bottom = int(scene[3]) - SCREEN_WIDTH, int(scene[4]) - SCREEN_HEIGHT
    return {
        (max(0, min(x - ENEMY_SCREEN_X, right)), max(0, min(y - ENEMY_SCREEN_Y, bottom)))
        for x, y in places
    }


def rooms_with_fights(runtime: Runtime, rom: bytes) -> list[tuple[int, tuple]]:
    """(index, camera positions) of each fight room that can lend a layer. Rooms of one map pool their
    fights, so that they can share a table."""
    fights, views, maps = fight_scenes(rom), {}, {}
    for index, (scene, graphics) in enumerate(zip(runtime.scenes, runtime.graphics)):
        if int(scene[0]) in fights and int(graphics[12]) >= LENDING_LAYERS:
            maps[index] = graphics[2], graphics[14], graphics[20], scene[16]
            views.setdefault(maps[index], set()).update(fight_views(scene, fights[int(scene[0])]))
    return [(index, tuple(sorted(views[key]))) for index, key in maps.items()]


_runtime: Runtime | None = None


def load_runtime(path: Path) -> None:
    global _runtime
    _runtime = Runtime(path)


def scene_table(job):
    index, fights = job
    return index, room_table(Room(_runtime, index), fights)


def tables(path: Path, rom: bytes, jobs: int):
    load_runtime(path)
    rooms = rooms_with_fights(_runtime, rom)
    if jobs == 1:
        return len(_runtime.scenes), dict(map(scene_table, rooms))
    with Pool(jobs, load_runtime, (path,)) as pool:
        return len(_runtime.scenes), dict(pool.imap_unordered(scene_table, rooms, 4))


def generate_c(count: int, rooms: dict, stamp: str) -> str:
    lines = [
        f"/* Generated by tools/effect_pair_tables.py from {stamp}. */",
        '#include "effect_pairs.h"',
    ]
    names: dict = {}
    map_names: dict = {}
    colour_names: dict = {}
    colour_maps: dict = {}
    rows = []
    for index in range(count):
        keys, values, maps, colours, peak = rooms.get(index, ((), (), (), (), 0))
        if not keys:
            rows.append("{0,0,0,0,0,0,0,0}")
            continue
        if (keys, values) not in names:
            name = names[keys, values] = f"ct_effect_pair_{index}"
            lines.append(
                f"static const uint32_t {name}_keys[{len(keys)}] = {{{','.join(map(str, keys))}}};"
            )
            lines.append(
                f"static const uint16_t {name}_values[{len(values)}] = {{{','.join(map(str, values))}}};"
            )
        if maps and maps not in map_names:
            map_names[maps] = f"ct_effect_maps_{index}"
            entries = [
                f"{{{move},0,{colour_maps.setdefault(indices, len(colour_maps))}}}"
                for move, indices in maps
            ]
            lines.append(
                f"static const CtEffectRowMap {map_names[maps]}[{len(maps)}] = {{{','.join(entries)}}};"
            )
        if colours and colours not in colour_names:
            colour_names[colours] = f"ct_effect_colours_{index}"
            entries = ",".join(f"{{{entry},{source}}}" for entry, source in colours)
            lines.append(
                f"static const CtPaletteBinding {colour_names[colours]}[{len(colours)}] = {{{entries}}};"
            )
        name = names[keys, values]
        rows.append(
            f"{{{name}_keys,{name}_values,{map_names.get(maps, 0)},{colour_names.get(colours, 0)},"
            f"{len(keys)},{peak},{len(maps)},{len(colours)}}}"
        )
    words = [
        [
            sum(index << (at % 8 * 4) for at, index in enumerate(colours) if at // 8 == half)
            for half in (0, 1)
        ]
        for colours in colour_maps
    ]
    lines.append(f"const uint32_t ct_effect_colour_maps[{len(words)}][2] = {{")
    lines.append(",\n".join("    {0x%08X,0x%08X}" % tuple(pair) for pair in words) + "\n};")
    lines.append(
        "const CtEffectPairs ct_effect_pairs[CT_OPENING_SCENE_COUNT] = {\n    "
        + ",\n    ".join(rows)
        + "\n};"
    )
    return "\n".join(lines) + "\n"


def main() -> None:
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("--directory", type=Path, default=ROOT / "build/generated")
    parser.add_argument("--jobs", type=int, default=min(6, os.cpu_count() or 1))
    args = parser.parse_args()
    runtime, out = args.directory / "opening_runtime.c", args.directory / "effect_pair_assets.c"
    sources = runtime, args.directory / "field_animation_assets.c", Path(__file__)
    stamp = hashlib.sha256(b"".join(path.read_bytes() for path in sources)).hexdigest()
    if out.exists() and stamp in out.open().readline():
        print("Effect pair tables are current")
        return
    data = ROM.read_bytes()
    rom = data[512:] if len(data) % 0x8000 == 512 else data
    count, rooms = tables(runtime, rom, args.jobs)
    out.write_text(generate_c(count, rooms, stamp))
    stored = {(keys, values) for keys, values, *_ in rooms.values() if keys}
    pairs = sum(len(keys) for keys, _ in stored)
    exact = sum(bool(value & VALUE_EXACT) for _, values in stored for value in values)
    colours = sum(len(added) for added in {room[3] for room in rooms.values()})
    print(
        f"Effect pairs: {len(rooms)} fight rooms, {len(stored)} tables, {pairs} pairs ({exact} exact), "
        f"{pairs * 6} bytes; {colours} added colours"
    )


if __name__ == "__main__":
    main()
