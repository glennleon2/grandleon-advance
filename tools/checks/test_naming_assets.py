"""Compare native naming BG/OBJ reconstruction to the previous bitmap pixels."""

from __future__ import annotations

import unittest

import toolpath  # noqa: F401
import port_font
from extract_assets import read_rom
import extract_shop_assets as shop
import gba_video
import portrait_colours


def unpack4(raw, width, height):
    pixels = bytearray(width * height)
    for y in range(height):
        for x in range(width):
            tile = (y // 8) * (width // 8) + x // 8
            value = raw[tile * 32 + (y & 7) * 4 + (x & 7) // 2]
            pixels[y * width + x] = (value >> ((x & 1) * 4)) & 15
    return pixels


# The renderer's name and portrait positions (src/render/render_menu_art.inc).
NAME_X = shop.NAMING_NAME_WINDOW[0] + 80
PORTRAIT_X = shop.NAMING_NAME_WINDOW[0] + 8


class NamingAssets(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rom = read_rom()
        cls.art = portrait_colours.menu_art(cls.rom)
        cls.plain = shop.naming_bases(cls.rom)
        cls.native = shop.naming_tiles(cls.rom, cls.plain)
        cls.font = port_font.glyphs()

    def background(self, colour, prompt):
        background = self.native["backgrounds"][colour]
        result = bytearray(240 * 160)
        for y in range(160):
            for x in range(240):
                tile = background["maps"][prompt][(y // 8) * 32 + x // 8]
                result[y * 240 + x] = background["tiles"][tile * 64 + (y & 7) * 8 + (x & 7)]
        return result

    def reference_window(self, pixels, colour, x0, y0, width, height):
        shape = gba_video.window_image(
            self.art, colour, width, height, gba_video.WINDOW_CROPS[colour], palette=range(8)
        )
        for y, row in enumerate(shape):
            for x, ink in enumerate(row):
                if ink is not None:
                    shade = gba_video.window_shade(y, height)
                    pixels[(y0 + y) * 240 + x0 + x] = 1 + shade * 8 + ink

    def reference_text(self, pixels, x, y, value):
        for dx, dy, ink in ((1, 1, 245), (0, 0, 241)):
            for index, char in enumerate(value):
                for column, bits in enumerate(self.font[ord(char) - 32]):
                    for row in range(8):
                        if bits & (1 << row):
                            pixels[(y + row + dy) * 240 + x + index * 6 + column + dx] = ink

    @staticmethod
    def blit(pixels, image, width, height, x0, y0, palette, flip=False):
        for y in range(height):
            for x in range(width):
                ink = image[(height - 1 - y if flip else y) * width + x]
                if ink:
                    pixels[(y0 + y) * 240 + x0 + x] = palette[ink]

    def test_both_native_maps_reconstruct_every_existing_background_pixel(self):
        for colour, plain in enumerate(self.plain):
            with self.subTest(colour=colour):
                self.assertEqual(self.background(colour, 0), plain)
                expected = bytearray(plain)
                self.reference_window(expected, colour, *shop.NAMING_PROMPT_WINDOW)
                self.reference_text(expected, 12, 82, "Enter a name, then push the")
                self.reference_text(expected, 12, 94, "Start Button.")
                self.assertEqual(self.background(colour, 1), expected)

    def test_every_theme_and_prompt_fits_the_existing_backup_and_vram_spans(self):
        for background in self.native["backgrounds"]:
            self.assertEqual(len(background["tiles"]) % 64, 0)
            tiles = len(background["tiles"]) // 64
            self.assertLessEqual(tiles, 431)
            self.assertLessEqual(tiles * 64 + 2624 + 8192, 38400)
            self.assertEqual(background["tiles"][:64], bytes(64))
            for tilemap in background["maps"]:
                self.assertEqual(len(tilemap), 1024)
                self.assertLess(max(tilemap), tiles)
        self.assertLessEqual((44 + 6 * 2 + 1) * 32, 2624)
        self.assertLess(0x10000 + 2624, 0x14000)

    def test_native_portrait_pieces_icons_and_descender_glyphs_preserve_source_pixels(self):
        for cid, packed in enumerate(self.native["portraits"]):
            raster = bytearray(48 * 48)
            for x0, y0, w, h, tile in (
                (0, 0, 32, 32, 0),
                (32, 0, 16, 32, 16),
                (0, 32, 32, 16, 24),
                (32, 32, 16, 16, 32),
            ):
                image = unpack4(packed[tile * 32 : tile * 32 + w * h // 2], w, h)
                for y in range(h):
                    raster[(y0 + y) * 48 + x0 : (y0 + y) * 48 + x0 + w] = image[y * w : (y + 1) * w]
            self.assertEqual(raster, bytes(self.art["portraits"][cid]))
        hand = unpack4(self.native["icons"][0], 16, 16)
        for y in range(16):
            self.assertEqual(
                hand[y * 16 : (y + 1) * 16],
                bytes(self.art["hand"][y * 16 + 3 : (y + 1) * 16]) + bytes(3),
            )
        self.assertEqual(unpack4(self.native["icons"][1], 16, 16), bytes(self.art["arrow"]))
        self.assertTrue(any(bits & 128 for char in "gjpqy" for bits in self.font[ord(char) - 32]))
        self.assertEqual(len(self.native["glyphs"]), 96)
        for index, data in enumerate(self.font[:96]):
            expected = bytearray(8 * 16)
            for dx, dy, ink in ((1, 1, 1), (0, 0, 2)):
                for x, bits in enumerate(data):
                    for y in range(8):
                        if bits & (1 << y):
                            expected[(y + dy) * 8 + x + dx] = ink
            self.assertEqual(unpack4(self.native["glyphs"][index], 8, 16), expected)

    def test_composed_hardware_layers_match_bitmap_colours_for_all_portraits_and_designs(self):
        # This reconstructs the C renderer's OBJ shapes and precedence,
        # independently of the former bitmap palette-index compositing.
        for colour in range(8):
            for cid in range(7):
                for prompt in (0, 1):
                    name = "gjpqy" if cid & 1 else "Crono"
                    cursor = (cid * 13 + colour) % 80
                    slot = 4 if cid & 1 else 0
                    x = NAME_X + slot * 6 - 5
                    source = self.background(colour, prompt)
                    old_indices = bytearray(source)
                    self.blit(
                        old_indices,
                        self.art["portraits"][cid],
                        48,
                        48,
                        PORTRAIT_X,
                        4,
                        list(range(129, 145)),
                    )
                    self.reference_text(old_indices, NAME_X, 26, name)
                    for i in range(len(name), 6):
                        x0 = NAME_X + i * 6
                        old_indices[35 * 240 + x0 : 35 * 240 + x0 + 5] = bytes(
                            (241, 241, 241, 241, 245)
                        )
                        old_indices[36 * 240 + x0 + 1 : 36 * 240 + x0 + 6] = bytes([245] * 5)
                    self.blit(
                        old_indices, self.art["arrow"], 16, 16, x, 8, list(range(161, 177)), True
                    )
                    self.blit(old_indices, self.art["arrow"], 16, 16, x, 37, list(range(161, 177)))
                    if not prompt:
                        hand = b"".join(
                            bytes(self.art["hand"][y * 16 + 3 : (y + 1) * 16]) + bytes(3)
                            for y in range(16)
                        )
                        self.blit(
                            old_indices,
                            hand,
                            16,
                            16,
                            18 + (cursor % 10) * 20,
                            61 + (cursor // 10) * 12,
                            list(range(161, 177)),
                        )
                    old_palette = list(self.native["bg_palettes"][colour])
                    for index in range(1, 16):
                        old_palette[129 + index] = self.art["portrait_palettes"][cid][index]
                    expected = [old_palette[index] for index in old_indices]
                    actual = [self.native["bg_palettes"][colour][index] for index in source]
                    objects = []
                    if not prompt:
                        objects.append(
                            (
                                unpack4(self.native["icons"][0], 16, 16),
                                16,
                                16,
                                18 + (cursor % 10) * 20,
                                61 + (cursor // 10) * 12,
                                self.native["obj_palettes"][7],
                                False,
                            )
                        )
                    for y, flip in ((8, True), (37, False)):
                        objects.append(
                            (
                                unpack4(self.native["icons"][1], 16, 16),
                                16,
                                16,
                                x,
                                y,
                                self.native["obj_palettes"][7],
                                flip,
                            )
                        )
                    for i, char in enumerate(name):
                        objects.append(
                            (
                                unpack4(self.native["glyphs"][ord(char) - 32], 8, 16),
                                8,
                                16,
                                NAME_X + i * 6,
                                26,
                                self.native["obj_palettes"][8],
                                False,
                            )
                        )
                    for i in range(len(name), 6):
                        objects.append(
                            (
                                unpack4(self.native["underline"], 8, 8),
                                8,
                                8,
                                NAME_X + i * 6,
                                35,
                                self.native["obj_palettes"][8],
                                False,
                            )
                        )
                    packed = self.native["portraits"][cid]
                    for px, py, w, h, tile in (
                        (PORTRAIT_X, 4, 32, 32, 0),
                        (PORTRAIT_X + 32, 4, 16, 32, 16),
                        (PORTRAIT_X, 36, 32, 16, 24),
                        (PORTRAIT_X + 32, 36, 16, 16, 32),
                    ):
                        objects.append(
                            (
                                unpack4(packed[tile * 32 : tile * 32 + w * h // 2], w, h),
                                w,
                                h,
                                px,
                                py,
                                self.native["obj_palettes"][cid],
                                False,
                            )
                        )
                    for arguments in reversed(objects):
                        self.blit(actual, *arguments)
                    self.assertEqual(actual, expected, (colour, cid, prompt))


if __name__ == "__main__":
    unittest.main(verbosity=2)
