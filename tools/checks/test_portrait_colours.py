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

    def test_every_portrait_keeps_its_size_and_leaves_colour_0_unused(self):
        for picture, palette in zip(
            self.art["portraits"], self.art["portrait_palettes"], strict=True
        ):
            self.assertEqual(len(picture), 48 * 48)
            self.assertEqual(len(palette), 16)
            self.assertGreaterEqual(min(picture), 1)
            self.assertLess(max(picture), 16)

    def test_backdrops_stay_solid_in_the_rom_colour(self):
        """The top left corner is backdrop in Robo's, Frog's and Magus's."""
        for cid in (3, 4, 6):
            colours = [
                art["portrait_palettes"][cid][art["portraits"][cid][0]]
                for art in (self.original, self.art)
            ]
            self.assertEqual(colours[0], colours[1])

    def test_only_the_portraits_change(self):
        for name, value in self.original.items():
            if name not in ("portraits", "portrait_palettes"):
                self.assertEqual(value, self.art[name], name)


if __name__ == "__main__":
    unittest.main()
