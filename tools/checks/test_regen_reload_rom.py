"""Execute C1/8B2C's original MP-regeneration timer reload."""

import unittest
import toolpath  # noqa: F401
from snes_leaf import Leaf, ROM


class RegenReloadRom(unittest.TestCase):
    def test_snes_reload_uses_equipment_haste_and_slow_precedence(self):
        self.assertEqual(
            ROM[0x18B2C:0x18B56],
            bytes.fromhex(
                "a9 01 99 19 b0 b9 37 b1 99 8a af bd 4d 5e bd 52 5e 89 80 f0 07 b9 37 b1 4a 99 8a af bd 4b 5e 89 20 f0 07 b9 37 b1 0a 99 8a af"
            ),
        )
        for haste, slow, expected in ((0, 0, 25), (0x80, 0, 12), (0, 0x20, 50), (0x80, 0x20, 50)):
            c = Leaf()
            c.y = 3
            c.x = 3 * 128
            c.write(0xB137 + 3, 25, 8)
            c.write(0x5E52 + c.x, haste, 8)
            c.write(0x5E4B + c.x, slow, 8)
            c.run(0x8B2C, 0x8B56)
            self.assertEqual(c.read(0xAF8A + 3, 8), expected)
            self.assertEqual(c.read(0xB019 + 3, 8), 1)


if __name__ == "__main__":
    unittest.main()
