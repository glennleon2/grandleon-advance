"""The area map's stair list packs into sorted, bounded records."""

import json
import unittest

import toolpath  # noqa: F401
import area_map_stairs as stairs


class AreaMapStairsTest(unittest.TestCase):
    def test_source_packs(self):
        maps = json.loads(stairs.SOURCE.read_text(encoding="utf-8"))["maps"]
        records, marks = stairs.packed(maps)
        self.assertEqual(records, sorted(records))
        self.assertEqual(max(first + count for _, first, count in records), len(marks))

    def test_scenes_share_a_run(self):
        records, marks = stairs.packed(
            [{"scenes": [9, 3], "across": [[1, 2, 3, 4]], "hidden": [[0, 0, 1, 1]]}]
        )
        self.assertEqual(records, [(3, 0, 2), (9, 0, 2)])
        self.assertEqual(marks, [(1, 2, 3, 4, 0), (0, 0, 1, 1, 3)])

    def test_a_passage_follows_the_hidden_scraps(self):
        _, marks = stairs.packed(
            [{"scenes": [75], "passage": [[2, 7, 3, 1]], "hidden": [[0, 0, 1, 1]]}]
        )
        self.assertEqual(marks, [(0, 0, 1, 1, 3), (2, 7, 3, 1, 4)])

    def test_side_flights_stay_on_the_map(self):
        stairs.checked("down_left", [0, 2, 3, 2])
        for kind, mark in (
            ("across", [60, 0, 5, 1]),
            ("down_right", [0, 61, 3, 2]),
            ("down_left", [0, 1, 4, 2]),
        ):
            with self.assertRaises(ValueError):
                stairs.checked(kind, mark)

    def test_a_scene_is_listed_once(self):
        with self.assertRaises(ValueError):
            stairs.packed([{"scenes": [1, 1], "across": [[0, 0, 1, 1]]}])


if __name__ == "__main__":
    unittest.main()
