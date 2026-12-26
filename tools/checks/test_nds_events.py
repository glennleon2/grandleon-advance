"""Native DS instruction extents, source coverage and branch-boundary checks."""

import json
import struct
import unittest

import toolpath  # noqa: F401
from extract_nds_assets import ROOT
from nds_events import decode_script, instruction_length, operands, special_handoff


class EventTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.root = ROOT / "build/generated/nds"
        cls.dataset = json.loads((cls.root / "event-decoding.json").read_text(encoding="utf-8"))

    def test_wide_native_operands(self):
        for raw, expected in (
            ("bb3401", 3),
            ("83280180", 4),
            ("d80200", 3),
            ("dc9c02030a14", 6),
            ("4a0112ff", 4),
            ("4b01123412", 5),
            ("cf0040", 3),
        ):
            self.assertEqual(instruction_length(bytes.fromhex(raw), 0), expected)
        self.assertEqual(operands(0x83, bytes.fromhex("83280180"))["enemy_id"], 296)
        self.assertEqual(operands(0xBB, bytes.fromhex("bb3401"))["message_id"], 308)
        self.assertEqual(operands(0xCA, bytes.fromhex("ca1950"))["item_id_packed"], 0x5019)
        self.assertEqual(operands(0xDC, bytes.fromhex("dc9c02030a14"))["scene_id"], 668)

    def test_variable_native_forms(self):
        for raw, size in (
            ("8800", 2),
            ("88200102", 4),
            ("88300102", 4),
            ("8840010203", 5),
            ("8850010203", 5),
            ("888001", 3),
            ("ff90010203", 5),
            ("ff91", 2),
            ("ff9c", 2),
            ("ff07", 2),
            ("ff82", 2),
            ("ff83", 2),
            ("4e01200500aabbcc", 8),
            ("f100", 2),
            ("f10108", 3),
        ):
            self.assertEqual(instruction_length(bytes.fromhex(raw), 0), size, raw)
        self.assertIsNone(instruction_length(bytes.fromhex("ffa4"), 0))
        self.assertIsNone(instruction_length(bytes.fromhex("8860"), 0))
        for raw in ("83ff", "ff90", "88", "4e01020100"):
            with self.assertRaises(ValueError):
                instruction_length(bytes.fromhex(raw), 0)

    def test_unknown_tail_preserved_without_resynchronizing(self):
        raw = b"\x01" + struct.pack("<16H", *([32] * 16)) + bytes.fromhex("ffa400000000")
        result = decode_script(raw, dict(rom_offset=0x1000), [0] * 256)
        self.assertEqual(result["decoded_bytes"], 0)
        self.assertEqual(len(result["unresolved"]), 1)
        self.assertEqual(result["unresolved"][0]["raw_hex"], "ffa400000000")
        self.assertEqual(result["unresolved"][0]["rom_offset"], 0x1021)

    def test_all_scripts_byte_exact_partition(self):
        data = self.dataset
        self.assertEqual(data["coverage"]["scripts"], 157)
        self.assertEqual(data["coverage"]["body_bytes"], 98006)
        self.assertEqual(data["coverage"]["decoded_bytes"], 98006)
        self.assertEqual(data["coverage"]["opaque_segments"], 0)
        for script in data["scripts"]:
            source = script["source"]
            raw = self.root.joinpath("nitrofs", *source["path"].split("/")).read_bytes()
            cursor = 1 + script["actor_count"] * 32
            chunks = [(i["file_offset"], i["raw_hex"]) for i in script["instructions"]]
            chunks += [(i["start"], i["raw_hex"]) for i in script["unresolved"]]
            for start, encoded in sorted(chunks):
                payload = bytes.fromhex(encoded)
                self.assertEqual(start, cursor, source["path"])
                self.assertEqual(raw[start : start + len(payload)], payload)
                cursor += len(payload)
            self.assertEqual(cursor, len(raw), source["path"])

    def test_nonlocal_special_services_preserve_selector_and_cursor_distinction(self):
        for selector, mode in ((7, 2), (0x82, 5), (0x83, 6)):
            flow = special_handoff(selector)
            self.assertFalse(flow["sequential_fallthrough"])
            self.assertEqual(flow["native_next_cursor_delta"], 1)
            self.assertEqual(flow["dispatcher_exit_code"], 3)
            self.assertEqual(flow["field_mode"], mode)
        self.assertEqual(special_handoff(7)["selector_storage"]["value"], 7)
        self.assertEqual(special_handoff(0x8F)["variant"], 3)
        self.assertIsNone(special_handoff(0x90))
        expected = {
            591: [(1664, 0x83), (1919, 0x83)],
            592: [(869, 7)],
            667: [(2731, 0x82), (2977, 0x82)],
        }
        for script in self.dataset["scripts"]:
            for offset, selector in expected.get(script["script_id"], []):
                row = next(i for i in script["instructions"] if i["file_offset"] == offset)
                self.assertEqual(row["raw_hex"], bytes([0xFF, selector]).hex())
                self.assertEqual(row["length"], 2)
                self.assertFalse(row["control_flow"]["sequential_fallthrough"])
                self.assertFalse(script["unresolved"])

    def test_branch_targets_land_on_boundaries_or_retained_tails(self):
        for script in self.dataset["scripts"]:
            starts = {i["file_offset"] for i in script["instructions"]} | {script["source"]["size"]}
            for instruction in script["instructions"]:
                if "branch_target" not in instruction:
                    continue
                target = instruction["branch_target"]
                self.assertTrue(
                    target in starts
                    or any(t["start"] <= target < t["end"] for t in script["unresolved"]),
                    (script["script_id"], instruction["file_offset"], target),
                )

    def test_message_bank_resource_bindings(self):
        banks = self.dataset["message_banks"]
        self.assertEqual(len(banks), 30)
        self.assertEqual(banks[0]["table"], "cmes0")
        self.assertEqual([b["table"] for b in banks[26:]], ["exms0", "exms1", "exms2", "exms3"])
        for bank in banks:
            source = self.root.joinpath("nitrofs", bank["source"]["path"])
            self.assertEqual(source.stat().st_size, bank["source"]["size"])


if __name__ == "__main__":
    unittest.main()
