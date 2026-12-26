"""Check DS AI bounds, complete byte coverage and widened real boss operands."""

from __future__ import annotations

import unittest

import toolpath  # noqa: F401
from extract_nds_assets import ROOT
from nds_ai import ADDED_IDS, DEATHCREEPER_PROFILE, decode_ai, extract_ai


class NdsAiTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.data = extract_ai()
        cls.rows = {row["enemy_id"]: row for row in cls.data["all_slots"]}

    def actions(self, enemy_id):
        return [token for token in self.rows[enemy_id]["tokens"] if token["kind"] == "action"]

    def test_corpus_byte_exact_coverage(self):
        self.assertEqual(len(self.rows), 333)
        self.assertEqual(self.data["coverage"]["structural_scripts"], 329)
        self.assertEqual(self.data["coverage"]["ordinary_structural_scripts"], 328)
        self.assertEqual(self.data["coverage"]["native_entry_profile_ids"], [264])
        self.assertEqual(self.data["coverage"]["native_default_condition_slots"], 1)
        self.assertEqual(self.data["coverage"]["candidate_script_ids"], [])
        self.assertEqual(self.data["coverage"]["added_structural_scripts"], 40)
        self.assertEqual(self.data["coverage"]["empty_ids"], [301, 302, 303, 304])
        for row in self.rows.values():
            path = ROOT.joinpath("build/generated/nds/nitrofs", *row["source"]["path"].split("/"))
            raw = path.read_bytes()
            self.assertEqual(b"".join(bytes.fromhex(t["raw_hex"]) for t in row["tokens"]), raw)
            cursor = 0
            for token in row["tokens"]:
                self.assertEqual(token["file_offset"], cursor)
                self.assertEqual(token["rom_offset"], row["source"]["rom_offset"] + cursor)
                cursor += token["byte_length"]
            self.assertEqual(cursor, len(raw))

    def test_added_boss_halfword_ids(self):
        self.assertEqual({r["enemy_id"] for r in self.data["entries"]}, set(ADDED_IDS))
        holy_light = [a for a in self.actions(292) if a.get("announcement_id") == 0x11F]
        self.assertEqual(len(holy_light), 1)
        self.assertEqual(holy_light[0]["tech_id"], 0x109)
        self.assertEqual(holy_light[0]["byte_length"], 8)
        self.assertIn("Holy Light", holy_light[0]["announcement_text_candidate"]["text"])

    def test_real_four_choice_groups(self):
        choices = [a for a in self.actions(263) if a["opcode"] == 4]
        self.assertEqual(len(choices), 1)
        self.assertEqual(choices[0]["byte_length"], 1)
        self.assertEqual(len(choices[0]["choice_file_offsets"]), 4)
        selected = {a["file_offset"]: a for a in self.actions(263)}
        self.assertEqual(
            [selected[o]["opcode"] for o in choices[0]["choice_file_offsets"]], [2, 2, 2, 0x0A]
        )

    def test_delimiter_bytes_inside_wide_operands(self):
        raw = bytes.fromhex(
            "00 00 00 00 fe 02 fe 00 05 00 00 ff 01 fe ff 00 00 00 00 fe 00 00 06 00 fe ff"
        )
        parsed = decode_ai(raw)
        action = parsed["sections"][0]["blocks"][0]["actions"][0]
        self.assertEqual(action["tech_id"], 0xFE)
        self.assertEqual(action["announcement_id"], 0x1FF)
        self.assertEqual(len(parsed["sections"]), 2)

    def test_stat_pairs_and_script_condition(self):
        actions = [a for a in self.actions(287) if a["opcode"] == 0x11]
        self.assertEqual(actions[0]["byte_length"], 11)
        self.assertEqual(
            actions[0]["stat_pairs"],
            [
                dict(offset=0x3C, value=0xD2),
                dict(offset=0x3C, value=0xD2),
                dict(offset=0x3E, value=0x6E),
                dict(offset=0x3E, value=0x6E),
            ],
        )
        start = self.rows[296]["sections"][0]["blocks"][0]["conditions"][0]
        self.assertEqual(start["operation"], "party_member_count_below")
        self.assertEqual(start["count"], 3)

    def test_deathcreeper_native_entry_and_shared_bytes(self):
        row = self.rows[264]
        path = ROOT.joinpath("build/generated/nds/nitrofs", *row["source"]["path"].split("/"))
        raw = path.read_bytes()
        with self.assertRaises(ValueError):
            decode_ai(raw)
        self.assertEqual(row["parse_status"], "structural")
        self.assertEqual(row["sections"][0]["start"], 0)
        first, second, separator, action = row["tokens"][:4]
        self.assertEqual(first["raw_hex"], "fe000000")
        self.assertEqual(first["kind"], "condition_default")
        self.assertEqual(first["dispatch_index"], 0x7E)
        self.assertIsNone(first["handler_address"])
        self.assertEqual(second["file_offset"], 4)
        self.assertEqual(second["raw_hex"], "00")
        self.assertEqual(second["nominal_slot_byte_length"], 4)
        self.assertEqual(second["native_operand_read_file_offsets"], [])
        self.assertEqual(second["shared_file_offsets"], [5, 6, 7])
        self.assertEqual(separator["file_offset"], 5)
        self.assertEqual(separator["raw_hex"], "fe")
        self.assertEqual(action["file_offset"], 6)
        self.assertEqual(action["tech_id"], 0x5A)
        trace = row["native_entry"]
        self.assertTrue(trace["lookahead"]["enables_second_condition"])
        self.assertEqual([s["file_offset"] for s in trace["condition_slots"]], [0, 4])
        self.assertEqual([s["dispatch_index"] for s in trace["condition_slots"]], [0x7E, 0])
        self.assertEqual(trace["commit"]["starting_file_offset"], 4)
        self.assertTrue(trace["commit"]["scan_advance_before_read"])
        self.assertEqual(trace["commit"]["scan_read_file_offsets"], [5])
        self.assertEqual(trace["commit"]["action_file_offset"], 6)
        self.assertEqual([s["start"] for s in row["sections"]], [0, 36])

    def test_native_entry_profile_requires_verified_payload(self):
        row = self.rows[264]
        raw = bytes.fromhex("".join(t["raw_hex"] for t in row["tokens"]))
        self.assertEqual(decode_ai(raw, native_entry_profile=DEATHCREEPER_PROFILE)["size"], 61)
        for offset in (0, 4, 5, 6, 60):
            modified = bytearray(raw)
            modified[offset] ^= 1
            with self.assertRaisesRegex(ValueError, "exact verified payload"):
                decode_ai(bytes(modified), native_entry_profile=DEATHCREEPER_PROFILE)
        with self.assertRaisesRegex(ValueError, "Unknown native"):
            decode_ai(raw, native_entry_profile="unverified")
        leading_fe = bytes.fromhex(
            "fe 00 00 00 00 fe 00 00 06 00 fe ff 00 00 00 00 fe 00 00 06 00 fe ff"
        )
        with self.assertRaises(ValueError):
            decode_ai(leading_fe)
        with self.assertRaisesRegex(ValueError, "exact verified payload"):
            decode_ai(leading_fe, native_entry_profile=DEATHCREEPER_PROFILE)

    def test_reject_truncation_unknown_opcode_and_short_choice(self):
        raw = bytes.fromhex("00 00 00 00 fe 00 00 06 00 fe ff 00 00 00 00 fe 00 00 06 00 fe ff")
        with self.assertRaises(ValueError):
            decode_ai(raw[:-1])
        bad = bytearray(raw)
        bad[5] = 0x23
        with self.assertRaises(ValueError):
            decode_ai(bytes(bad))
        short_choice = bytes.fromhex(
            "00 00 00 00 fe 04 00 00 06 00 fe ff 00 00 00 00 fe 00 00 06 00 fe ff"
        )
        with self.assertRaises(ValueError):
            decode_ai(short_choice)


if __name__ == "__main__":
    unittest.main()
