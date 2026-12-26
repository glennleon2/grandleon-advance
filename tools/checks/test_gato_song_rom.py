"""Execute the original formula0 and minimum-damage leaves for Gato's song."""

import unittest
import toolpath  # noqa: F401
from test_battle_math_rom import formula
from snes_leaf import Leaf, ROM


class OriginalGatoSong(unittest.TestCase):
    def test_original_song_record(self):
        action = ROM[0x0C6FCA + 16 * 11 : 0x0C6FCA + 17 * 11]
        self.assertEqual(action, bytes.fromhex("0040030010FFFF000000FF"))
        header = ROM[0x0C7AC9 + action[4] * 12 : 0x0C7AC9 + (action[4] + 1) * 12]
        self.assertEqual(header, bytes.fromhex("030120393900003000000080"))
        self.assertEqual(header[7] & 0x26, 0x20)  # cannot miss, no status rider

    def test_original_zero_power_formula(self):
        for seed in (0, 1, 2, 7, 9, 255):
            with self.subTest(seed=seed):
                self.assertEqual(formula(0, 0, 0, 0, 1, seed), (0, 0, (seed + 1) & 255))
        for power_stat, seed, bonus, cursor in (
            (5, 0, 1, 1),
            (99, 0, 27, 1),
            (99, 1, 22, 2),
            (99, 255, 12, 0),
        ):
            self.assertEqual(formula(0, 0, power_stat, 0, 1, seed), (0, bonus, cursor))
        for defence in (0, 16, 127, 255):
            core = Leaf()
            core.write(0x16, 0)
            core.write(0x18, defence)
            core.write(0xB2BE, 0, 8)
            core.write(0xB1F6, 0x180)
            core.run(0xDCAD, 0xDCFD)
            self.assertEqual(core.read(0xAD89), 1)


if __name__ == "__main__":
    unittest.main()
