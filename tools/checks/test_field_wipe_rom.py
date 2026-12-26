"""Replay FF92–95 in the original field and check the C3 wipe fixtures."""

import unittest

import toolpath  # noqa: F401
from roms import snes_rom
from extract_assets import read_rom
from extract_sequence_streams import Capture

ROM_PATH = snes_rom()
HASHES = (0x496DBBD7, 0x3BEDF9EC, 0x842BE9F7, 0x9C39F8A8)


class OriginalWipes(unittest.TestCase):
    def test_output_pages_and_exit_shadows(self):
        read_rom(ROM_PATH)
        for selector, expected in zip(range(0x92, 0x96), HASHES):
            with self.subTest(selector=hex(selector)):
                self.check_wipe(selector, expected)

    def check_wipe(self, selector, expected):
        capture = Capture(ROM_PATH, {"selector": f"{selector:02X}"}, {})
        try:
            capture.begin()
            w = capture.step().wram
            self.assertEqual(w[0x350:0x352], bytes((1 + (selector & 1), 0)))
            digest = 2166136261
            for visit in range(1, 32):
                w = capture.step().wram
                self.assertEqual(w[0x351], visit)
                output = 0x117C8 if visit & 1 else 0x118A8
                accumulator = w[0x11988:0x11A68]
                self.assertEqual(w[output : output + 224], accumulator)
                for value in accumulator:
                    digest = ((digest ^ value) * 16777619) & 0xFFFFFFFF
            self.assertEqual(digest, expected)
            w = capture.step().wram
            self.assertEqual(w[0x351], 0)
            self.assertEqual(w[0x119], 0 if selector >= 0x94 else 15)
            self.assertEqual(w[0x11522:0x11524], bytes([23 if selector >= 0x94 else 0] * 2))
        finally:
            capture.close()


if __name__ == "__main__":
    unittest.main(verbosity=2)
