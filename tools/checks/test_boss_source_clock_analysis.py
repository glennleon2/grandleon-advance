"""Check source-clock stage attribution and duration boundaries."""

import copy
import unittest

import toolpath  # noqa: F401
from boss_source_clock_analysis import (
    INTERRUPTS,
    LOAD_START,
    POSE_COPY,
    POSE_RETURN,
    POSE_SELECT,
    SCRIPT_VISIT,
    STAGES,
    analyze,
)


def event(pc, frame=0, scanline=90, cycles=100, **values):
    return dict(
        pc=pc,
        frame=frame,
        scanline=scanline,
        cycles=cycles,
        effect=255,
        sheets=[225, 229],
        x=7,
        accumulator=2,
        **values,
    )


def capture(events):
    return dict(
        passed=True,
        differing_frames=[],
        final_machine_state_identical=True,
        source_rom_patched=False,
        source_core_file_patched=False,
        system=dict(rom_patches=[]),
        control_recording_sha256="recording",
        traced_recording_sha256="recording",
        control_machine_sha256="machine",
        traced_machine_sha256="machine",
        events=events,
        frames=100,
    )


class SourceClockAnalysis(unittest.TestCase):
    def test_loader_boundaries_and_visits_remain_with_their_action(self):
        events = [event(pc, 10 + index) for index, pc in enumerate(STAGES)]
        events += [event(SCRIPT_VISIT, 17), event(SCRIPT_VISIT, 19)]
        events += [event(LOAD_START, 40), event(0xC14841, 48)]
        result = analyze(capture(events))
        first, last = result["actions"]
        self.assertTrue(first["loader_complete"])
        self.assertEqual(first["boundaries"]["script_visit"]["frame"], 6)
        self.assertEqual(first["script_visits"], 3)
        self.assertEqual(first["script_visit_gaps"], [dict(after=7, before=9, refreshes=1)])
        self.assertFalse(last["loader_complete"])
        self.assertEqual(last["boundaries"]["sheets_done"]["frame"], 8)

    def test_copy_uses_selected_seat_and_exact_noninterrupted_clock(self):
        result = analyze(
            capture(
                [
                    event(POSE_SELECT),
                    event(POSE_COPY, 221, 94, 476),
                    event(POSE_RETURN, 221, 202, 474),
                ]
            )
        )
        recorded = result["pose_copies"][0]
        self.assertEqual(recorded["unit"], 7)
        self.assertEqual(recorded["assembly"], 2)
        self.assertEqual(recorded["elapsed_master_cycles"], 147310)

    def test_interrupted_or_cross_field_copy_does_not_claim_exact_work_cost(self):
        variants = [[event(pc), event(POSE_RETURN)] for pc in INTERRUPTS] + [
            [event(POSE_RETURN, 1)],
            [event(POSE_RETURN, 0, 242)],
        ]
        for tail in variants:
            with self.subTest(tail=tail):
                result = analyze(capture([event(POSE_COPY), *tail]))
                self.assertIsNone(result["pose_copies"][0]["elapsed_master_cycles"])

    def test_source_changes_or_missing_control_evidence_are_rejected(self):
        original = capture([])
        for key, value in (
            ("differing_frames", [1]),
            ("final_machine_state_identical", False),
            ("source_rom_patched", True),
            ("source_core_file_patched", True),
            ("traced_recording_sha256", "different"),
            ("traced_machine_sha256", "different"),
            ("system", dict(rom_patches=["probe"])),
        ):
            with self.subTest(key=key):
                modified = copy.deepcopy(original)
                modified[key] = value
                with self.assertRaises(ValueError):
                    analyze(modified)


if __name__ == "__main__":
    unittest.main()
