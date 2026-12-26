"""Coverage, lifetime and non-aliasing checks for original event flags."""

import json
import unittest
import toolpath  # noqa: F401
import event_memory as memory
import event_audit as audit
from event_catalog import census


class EventMemory(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rom = audit.read_rom()

    def test_all_usable_packets_are_included_once_and_match_source(self):
        rows = census(self.rom)
        self.assertEqual(len(rows), 513)
        usable = {r["index"]: r for r in rows if r["status"] == "usable"}
        extracted = json.loads((audit.ROOT / "build/generated/events-manifest.json").read_text())
        self.assertEqual(len(usable), 489)
        self.assertEqual(set(usable), {s["script"] for s in extracted["scenes"]})
        self.assertEqual(len(extracted["scenes"]), len(usable))
        for s in extracted["scenes"]:
            self.assertEqual(s["sha256"], usable[s["script"]]["body_sha256"])
        self.assertEqual(extracted["packet_catalog"], rows)

    def test_all_literal_reads_writes_and_inline_payloads_have_native_storage(self):
        checked = 0
        for scene in audit.EVENT_SCENES:
            _, _, body = audit.load_program(self.rom, scene)
            p = 0
            while p < len(body):
                n = audit.script.op_len(body, p)
                span = memory.inspect_access(body[p], body[p : p + n])
                if span:
                    self.assertFalse(span["unmapped"], (scene, p, span))
                    checked += 1
                p += n
        self.assertGreater(checked, 2000)

    def test_mirrors_ports_and_private_scratch_have_distinct_ownership(self):
        for address in (0x110, 0x800110, 0xBF0110):
            self.assertEqual(memory.canonical(address), 0x7E0110)
        self.assertEqual(memory.canonical(0x7F0110), 0x7F0110)
        self.assertEqual(memory.region_at(0x2142), "audio_port")
        self.assertIsNone(memory.region_at(0x2142, True))
        self.assertIsNone(memory.region_at(0x7E3000))
        self.assertEqual(memory.region_at(0x7F0400), "event_records")
        for address in range(0x7F1520, 0x7F1524):
            self.assertEqual(memory.region_at(address), "field_latch")
        self.assertIsNone(memory.region_at(0x7F0580))
        self.assertFalse(memory.inspect_access(0x49, bytes.fromhex("49 ff 03 7f 00"))["unmapped"])
        self.assertEqual(
            memory.inspect_access(0x49, bytes.fromhex("49 ff 01 7f 00"))["regions"],
            ["locals", "story_flags"],
        )

    def test_native_region_layout_does_not_overlap_and_keeps_save_flags_complete(self):
        owned = set()
        for r in memory.REGIONS:
            cells = {(r["storage"], r["offset"] + n) for n in range(r["size"])}
            self.assertFalse(owned & cells, r["name"])
            owned |= cells
        header = (audit.ROOT / "src/event/event_vm.h").read_text()
        self.assertIn("EVENT_RECORDS_SCRATCH = 0x3000", header)
        self.assertIn("EVENT_FIELD_TM = 0x3180", header)
        self.assertIn("EVENT_PALETTE_BASE = 0x3200", header)
        self.assertIn(memory.generate_c(), (audit.ROOT / "build/generated/events.c").read_text())


if __name__ == "__main__":
    unittest.main(verbosity=2)
