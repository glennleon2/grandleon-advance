"""DS scene/map bounds and source-consumption regression checks."""

import json
import unittest

import toolpath  # noqa: F401
from extract_nds_assets import ROOT
from nds_scenes import decode_map


class SceneTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.root = ROOT / "build/generated/nds"
        cls.result = json.loads((cls.root / "scene-decoding.json").read_text())

    def test_bindings_include_real_aliases(self):
        scenes = self.result["scenes"]
        self.assertEqual(len(scenes), 669)
        self.assertEqual((scenes[1]["map_asset_id"], scenes[1]["script_id"]), (60, 323))
        self.assertEqual((scenes[514]["map_asset_id"], scenes[514]["script_id"]), (513, 513))
        for row in scenes[512:]:
            self.assertIsNotNone(row["map_source"])
            self.assertIsNotNone(row["script_source"])

    def test_all_expanded_maps_consume_source_exactly(self):
        self.assertEqual(len(self.result["maps"]), 137)
        for row in self.result["maps"]:
            payload = self.root.joinpath("nitrofs", row["source"]["path"]).read_bytes()
            decoded = decode_map(payload)
            saved = json.loads((self.root / "maps" / f"map_{row['asset_id']:04d}.json").read_text())
            self.assertEqual(decoded["layers"], saved["layers"])
            self.assertEqual(decoded["property_planes"], saved["property_planes"])
            self.assertEqual(decoded["consumed_bytes"], len(payload))
            props = decoded["property_planes"]
            count = props["width"] * props["height"]
            self.assertTrue(all(len(bytes.fromhex(p)) == count for p in props["raw_plane_hex"]))

    def test_exit_indices_and_destinations(self):
        scenes = self.result["scenes"]
        exits = [e for s in scenes for e in s["exits"]]
        self.assertEqual(len(exits), 1020)
        self.assertEqual([e["index"] for e in exits], list(range(1020)))
        self.assertEqual(scenes[532]["exits"][0]["destination_word"], 576)
        self.assertEqual(scenes[532]["exits"][1]["destination_word"], 533)
        self.assertTrue(all(0 <= e["destination_word"] < len(scenes) for e in exits))

    def test_truncated_and_overrun_maps_rejected(self):
        # Three 16x16 planes, then one RLE property run of256 tiles.
        header = bytes([0, 0x80, 0, 0, 0, 0])
        raw = header + bytes(3 * 256) + bytes([0x80, 3, 4, 0])
        self.assertEqual(decode_map(raw)["consumed_bytes"], len(raw))
        with self.assertRaises(ValueError):
            decode_map(raw[:-1])
        with self.assertRaises(ValueError):
            decode_map(raw + b"\0")
        # A literal followed by a256-tile repeat exceeds256 output tiles.
        with self.assertRaises(ValueError):
            decode_map(header + bytes(3 * 256) + bytes([0, 0, 0, 0x80, 3, 4, 0]))


if __name__ == "__main__":
    unittest.main()
