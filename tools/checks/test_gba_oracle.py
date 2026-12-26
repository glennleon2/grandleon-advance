"""Frontend ABI/bounds/pixel tests; no emulator library or ROM is executed."""

import ctypes as C
from pathlib import Path
import struct
import tempfile
import unittest
import zlib

import toolpath  # noqa: F401
from gba_oracle import GbaOracle, Mapping, gba_mask, MAX_READ

ROOT = Path(__file__).resolve().parents[2]


class FrontendTests(unittest.TestCase):
    def test_address_pins_and_mirrors(self):
        m = Mapping(1, 5, 0x03000000, 0xFF000000, 0, 0x8000)
        self.assertEqual(m.physical(0x03000003), 8)
        self.assertEqual(m.physical(0x03008003), 8)
        self.assertIsNone(m.physical(0x02000003))
        compact = Mapping(1, 0, 0x1000, 0xF000, 8, 16)
        self.assertEqual(compact.physical(0x1007), 7)
        self.assertEqual(compact.physical(0x100F), 7)
        self.assertEqual(compact.physical(0x1010), 8)
        self.assertEqual(compact.physical(0x101F), 15)

    def test_bounded_reads_and_null_first_claim(self):
        backing = C.create_string_buffer(bytes(range(16)))
        o = GbaOracle.__new__(GbaOracle)
        m = Mapping(C.addressof(backing), 0, 0x03000000, 0xFF000000, 0, 16)
        o.mappings = [m]
        self.assertEqual(o.read(0x0300000E, 4), bytes((14, 15, 0, 1)))
        for address, count in (
            (-1, 1),
            (0, -1),
            (0, MAX_READ + 1),
            (0xFFFFFFFF, 2),
            (0x100000000, 0),
        ):
            with self.assertRaises(ValueError):
                o.read(address, count)
        with self.assertRaises(ValueError):
            o.read(0x02000000, 1)
        o.mappings.insert(0, Mapping(0, 0, 0x03000000, 0xFF000000, 0, 16))
        with self.assertRaisesRegex(ValueError, "no readable backing"):
            o.read(0x03000000, 1)

    def test_gba_buttons_reach_the_corresponding_retro_buttons(self):
        o = GbaOracle.__new__(GbaOracle)
        pairs = (
            ("A", 8),
            ("B", 0),
            ("SELECT", 2),
            ("START", 3),
            ("RIGHT", 7),
            ("LEFT", 6),
            ("UP", 4),
            ("DOWN", 5),
            ("R", 11),
            ("L", 10),
        )
        for button, retro in pairs:
            o.keys = gba_mask([button])
            self.assertEqual(o._input(0, 1, 0, retro), 1)
            self.assertEqual(o._input(0, 1, 0, 256), 1 << retro)
            self.assertEqual(o._input(1, 1, 0, retro), 0)
        self.assertEqual(gba_mask(["A", "A", "LEFT"]), 33)
        with self.assertRaises(ValueError):
            gba_mask(0x400)
        with self.assertRaises(ValueError):
            gba_mask(["X"])

    def test_actual_video_pixel_conversion_and_pitch(self):
        o = GbaOracle.__new__(GbaOracle)
        folder = ROOT / "build/gba-oracle-tests"
        folder.mkdir(parents=True, exist_ok=True)
        # Red/green plus nonpixel padding catches confusing pitch with width.
        formats = (
            (2, b"\x00\xf8\xe0\x07\xff\xff\xff\xff", 8),
            (0, b"\x00\x7c\xe0\x03\xff\xff\xff\xff", 8),
            (1, b"\x00\x00\xff\x00\x00\xff\x00\x00\xff\xff\xff\xff", 12),
        )
        with tempfile.TemporaryDirectory(dir=folder) as temp:
            for pixel_format, raw, pitch in formats:
                o.pixel_format = pixel_format
                o.video = (2, 1, pitch, raw)
                path = Path(temp) / f"format{pixel_format}.png"
                o.screenshot(path)
                png = path.read_bytes()
                at, image = 8, b""
                while at < len(png):
                    size = struct.unpack_from(">I", png, at)[0]
                    if png[at + 4 : at + 8] == b"IDAT":
                        image += png[at + 8 : at + 8 + size]
                    at += size + 12
                self.assertEqual(zlib.decompress(image), b"\0\xff\0\0\0\xff\0")

    def test_nonzero_input_flushes_pending_update_without_lengthening_zero_waits(self):
        # Model the frame API's actual ordering: the prepared position reaches
        # a snapshot before the CPU samples this PPU frame's controller input.
        o = GbaOracle.__new__(GbaOracle)
        o.keys = o._override_mode = 0
        o.system = {"neutral_input_flushes": 0}
        o.serial = o.pending_x = o.shown_x = 0

        def state():
            words = [0] * 32
            words[6], words[11] = o.shown_x, o.serial
            return tuple(words)

        def run_one():
            o.serial += 1
            o.shown_x = o.pending_x
            o.pending_x += bool(o.keys & 16)

        o.state, o._run_one = state, run_one
        self.assertEqual(o.tick(16, 4)[6], 4)
        self.assertEqual(o.serial, 5)
        self.assertEqual(o.system["neutral_input_flushes"], 1)
        self.assertEqual(o.tick(0, 3)[6], 4)
        self.assertEqual(o.serial, 8)
        self.assertEqual(o.system["neutral_input_flushes"], 1)
        self.assertEqual(o.tick(16, 1)[6], 5)
        self.assertEqual(o.serial, 10)
        self.assertEqual(o.system["neutral_input_flushes"], 2)
        o._override_mode = 2
        o.tick(16, 2)
        self.assertEqual(o.serial, 12)
        self.assertEqual(o.system["neutral_input_flushes"], 2)


if __name__ == "__main__":
    unittest.main()
