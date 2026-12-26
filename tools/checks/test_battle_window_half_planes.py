"""Exact window arithmetic tables against the previous integer edge walks."""

import unittest

import toolpath  # noqa: F401
from extract_assets import read_rom
from extract_battle_script_assets import BANKS, half_plane_span


class WindowMathTables(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rom = read_rom()

    def test_all_half_plane_spans_match_the_integer_walk(self):
        for angle in range(256):
            ray = BANKS["ce"] + 0xF28E + angle * 2
            across, down = self.rom[ray] - 128, self.rom[ray + 1] - 112
            sign = -1 if (across < 0) != (down < 0) else 1
            if down:
                step, rest = divmod(abs(across), abs(down))
                size, quotient, remainder = abs(down), 0, 0
            else:
                step, rest, size, quotient, remainder = 0, 0, 1, 65535, 0
                sign = 1 if across > 0 else -1
            distances = []
            for _ in range(113):
                distances.append(min(65535, quotient))
                quotient += step
                remainder += rest
                if remainder >= size:
                    quotient += 1
                    remainder -= size
            for row in range(224):
                intercept = 128 + (-sign if row < 112 else sign) * distances[abs(row - 112)]
                intercept = min(255, max(0, intercept))
                expected = intercept << 8 if angle < 128 else 0xFF00 | intercept
                self.assertEqual(half_plane_span(self.rom, angle, row), expected, (angle, row))

    def test_corrected_reciprocal_is_exact_for_every_edge(self):
        for divisor in range(1, 256):
            reciprocal = 65536 // divisor
            for distance in range(256):
                numerator = distance << 8
                product = numerator * reciprocal
                self.assertLess(product, 1 << 32)
                estimate = product >> 16
                result = estimate + (numerator - estimate * divisor >= divisor)
                self.assertEqual(result, numerator // divisor, (distance, divisor))


if __name__ == "__main__":
    unittest.main()
