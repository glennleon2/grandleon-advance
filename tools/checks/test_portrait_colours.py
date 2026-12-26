"""The character portraits' new colours (tools/portrait_colours.py)."""

import unittest

import toolpath  # noqa: F401
import gba_video
import portrait_colours
from extract_assets import read_rom


class PortraitColours(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        rom = read_rom()
        cls.original = gba_video.menu_art(rom)
        cls.art = portrait_colours.menu_art(rom)

    def test_every_portrait_keeps_its_size_and_has_at_most_32_colours(self):
        for picture, palette in zip(
            self.art["portraits"], self.art["portrait_palettes"], strict=True
        ):
            self.assertEqual(len(picture), 48 * 48)
            self.assertEqual(len(palette), portrait_colours.COLOURS + 1)
            self.assertLessEqual(max(picture), portrait_colours.COLOURS)

    def test_tiles_hold_every_pixel_in_the_order_of_the_objs(self):
        picture = [(y * 48 + x) % 251 for y in range(48) for x in range(48)]
        packed = portrait_colours.tiles(picture)
        raster, at = [None] * len(picture), 0
        for left, top, width, height in portrait_colours.PIECES:
            for tile in range(width * height // 64):
                x0, y0 = left + tile * 8 % width, top + tile * 8 // width * 8
                for pixel in range(64):
                    raster[(y0 + pixel // 8) * 48 + x0 + pixel % 8] = packed[at]
                    at += 1
        self.assertEqual(raster, picture)

    def test_backdrops_are_colour_0(self):
        """The top left corner is backdrop in Robo's, Frog's and Magus's; Crono fills his picture."""
        for cid in (3, 4, 6):
            self.assertEqual(self.art["portraits"][cid][0], 0)
        self.assertGreaterEqual(min(self.art["portraits"][0]), 1)

    def test_only_the_portraits_change(self):
        for name, value in self.original.items():
            if name not in ("portraits", "portrait_palettes"):
                self.assertEqual(value, self.art[name], name)


if __name__ == "__main__":
    unittest.main()
