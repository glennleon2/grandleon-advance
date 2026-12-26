"""Checks source-bound collection mappings, alias dispatch and save boundaries."""

import json
import unittest

import toolpath  # noqa: F401
from extract_nds_assets import ROOT
from nds_discovery import (
    COLLECTION_STATE_OFFSET,
    COLLECTION_PAYLOAD_OFFSET,
    COLLECTION_SIZE,
    CATEGORY_LENGTHS,
    packed_item_to_linear,
    linear_item_to_packed,
    item_flag_location,
    enemy_flag_location,
    enemy_discovery_writes,
    read_flag,
)


class DiscoveryTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.arm9 = (ROOT / "build/re/nds/arm9-decoded.bin").read_bytes()
        cls.dataset = json.loads(
            (ROOT / "build/generated/nds/discovery-flags.json").read_text(encoding="utf-8")
        )

    def test_category_mapping_matches_named_source(self):
        rows = self.dataset["items"]
        self.assertEqual(len(rows), 347)
        self.assertEqual(rows[260]["name"], "<GLYPH_3E>Potion")
        self.assertEqual(rows[260]["packed_id"], 0x4001)
        self.assertEqual(rows[327]["name"], "<GLYPH_3E>Golden Sand")
        self.assertEqual(rows[327]["packed_id"], 0x5019)
        self.assertEqual(rows[96]["name"], "<GLYPH_3E>Dreamseeker")
        self.assertEqual(rows[96]["packed_id"], 96)
        for i, row in enumerate(rows):
            self.assertEqual(packed_item_to_linear(row["packed_id"]), i)
            self.assertEqual(linear_item_to_packed(i), row["packed_id"])

    def test_invalid_category_and_capacity_are_rejected(self):
        for value in (-1, 0x6000, 0x10000, 0x40FF):
            with self.assertRaises(ValueError):
                packed_item_to_linear(value)
        with self.assertRaises(ValueError):
            linear_item_to_packed(sum(CATEGORY_LENGTHS))
        with self.assertRaises(ValueError):
            enemy_flag_location(384)

    def test_masks_are_not_getter_booleans(self):
        state = bytearray(0x2600)
        location = item_flag_location(0x4001)
        self.assertEqual(location, dict(byte_offset=0x24C4, mask=16))
        self.assertIs(read_flag(state, location), False)
        state[location["byte_offset"]] = location["mask"]
        self.assertIs(read_flag(state, location), True)
        self.assertFalse(read_flag(state, item_flag_location(0x4002)))
        with self.assertRaises(ValueError):
            read_flag(bytes(4), location)

    def test_multipart_and_cross_form_aliases(self):
        expected = {
            147: [147, 148, 173],
            173: [147, 148, 173],
            58: [58, 181, 182],
            190: [183, 190],
            203: [203, 204, 205],
            206: [206, 237, 239],
            237: [206, 237, 239],
            246: [246, 247],
        }
        for enemy_id, flag_ids in expected.items():
            result = enemy_discovery_writes(self.arm9, enemy_id)
            self.assertEqual(result["discovered_enemy_ids"], flag_ids)
        # These exercise entries in the branch table Ghidra did not recover.
        self.assertIn(0x0202E1B0, enemy_discovery_writes(self.arm9, 203)["route_addresses"])
        self.assertIn(0x0202E1BC, enemy_discovery_writes(self.arm9, 206)["route_addresses"])

    def test_spekkio_progression_marks_lower_forms(self):
        self.assertEqual(enemy_discovery_writes(self.arm9, 224)["discovered_enemy_ids"], [224])
        for enemy_id in range(225, 230):
            self.assertEqual(
                enemy_discovery_writes(self.arm9, enemy_id)["discovered_enemy_ids"],
                list(range(224, enemy_id + 1)),
            )

    def test_all_added_enemies_use_their_own_bit(self):
        for enemy_id in [252, 253, 254, *range(260, 297)]:
            result = enemy_discovery_writes(self.arm9, enemy_id)
            self.assertEqual(result["handler_address"], 0x0202E4D0)
            self.assertEqual(result["discovered_enemy_ids"], [enemy_id])

    def test_collection_payload_mapping_and_guard_bytes(self):
        state, payload = bytearray([0xA5] * 0x2600), bytearray([0x5A] * 0x2200)
        state[COLLECTION_STATE_OFFSET : COLLECTION_STATE_OFFSET + COLLECTION_SIZE] = bytes(
            COLLECTION_SIZE
        )
        for location in (item_flag_location(0x4001), enemy_flag_location(296)):
            state[location["byte_offset"]] |= location["mask"]
        payload[COLLECTION_PAYLOAD_OFFSET : COLLECTION_PAYLOAD_OFFSET + COLLECTION_SIZE] = state[
            COLLECTION_STATE_OFFSET : COLLECTION_STATE_OFFSET + COLLECTION_SIZE
        ]
        self.assertTrue(read_flag(payload, item_flag_location(0x4001, serialized=True)))
        self.assertTrue(read_flag(payload, enemy_flag_location(296, serialized=True)))
        self.assertEqual(
            enemy_flag_location(296, serialized=True), dict(byte_offset=0x211E, mask=1)
        )
        self.assertEqual(payload[COLLECTION_PAYLOAD_OFFSET - 1], 0x5A)
        self.assertEqual(payload[COLLECTION_PAYLOAD_OFFSET + COLLECTION_SIZE], 0x5A)
        self.assertEqual(self.dataset["layout"]["bestiary"]["bytes"], 48)


if __name__ == "__main__":
    unittest.main()
