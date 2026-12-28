"""Vortex room lighting: the DS subscreen sum as GBA blends, scored against the room data.

The DS adds the drifting light at full weight (BLDALPHA 0x1010), as SNES colour math does,
and averages the mist with what is behind it (0x0808).
"""

import unittest

import toolpath  # noqa: F401
import dream_field_assets
import extract_opening_assets as opening
import gba_video
from test_hull_light import shade_steps

VIEW = (120, 80)
DRIFTING_LIGHT_ROOMS = (578, 581, 601, 648, 663, 664)
# Among them the waterfall (597) and the mouths of the three Vortexes (595, 661, 662).
MIST_ROOMS = (595, 597, 624, 661, 662, 665, 666)
HAZE_ROOM = 626
# Bands of BG1-3 from back to front, as bg * 2 + priority.
BACK_TO_FRONT = (4, 2, 0, 3, 1, 5)
# Merged layers round a few shades to the room's sixteen palette rows.
PALETTE_STEP = 2


def layer_colour(room, band, x, y):
    """The colour one band of a BG shows at a room pixel, or None."""
    video = room["video"]
    cells, (width, height) = room["layers"][band >> 1], room["sizes"][band >> 1]
    if not cells:
        return None
    metatile = cells[(y >> 4) % height * width + (x >> 4) % width]
    entry = video["entries"][band][metatile * 4 + (y >> 3 & 1) * 2 + (x >> 3 & 1)]
    column = x & 7 ^ (7 if entry & 1024 else 0)
    row = y & 7 ^ (7 if entry & 2048 else 0)
    ink = video["tiles"][(entry & 1023) * 32 + row * 4 + column // 2] >> (4 * (column & 1)) & 15
    return video["palette"][(entry >> 12) * 16 + ink] if entry and ink else None


def composite(room, x, y):
    """The front main and subscreen pixels, summed where the main BG is lit."""
    front = {"main": None, "sub": None}
    lit = False
    for band in BACK_TO_FRONT:
        colour = layer_colour(room, band, x, y)
        if colour is None:
            continue
        screen = 1 << (band >> 1)
        if room["main"] & screen:
            front["main"], lit = colour, bool(room["effect"] & screen)
        if room["sub"] & screen:
            front["sub"] = colour
    if front["main"] is None:
        return room["video"]["palette"][0] if front["sub"] is None else front["sub"]
    if front["sub"] is None or not lit:
        return front["main"]
    return opening.blend_color(front["main"], front["sub"], room["effect"])


class VortexLight(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.sources = dream_field_assets.Sources()

    def assert_light(self, scene_id):
        room = self.sources.scene(scene_id)
        x0, y0, width, height = room["camera"]
        shown = gba_video.compose_preview(
            room["video"], room["layers"], room["sizes"], x0, y0, width, height, VIEW
        )
        wrong = sum(
            shade_steps(
                shown[row * VIEW[0] + column],
                composite(room, x0 + column * width // VIEW[0], y0 + row * height // VIEW[1]),
            )
            > PALETTE_STEP
            for row in range(VIEW[1])
            for column in range(VIEW[0])
        )
        self.assertEqual(wrong, 0)
        return room["video"]

    def test_drifting_light_covers_the_whole_room(self):
        for scene_id in DRIFTING_LIGHT_ROOMS:
            with self.subTest(scene=scene_id):
                video = self.assert_light(scene_id)
                self.assertEqual([ids for _, ids in video["plan"]], [[5], [4], [1, 3], [0, 2]])

    def test_mist_covers_the_whole_room(self):
        for scene_id in MIST_ROOMS:
            with self.subTest(scene=scene_id):
                video = self.assert_light(scene_id)
                self.assertEqual([ids for _, ids in video["plan"]], [[5], [4], [1, 3], [0, 2]])
                self.assertEqual(video["bldalpha"], 0x0808)

    def test_mountain_haze_keeps_the_ground_bands_apart(self):
        video = self.assert_light(HAZE_ROOM)
        self.assertEqual(video["plan"], [(0, [5]), (1, [1]), (2, [0]), (2, [2])])

    def test_mountain_haze_lights_the_actors(self):
        video = self.sources.scene(HAZE_ROOM)["video"]
        light = video["palette"][video["actor_light"]]
        self.assertEqual([light >> shift & 31 for shift in (0, 5, 10)], [4, 4, 3])
        for scene_id in DRIFTING_LIGHT_ROOMS:
            with self.subTest(scene=scene_id):
                self.assertEqual(self.sources.scene(scene_id)["video"]["actor_light"], 0)


if __name__ == "__main__":
    unittest.main()
