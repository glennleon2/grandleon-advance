"""Check item identity conversion and the separate acquisition text ordering."""

import json
import unittest

import toolpath  # noqa: F401
from extract_nds_assets import ROOT
from nds_items import packed_to_linear


class ItemMappingTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.result = json.loads((ROOT / "build/generated/nds/item-guide-decoding.json").read_text())
        cls.bases = [r["linear_base"] for r in cls.result["categories"]]
        cls.lengths = [r["count"] for r in cls.result["categories"]]
        cls.rows = cls.result["entries"]

    def test_all_identity_domains_roundtrip(self):
        self.assertEqual(len(self.rows), 347)
        self.assertEqual(sorted(r["linear_index"] for r in self.rows), list(range(347)))
        for row in self.rows:
            self.assertEqual(
                packed_to_linear(row["packed_id"], self.bases, self.lengths), row["linear_index"]
            )

    def test_key_acquisition_tail_uses_own_base(self):
        rows = {r["linear_index"]: r for r in self.rows}
        self.assertEqual(rows[337]["packed_id"], 0x5023)
        self.assertEqual(rows[337]["acquisition_index"], 327)
        self.assertIn("Lost Sanctum", rows[337]["acquisition"]["text"])
        self.assertEqual(rows[338]["acquisition_index"], 328)
        self.assertIn("Wonder Rock", rows[338]["acquisition"]["text"])
        self.assertEqual(rows[260]["packed_id"], 0x4001)
        self.assertEqual(rows[260]["acquisition_index"], 260)

    def test_discovery_bits_cover_source_slots(self):
        self.assertEqual(
            len(
                {
                    (r["discovery"]["state_byte_offset"], r["discovery"]["bit_mask"])
                    for r in self.rows
                }
            ),
            347,
        )
        self.assertEqual(self.rows[-1]["discovery"]["state_byte_offset"], 0x24A4 + 43)
        self.assertEqual(self.rows[-1]["discovery"]["serialized_payload_byte_offset"], 0x20CA + 43)

    def test_invalid_packed_id_rejected(self):
        for packed in (-1, 65536, 0x6000, 0x0FFF, 0x1000 + 50):
            with self.assertRaises(ValueError):
                packed_to_linear(packed, self.bases, self.lengths)


if __name__ == "__main__":
    unittest.main()
