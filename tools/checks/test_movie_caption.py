"""The renamed caption changes only the word's own area, and only while it shows."""

import unittest

import numpy as np

import toolpath  # noqa: F401
import movie_caption as caption
import theater_movies


class MovieCaptionTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        noise = np.random.default_rng(1).integers(
            0, 40, (caption.FADE_END + 4, caption.HEIGHT, caption.WIDTH, 3), np.uint8
        )
        cls.before = noise
        cls.after = noise.copy()
        caption.rename_sword(cls.after)

    def test_original_word_overlay(self):
        data = theater_movies.sword_caption()
        self.assertEqual(len(data), 18 + 16 * 70)
        for ink, end in zip(data[:18:2], data[1:18:2]):
            self.assertTrue(0 <= ink <= end <= 70)
        self.assertLessEqual(max(data[18:]), 31)
        self.assertGreater(max(data[18:]), 20)

    def test_only_the_word_area_changes(self):
        outside = self.after != self.before
        outside[:, caption.TOP : caption.BOTTOM, caption.LEFT : caption.RIGHT] = False
        self.assertFalse(outside.any())

    def test_only_captioned_pictures_change(self):
        changed = np.nonzero((self.after != self.before).any((1, 2, 3)))[0]
        self.assertGreaterEqual(changed[0], min(caption.TYPED))
        self.assertLess(changed[-1], caption.FADE_END)

    def test_word_is_typed_from_the_left(self):
        def letters(number):
            return int((self.after[number][caption.BOX].min(2) > 150).sum())

        self.assertLess(letters(327), letters(330))
        self.assertLess(letters(330), letters(333))
        self.assertLess(letters(333), letters(335))

    def test_new_word_fits_its_area(self):
        for word in caption.read_words():
            self.assertEqual(float(word[:, -4:].max()), 0)
            self.assertEqual(float(word[[0, -1]].max()), 0)


if __name__ == "__main__":
    unittest.main()
