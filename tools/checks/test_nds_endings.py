"""DS Ending Log identities, source ordering, completion bits and persistence."""

import json
import unittest

import toolpath  # noqa: F401
from extract_nds_assets import ROOT
from nds_endings import ending_flag_location, ending_discovered


class EndingTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.data = json.loads((ROOT / "build/generated/nds/ending-tracker.json").read_text())

    def test_thirteen_endings_include_extra(self):
        rows = self.data["entries"]
        self.assertEqual(len(rows), 13)
        self.assertEqual([r["number"] for r in rows], list(range(1, 14)))
        self.assertEqual(rows[0]["title"]["text"], "Beyond Time")
        self.assertEqual(rows[12]["title"]["text"], "Dream's Epilogue")
        self.assertEqual([r["index"] for r in rows if r["ds_added"]], [12])
        self.assertIn("Dream Devourer", rows[12]["timing"]["text"])
        self.assertIn("dimensional vortex", rows[12]["notes"]["text"])

    def test_text_triplets_follow_source_offsets(self):
        for index, row in enumerate(self.data["entries"]):
            self.assertEqual(row["title"]["index"], 26 + index)
            self.assertEqual(row["timing"]["index"], index)
            self.assertEqual(row["notes"]["index"], 13 + index)

    def test_completion_uses_own_bitset(self):
        state = bytearray(0x2600)
        position = ending_flag_location(12)
        self.assertEqual(position, dict(byte_offset=0x24D1, mask=16))
        self.assertIs(ending_discovered(state, 12), False)
        state[position["byte_offset"]] |= position["mask"]
        self.assertIs(ending_discovered(state, 12), True)
        self.assertFalse(ending_discovered(state, 11))
        self.assertEqual(state[0x2486:0x2488], b"\0\0")  # Movie viewing flags stay distinct.
        self.assertEqual(state[0x24D3], 0)  # Bestiary is the next independent field.

    def test_payload_copy_preserves_completion(self):
        state, payload = bytearray(0x2600), bytearray(0x2200)
        for row in self.data["entries"]:
            at = ending_flag_location(row["index"])
            state[at["byte_offset"]] |= at["mask"]
        payload[0x20AC : 0x20AC + 125] = state[0x2486 : 0x2486 + 125]
        self.assertEqual(ending_flag_location(12, True), dict(byte_offset=0x20F7, mask=16))
        self.assertTrue(all(ending_discovered(payload, i, True) for i in range(13)))

    def test_ui_labels_and_preserved_art(self):
        self.assertEqual(self.data["ui"]["menu_label"]["text"], "Ending Log")
        self.assertEqual(self.data["ui"]["undiscovered_label"]["text"], "???")
        self.assertEqual(len(self.data["raw_menu_art"]), 27)
        for source in self.data["raw_menu_art"]:
            path = ROOT.joinpath("build/generated/nds/nitrofs", *source["path"].split("/"))
            self.assertEqual(path.stat().st_size, source["size"])

    def test_offline_bounds_are_explicit(self):
        for index in (-1, 13, 65535):
            with self.assertRaises(ValueError):
                ending_flag_location(index)
        with self.assertRaises(ValueError):
            ending_discovered(b"\0", 0)


if __name__ == "__main__":
    unittest.main()
