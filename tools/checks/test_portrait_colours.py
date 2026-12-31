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

    def test_aylas_and_kinos_irises_are_blue(self):
        import make_dialogue_portraits as dialogue

        irises = {"ayla": ((11, 17), (11, 18), (20, 17), (20, 18)), "kino": ((10, 17), (17, 18))}
        for name, places in irises.items():
            picture, levels = dialogue.portrait_picture(name)
            for x, y in places:
                red, green, blue = levels[picture[y, x]]
                self.assertGreater(blue, green, name)
                self.assertGreater(green, red, name)

    def test_dialogue_eyes_keep_dark_pupils_and_bright_glints(self):
        import make_dialogue_portraits as dialogue

        eyes = {
            "ayla": (((12, 17), (19, 17)), ((10, 17), (21, 17))),
            "kino": (((11, 16), (16, 17)), ((10, 16), (17, 17))),
        }
        for name, (pupils, glints) in eyes.items():
            picture, levels = dialogue.portrait_picture(name)
            for x, y in pupils:
                self.assertLess(max(levels[picture[y, x]]), 112, name)
            for x, y in glints:
                self.assertGreater(min(levels[picture[y, x]]), 208, name)

    def test_aylas_menu_irises_are_blue_and_keep_dark_pupils(self):
        pixels = self.art["portraits"][5]
        palette = self.art["portrait_palettes"][5]
        for x, y in ((22, 25), (25, 25), (23, 26), (24, 26), (11, 28), (12, 29)):
            word = palette[pixels[y * 48 + x]]
            red, green, blue = word & 31, word >> 5 & 31, word >> 10 & 31
            self.assertGreater(blue, green)
            self.assertGreater(green, red)
        for x, y in ((23, 25), (24, 25)):
            word = palette[pixels[y * 48 + x]]
            self.assertLess(max(word & 31, word >> 5 & 31, word >> 10 & 31), 14)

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

    def test_the_epoch_is_the_ds_ship_without_its_backdrop(self):
        source, palette = portrait_colours.ds_epoch()
        picture = self.art["portraits"][portrait_colours.EPOCH_FACE]
        clear = (0, *portrait_colours.EPOCH_BACKDROP)
        self.assertEqual(
            [pixel for pixel in picture if pixel], [pixel for pixel in source if pixel not in clear]
        )
        for corner in (0, 47, 47 * 48, 48 * 48 - 1):
            self.assertEqual(picture[corner], 0)
        colours = self.art["portrait_palettes"][portrait_colours.EPOCH_FACE]
        self.assertEqual(colours[:16], list(palette))

    def test_only_the_portraits_change(self):
        for name, value in self.original.items():
            if name not in ("portraits", "portrait_palettes"):
                self.assertEqual(value, self.art[name], name)


if __name__ == "__main__":
    unittest.main()
