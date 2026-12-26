"""Execute untouched USA65816 stat-mutation and reaction-condition leaves.

These are scratch CPU fixtures, not writes to the ROM or a running emulator.
Native assertions use the same source records in tests/test_battle_ai.c.
"""

import unittest

import toolpath  # noqa: F401
from snes_leaf import Leaf, ROM


class OriginalLaterCombat(unittest.TestCase):
    def test_actor_stat_set_and_or(self):
        # C1/9D43 is0B after decoding its four operands. The typed native
        # destination defence3E is physically at5FAD+3E for enemy seat3.
        for old, value, merge, expected in [
            (230, 64, 0, 64),
            (0x40, 0x81, 1, 0xC1),
            (255, 0, 0, 0),
            (127, 128, 1, 255),
        ]:
            c = Leaf()
            c.write(0xB18B, 3, 8)
            c.write(0x0E, 0x3E)
            c.write(0x10, value)
            c.write(0x12, merge)
            c.write(0x5FEB, old, 8)
            c.run(0x9D43)
            self.assertEqual((c.read(0x5FEB, 8), c.read(0xB3B8, 8)), (expected, 2))

    def test_stat_move_preserves_original_sign_quirk(self):
        for old, delta, expected in [
            (240, 48, 255),
            (127, 0x81, 126),
            (200, 0x81, 0),
            (1, 0x82, 0),
            (0, 0xFF, 0),
        ]:
            c = Leaf()
            c.write(0xB18B, 3, 8)
            c.write(0x0E, 0x3E)
            c.write(0x10, delta)
            c.write(0x5FEB, old, 8)
            c.run(0x9D91)
            self.assertEqual(c.read(0x5FEB, 8), expected)

    def test_multi_stat_clamp_differs_from_op0c(self):
        # A3D1's >= branch preserves a high-bit result, unlike9D72's SBC/N.
        for old, delta, expected in [
            (200, 0x81, 199),
            (127, 0x81, 126),
            (1, 0x82, 0),
            (250, 20, 255),
            (0, 0, 0),
        ]:
            c = Leaf()
            c.y = 0x5FAD
            c.write(0x0E, 0x3E)
            c.write(0x10, delta)
            c.write(0x5FEB, old, 8)
            c.run(0xA3D1)
            self.assertEqual(c.read(0x5FEB, 8), expected)

    def test_elemental_and_magic_reaction_conditions(self):
        self.assertEqual(ROM[0xC8DEF:0xC8DF3], bytes.fromhex("15 80 00 00"))
        for element in (0, 0x10, 0x40, 0x80, 0xFF):
            c = Leaf()
            c.write(0xB1D2, 0x8DEF)
            c.write(0xB1A0, element, 8)
            c.run(0x959A, 0x8C3E)
            self.assertEqual(c.pc == 0x8C3E, bool(element & 128))
        self.assertEqual(ROM[0xC8EE1:0xC8EE5], bytes.fromhex("13 01 00 00"))
        for action_class in (0, 0x40, 0x50, 0x80, 0x90):
            c = Leaf()
            c.write(0xB1D2, 0x8EE1)
            c.write(0xB19E, action_class, 8)
            c.run(0x94D2, 0x8C3E)
            self.assertEqual(c.pc == 0x8C3E, bool(action_class & 0x10))

    def test_arbitrary_enemy_id_predicate(self):
        self.assertEqual(ROM[0xC9395:0xC9399], bytes.fromhex("1a 22 00 00"))
        for roster, expected in [
            ([34, 34], True),
            ([34, 35], False),
            ([255, 34], True),
            ([255, 255], True),
        ]:
            c = Leaf()
            c.write(0xB1D2, 0x9395)
            c.write(0xAEC6, 2, 8)
            c.mem[0xAF02:0xAF0A] = bytes(roster + [255] * 6)
            c.run(0x9656, 0x8C3E)
            self.assertEqual(c.pc == 0x8C3E, expected)


if __name__ == "__main__":
    unittest.main(verbosity=2)
