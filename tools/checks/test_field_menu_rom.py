"""Execute original65816 field restore leaves for the native menu fixtures.

This uses only scratch CPU/RAM and the unchanged supplied ROM. It does not
run or patch the GBA game, and no scratch SNES code enters the cartridge.
"""

from __future__ import annotations
import unittest
import toolpath  # noqa: F401
from snes_leaf import Leaf


class FieldLeaf(Leaf):
    def __init__(self):
        super().__init__()
        self.bank = 0xC2

    def write(self, address, value, width=16, **kwargs):
        super().write(address, value, width, **kwargs)
        # C2:8ECC uses the SNES's8x8 unsigned multiplier. No overflow or
        # timing-sensitive read occurs in the exercised flat-item branch.
        if address == 0x4203:
            super().write(0x4216, self.mem[0x4202] * self.mem[0x4203])


class OriginalFieldMenuLeaves(unittest.TestCase):
    def test_source_tonic_and_ether_flat_amounts(self):
        # C2:8ED5 is after the data-bank/flags prologue. Stop before its
        # matching epilogue; each case starts with the established M8/X8.
        for amount_source, multiplier, expected in (
            (0xB2, 1, 50),
            (0xB2, 4, 200),
            (0xB2, 10, 500),
            (0x8A, 1, 10),
            (0x8A, 3, 30),
            (0x8A, 6, 60),
        ):
            with self.subTest(source=amount_source, multiplier=multiplier):
                c = FieldLeaf()
                c.p = 0x30
                c.write(0x0DBF, amount_source, 8)
                c.write(0x0DC0, multiplier, 8)
                c.run(0x8ED5, 0x8F52)
                self.assertEqual([c.read(0x22 + i * 2) for i in range(6)], [expected] * 6)

    def test_source_hp_cap_and_full_restore(self):
        for current, maximum, amount, full, result, popup in (
            (1, 70, 50, False, 51, 50),
            (51, 70, 50, False, 70, 50),
            (70, 70, 50, False, 70, 50),
            (1, 105, 1500, False, 105, 999),
            (1, 105, 0, True, 105, 105),
        ):
            with self.subTest(current=current, maximum=maximum, amount=amount, full=full):
                c = FieldLeaf()
                c.y = 0x2600
                c.write(0x2603, current)
                c.write(0x263F, maximum)
                c.write(0x22, amount)
                c.write(0x0DBF, 0x4000 if full else 0)
                c.run(0x8E82)
                self.assertEqual((c.read(0x2603), c.read(0x0F63)), (result, popup))

    def test_source_slurp_six_reverse_rng_rolls_and_unmasked_tail(self):
        for seed, expected in (
            (0, [43, 43, 43, 48, 47, 46]),
            (250, [40, 46, 46, 48, 43, 43]),
            (255, [40, 43, 48, 40, 44, 40]),
        ):
            c = FieldLeaf()
            c.p = 0x30
            c.write(0x0DBF, 8, 8)
            c.write(0x0DC0, 5, 8)
            c.write(0x0D00, seed, 8)
            c.run(0x8ED5, 0x8F52)
            self.assertEqual([c.read(0x22 + i * 2) for i in range(6)], expected)

    def test_source_mp_reads_base_maximum_at_sheet9(self):
        for current, maximum, amount, full, result in (
            (1, 8, 10, False, 8),
            (1, 99, 10, False, 11),
            (1, 99, 0, True, 99),
        ):
            c = FieldLeaf()
            c.y = 0x2740
            c.write(0x2747, current)
            c.write(0x2749, maximum)
            c.write(0x2781, 0xFFFF)
            c.write(0x28, amount)
            c.write(0x0DBF, 0x4000 if full else 0)
            c.run(0x8EAB)
            self.assertEqual(c.read(0x2747), result)
            self.assertEqual(c.read(0x0F69), maximum if full else amount)


if __name__ == "__main__":
    unittest.main(verbosity=2)
