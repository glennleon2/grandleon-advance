"""Check that source-clock diagnostics preserve the complete emulated machine."""

import ctypes as C
import os
import unittest

import toolpath  # noqa: F401
from roms import snes_rom
from snes_oracle import ROOT, SnesOracle
from snes_cpu_clock_trace import (
    DISPATCH_INSTRUCTIONS,
    DISPATCH_RVA,
    SnesCpuClockTrace,
    compare,
)

REFERENCE = ROOT / "build/boss-snes-reference/battle-giga-gaia/encounter-00.state"
AVAILABLE = os.name == "nt" and C.sizeof(C.c_void_p) == 8 and REFERENCE.exists()


@unittest.skipUnless(AVAILABLE, "Requires Windows x64 and the original Giga Gaia entry fixture")
class SourceCpuClock(unittest.TestCase):
    def test_trace_preserves_each_refresh_and_the_complete_machine(self):
        report = compare(REFERENCE, 850)
        self.assertTrue(report["passed"])
        self.assertEqual(report["differing_frames"], [])
        self.assertEqual(report["control_recording_sha256"], report["traced_recording_sha256"])
        self.assertEqual(report["control_machine_sha256"], report["traced_machine_sha256"])
        self.assertFalse(report["system"]["rom_patches"])
        points = {event["pc"] for event in report["events"]}
        self.assertTrue({0xC140A6, 0xC14283, 0xC11C4A, 0xCD1368} <= points)

    def test_close_restores_dispatch_and_is_idempotent(self):
        oracle = SnesOracle(snes_rom())
        trace = None
        try:
            oracle.load(REFERENCE)
            trace = SnesCpuClockTrace(oracle)
            oracle.run(50)
            self.assertTrue(trace.read(50))
            trace.close()
            trace.close()
            self.assertEqual(
                C.string_at(oracle.lib._handle + DISPATCH_RVA, 7), DISPATCH_INSTRUCTIONS
            )
            oracle.run(1)
        finally:
            if trace is not None:
                trace.close()
            oracle.close()


if __name__ == "__main__":
    unittest.main()
