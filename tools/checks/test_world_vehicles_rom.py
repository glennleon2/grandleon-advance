"""Execute original vehicle leaves in isolated65816 scratch RAM.

The native object tests separately cover GBA movement and handoff. These
fixtures check the source boarding/count/leave decisions and era tables;
neither suite establishes earned vehicle or ending progression.
"""

import unittest

import toolpath  # noqa: F401
from test_world_operations_rom import WorldLeaf
from extract_assets import read_rom
import extract_opening_assets as opening
import checkpoints


def board(module=0, kind=2, count=0, party=(0, 1, 2)):
    c = WorldLeaf()
    c.p = 0x20
    c.write(0x27C, 1, 8)
    c.write(0x27E, module, 8)
    c.write(0x28F, kind, 8)
    c.write(0x100, 0x1F0 if kind == 2 else 0x1F3)
    c.write(0x29F, 0x1F0)
    c.write(0x283, 440)
    c.write(0x285, 280)
    c.write(0x290 if kind == 2 else 0x29A, 440)
    c.write(0x292 if kind == 2 else 0x29C, 280)
    c.write(0x294 if kind == 2 else 0x29E, 0xA0 | count if kind == 2 else 0x80 | count, 8)
    c.write(0x1BA6, 0xD5, 8)
    c.write(0xF8, 0x80)
    for i, member in enumerate(party):
        c.write(0x2980 + i, member, 8)
    return c


class OriginalWorldVehicles(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rom = read_rom()

    def test_original_boarding_chooses_present_vehicle_and_clears_entry_state(self):
        for kind in (2, 3):
            c = board(kind=kind)
            c.write(0x1B58, 0x55)
            c.write(0x1B32, 0x100)
            c.run(0x309E)
            self.assertEqual((c.read(0x27E, 8), c.read(0x28F, 8), c.read(0x27F, 8)), (4, kind, 0))
            self.assertEqual(
                (c.read(0x1B58), c.read(0x1B32), c.read(0x1B34), c.read(0x1B36)),
                (0, 65535, 65535, 65535),
            )

    def test_original_boarding_requires_a_same_world_and_overlap(self):
        for change in ("button", "world", "x", "entry", "screen"):
            c = board()
            if change == "button":
                c.write(0xF8, 0)
            elif change == "world":
                c.write(0x29F, 0x1F1)
            elif change == "x":
                c.write(0x283, 600)
            elif change == "entry":
                c.write(0x280, 1, 8)
            else:
                c.write(0x27C, 8, 8)
            c.run(0x309E)
            self.assertEqual(c.read(0x27E, 8), 0, change)

    def test_original_party_count_masks_empty_seats(self):
        for kind in (2, 3):
            for party in ((0, 0x80, 0x80), (0, 1, 0x80), (0, 1, 2)):
                for count in range(4):
                    c = board(4, kind, count, party)
                    c.run(0x309E)
                    self.assertEqual(
                        c.read(0x27E, 8), kind if count == sum(m < 128 for m in party) else 4
                    )

    def test_original_disembark_waits_for_every_member(self):
        for kind, flags in ((2, 0x294), (3, 0x29E)):
            c = board(kind, kind)
            c.run(0x309E)
            self.assertEqual(c.read(0x27E, 8), 5)
            for count in range(4):
                c = board(5, kind, count)
                c.run(0x309E)
                self.assertEqual(
                    (c.read(0x27E, 8), c.read(0x28F, 8)), (5, kind) if count else (0, 0)
                )

    def test_source_era_tables_and_needle_angles(self):
        def w(a):
            return int.from_bytes(self.rom[a : a + 2], "little")

        self.assertEqual(
            [w(0x26C97 + i * 2) for i in range(7)],
            [0x1D9, 0x1F2, 0x1F7, 0x1F0, 0x1F1, 0x1F4, 0x1F3],
        )
        self.assertEqual(
            [w(0x26CA5 + i * 2) for i in range(7)],
            [0x1D9, 0x1F2, 0x1F7, 0x1F0, 0x1F1, 0x1F6, 0x1F3],
        )
        self.assertEqual(
            [w(0x26CB3 + i * 2) for i in range(7)], [0xFF80, 0, 100, 204, 304, 408, 512]
        )
        self.assertEqual(self.rom[0x6F5E0:0x6F640], b"\0\0" + b"\xff\x7f" * 31 + b"\0" * 32)

    def test_party_graphics_and_palettes_have_original_copy_ranges(self):
        packet = opening.packet(self.rom, 0x6FDF0, 0)
        pal = opening.packet(self.rom, 0x6FEA0, 0)
        self.assertEqual(len(packet), 8192)
        self.assertGreaterEqual(len(pal), 7 * 32)
        for member in range(7):
            self.assertEqual(len(packet[member * 1024 : member * 1024 + 1024]), 1024)
            self.assertEqual(len(packet[0x1C00 + member * 64 : 0x1C40 + member * 64]), 64)
            self.assertEqual(len(packet[0x1E00 + member * 64 : 0x1E40 + member * 64]), 64)

    def test_prepared_vehicle_exports_use_version3_original_records(self):
        for name, kind in (("epoch-world", 2), ("dactyl-world", 3)):
            battery, provenance = checkpoints.prepare_named_save(name)
            self.assertEqual(len(battery), 32768)
            self.assertEqual(int.from_bytes(battery[4:6], "little"), 3)
            self.assertEqual(int.from_bytes(battery[6:8], "little"), 4723)
            extra = battery[24 + 4704 : 24 + 4723]
            base = 0 if kind == 2 else 10
            self.assertEqual(extra[2 + base + 4], 0xA0 if kind == 2 else 0x80)
            self.assertIn("Prepared", provenance["scope"])

    def test_original_region_nibbles_and_epoch_landing_song(self):
        for era in range(8):
            descriptor = self.rom[
                0x60000
                + int.from_bytes(self.rom[0x6FD00 + era * 2 : 0x6FD02 + era * 2], "little") :
            ]
            regions = opening.packet(self.rom, 0x6FFA0, descriptor[19])
            self.assertEqual(len(regions), 3072)
            for col, row in ((0, 0), (1, 0), (47, 21), (48, 22), (94, 63), (95, 63)):
                c = WorldLeaf()
                c.p = 0x20
                c.mem[0x7200:0x7E00] = regions
                c.write(0, col, 8)
                c.write(1, row, 8)
                c.run(0x62ED)
                packed = regions[row * 48 + (col >> 1)]
                self.assertEqual(c.a, packed & 15 if col & 1 else packed >> 4)
            for hold in (False, True):
                c = WorldLeaf()
                c.p = 0x20
                c.mem[0x7200:0x7E00] = regions
                c.write(0xE3, 32, 8)
                c.write(0xE7, 24, 8)
                c.bank7f[0x1ED] = int(hold)
                c.write(0x29AE, 0x3A, 8)
                for region in range(8):
                    c.write(0x1B9B + region, 0x20 + region, 8)
                c.run(0x2F4E)
                packed = regions[19 * 48 + 12]
                expected = 0x3A if hold else 0x20 + (packed >> 4)
                self.assertEqual(
                    (c.read(0x2AE, 8), c.read(0x1E00, 8), c.read(0x1E01, 8)),
                    (expected, 0x10, expected),
                )


if __name__ == "__main__":
    unittest.main(verbosity=2)
