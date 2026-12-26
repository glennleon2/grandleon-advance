"""Checks against native DS unlock source and resource bindings."""

import unittest
import toolpath  # noqa: F401
from nds_extras_unlocks import extract, atlas_unlocks, completion_gallery


class ExtrasUnlockTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.data = extract()

    def test_native_movie_gallery_and_tech_bindings(self):
        self.assertEqual(self.data["movie_order"], [0, 3, 4, 5, 6, 7, 8, 9, 1, 2])
        self.assertEqual(len({r["ncg"] for r in self.data["art_images"]}), 30)
        self.assertEqual(self.data["art_images"][23]["ncg"], "menu/Extra/illust/024_ncg.bin")
        techs = self.data["tech_images"]
        self.assertEqual(len({r["ncg"] for r in techs}), 116)
        self.assertEqual(techs[0]["ncg"], "menu/Extra/skill/000_000_ncg.bin")
        self.assertEqual(techs[32]["ncg"], "menu/Extra/skill/001_008_ncg.bin")

    def test_native_variable_atlas_geometry(self):
        rows = self.data["atlas_geometry"]
        self.assertEqual(len(rows), 523)
        self.assertEqual(sum(r["kind"] == 1 for r in rows), 513)
        self.assertEqual(
            (rows[1]["width"], rows[1]["height"], rows[1]["source_pixel_width"]), (384, 256, 384)
        )
        self.assertTrue(all(r["width"] <= r["source_pixel_width"] for r in rows))
        self.assertEqual(rows[521]["source_pixel_width"], 256)
        self.assertEqual(rows[521]["width"], 192)

    def test_atlas_unlocks_are_collection_requirements_not_visits(self):
        self.assertEqual(atlas_unlocks([], [], []), 0)
        self.assertEqual(atlas_unlocks([154], [], []), 0)
        self.assertEqual(atlas_unlocks([154, 188], [], []), 1)
        self.assertEqual(atlas_unlocks([], [], [6]), 2)
        self.assertEqual(atlas_unlocks([250], [], []), 2)
        self.assertEqual(atlas_unlocks([168, 58, 189], [66], []), 4)
        self.assertEqual(atlas_unlocks([168, 58, 189], [], []), 0)
        self.assertEqual(atlas_unlocks([190], [238], []), 16)
        self.assertEqual(atlas_unlocks([239, 176, 296], [85, 222], []), 232)

    def test_first_and_later_completion_artwork(self):
        first = completion_gallery(set())
        self.assertEqual(first, set(range(15, 23)))
        self.assertEqual(completion_gallery(first), set(range(15, 31)))
        self.assertNotIn(23, completion_gallery({0, 6}))

    def test_native_atlas_routes_exclude_absent_bitmap_records(self):
        nav = self.data["atlas_navigation"]
        self.assertEqual(nav["era_roots"], [78, 280, 116, 0, 217, 349, 352, 383])
        self.assertEqual(len(nav["reachable_from_all_world_roots"]), 492)
        self.assertTrue(
            set([440, 442, 445, 508, 509, 510]).issubset(nav["unreachable_from_world_roots"])
        )
        self.assertIn(522, nav["reachable_from_all_world_roots"])
        self.assertEqual(nav["links"][349][0]["target"], 350)


if __name__ == "__main__":
    unittest.main()
