"""Execute original C0:3CBC/3CC5 waits against every output-port byte."""

import unittest
import toolpath  # noqa: F401
from snes_leaf import Leaf


class OriginalAudioWaits(unittest.TestCase):
    def test_fade_wait_parks_until_port_one_is_zero_and_always_yields(self):
        for value in range(256):
            c = Leaf()
            c.bank = 0xC0
            c.y = 0x1234
            c.p = 0x21
            c.write(0x2141, value, 8)
            c.run(0x3CBC)
            self.assertEqual(c.x, 0x1234 + (value == 0))
            self.assertFalse(c.p & 1)
            self.assertEqual(c.read(0x2141, 8), value)

    def test_song_wait_ignores_effect_voices_in_high_nibble(self):
        for value in range(256):
            c = Leaf()
            c.bank = 0xC0
            c.y = 0xABCD
            c.p = 0x21
            c.write(0x2143, value, 8)
            c.run(0x3CC5)
            self.assertEqual(c.x, 0xABCD + ((value & 15) == 0))
            self.assertFalse(c.p & 1)
            self.assertEqual(c.read(0x2143, 8), value)


if __name__ == "__main__":
    unittest.main(verbosity=2)
