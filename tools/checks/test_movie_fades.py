"""Movie fades end on flat black and flat white (settle_fades in tools/encode_movie.py)."""

import json
import unittest

import numpy as np

import toolpath  # noqa: F401
from encode_movie import (
    COLOURS,
    PICTURE_TOP,
    SOURCE_HEIGHT,
    SOURCE_WIDTH,
    WHITE,
    WIDTH,
    colour_table,
    picture,
)
from movie_player_test import converted

SHOWN_ROWS = 134
WHITE_PIXEL = 0x7FFF
OFF_WHITE, OFF_BLACK, INK = 236, 7, 40


def shown(rgb):
    """A picture as the screen shows it, had the encoder lost nothing."""
    coded = np.frombuffer(picture(rgb, json.loads(COLOURS.read_text())), np.uint8)
    table = np.frombuffer(colour_table(), "<u2").reshape(32, 32, 32, 2)
    planes = coded.reshape(-1, WIDTH)
    return planes, converted(planes, table) & WHITE_PIXEL


def flat(level):
    rgb = np.full((SOURCE_HEIGHT, SOURCE_WIDTH, 3), level, np.uint8)
    rgb[: PICTURE_TOP + 1] = 0  # the letterbox takes the first line of the movie's area
    return rgb


class MovieFades(unittest.TestCase):
    def test_almost_white_becomes_flat_white(self):
        planes, screen = shown(flat(OFF_WHITE))
        self.assertTrue((planes[:SHOWN_ROWS] == WHITE).all())
        self.assertTrue((screen == WHITE_PIXEL).all())

    def test_tinted_white_loses_its_tint(self):
        rgb = flat(OFF_WHITE)
        rgb[PICTURE_TOP + 1 :, :, 2] -= 8
        self.assertTrue((shown(rgb)[1] == WHITE_PIXEL).all())

    def test_almost_black_becomes_flat_black(self):
        self.assertFalse(shown(flat(OFF_BLACK))[1].any())

    def test_caption_on_white_stays(self):
        rgb = flat(OFF_WHITE)
        rgb[100:120, 100:140] = INK
        planes, screen = shown(rgb)
        self.assertLess(int(planes[82, 112]), INK + 8)
        self.assertEqual(int(screen[20, 20]), WHITE_PIXEL)

    def test_other_pictures_keep_their_levels(self):
        rgb = flat(OFF_WHITE)
        rgb[:, : SOURCE_WIDTH * 6 // 10] = 90
        planes, _ = shown(rgb)
        self.assertLess(int(planes[60, 220]), WHITE - 8)


if __name__ == "__main__":
    unittest.main()
