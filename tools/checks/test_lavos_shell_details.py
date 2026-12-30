"""The shell keeps its fine red details, and its sky, mist and own layer fit their tiles."""

import unittest

import numpy as np
import toolpath  # noqa: F401
import lavos_stage_assets as stage


class ShellDetails(unittest.TestCase):
    def test_source_red_ramp_keeps_its_hue(self):
        rom = stage.read_rom()
        palette = stage.source_palette(rom, rom[0x360003 + stage.SHELL_SCENE * 14])[
            stage.FRONT_ROW * 16 :
        ][:16]
        source = stage.channels(palette)
        result = stage.green_shades(palette)
        for ink in stage.SHELL_FLESH_COLOURS:
            np.testing.assert_array_equal(result[ink], np.rint(source[ink] * 1.12))
            self.assertGreater(result[ink, 0], result[ink, 1])
        self.assertGreater(result[7, 1], result[7, 0])

    def test_thin_red_lines_survive_beside_green(self):
        colours = np.zeros((16, 3))
        colours[7] = (6, 14, 9)
        colours[4] = (22, 10, 9)
        colours[6] = (13, 10, 9)
        colours[8] = (8, 7, 7)
        source = np.full((4, stage.WIDTH), 7)
        source[:, 126] = 4
        picture = stage.set_back(source, colours, 0.5, 10000, 2, 0, stage.SHELL_FLESH_COLOURS)
        self.assertTrue(np.any(picture == 4))
        self.assertTrue(np.any(picture == 7))
        self.assertTrue(set(np.unique(picture)) <= {0, 4, 7})

    def test_the_sky_the_shell_and_the_mist_share_one_block(self):
        numbers = stage.constants("src/battle/lavos_stage.h", "LAVOS_")
        shell = stage.build_shell(stage.read_rom(), numbers)
        self.assertEqual(len(shell["maps"][0]), 32 * 12)
        self.assertEqual(len(shell["mist_map"]), 32 * 3)
        block, _ = stage.block_with_front(shell["front"], b"", shell["sky_bank"].tiles[1:])
        self.assertLessEqual(len(block), 0x4000)
        blends = range(stage.BLEND_ROW, stage.BLEND_ROW + stage.BLEND_ROWS)
        self.assertTrue(set(np.unique(shell["sky"] // 16)) <= {*stage.SKY_ROWS, *blends})

    def test_the_shell_comes_out_of_the_storm_a_step_at_a_time(self):
        numbers = stage.constants("src/battle/lavos_stage.h", "LAVOS_")
        steps = stage.into_the_storm(numbers)
        self.assertFalse(steps[0].any())
        self.assertTrue(np.all(np.diff(steps, axis=0) >= 0))
        self.assertLessEqual(np.diff(steps, axis=0).max(), 1)
        # The rows it takes must be among those of the sky that keep to the shell.
        still = numbers["LAVOS_SKY_STILL_ROWS"] - numbers["LAVOS_SHELL_FOOT_ROW"]
        still += numbers["LAVOS_SHELL_ROWS"]
        self.assertTrue(np.all(steps[still:] == stage.BLEND_ROWS + 1))

    def test_the_mist_repeats_without_a_seam_and_ends_above_the_shell(self):
        mist = stage.mist_picture()
        half = stage.WIDTH // 2
        np.testing.assert_array_equal(mist[:, :half], mist[:, half:])
        self.assertFalse(mist[-stage.MIST_CLEAR_ROWS :].any())
        shown = np.count_nonzero(mist[8:]) / mist[8:].size
        self.assertGreater(shown, 0.1)
        self.assertLess(shown, 0.9)

    def test_the_mist_has_no_outline(self):
        mist = stage.mist_picture()[8:]
        steps = np.abs(np.diff(mist, axis=1, append=mist[:, :1]))
        self.assertLessEqual(steps.max(), 2)
        self.assertLess(np.count_nonzero(steps > 1) / steps.size, 0.05)

    def test_the_shadow_lies_under_the_shell(self):
        numbers = stage.constants("src/battle/lavos_stage.h", "LAVOS_")
        shadow = stage.shadow_on_water(stage.water_picture(numbers), numbers)
        rows = np.count_nonzero(shadow, axis=1)
        self.assertGreater(rows[stage.SHADOW_BEHIND - 1], 120)
        behind = shadow[: stage.SHADOW_BEHIND]
        levels = ((behind[behind > 0] & 15) - 1) // stage.SHADOW_PHASES
        self.assertFalse(levels.any(), "a lighter patch between the feet")
        self.assertLess(rows[-1], rows[stage.SHADOW_BEHIND])
        shell = stage.build_shell(stage.read_rom(), numbers)
        self.assertFalse((np.array(shell["pictures"]) == stage.SHADOW_INK).any())


if __name__ == "__main__":
    unittest.main()
