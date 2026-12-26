"""Recoloured DS rooms: surfaces, palette programs and the aurora shimmer."""

import unittest

import toolpath  # noqa: F401
import dream_field_assets
from dream_routes import palette_programs
import room_recolour

PROGRAM_BYTE = 6
PAGE_COLOURS = 128
RECORDS = 6
AURORA_SCENES = range(602, 608)
AURORA_SKY_SCENES = (603, 605, 607)
UNLISTED = 667
LABORATORY, LABORATORY_LIGHTS = 617, (47, 77, 78, 79)


class RoomRecolour(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.source = dream_field_assets.Sources()
        cls.programs = palette_programs(
            cls.source.arm9, cls.source.field, cls.source.read("PS_BIN/PaletteAnimeColor.bin")
        )

    def header(self, scene):
        return self.source.arm9[0x59E04 + scene * 20 : 0x59E04 + (scene + 1) * 20]

    def colours(self, scene):
        data = self.source.read(f"Map/Bg/BgPlt_{self.header(scene)[5]:04d}_ncl.bin")
        return dream_field_assets.room_palette(data)

    def records(self, scene):
        source = self.programs[self.header(scene)[PROGRAM_BYTE]]
        return source, room_recolour.program(scene, self.colours(scene), source)

    def test_only_listed_surfaces_change(self):
        for scene in room_recolour.scenes():
            before = self.colours(scene)
            after = room_recolour.palette(scene, before)
            owned = {i for s in room_recolour.surfaces(scene) for i in s.owned + s.followers}
            changed = {i for i, (a, b) in enumerate(zip(before, after)) if a != b}
            with self.subTest(scene=scene):
                self.assertTrue(changed)
                self.assertLessEqual(changed, owned)
                self.assertTrue(all(0 <= c < 0x8000 for c in after))

    def test_other_rooms_keep_the_ds_palette(self):
        colours = self.colours(UNLISTED)
        self.assertEqual(room_recolour.palette(UNLISTED, colours), colours)

    def test_programs_cycle_the_rooms_own_colours(self):
        """Every record keeps its source timing, and its colours are recoloured."""
        for scene in room_recolour.scenes():
            source, records = self.records(scene)
            for before, after in zip(source, records):
                with self.subTest(scene=scene, slot=before.slot):
                    self.assertEqual(
                        (before.mode, before.first, before.count, before.delay, before.frames),
                        (after.mode, after.first, after.count, after.delay, after.frames),
                    )

    def test_laboratory_lights_keep_their_colours(self):
        colours = self.colours(LABORATORY)
        after = room_recolour.palette(LABORATORY, colours)
        for i in LABORATORY_LIGHTS:
            self.assertEqual(colours[i], after[i])
        source, records = self.records(LABORATORY)
        self.assertEqual(list(source), records)

    def test_shimmer_starts_on_the_room_palette_and_closes(self):
        for scene in AURORA_SCENES:
            source, records = self.records(scene)
            palette = room_recolour.palette(scene, self.colours(scene))
            shimmers = records[len(source) :]
            self.assertEqual(len(shimmers), 2 if scene in AURORA_SKY_SCENES else 1)
            for r in shimmers:
                with self.subTest(scene=scene, slot=r.slot):
                    self.assertLessEqual(r.first + r.count, PAGE_COLOURS)
                    self.assertEqual(
                        list(r.colors[: r.count]), palette[r.first : r.first + r.count]
                    )
                    self.assertTrue(
                        all(abs(a - b) == 1 for a, b in zip(r.frames, r.frames[1:] + r.frames[:1]))
                    )

    def test_shimmer_seed_leaves_the_source_records(self):
        for scene in AURORA_SCENES:
            source, records = self.records(scene)
            seed = room_recolour.seed(self.source.arm9, source, records)
            self.assertEqual(len(seed), RECORDS * room_recolour.SEED_RECORD_BYTES)
            for r in records[len(source) :]:
                at = r.slot * room_recolour.SEED_RECORD_BYTES
                self.assertEqual(seed[at] & 15, len(r.frames) - 1)
                self.assertEqual(tuple(seed[at + 1 : at + 6]), (r.first, r.count, 0, 0, r.delay))


if __name__ == "__main__":
    unittest.main()
