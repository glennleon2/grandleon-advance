"""Exercise malformed compression and the extracted native artwork contract."""

import tempfile
import unittest
from pathlib import Path

import toolpath  # noqa: F401
from roms import have_rom
import extract_assets as assets
from lz import LzError, lz_decompress


class LzBoundsTests(unittest.TestCase):
    def test_eight_literals(self):
        self.assertEqual(lz_decompress(bytes([9, 0, 0]) + b"abcdefgh" + b"\x00", 0), b"abcdefgh")

    def test_overlapping_reference(self):
        stream = bytes([10, 0, 2, ord("A"), 1, 0]) + b"bcdefg" + b"\x00"
        self.assertEqual(lz_decompress(stream, 0), b"AAAAbcdefg")

    def test_partial_continuation(self):
        stream = bytes([9, 0, 0]) + b"abcdefgh" + bytes([3, 18, 0, 128]) + b"XYZ" + b"\x00"
        self.assertEqual(lz_decompress(stream, 0), b"abcdefghXYZ")

    def test_rejects_bad_headers_references_and_segments(self):
        malformed = [
            b"",
            b"\x00",
            b"\xff\xff\x00",  # missing/oversized header
            bytes([3, 0, 255, 0, 0, 0]),  # zero reference distance
            bytes([3, 0, 255, 1, 0, 0]),  # no earlier output
            bytes([1, 0, 0, 0]),  # truncated literal group
            bytes([0, 0, 9, 4, 0, 0]),  # impossible continuation bit count
            bytes([0, 0, 1, 0, 0]),  # backwards continuation extent
        ]
        for stream in malformed:
            with self.subTest(stream=stream), self.assertRaises(LzError):
                lz_decompress(stream, 0)

    def test_output_budget(self):
        with self.assertRaises(LzError):
            lz_decompress(bytes([9, 0, 0]) + b"abcdefgh" + b"\x00", 0, max_output=7)


class LocalRomAssetsTests(unittest.TestCase):
    @unittest.skipUnless(have_rom(".sfc"), "local USA ROM not present")
    def test_verified_artwork_and_rom_header_handling(self):
        rom = assets.read_rom()
        # A published upstream decompressor fingerprint, independent of this
        # exporter, checks the actual ROM's 4bpp graphics pack.
        block = lz_decompress(rom, 0x2A0CD4)
        self.assertEqual(len(block), 4096)
        fnv = 2166136261
        for value in block:
            fnv = ((fnv ^ value) * 16777619) & 0xFFFFFFFF
        self.assertEqual(fnv, 0x01CE97F4)
        test_root = (assets.ROOT / "build" / "asset-tests").resolve()
        test_root.mkdir(parents=True, exist_ok=True)
        if not test_root.is_relative_to(assets.ROOT.resolve()):
            raise RuntimeError("Asset test directory escaped workspace")
        with tempfile.TemporaryDirectory(dir=test_root) as folder:
            folder = Path(folder)
            headered = folder / "headered.smc"
            headered.write_bytes(bytes(512) + rom)
            self.assertEqual(assets.read_rom(headered), rom)
            damaged = bytearray(rom)
            damaged[0] ^= 1
            headered.write_bytes(damaged)
            with self.assertRaises(ValueError):
                assets.read_rom(headered)


if __name__ == "__main__":
    unittest.main()
