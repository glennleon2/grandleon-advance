"""Direct-ROM entrance labels, source colors and idle-year frame."""

import unittest
import toolpath  # noqa: F401
import ds_names
import world_1999
import extract_world_labels as labels
import extract_opening_assets as opening


class WorldLabels(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rom = opening.read_rom()
        cls.data = labels.decode(cls.rom)

    def test_original_titles_are_selected_by_entrance_record(self):
        d = self.data
        lookup = {(scene, x, y): d["names"][index] for scene, x, y, index in d["labels"]}
        self.assertEqual(lookup[496, 432, 272], "Crono's House")
        self.assertEqual(lookup[496, 416, 224], "Leene Square")
        self.assertEqual(lookup[497, 432, 208], "Truce Canyon")
        self.assertEqual(lookup[497, 368, 256], "Residence")
        self.assertEqual(lookup[497, 400, 304], "Truce Inn")
        self.assertEqual(lookup[497, 352, 288], "Market")
        self.assertEqual(lookup[497, 272, 272], "Guardia Forest")
        self.assertEqual(lookup[497, 272, 192], "Guardia Castle")
        self.assertEqual(lookup[497, 192, 272], "Manolia Cathedral")

    def test_era_pointers_and_full_name_table(self):
        self.assertEqual(self.data["eras"][:2], ["A.D. 1000", "A.D. 600"])
        self.assertEqual(self.data["names"][112:], world_1999.place_names())
        for at, values in ((0x6F400, self.data["names"][:112]), (0x6F4D4, self.data["eras"])):
            subs = opening.text.load_dict(self.rom)
            for i, value in enumerate(values):
                pointer = 0x60000 + int.from_bytes(self.rom[at + i * 2 : at + i * 2 + 2], "little")
                original = opening.text.decode_string(self.rom, pointer, subs)
                self.assertEqual(value, ds_names.rename_place(original))

    def test_unboxed_name_uses_source_colors_with_normal_font(self):
        self.assertNotIn("tiles", self.data)
        self.assertEqual(self.data["palette"][:4], [0, 0x14A5, 0x294A, 0x6B5A])
        for index, offset in enumerate((0x22D19, 0x22D20, 0x22D27), 1):
            self.assertEqual(
                int.from_bytes(self.rom[offset : offset + 2], "little"), self.data["palette"][index]
            )
        self.assertTrue(all(c == 0 for c in self.data["palette"][4:]))
        # Original frame C2:57C6 has six map-relative pieces at Y=-48.
        self.assertEqual(list(self.rom[0x257C8:0x257E0:4]), [0xD0] * 6)

    def test_year_frame_keeps_original_bevel_and_clears_only_glyph(self):
        year = labels.decode_year_frame(self.rom)
        self.assertEqual((year["source_animation"], year["source_descriptor"]), (0x3F84E, 0x3F875))
        self.assertEqual((year["frame_width"], year["frame_height"]), (20, 16))
        self.assertEqual(year["slice_x"], (6, 8, 6))
        self.assertEqual(len(year["frame_pixels"]), 320)

        def source(y, x):
            return year["pixels"][y * 32 + x + 12]

        for y in range(16):
            for x in range(20):
                actual = year["frame_pixels"][y * 20 + x]
                expected = year["background"] if 5 <= y < 12 and 7 <= x < 17 else source(y, x)
                if y in labels.BOLT_ROWS:
                    # Bolts move from columns 3/18 to the first column inside
                    # each edge; the plate and right shade fill their old spots.
                    expected = {
                        labels.BOLT_X[0]: source(y, 3),
                        labels.BOLT_X[1]: source(y, 18),
                        3: source(6, 3),
                        18: source(6, 18),
                    }.get(x, expected)
                self.assertEqual(actual, expected)
                self.assertLess(actual, 16)
        bolt = source(3, 3)
        for y, x in ((3, 1), (3, 17), (12, 1), (12, 17)):
            self.assertEqual(year["frame_pixels"][y * 20 + x], bolt)
        self.assertEqual(year["source_palette_permutation"][1], 12)
        self.assertEqual(year["source_palette_permutation"][2], 6)

    def test_save_summary_era_is_original_packed_scene_table(self):
        self.assertEqual(
            self.data["save_eras"],
            [
                "???",
                "Present",
                "Middle Ages",
                "Future",
                "Pre-historic",
                "Dark Ages",
                "Black Omen",
                "End of Time",
            ],
        )
        for scene in (1, 2, 12, 496):
            self.assertEqual(self.data["scene_eras"][scene], 1)
        for scene in (112, 114, 119, 120, 129, 497):
            self.assertEqual(self.data["scene_eras"][scene], 2)
        self.assertEqual(self.data["scene_eras"][271], 0)

    def test_original_chapter_thresholds_and_titles(self):
        self.assertEqual(len(self.data["thresholds"]), 26)
        self.assertEqual(len(self.data["chapters"]), 27)

        def title(story):
            index = max(
                i for i, threshold in enumerate(self.data["thresholds"]) if story >= threshold
            )
            return self.data["chapters"][index]

        self.assertEqual(title(0), "The Millennial Fair")
        self.assertEqual(title(11), "The Millennial Fair")
        self.assertEqual(title(12), "The Queen Returns")
        self.assertEqual(title(15), "The Queen Returns")
        self.assertEqual(title(16), "The Queen is Gone")
        self.assertEqual(title(214), "Dream's End")


if __name__ == "__main__":
    unittest.main(verbosity=2)
