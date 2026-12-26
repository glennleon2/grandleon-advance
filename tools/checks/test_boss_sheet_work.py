"""Verify original sheet paths, live scanline tables and capture preservation."""

import unittest

import toolpath  # noqa: F401
from boss_sheet_work import hdma_calendar, instruction_cycles, sheet_work
from extract_assets import ROOT, read_rom
from snes_cpu_clock_trace import compare
from test_snes_cpu_clock_trace import AVAILABLE


class OriginalSheetWork(unittest.TestCase):
    def test_all_sheets_execute_to_the_extracted_original_bytes(self):
        rom = read_rom()
        rows = [sheet_work(rom, sheet) for sheet in range(256)]
        self.assertEqual(min(r["master_cycles"] for r in rows), 94324)
        self.assertEqual(max(r["master_cycles"] for r in rows), 208898)
        self.assertEqual(rows[0xC4]["master_cycles"], 117700)
        self.assertEqual(rows[0xC1]["master_cycles"], 178920)
        self.assertTrue(all(r["decoded_bytes"] == 1024 for r in rows))

    def test_unsupported_instruction_context_is_rejected(self):
        rom = read_rom()
        for pc, flags in ((0xCD1367, 0x20), (0xCD1368, 0x30)):
            with self.assertRaises(ValueError):
                instruction_cycles(rom, pc, flags, pc + 1)

    @unittest.skipUnless(AVAILABLE, "Requires Windows x64 and original battle fixtures")
    def test_live_sheet_capture_preserves_the_machine_and_channel_seven(self):
        reference = ROOT / "build/boss-snes-reference/battle-guardian/encounter-00.state"
        if not reference.exists():
            self.skipTest("Requires the original Guardian entry fixture")
        report = compare(reference, 40, start=399, sheet_work=True)
        self.assertTrue(report["passed"])
        self.assertEqual(report["differing_frames"], [])
        self.assertTrue(report["final_machine_state_identical"])
        sheets = [e for e in report["events"] if "sheet_hardware" in e]
        self.assertEqual([e["x"] for e in sheets], [0xC4, 0xC5, 0xC6, 0xC7, 0, 1])
        hardware = sheets[0]["sheet_hardware"]
        calendar = hdma_calendar(hardware)
        self.assertEqual(calendar[77], 210)
        self.assertEqual(calendar[161], 146)
        # A refresh-end snapshot can show the VRAM upload layout in channel 7.
        # It removes 16 bus cycles per active line and must not replace the
        # captured in-flight window/color HDMA table.
        dma = bytearray.fromhex(hardware["dma"])
        dma[7 * 22 + 5] = 1
        dma[7 * 22 + 8 : 7 * 22 + 10] = (0xC9A2).to_bytes(2, "little")
        upload_layout = dict(hardware, dma=dma.hex())
        self.assertEqual(hdma_calendar(upload_layout)[77], 194)


if __name__ == "__main__":
    unittest.main()
