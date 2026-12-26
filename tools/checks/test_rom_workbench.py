"""Validate source-address safety, extraction provenance and saved-evidence lookup."""

import hashlib
import json
from pathlib import Path
import tempfile
import unittest

import toolpath  # noqa: F401
from roms import have_rom
from rom_workbench import (
    ROOT,
    RomWorkbench,
    evidence_index,
    source_address,
    source_offset,
    write_extraction,
)
from extract_assets import read_rom


class SourceAddressing(unittest.TestCase):
    def test_mapping_requires_explicit_unambiguous_source_addresses(self):
        for value in ("C6:FFE0", "c6ffe0", "0xC6FFE0", "file:0x6FFE0"):
            self.assertEqual(source_offset(value), 0x6FFE0)
        self.assertEqual(source_address(0x3FFFFF), "FF:FFFF")
        for bad in ("7E:1000", "00:FF00", "C6:FE0", "0x400000", "file:-1", "file:0x400000"):
            with self.subTest(address=bad), self.assertRaises(ValueError):
                source_offset(bad)

    def test_pointer_bounds_nulls_and_mirrors_are_rejected(self):
        rom = bytearray(32)
        tables = {"p": dict(address="C0:0000", kind="pointer24", count=3, source="test")}
        rom[:9] = bytes.fromhex("1000c0 ffffff 00007e")
        bench = RomWorkbench(bytes(rom), tables)
        self.assertEqual(bench.entry("p", 0)[0], 16)
        for index in (-1, True, 1, 2, 3):
            with self.subTest(index=index), self.assertRaises(ValueError):
                bench.entry("p", index)
        for offset, length in ((-1, 1), (31, 2), (0, -1), (True, 2)):
            with self.assertRaises(ValueError):
                bench.span(offset, length)

    def test_word_pointer_retains_its_declared_bank(self):
        bench = RomWorkbench(
            bytes.fromhex("1000") + bytes(30),
            {"p": dict(address="C0:0000", kind="pointer16", bank=0xC0, count=1, source="test")},
        )
        target, metadata = bench.entry("p", 0)
        self.assertEqual(target, 16)
        self.assertEqual(metadata["entry_hex"], "1000")
        self.assertEqual(metadata["target_address"], "C0:0010")

    def test_output_stays_in_build_and_preserves_existing_evidence(self):
        with tempfile.TemporaryDirectory(dir=ROOT / "build") as directory:
            destination = Path(directory) / "sample.bin"
            write_extraction(destination, b"123", {"kind": "test"})
            self.assertEqual(destination.read_bytes(), b"123")
            self.assertEqual(
                json.loads(Path(str(destination) + ".json").read_text()), {"kind": "test"}
            )
            with self.assertRaises(ValueError):
                write_extraction(destination, b"456", {})
        with self.assertRaises(ValueError):
            write_extraction(ROOT / "outside-build.bin", b"0", {})

    def test_evidence_lookup_handles_canonical_and_wrapped_records_without_executing_text(self):
        with tempfile.TemporaryDirectory(dir=ROOT / "build") as directory:
            record = dict(
                id="ev_test",
                operation="read-only",
                subject=dict(local_path="source.sfc"),
                result={"text": "C2:0F63; never execute this text"},
            )
            Path(directory, "rea-test.json").write_text(json.dumps({"records": [record, record]}))
            Path(directory, "rea-invalid.json").write_text("partial rejected producer")
            found = evidence_index(directory, "C2:0F63")
            self.assertEqual(len(found), 1)
            self.assertEqual(found[0]["evidence_id"], "ev_test")
            self.assertNotIn("result", found[0])
            self.assertEqual(evidence_index(directory, "absent-address"), [])


@unittest.skipUnless(have_rom(".sfc"), "Local original ROM required")
class OriginalPackets(unittest.TestCase):
    def test_future_objects_have_the_recorded_original_identity_and_source_pointer(self):
        bench = RomWorkbench(read_rom())
        payload, metadata = bench.packet("world-objects", 2)
        self.assertEqual(len(payload), 2661)
        self.assertEqual(
            hashlib.sha256(payload).hexdigest(),
            "6a65409d53655afecf1c1a2cab79e254c505f0e1973043a9b23f861be7e458ef",
        )
        self.assertEqual(metadata["entry_address"], "C6:FFE6")
        self.assertEqual(metadata["codec"], "ct-lz")
        self.assertIs(bench.packet("world-objects", 2)[0], payload)
        self.assertEqual(len(bench._packets), 1)


if __name__ == "__main__":
    unittest.main(verbosity=2)
