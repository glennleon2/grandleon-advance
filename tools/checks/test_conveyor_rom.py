"""Verify the field conveyor nibble kept from the ROM's prop1 plane."""

import unittest

import toolpath  # noqa: F401
from extract_opening_assets import maps
from test_battle_wall_rom import source_properties
from snes_leaf import ROM

GENO_DOME_HUB = 256
CONVEYOR_SHIFT = 3
CONVEYOR_NIBBLE = 0x0F


def conveyor(mover):
    return (mover >> CONVEYOR_SHIFT) & CONVEYOR_NIBBLE


class ConveyorProperties(unittest.TestCase):
    def test_mover_keeps_prop1_low_nibble_for_every_tile(self):
        records = source_properties(GENO_DOME_HUB)
        *_, movers = maps.scene_props(ROM, GENO_DOME_HUB)
        self.assertEqual(len(movers), len(records))
        for native, record in zip(movers, records):
            self.assertEqual(conveyor(native), record[1] & CONVEYOR_NIBBLE)

    def test_geno_dome_belt_runs_down_at_one_pixel_a_frame(self):
        width, _, _, _, _, movers = maps.scene_props(ROM, GENO_DOME_HUB)
        # Column $22..$23 from row $0B down: speed bits 8 select $10 (one
        # pixel a frame in 12.4) and direction 1 is down, as C0/9D6A reads.
        for row in range(0x0B, 0x1F):
            for column in (0x22, 0x23):
                self.assertEqual(conveyor(movers[row * width + column]), 9)


if __name__ == "__main__":
    unittest.main()
