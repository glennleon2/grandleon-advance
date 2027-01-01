"""Room lighting: subscreen colour math as GBA blends, scored against the SNES composite."""

import unittest

import toolpath  # noqa: F401
import extract_opening_assets as opening
import gba_video
import hull_light
from cloud_seams import BLACKBIRD_SCENE

VIEW = (240, 160)
SEE_THROUGH_ROOMS = (97, 98, 404, 451)
HAZE_ROOMS = (392, 393, 394)
HAZE_IN_FRONT_ROOM = 395
CLOUD_SEAM_SHARE = 0.002
# The composite has one 238-colour palette, so it rounds a few blended shades.
PALETTE_STEP = 3


def shade_steps(first, second):
    return max(abs((first >> shift & 31) - (second >> shift & 31)) for shift in (0, 5, 10))


class RoomLight(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rom = opening.read_rom()

    def mismatch(self, sid):
        scene = opening.field_data(self.rom, sid, compact=True)
        video = opening.native_video(scene)
        shown = gba_video.compose_preview(
            video,
            video["maps"],
            video["sizes"],
            scene["x"],
            scene["y"],
            scene["width"],
            scene["height"],
            VIEW,
        )
        wrong = sum(
            shade_steps(colour, scene["palette"][index]) > PALETTE_STEP
            for colour, index in zip(shown, scene["pixels"])
        )
        return wrong / len(shown), video

    def test_heckran_waterfall_stays_behind_rocks(self):
        self.assertEqual(self.mismatch(49)[0], 0)

    def test_tubes_and_domes_are_see_through(self):
        for sid in SEE_THROUGH_ROOMS:
            with self.subTest(scene=sid):
                wrong, video = self.mismatch(sid)
                self.assertEqual(wrong, 0)
                self.assertNotEqual(video["bldcnt"], 0)

    def test_hunting_range_rain_adds_to_terrain_and_actors(self):
        video = self.actor_video(291)
        self.assertEqual(video["plan"][0], (0, [5]))
        self.assertEqual(video["bldcnt"] & 0x1F7F, 0x1E41)
        self.assertEqual(video["bldalpha"], 0x1010)

    def test_mountain_of_woe_haze_covers_the_ground(self):
        for sid in HAZE_ROOMS:
            with self.subTest(scene=sid):
                self.assertEqual(self.mismatch(sid)[0], 0)

    def actor_video(self, sid):
        """The room as the extractor builds it, with the actors' screens in the masks."""
        return opening.native_video(opening.field_data(self.rom, sid, compact=True))

    def test_mountain_of_woe_haze_lights_the_actors(self):
        for sid in HAZE_ROOMS:
            with self.subTest(scene=sid):
                video = self.actor_video(sid)
                light = video["palette"][video["actor_light"]]
                self.assertEqual([light >> shift & 31 for shift in (0, 5, 10)], [4, 6, 6])
                self.assertFalse(video["bldcnt"] & 0x1000)  # no OBJ under a bridge
        video = self.actor_video(HAZE_IN_FRONT_ROOM)
        self.assertEqual(video["plan"], [(0, [2]), (1, [1]), (2, [0])])
        self.assertEqual((video["bldcnt"], video["actor_light"]), (0x1641, 0))

    def test_blackbird_cloud_lights_the_hull(self):
        wrong, video = self.mismatch(BLACKBIRD_SCENE)
        self.assertLess(wrong, CLOUD_SEAM_SHARE)
        self.assertEqual([ids for _, ids in video["plan"]], [[0], [5], [4], [2]])
        self.assertEqual(video["bldcnt"], 0x0641)

    def test_hull_window_covers_only_solid_lines(self):
        scene = opening.field_data(self.rom, BLACKBIRD_SCENE, compact=True)
        halves = scene["light_window"]
        self.assertEqual(len(halves), hull_light.HULL_ROWS)
        self.assertEqual(max(halves), 200)
        self.assertFalse(hull_light.lit(halves, hull_light.HULL_CENTRE, hull_light.HULL_TOP - 1))
        self.assertTrue(hull_light.lit(halves, hull_light.HULL_CENTRE, 96))


if __name__ == "__main__":
    unittest.main()
