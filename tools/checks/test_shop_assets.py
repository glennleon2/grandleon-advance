"""Independent checks for shop text and cartridge equipment preview assets."""

import re
import unittest
import toolpath  # noqa: F401
from extract_assets import read_rom
import extract_shop_assets as shop
import item_type_icons
from item_details import LINE_PIXELS, pixel_width
import sprites
import maps


class ShopAssets(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rom = read_rom()
        cls.data = shop.decode(cls.rom)

    def test_stored_descriptions_and_unprefixed_names(self):
        d = self.data
        self.assertEqual(len(d["descriptions"]), 242)
        self.assertEqual(sum(not s for s in d["descriptions"]), 135)
        self.assertEqual(d["descriptions"][149], "Speed +1")
        self.assertEqual(d["descriptions"][150], "Strike +2")
        self.assertEqual(d["descriptions"][161], "Maximum HP up by 50%")
        self.assertEqual(d["names"][1:4], ["Wooden Sword", "Bronze Blade", "Steel Saber"])
        self.assertEqual(d["names"][17], "Bronze Bowgun")
        self.assertEqual((d["names"][144], d["descriptions"][144]), ("Vynega Underpants", "???"))
        self.assertEqual(
            (d["names"][181], d["descriptions"][181]), ("Mayon\u00e9's Bra", "Magic Defense +12")
        )
        self.assertTrue(all(len(n) <= 17 and "<" not in n for n in d["names"]))
        self.assertEqual(max(map(len, d["descriptions"])), 38)

    def test_names_and_descriptions_have_spaces_between_words(self):
        d = self.data
        for text in d["names"] + d["descriptions"]:
            with self.subTest(text=text):
                self.assertNotRegex(text, "[a-z][A-Z]")
                self.assertLessEqual(pixel_width(text), LINE_PIXELS)
        self.assertEqual(d["names"][34], "Pico Magnum")
        self.assertEqual(d["names"][125], "Bronze Helm")

    def test_details_follow_the_item_and_fit_one_line(self):
        d = self.data
        self.assertEqual(len(d["details"]), 242)
        for item, (name, details) in enumerate(zip(d["names"], d["details"])):
            with self.subTest(item=item):
                self.assertEqual(bool(details), bool(name.strip()))
                self.assertLessEqual(pixel_width(details), LINE_PIXELS)
                self.assertNotIn("bustier", details)
        self.assertEqual(d["details"][41], "A mighty weapon that alters gravity.")
        self.assertEqual(d["details"][144], "Disgusting pants that reek of Vynega.")
        self.assertEqual(d["details"][181], "Mayon\u00e9's favorite bra.")
        self.assertEqual(d["details"][189], "Medicine that restores a small amount of HP.")

    def test_menu_lines_say_everything_once(self):
        d = self.data
        lines = dict(zip(d["names"], d["lines"]))
        self.assertEqual(lines["Elixir"], "Medicine that fully restores HP and MP.")
        self.assertEqual(lines["Wooden Sword"], "A sturdy hardwood blade.")
        for name, line, effect in zip(d["names"], d["lines"], d["descriptions"]):
            with self.subTest(name=name):
                self.assertLessEqual(pixel_width(line), LINE_PIXELS)
                # Every stat bonus of the effect text survives in the line.
                for amount in re.findall(r"\+\d+", effect):
                    self.assertIn(amount if name.split()[-1] != "Capsule" else "by 1", line)

    def test_equipment_icons_retain_snes_bitplane_pixels(self):
        # Repack each decoded row independently; the original 16 source
        # bytes must survive, including the sword/bow/gun and shield icons.
        r = self.rom
        for code, image in enumerate(self.data["icons"][:-1], 0x20):
            self.assertEqual(len(image), 64)
            repacked = []
            for y in range(8):
                for plane in range(2):
                    row = 0
                    for x in range(8):
                        row = (row << 1) | ((image[y * 8 + x] >> plane) & 1)
                    repacked.append(row)
            self.assertEqual(bytes(repacked), r[0x3F8C60 + code * 16 : 0x3F8C70 + code * 16])
        self.assertNotEqual(self.data["icons"][0], self.data["icons"][1])
        self.assertTrue(any(self.data["icons"][14]))

    def test_star_is_redrawn_without_the_soft_edge(self):
        star = self.data["icons"][-1]
        rows = ["".join(".#+O"[star[y * 8 + x]] for x in range(8)) for y in range(8)]
        self.assertEqual(
            rows,
            [
                "...O....",
                "...O#...",
                "OOOOOOO.",
                ".OOOOO##",
                "..OOO##.",
                ".OO#OO..",
                ".O##.O#.",
                "..#...#.",
            ],
        )

    def test_only_a_leap_has_air_under_it(self):
        lifted = [f for f in self.data["party_frames"] if f["air"]]
        self.assertEqual(
            [(f["character"], -f["y"], f["air"]) for f in lifted], [(1, 42, 29), (1, 43, 29)]
        )

    def test_menu_comparison_operands_use_distinct_original_tables(self):
        d = self.data
        self.assertEqual(d["stat_offsets"], [0, 2, 1, 4, 5, 3, 6])
        self.assertEqual(d["stat_caps"], [99, 16, 99, 99, 99, 99, 99])
        self.assertEqual(d["power"][1:4], [3, 7, 15])
        self.assertEqual(d["bonus"][149:151], [1, 2])
        self.assertEqual(len(d["ayla_power"]), 100)
        self.assertTrue(all(0 <= n < 23 for n in d["bonus"]))

    def test_compact_menu_poses_preserve_original_units_and_feet(self):
        r = self.rom
        _, gfx, _, assembly = sprites.parse_tables(r)
        for f in self.data["party_frames"]:
            c = f["character"]
            header = sprites.read_header(r, c)
            tiles = list(
                maps.decode_tiles(sprites.read_sprite_graphics(r, gfx, header["bitmap"]), 4)
            )
            chips, offsets, units = sprites.assembly_frame(r, assembly, header, f["assembly"])
            expected = {}
            for unit in range(units):
                ox, oy = offsets[unit]
                for corner, (cx, cy) in sprites.CHIP_LOCAL.items():
                    word = chips[unit * 4 + corner]
                    ti = word & 1023
                    if ti >= len(tiles):
                        continue
                    tile = tiles[ti]
                    for y in range(8):
                        for x in range(8):
                            ink = tile[
                                (7 - y if word & 0x8000 else y) * 8
                                + (7 - x if word & 0x4000 else x)
                            ]
                            if ink:
                                expected.setdefault((ox + cx + x, oy + cy + y), ink)
            actual = {
                (i % f["width"] + f["x"], i // f["width"] + f["y"]): ink
                for i, ink in enumerate(f["pixels"])
                if ink
            }
            self.assertEqual(actual, expected)
            self.assertEqual((17 + f["x"]) % 4, 0)
            self.assertEqual(f["width"] % 4, 0)
            self.assertGreaterEqual(17 + f["x"], 0)
            self.assertLessEqual(177 + f["x"] + f["width"], 240)
            # Complete Marle jump heads fit the enlarged56px party panel.
            self.assertGreaterEqual(151 + f["y"], 107)
            self.assertLessEqual(151 + f["y"] + f["height"], 158)

    def test_four_pixel_mask_blit_matches_per_pixel_reference(self):
        words = {
            int.from_bytes(f["pixels"][p : p + 4], "little")
            for f in self.data["party_frames"]
            for p in range(0, len(f["pixels"]), 4)
        }
        for base in (177, 193, 209):
            for pixels in words:
                high = (pixels + 0x7F7F7F7F) & 0x80808080
                mask = high | (high - (high >> 7))
                background = 0x81726354
                actual = (background & ~mask) | ((pixels + base * 0x01010101) & mask)
                expected = bytearray(background.to_bytes(4, "little"))
                for i, ink in enumerate(pixels.to_bytes(4, "little")):
                    if ink:
                        expected[i] = base + ink
                self.assertEqual(actual, int.from_bytes(expected, "little"))

    def test_element_pictures_stand_on_the_window_without_a_tile(self):
        width, height = item_type_icons.ICON_SIZE
        pictures = item_type_icons.icons()[1]["ct_element_icons"]
        self.assertEqual(len(pictures), 6)
        for picture in pictures:
            for at, ink in enumerate(picture):
                x, y = at % width, at // width
                if x in (0, width - 1) or y in (0, height - 1):
                    self.assertEqual(ink, item_type_icons.CLEAR)
        # The star's core, the droplet's glint and the flame's hot spots are the
        # only cream left; the gear's hole and the swirl's gaps are clear.
        highlights = [
            sum(ink == item_type_icons.ELEMENT_TILE for ink in picture) for picture in pictures[:4]
        ]
        self.assertEqual(highlights, [5, 0, 2, 6])
        self.assertEqual(pictures[4][7 * width + 7], item_type_icons.CLEAR)


if __name__ == "__main__":
    unittest.main()
