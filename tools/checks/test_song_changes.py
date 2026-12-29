"""The single-song changes of data/music-song-changes.json and the drums' low notes."""

import json
import unittest

import numpy as np
import toolpath  # noqa: F401
from extract_music import (
    CHANGES,
    FIRST_SLOT,
    INSTRUMENT_SETS,
    STEADY_WINDOW,
    changed_volumes,
    middle_level,
    read_rom,
    r16,
    steady_loop,
)
from roms import snes_rom

SEWER, WIND = 0x2F, 0x39
TICK_LEVEL = 6
LOUDEST_MOMENT = 1.5  # times the middle level


def short_levels(samples):
    pieces = samples[: len(samples) // STEADY_WINDOW * STEADY_WINDOW].reshape(-1, STEADY_WINDOW)
    return np.sqrt((pieces**2).mean(axis=1))


class SongChanges(unittest.TestCase):
    def setUp(self):
        self.changes = json.loads(CHANGES.read_text(encoding="utf-8"))
        self.noise = np.random.default_rng(1).normal(0, 1000, 6528)
        self.noise[3000:3100] *= TICK_LEVEL

    def test_ticks_go_and_the_noise_keeps_its_level(self):
        steady = steady_loop(list(self.noise), 0)
        self.assertEqual(len(steady), len(self.noise))
        self.assertGreater(short_levels(self.noise).max(), 3 * middle_level(self.noise))
        self.assertLess(short_levels(steady).max(), LOUDEST_MOMENT * middle_level(steady))
        self.assertAlmostEqual(middle_level(steady) / middle_level(self.noise), 1, places=6)

    def test_the_loop_joins_without_a_step(self):
        steady = steady_loop(list(self.noise), 0)
        steps = np.abs(np.diff(steady))
        self.assertLess(abs(steady[0] - steady[-1]), steps.max())

    def test_a_volume_that_is_not_there_is_refused(self):
        change = {"volumes": [[1, 5, 22]]}
        self.assertEqual(changed_volumes(b"\xc4\x05", change), b"\xc4\x16")
        with self.assertRaises(ValueError):
            changed_volumes(b"\xc4\x06", change)

    def test_the_sewer_song_changes_its_wind(self):
        slot = int(self.changes[f"0x{SEWER:02X}"]["steady"][0], 16) - FIRST_SLOT
        rom = read_rom(snes_rom())
        self.assertEqual(r16(rom, INSTRUMENT_SETS + SEWER * 32 + 2 * slot), WIND)


if __name__ == "__main__":
    unittest.main()
