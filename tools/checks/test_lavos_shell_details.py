"""Fine red shell details retain their source palette family during reduction."""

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

    def test_upper_spines_share_the_shell_map_and_leave_room_for_the_sky(self):
        numbers = stage.constants("src/battle/lavos_stage.h", "LAVOS_")
        shell = stage.build_shell(stage.read_rom(), numbers)
        above = numbers["LAVOS_SHELL_ROWS_ABOVE"]
        self.assertGreater(np.count_nonzero(shell["pictures"][0][:above]), 0)
        np.testing.assert_array_equal(shell["pictures"][0][:above], shell["pictures"][1][:above])
        self.assertEqual(len(shell["maps"][0]), 32 * 13)
        block, _ = stage.block_with_front(shell["front"], b"", shell["sky_bank"].tiles[1:])
        self.assertLessEqual(len(block), 0x4000)
        self.assertTrue(set(np.unique(shell["sky"] // 16)) <= set(stage.SKY_ROWS))


if __name__ == "__main__":
    unittest.main()
