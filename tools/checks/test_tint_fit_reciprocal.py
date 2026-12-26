"""Check corrected tint-fit division against exact division over its full domain."""

import unittest
import toolpath  # noqa: F401


class TintFitDivisionTests(unittest.TestCase):
    def test_all_representable_offset_magnitudes(self):
        for total in range(1, 241):
            divisor = total * 16
            reciprocal = 4096 // total
            for magnitude in range(31 * divisor + 1):
                quotient = magnitude * reciprocal >> 16
                remainder = magnitude - quotient * divisor
                if remainder >= divisor:
                    quotient += 1
                    remainder -= divisor
                if remainder >= divisor:
                    quotient += 1
                if quotient != magnitude // divisor:
                    self.fail(f"total={total}, magnitude={magnitude}")
                if magnitude * reciprocal >= 2**32:
                    self.fail("product exceeds the ARM unsigned word")


if __name__ == "__main__":
    unittest.main()
