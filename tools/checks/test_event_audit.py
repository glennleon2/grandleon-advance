"""Checks for the reusable event/service audit, independent of generated C."""

import unittest

import toolpath  # noqa: F401
import event_audit as audit


class EventAudit(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rom = audit.read_rom()
        cls.admitted = audit.implemented_opcodes()
        cls.catalog = audit.source_catalog(cls.rom, cls.admitted)

    def inspect(self, body, functions=()):
        return audit.audit_program(
            self.rom, -1, functions, bytes(body), self.admitted, self.catalog
        )

    def test_source_dispatch_uses_rom_addresses_for_the_added_families(self):
        self.assertEqual(len(self.catalog), 256)
        for op, address in (
            (0x2D, "C0:66A5"),
            (0x47, "C0:6788"),
            (0xC7, "C0:37C7"),
            (0xD6, "C0:3A07"),
            (0xD7, "C0:37F9"),
            (0xDC, "C0:3AF1"),
            (0xF4, "C0:3D84"),
        ):
            self.assertEqual(self.catalog[op]["source_handler"], address)
            self.assertTrue(self.catalog[op]["native_admitted"])

    def test_inline_payload_bytes_do_not_become_fake_service_calls(self):
        # 4E countword5 holds3 payload bytes, including apparent FF/C8 opcodes.
        row = self.inspect((0x4E, 0, 2, 0x7E, 5, 0, 0xFF, 0xC8, 9, 0xB2))
        self.assertEqual([r["opcode"] for r in row["instructions"]], ["4E", "B2"])
        self.assertEqual(row["counts"], {"native": 2})

    def test_selector_consumers_do_not_follow_case_label_admission(self):
        row = self.inspect(
            (
                0xC8,
                0,
                0xC8,
                0x40,
                0xC8,
                0x41,
                0xFF,
                2,
                0xFF,
                0x2D,
                0xFF,
                0x9B,
                0xFF,
                0x93,
                0xFF,
                0x9D,
            )
        )
        self.assertEqual(
            [r["consumer"] for r in row["instructions"]],
            [
                "party exchange",
                "save picker",
                "load/new game",
                "title sequence",
                "captured sequence stream",
                "captured sequence stream",
                "32-frame native wipe",
                "clear script-owned screen flag",
            ],
        )
        self.assertEqual(row["counts"], {"native": 5, "host-request": 3})

    def test_invalid_body_and_function_offsets_are_reported(self):
        with self.assertRaisesRegex(ValueError, "overruns"):
            self.inspect((0x4E, 0, 2, 0x7E, 15, 0, 0))
        row = self.inspect((0x4F, 1, 2, 0xB2), ((0, 1, 3, 4),))
        self.assertEqual(row["invalid_function_entries"], [1, 4])
        row = self.inspect((1,))
        self.assertEqual(row["counts"], {"unsupported": 1})

    def test_new_services_keep_reset_distinct_from_race_and_adapted_windows(self):
        row = self.inspect(
            (0xFF, 0x96, 0xFF, 0x97, 1, 2, 3, 0xFF, 0x98, 0xFF, 0x99, 0xFF, 0x9A, 0xFF, 0x9F)
        )
        self.assertEqual(
            [r["status"] for r in row["instructions"]],
            ["host-request", "partial", "partial", "partial", "partial", "native"],
        )
        self.assertEqual(row["instructions"][0]["consumer"], "cold reset")

    def test_interlude_scan_distinguishes_title_from_unported_demo_overlays(self):
        index, functions, body = audit.load_program(self.rom, 433)
        row = audit.audit_program(self.rom, 433, functions, body, self.admitted, self.catalog)
        services = [r for r in row["instructions"] if r["opcode"] == "FF"]
        self.assertEqual(
            [(r["selector"], r["status"]) for r in services],
            [
                ("02", "host-request"),
                ("61", "host-request"),
                ("61", "host-request"),
                ("60", "host-request"),
                ("61", "host-request"),
            ],
        )
        self.assertFalse(row["invalid_function_entries"])
        self.assertEqual(row["scan_scope"], "all encoded instructions, not executed paths")

    def test_caption_audio_and_pulse_have_distinct_consumers(self):
        row = self.inspect(
            (
                0x29,
                0,
                0x2A,
                0x2B,
                0x2C,
                0,
                32,
                0x2F,
                31,
                63,
                0x32,
                0xED,
                0xEE,
                0xFF,
                0x9E,
                0xFF,
                0x9B,
            )
        )
        self.assertEqual(
            [r["status"] for r in row["instructions"]], ["native"] * 8 + ["partial", "host-request"]
        )
        self.assertEqual(row["instructions"][-2]["consumer"], "blocking field map pulse")
        self.assertEqual(self.inspect((0x29, 47))["counts"], {"unsupported": 1})


if __name__ == "__main__":
    unittest.main(verbosity=2)
