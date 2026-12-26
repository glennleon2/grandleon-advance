"""Check procedural warp assets against independently captured original RAM."""

from __future__ import annotations
import unittest
import toolpath  # noqa: F401
from extract_assets import read_rom
from extract_warp_assets import procedural, validate_original, original_planar


class WarpAssets(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.data = procedural(read_rom())

    def test_original_graphics_and_divider(self):
        checks = validate_original(self.data)
        if not checks:
            self.skipTest("Original controller-run RAM snapshots are not installed")
        self.assertEqual({c["counter"] for c in checks}, {24, 408})

    def test_gba_object_tiles_are_lossless(self):
        source = self.data["picture"]
        packed = self.data["packed"]
        offset = 0
        for by, bx in [(0, 0), (0, 64), (64, 0), (64, 64)]:
            for ty in range(0, 64, 8):
                for tx in range(0, 64, 8):
                    for y in range(8):
                        for x in range(0, 8, 2):
                            byte = packed[offset]
                            offset += 1
                            at = (by + ty + y) * 128 + bx + tx + x
                            self.assertEqual((byte & 15, byte >> 4), (source[at], source[at + 1]))
        self.assertEqual(offset, 8192)

    def test_vram_and_object_budget(self):
        self.assertEqual(len(self.data["map"]), 16384)
        self.assertLess(max(self.data["map"]), 128)
        self.assertEqual(len(original_planar(self.data["picture"])), 8192)
        objects = self.data["objects"]
        self.assertEqual(len(objects), 64)
        for i in range(0, 64, 4):
            self.assertEqual(objects[i + 1] & 0xC000, 0xC000)
            self.assertEqual(objects[i + 2] & 0xC00, 0x800)
            self.assertLess(objects[i + 2] & 1023, 256)


if __name__ == "__main__":
    unittest.main()
