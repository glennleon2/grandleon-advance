"""NG+ source fixtures from unchanged original instructions and ROM tables.

Only isolated test SRAM/WRAM is changed; no live state or save is patched.
The actual ARM integration suite separately tests native FRAM/read/reset.
"""

import unittest
import toolpath  # noqa: F401
from snes_leaf import ROM, ScreenLeaf


class PlusLeaf(ScreenLeaf):
    def __init__(self):
        super().__init__()
        self.sram = bytearray(8192)

    def read(self, address, width=16):
        if address >> 16 == 0x30:
            i = address & 8191
            return self.sram[i] | (self.sram[(i + 1) & 8191] << 8 if width == 16 else 0)
        return super().read(address, width)


def item_flags(item):
    limits = (0x5A, 0x7B, 0x94, 0xBC, 0xF2)
    starts = (0, 0x5A, 0x7B, 0x94, 0xBC)
    cls = next(i for i, limit in enumerate(limits) if item < limit)
    ptr = int.from_bytes(ROM[0x3FCF0E + cls * 2 : 0x3FCF10 + cls * 2], "little")
    return ROM[0xC0000 + ptr + (item - starts[cls]) * ROM[0x3FCF18 + cls]] & 0x1E


class OriginalNewGamePlus(unittest.TestCase):
    def test_original_copy_records_exclude_roster_config_and_story(self):
        table = ROM[0x3FFBC1:0x3FFBCF]
        records = [
            tuple(
                (
                    int.from_bytes(table[i : i + 2], "little"),
                    int.from_bytes(table[i + 2 : i + 4], "little"),
                    table[i + 4],
                    int.from_bytes(table[i + 5 : i + 7], "little"),
                )
            )
            for i in (0, 7)
        ]
        self.assertEqual(records, [(0, 0x2400, 0x7E, 0x580), (0x5B0, 0x2C23, 0x7E, 0x33)])
        self.assertEqual(ROM[0x3FFBCF:0x3FFBD3], bytes((0x27, 0x28, 0x2A, 0x29)))
        self.assertEqual(ROM[0x2E6D8:0x2E6DC], bytes.fromhex("22 ed fa ff"))

    def test_magic_unlock_is_selected_file_global_1e0(self):
        for slot, base in enumerate((0x6000, 0x6A00, 0x7400)):
            c = PlusLeaf()
            c.bank = 0xFF
            c.p = 0
            c.write(0x7B, base)
            c.sram[(base + 0x7E3) & 8191] = 0x47 + slot
            c.run(0xFB3B, 0xFB47)
            self.assertEqual(c.bank7f[0x1E0], 0x47 + slot)

    def test_key_removal_uses_item_flags_and_retains_original_scan_bound(self):
        c = PlusLeaf()
        c.bank = 0xFF
        c.p = 0x30
        for i in range(1, 242):
            c.write(0x2400 + i, i, 8)
            c.write(0x2500 + i, 3, 8)
            c.write(0x7700 + i, item_flags(i), 8)
        c.write(0x24F2, 0xD6, 8)
        c.write(0x25F2, 7, 8)
        c.run(0xFB9C, 0xFBBF)
        for i in range(1, 242):
            expected = (0, 0) if item_flags(i) & 0x10 else (i, 3)
            self.assertEqual((c.read(0x2400 + i, 8), c.read(0x2500 + i, 8)), expected)
        self.assertEqual((c.read(0x24F2, 8), c.read(0x25F2, 8)), (0xD6, 7))
        self.assertEqual(c.bank7f[0x1CF], 0x10)

    def test_template_equipment_restores_stats_and_returns_prior_pieces(self):
        for character in range(7):
            c = PlusLeaf()
            c.bank = 0xC2
            c.dp = 0x400
            c.p = 0x30
            base = 0x2600 + character * 80
            c.mem[base : base + 80] = ROM[0xC0000 + character * 80 : 0xC0000 + (character + 1) * 80]
            c.write(base + 5, 456 + character)
            c.write(base + 3, 1)
            c.write(base + 7, 1, 8)
            c.write(base + 9, 40 + character, 8)
            for offset, item in (
                (0x29, 0x46 if character == 5 else 0x3D),
                (0x2A, 0xB0),
                (0x28, 0x70),
                (0x27, 0x90),
            ):
                c.write(base + offset, item, 8)
            for offset in (0x2A, 0x28, 0x27) if character == 5 else (0x29, 0x2A, 0x28, 0x27):
                c.p = 0x30  # C2/8C36 selects byte-width before each leaf.
                c.write(0x4C0, character, 8)
                c.write(0x4C9, ROM[0xC0000 + character * 80 + offset], 8)
                c.run(0x8D8F)
            c.dp = 0
            c.run(0x8D05)
            c.run(0x8D45)
            self.assertEqual(c.read(base + 3), 456 + character)
            self.assertEqual(c.read(base + 7, 8), 40 + character)
            for offset in (0x27, 0x28, 0x29, 0x2A):
                self.assertEqual(
                    c.read(base + offset, 8),
                    0x46
                    if character == 5 and offset == 0x29
                    else ROM[0xC0000 + character * 80 + offset],
                )


if __name__ == "__main__":
    unittest.main()
