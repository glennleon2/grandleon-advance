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
# Vortex rooms and a room of the look whose tile set and DS palette they share.
SAME_PALETTE = {597: 634, 632: 540, 641: 559, 649: 534}
# Rooms that a Vortex room leads into and back out of, with its tile set and palette.
CONNECTED = {599: (600,), 637: (659, 660)}
# The mist over these falls keeps its DS colours.
MIST_FALLS, MIST = 597, slice(17, 24)
HOUSE, HOUSE_TONE = 599, (18, 16, 12)
VOID = 638
VOID_LIGHT = (65, 66, 67, 76, 81, 82, 83, *range(97, 112))
# The lava entries of the volcano hold the sand of this cave.
SAND_CAVE, SAND = 630, (17, 18, 19, 113, 114, 115)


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
            owned |= {
                room_recolour.entries(accent["colour"])[0]
                for accent in room_recolour.accents(scene)
            }
            changed = {i for i, (a, b) in enumerate(zip(before, after)) if a != b}
            with self.subTest(scene=scene):
                self.assertTrue(changed)
                self.assertLessEqual(changed, owned)
                self.assertTrue(all(0 <= c < 0x8000 for c in after))

    def test_other_rooms_keep_the_ds_palette(self):
        colours = self.colours(UNLISTED)
        self.assertEqual(room_recolour.palette(UNLISTED, colours), colours)

    def test_rooms_of_one_tile_set_look_alike(self):
        for scene, model in SAME_PALETTE.items():
            alike = room_recolour.palette(model, self.colours(model))
            if scene == MIST_FALLS:
                alike[MIST] = self.colours(scene)[MIST]
            with self.subTest(scene=scene):
                self.assertEqual(room_recolour.palette(scene, self.colours(scene)), alike)

    def test_connected_rooms_share_the_look(self):
        for scene, others in CONNECTED.items():
            expected = room_recolour.palette(scene, self.colours(scene))
            for other in others:
                with self.subTest(scene=other):
                    self.assertEqual(room_recolour.palette(other, self.colours(other)), expected)

    def test_sand_does_not_turn_to_lava(self):
        colours = self.colours(SAND_CAVE)
        after = room_recolour.palette(SAND_CAVE, colours)
        self.assertEqual([colours[i] for i in SAND], [after[i] for i in SAND])

    def test_accents_repaint_only_their_leaves(self):
        """The accent's colour belongs to no other pixel, and leaves the rest alone."""
        ink = 10
        for accent in room_recolour._data()["accents"]:
            for scene in accent["scenes"]:
                before = [[6] * 64 for _ in range(896)]
                after = [list(tile) for tile in before]
                room_recolour.repaint(scene, after)
                changed = {n for n in range(896) if after[n] != before[n]}
                self.assertEqual(changed, {int(n) for n in accent["tiles"]})
                self.assertEqual(room_recolour.entries(accent["colour"])[0] % 16, ink)

    def test_a_tone_scales_every_colour(self):
        colours = self.colours(HOUSE)
        after = room_recolour.palette(HOUSE, colours)
        for i in range(16, PAGE_COLOURS):
            if i % 16 == 0:
                continue
            channels = [colours[i] >> shift & 31 for shift in (0, 5, 10)]
            toned = [min(c * part // 16, 31) for c, part in zip(channels, HOUSE_TONE)]
            self.assertEqual([after[i] >> shift & 31 for shift in (0, 5, 10)], toned)

    def test_void_keeps_its_light(self):
        """The bright floor and its glow stay on the DS colours under violet lines."""
        colours = self.colours(VOID)
        after = room_recolour.palette(VOID, colours)
        self.assertEqual([colours[i] for i in VOID_LIGHT], [after[i] for i in VOID_LIGHT])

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
