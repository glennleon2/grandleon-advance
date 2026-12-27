"""Dense SNES/DS room pressure preserves tech pictures and the GBA frame budget."""

import contextlib
import io
import unittest

import toolpath  # noqa: F401
import battle_lab_compare
import battle_lab_test
from cartridge import GAME, ROOT


@unittest.skipUnless(GAME.is_file(), "Build the playable cartridge first")
class DenseBattleAllocation(unittest.TestCase):
    def test_effect_pixels_and_commits_match_native_allocation(self):
        cases = [(0, 1, 0), (0, 8, 0), (0, 32, 0), (0, 65, 0), (0, 101, 0), (1, 58, 146)]
        output = ROOT / "build/pressure-regression"
        for tiles in (0, 896, 912):
            with contextlib.redirect_stdout(io.StringIO()):
                results = battle_lab_test.run(
                    GAME,
                    output / str(tiles),
                    tile_level=battle_lab_test.TILE_LEVELS.index(tiles),
                    trace=True,
                    actions=cases,
                    settle_frames=8,
                    capture_frames=(),
                    verify_layers=True,
                )
            for result in results:
                with self.subTest(tiles=tiles, mode=result["mode"], action=result["action"]):
                    self.assertTrue(result["completed"])
                    self.assertEqual(result["script_fault"], 0)
                    self.assertEqual(result["unsupported"], 0)
                    self.assertEqual(result["late_commits"], 0)
                    self.assertEqual(result["over_budget"], 0)
                    self.assertEqual(result["approximated_cells"], 0)
            if not tiles:
                continue
            for trace in sorted((output / str(tiles) / "traces").glob("*.json.gz")):
                control = output / "0/traces" / trace.name
                comparison = battle_lab_compare.compare(
                    battle_lab_compare.load(trace), battle_lab_compare.load(control)
                )
                with self.subTest(tiles=tiles, trace=trace.name):
                    self.assertEqual(comparison["frames"][0], comparison["frames"][1])
                    for key in (
                        "screen",
                        "tint",
                        "blend",
                        "bgcnt",
                        "oam",
                        "objects",
                        "palette",
                        "field_tiles",
                    ):
                        self.assertEqual(comparison[key], 0, key)


if __name__ == "__main__":
    unittest.main(verbosity=2)
