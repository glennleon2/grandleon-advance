"""Check the prepared effect pair tables against the scene tables they came from."""

from pathlib import Path
import re
import unittest

import numpy as np

import toolpath  # noqa: F401
from effect_pair_tables import (
    ROM,
    ROOT,
    Room,
    Runtime,
    VALUE_EXACT,
    VALUE_RANK_SHIFT,
    WORD_BITS,
    exact_row,
    pair_cells,
    room_table,
    rooms_with_fights,
)

GENERATED = ROOT / "build/generated"


def stored_tables(path: Path):
    text = path.read_text()
    arrays = {
        name: tuple(map(int, values.split(",")))
        for name, values in re.findall(r"(ct_effect_pair_\w+)\[\d+\] = \{([\d,]+)\};", text)
    }
    words = [
        tuple(int(word, 16) for word in pair) for pair in re.findall(r"\{(0x\w+),(0x\w+)\}", text)
    ]
    colours = [tuple(pair[at // 8] >> (at % 8 * 4) & 15 for at in range(16)) for pair in words]
    maps = {
        name: tuple(
            (int(move), colours[int(number)])
            for move, number in re.findall(r"\{(\d+),0,(\d+)\}", values)
        )
        for name, values in re.findall(r"(ct_effect_maps_\d+)\[\d+\] = \{(.*)\};", text)
    }
    added = {
        name: tuple(
            (int(entry), int(source)) for entry, source in re.findall(r"\{(\d+),(\d+)\}", values)
        )
        for name, values in re.findall(r"(ct_effect_colours_\d+)\[\d+\] = \{(.*)\};", text)
    }
    rows = re.findall(
        r"\{(\w+),(\w+),(\w+),(\w+),(\d+),(\d+),(\d+),(\d+)\}",
        text[text.index("ct_effect_pairs[") :],
    )
    return [
        (arrays[keys], arrays[values], maps.get(moves, ()), added.get(colours, ()), int(peak))
        if keys != "0"
        else None
        for keys, values, moves, colours, _, peak, _, _ in rows
    ]


def room_with_colours(runtime, index, added):
    """A room with the added colours in place, each checked to land on an entry nothing draws with."""
    room = Room(runtime, index)
    for entry, source in added:
        row, column = divmod(entry, 16)
        assert column in room.free[row], (index, entry)
        room.free[row].remove(column)
        room.words[row, column] = room.words[source // 16, source % 16]
        room.colours[row, column] = room.colours[source // 16, source % 16]
    return room


class EffectPairTables(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.runtime = Runtime(GENERATED / "opening_runtime.c")
        cls.tables = stored_tables(GENERATED / "effect_pair_assets.c")

    def test_every_scene_has_a_row(self):
        self.assertEqual(len(self.tables), len(self.runtime.scenes))

    def test_keys_ascend_and_ranks_are_distinct(self):
        for table in filter(None, self.tables):
            keys, values, *_ = table
            self.assertEqual(list(keys), sorted(set(keys)))
            self.assertEqual(
                sorted(value >> VALUE_RANK_SHIFT for value in values), list(range(len(keys)))
            )

    def test_added_colours_use_free_entries(self):
        for index in [k for k, table in enumerate(self.tables) if table and table[3]][::12]:
            room_with_colours(self.runtime, index, self.tables[index][3])

    def test_exact_rows_hold_every_colour(self):
        for index in [k for k, table in enumerate(self.tables) if table][::12]:
            room = room_with_colours(self.runtime, index, self.tables[index][3])
            for key, value in zip(*self.tables[index][:2]):
                front, back = key >> 16, key & 0xFFFF
                top, under = room.tile(front), room.tile(back)
                cells = [
                    (entry >> 12, np.bincount(pixels.ravel(), minlength=16) * (np.arange(16) > 0))
                    for entry, pixels in ((front, top), (back, under * (top == 0)))
                ]
                row = exact_row(room, cells)
                self.assertEqual(row is not None, bool(value & VALUE_EXACT))
                if row is not None:
                    self.assertEqual(row, value & 15)
                    self.check_exact_colours(room, dict(self.tables[index][2]), cells, row)

    def check_exact_colours(self, room, maps, cells, row):
        for source, counts in cells:
            colours = maps.get(source << 4 | row, range(16))
            for used in np.nonzero(counts)[0]:
                self.assertEqual(room.words[source, used], room.words[row, colours[used]])

    def test_nearest_colours_do_not_cycle(self):
        for index in [
            k
            for k, table in enumerate(self.tables)
            if table and self.runtime.colour_cycles[k].any()
        ][::4]:
            keys, values, moves, added, _ = self.tables[index]
            room, maps = room_with_colours(self.runtime, index, added), dict(moves)
            for key, value in zip(keys, values):
                row = value & 15
                for source, counts in pair_cells(room, key >> 16, key & 0xFFFF):
                    colours = maps.get(source << 4 | row, range(16))
                    for used in np.nonzero(counts)[0]:
                        target = room.words[row, colours[used]]
                        self.assertTrue(
                            target >> WORD_BITS == 0 or target == room.words[source, used],
                            (index, key),
                        )

    def test_tables_are_reproducible(self):
        rom = ROM.read_bytes()
        rooms = rooms_with_fights(self.runtime, rom[512:] if len(rom) % 0x8000 == 512 else rom)
        index, fights = next((k, views) for k, views in rooms if self.tables[k] and views)
        self.assertEqual(room_table(Room(self.runtime, index), fights), self.tables[index])


if __name__ == "__main__":
    unittest.main()
