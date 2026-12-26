"""Check that every generated sprite frame fits the dissolve staging area.

Run after asset generation: python tools/checks/test_dissolve_capacity.py
This checks actual packed frame sizes; it does not simulate VRAM contention or
replace an emulator rendering test.
"""

from pathlib import Path
import re
import unittest
import toolpath  # noqa: F401

ROOT = Path(__file__).resolve().parents[2]


class DissolveCapacity(unittest.TestCase):
    def test_all_generated_frames_fit_and_exercise_large_path(self):
        source = (ROOT / "build/generated/opening_runtime.c").read_text()
        pattern = re.compile(
            r"const uint16_t ct_opening_sprite_(\d+)_obj_tile_start\[\d+\]"
            r"[^\{]*\{([^}]*)\}"
        )
        frames = []
        for match in pattern.finditer(source):
            offsets = [int(value) for value in re.findall(r"\d+", match[2])]
            self.assertTrue(all(a <= b for a, b in zip(offsets, offsets[1:])))
            frames.extend(
                (b - a, int(match[1]), frame)
                for frame, (a, b) in enumerate(zip(offsets, offsets[1:]))
            )
        self.assertTrue(frames, "Generate opening runtime assets before this test")
        largest = max(frames)
        # The actor cache spans OBJ tile 512 through 839; the next 64 tiles
        # are reserved for priority masks. Tiles 944–1007 are the small bank.
        self.assertLessEqual(largest[0], 110, f"Largest frame exceeds dissolve staging: {largest}")
        self.assertGreater(largest[0], 64, "The generated data must exercise large sprites")
        delta = (ROOT / "build/generated/battle_dissolve_deltas.c").read_text()
        records = re.findall(r"\{\d+,\d+,\{[^}]*\},\w+,(?:\w+|0),(\d+),(\d+),\w+\}", delta)
        self.assertTrue(records, "Generate priority-aware dissolve data before this test")
        self.assertLessEqual(max(int(tiles) for tiles, _ in records), 110)
        self.assertTrue(any(int(pieces) for _, pieces in records), "No extra priority pieces found")


if __name__ == "__main__":
    unittest.main()
