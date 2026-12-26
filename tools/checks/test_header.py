"""The cartridge header must never shift ARM instructions or linked ROM data."""

import pathlib
import tempfile
import unittest
import toolpath  # noqa: F401
from fix_header import LOGO, TITLE, fix

TEST_DIR = pathlib.Path(__file__).resolve().parents[2] / "build" / "header-tests"
TEST_DIR.mkdir(parents=True, exist_ok=True)


class HeaderTests(unittest.TestCase):
    def test_header_preserves_executable_offsets(self):
        original = bytes((i * 37 + 11) & 255 for i in range(1024))
        with tempfile.TemporaryDirectory(dir=TEST_DIR) as folder:
            path = pathlib.Path(folder) / "test.gba"
            path.write_bytes(original)
            fix(path)
            result = path.read_bytes()
            self.assertEqual(result[:4], original[:4])
            self.assertEqual(result[192:1024], original[192:])
            self.assertEqual(result[4:160], LOGO)
            self.assertEqual(result[160:172], TITLE)
            self.assertEqual((sum(result[160:190]) + 0x19) & 255, 0)
            self.assertEqual(len(result), 0x40000)
            fix(path)
            self.assertEqual(path.read_bytes(), result)

    def test_short_image_is_rejected(self):
        with tempfile.TemporaryDirectory(dir=TEST_DIR) as folder:
            path = pathlib.Path(folder) / "test.gba"
            path.write_bytes(bytes(191))
            with self.assertRaises(ValueError):
                fix(path)

    def test_large_image_uses_alignment_with_optional_capacity_padding(self):
        original = bytes((i * 19 + 3) & 255 for i in range(0x40005))
        with tempfile.TemporaryDirectory(dir=TEST_DIR) as folder:
            path = pathlib.Path(folder) / "test.gba"
            path.write_bytes(original)
            fix(path)
            result = path.read_bytes()
            self.assertEqual(len(result), 0x40008)
            self.assertEqual(result[192 : len(original)], original[192:])
            self.assertEqual(result[len(original) :], b"\xff" * 3)
            fix(path, pad_power_of_two=True)
            self.assertEqual(len(path.read_bytes()), 0x80000)


if __name__ == "__main__":
    unittest.main()
