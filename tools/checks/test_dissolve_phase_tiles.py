"""Phase tiles reproduce every enemy dissolve frame exactly.

For every enemy sprite and assembly frame the cartridge can dissolve, the
tile words after each of the 32 levels are computed twice: from every event,
and from the per-tile phases plus the events left for the other tiles (what
tools/extract_dissolve_deltas.py stores). They must be equal at every level.
"""

import json
import struct
import unittest

import toolpath  # noqa: F401
from extract_dissolve_deltas import (
    ROOT,
    read_rom,
    sprites,
    sprite_data,
    pack_sprite,
    dissolve_tables,
)
from dissolve_priority import (
    priority_layers,
    priority_frame_events,
    split_phase_tiles,
    replay,
    NO_PHASE,
)


PARTS = 4


def frames(rom, part):
    """The dissolve frames of every fourth enemy sprite, starting from `part`."""
    manifest = json.loads((ROOT / "build/generated/opening-assets-manifest.json").read_text())
    enemies = sorted(s["id"] for s in manifest["sprites"] if 256 <= s["id"] < 512)
    for sid in enemies[part::PARTS]:
        sp = sprite_data(rom, sid)
        obj = pack_sprite(sp)
        used = {f for anim in sp["animations"][:64] for fs, _ in anim for f in fs} | {0}
        if sprites.read_header(rom, sid)["assembly"] == 155:
            used.update((5, 6))
        for frame in sorted(used):
            yield sid, frame, sp, obj


class PhaseTiles(unittest.TestCase):
    def test_first_part(self):
        self.check_part(0)

    def test_second_part(self):
        self.check_part(1)

    def test_third_part(self):
        self.check_part(2)

    def test_fourth_part(self):
        self.check_part(3)

    def check_part(self, part):
        """Every frame of one part of the enemies, at every level."""
        rom = read_rom()
        order = dissolve_tables(rom)["order"]
        tables = sprites.parse_tables(rom)
        checked = phase_tiles = tiles = 0
        for sid, frame, sp, obj in frames(rom, part):
            dense = sp["assembly_frames"][frame]
            groups, _, total = priority_frame_events(
                priority_layers(rom, sid, frame, order, tables), sp, obj, dense
            )
            start, end = obj["tile_start"][dense : dense + 2]
            initial = struct.unpack(
                "<%dI" % (total * 8),
                obj["tiles"][start * 32 : end * 32] + bytes((total - (end - start)) * 32),
            )
            phases, rest = split_phase_tiles(groups, total, order)
            none = bytes([NO_PHASE]) * total
            for step in range(1, 33):
                self.assertEqual(
                    replay(initial, rest, phases, order, step),
                    replay(initial, groups, none, order, step),
                    f"sprite {sid} frame {frame} level {step}",
                )
            checked += 1
            tiles += total
            phase_tiles += sum(p != NO_PHASE for p in phases)
        print(f"{checked} frames, {phase_tiles} of {tiles} tiles fade by phase")
        self.assertGreater(checked, 800)


if __name__ == "__main__":
    unittest.main()
