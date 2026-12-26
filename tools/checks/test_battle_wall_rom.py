"""Verify the independent battle-wall plane against ROM properties and code."""

import unittest

import toolpath  # noqa: F401
from extract_opening_assets import maps, sprites
from snes_leaf import Leaf, ROM


def source_properties(scene):
    header = ROM[0x360000 + scene * 14 : 0x36000E + scene * 14]
    index = int.from_bytes(header[4:6], "little")
    data = maps.lz_decompress(ROM, sprites.get_entries_3byte(ROM, maps.MAP_PTRS, 202)[index])
    size, flags = data[:2]
    widths = [((size >> 0) & 3) * 16 + 16, ((size >> 4) & 3) * 16 + 16, (flags & 3) * 16 + 16]
    heights = [
        ((size >> 2) & 3) * 16 + 16,
        ((size >> 6) & 3) * 16 + 16,
        ((flags >> 2) & 3) * 16 + 16,
    ]
    count = max(widths[:2]) * max(heights[:2])
    position = 6 + sum(w * h for w, h in zip(widths[:2], heights[:2]))
    if flags & 128:
        position += widths[2] * heights[2]
    records = []
    while len(records) < count:
        record = data[position : position + 3]
        position += 3
        repeat = 1
        if record[0] & 128:
            repeat = data[position] or 256
            position += 1
        records.extend([record] * repeat)
    return records[:count]


class OriginalBattleWalls(unittest.TestCase):
    def test_lab16_retains_every_source_wall_and_mover_flag_independently(self):
        records = source_properties(212)
        *_, movers = maps.scene_props(ROM, 212)
        self.assertEqual(sum(bool(record[1] & 128) for record in records), 2077)
        self.assertEqual(len(movers), len(records))
        for native, record in zip(movers, records):
            self.assertEqual(bool(native & 4), bool(record[1] & 128))
            self.assertEqual(bool(native & 1), bool(record[2] & 128))
            self.assertEqual(bool(native & 2), bool(record[2] & 16))

    def test_original_grid_builder_keeps_both_planes(self):
        cpu = Leaf()
        cpu.bank = 0xCC
        cpu.p = 0x20
        for cell in range(256):
            cpu.write(0x2A23 + cell, 0x80 if cell & 1 else 0, 8)
            cpu.write(0x2B23 + cell, 0x80 if cell & 2 else 0, 8)
        cpu.run(0xE49F, 0xE4BA)
        self.assertEqual(
            list(cpu.mem[0x7BFD:0x7CFD]),
            [(0x80 if cell & 1 else 0) | (0x40 if cell & 2 else 0) for cell in range(256)],
        )

    def test_original_grid_probe_waives_only_the_wall_plane(self):
        for flags in (0, 0x40, 0x80, 0xC0):
            for waived in (0, 1):
                cpu = Leaf()
                cpu.bank = 0xC1
                cpu.p = 0x20
                cpu.write(0x80, 3)
                for address, value in ((0x975A, 64), (0x9765, 64), (0x9770, 71), (0x977B, 71)):
                    cpu.write(address + 3, value, 8)
                cpu.write(0x7BFD + 0x44, flags, 8)
                cpu.write(0x9875, waived, 8)
                cpu.run(0x2926)
                self.assertEqual(
                    cpu.a & 255, 0xFF if flags & 0x40 or flags & 0x80 and not waived else 0
                )


if __name__ == "__main__":
    unittest.main(verbosity=2)
