"""The Blackbird cloud repair, on the room's own ROM data."""

import unittest
from unittest import mock

import numpy as np

import toolpath  # noqa: F401
from roms import snes_rom
import cloud_seams
import extract_opening_assets as opening

ROM = snes_rom()


def mean_steps(texture):
    """The mean colour step across the vertical and horizontal tile joins."""
    colors = np.array(
        [cloud_seams.rgb555(cloud_seams.CLOUD_PALETTE[index]) for index in texture], dtype=float
    )
    joins = cloud_seams._joins(
        colors.reshape(cloud_seams.CLOUD_PERIOD, cloud_seams.CLOUD_PERIOD, 3)
    )
    vertical = np.abs(joins[:, 0]).sum(axis=1).mean()
    horizontal = np.abs(joins[0, 1 : cloud_seams.CLOUD_TILE - 1]).sum(axis=1).mean()
    return vertical, horizontal


@unittest.skipUnless(ROM.exists(), "needs the local USA ROM")
class CloudSeams(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rom = opening.read_rom(ROM)
        seen = {}

        def repair(chips, metatiles, layer, width):
            seen["chips"] = chips
            seen["repaired"] = cloud_seams_repair(chips, metatiles, layer, width)
            seen["corners"] = list(cloud_seams._texture_corners(metatiles, layer, width))
            return seen["repaired"]

        cloud_seams_repair = cloud_seams.repair_chips
        with mock.patch.object(cloud_seams, "repair_chips", repair):
            cls.scene = opening.field_data(cls.rom, cloud_seams.BLACKBIRD_SCENE, compact=True)
        cls.seen = seen

    def texture(self, chips):
        texture = bytearray(cloud_seams.CLOUD_PERIOD**2)
        for tile_x, tile_y, chip, flip_x, flip_y in self.seen["corners"]:
            offsets = cloud_seams._tile_offsets(tile_x, tile_y, flip_x, flip_y)
            for offset, color in zip(offsets, chips[chip]):
                texture[offset] = color
        return bytes(texture)

    def test_native_room_uses_the_repair(self):
        self.assertIs(self.scene["gba_groups"][0][0], self.seen["repaired"])

    def test_joins_are_no_rougher_than_the_clouds(self):
        before = mean_steps(self.texture(self.seen["chips"]))
        after = mean_steps(self.texture(self.seen["repaired"]))
        self.assertLess(after[0], before[0] / 2)
        self.assertLess(after[1], before[1] / 1.5)

    def test_only_cloud_chips_change(self):
        clouds = {chip for _, _, chip, _, _ in self.seen["corners"]}
        changed = {
            index
            for index, (old, new) in enumerate(zip(self.seen["chips"], self.seen["repaired"]))
            if old != new
        }
        self.assertTrue(changed)
        self.assertLessEqual(changed, clouds)


if __name__ == "__main__":
    unittest.main()
