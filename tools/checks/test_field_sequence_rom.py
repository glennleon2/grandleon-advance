"""Original65816 fixtures for FF97–9A and C3 circle mode1.

Only isolated scratch RAM is written. The supplied USA cartridge remains
unchanged. Raster calls are verified separately from their C0 state writers.
"""

import re
import unittest
import toolpath  # noqa: F401
from c_source import array_text
import extract_opening_assets as opening
from extract_assets import ROOT
from snes_leaf import ScreenLeaf
from test_iris_rom import original, table_hash


def cpu():
    c = ScreenLeaf()
    c.bank = 0xC0
    c.dp = 0x100
    c.p = 0x20
    c.y = 0x20
    return c


class OriginalFieldSequences(unittest.TestCase):
    def test_color_circle_arm_uses_literal_operands(self):
        for x, y, r in ((0, 0, 0), (127, 112, 32), (255, 255, 255)):
            c = cpu()
            c.bank7f[0x2023:0x2026] = bytes((x, y, r))
            c.run(0x4191)
            self.assertEqual(tuple(c.read(0x139 + i, 8) for i in range(5)), (4, x, y, 0, r))
            self.assertEqual(c.x, 0x25)

    def test_open_visit_keeps_byte_underflow_and_completion(self):
        for limit in (0, 1, 2, 32, 255):
            for radius in sorted(set((0, limit, max(0, limit - 1), 255))):
                c = cpu()
                c.write(0x139, 4, 8)
                c.write(0x13A, 127, 8)
                c.write(0x13B, 112, 8)
                c.write(0x13C, radius, 8)
                c.write(0x13D, limit, 8)
                c.run(0x232A, 0x237B)
                self.assertEqual(c.bank7f[0x1522:0x1524], b"\x17\x17")
                self.assertEqual((c.read(0x350, 8), c.read(0x352, 8)), (127, 112))
                self.assertEqual(c.read(0x354, 8), radius if radius < limit else (radius - 1) & 255)
                self.assertEqual(c.read(0x139, 8), 4 if radius < limit else 0)
                c.run(0x2381)
                self.assertEqual(c.read(0x13C, 8), (radius + 1) & 255 if radius < limit else radius)

    def test_close_waits_until_the_visit_after_radius_zero(self):
        for radius in (0, 1, 32, 255):
            c = cpu()
            c.write(0x139, 5, 8)
            c.write(0x13C, radius, 8)
            if radius:
                c.run(0x238A, 0x23DB)
                self.assertEqual(c.bank7f[0x1522:0x1524], b"\x17\x17")
                self.assertEqual(
                    (c.read(0x139, 8), c.read(0x13C, 8), c.read(0x354, 8)),
                    (5, radius - 1, radius - 1),
                )
            else:
                c.write(0x128, 0xFF, 8)
                c.bank7f[0x1522:0x1524] = b"\x17\x17"
                c.run(0x238A)
                self.assertEqual(c.bank7f[0x1522:0x1524], b"\0\0")
                self.assertEqual((c.read(0x139, 8), c.read(0xBDB, 8), c.read(0xBDE, 8)), (0, 0, 2))
                self.assertEqual(
                    (c.read(0x121, 8), c.read(0x122, 8), c.read(0x128, 8)), (0xE0, 0xE0, 0xDF)
                )

    def test_fixed_transition_services_publish_twice(self):
        for service, start, stop, tail, radius in (
            (7, 0x2514, 0x2577, 0x257D, 41),
            (8, 0x2514, 0x2577, 0x257D, 41),
            (9, 0x2589, 0x25FC, 0x2602, 39),
            (10, 0x2589, 0x25FC, 0x2602, 39),
        ):
            c = cpu()
            c.write(0x139, service, 8)
            c.run(start, stop)
            self.assertEqual(
                (c.read(0x350, 8), c.read(0x352, 8), c.read(0x354, 8)), (124, 6, radius)
            )
            self.assertEqual(
                (c.read(0xBD9, 8), c.read(0xBDA, 8), c.read(0xBDB, 8), c.read(0xBDE, 8)),
                (0, 3, 0, 0x22) if service < 9 else (0x20, 2, 0, 0x22),
            )
            self.assertEqual(c.bank7f[0x1522:0x1524], bytes((0x17, 0)))
            self.assertEqual(c.read(0x1D8D), 0x100)
            if service < 9:
                self.assertEqual((c.read(0x1D8F), c.read(0x1D91)), (0xF01D, 0x1C0))
            else:
                self.assertEqual(c.bank7f[0x1520:0x1522], bytes((4, 0x13)))
            c.run(tail)
            self.assertEqual(c.read(0x139, 8), service + 1 if service in (7, 9) else 0)

    def test_original_transition_map_allows_bg3_priority_bands_to_share_a_slot(self):
        rom = opening.read_rom()
        for sid, offset, selector in ((265, 436, 0x99), (429, 43, 0x9A)):
            header = rom[0x360000 + sid * 14 : 0x360000 + sid * 14 + 14]
            self.assertEqual(int.from_bytes(header[4:6], "little"), 144)
            _, body = opening.script.load_script(rom, int.from_bytes(header[8:10], "little"))
            self.assertEqual(body[offset : offset + 2], bytes((0xFF, selector)))

        scene = opening.field_data(rom, 265, compact=True)
        video = opening.native_video(scene)
        self.assertEqual(video["plan"], [(0, [5]), (1, [1]), (2, [0]), (2, [2])])
        self.assertTrue(all(not (low and high) for low, high in zip(*video["entries"][4:6])))
        self.assertEqual(scene["cgram"][0], 0)

        def bg3_pixel(band, x, y):
            width, height = video["sizes"][2]
            tile = video["maps"][2][((y // 16) % height) * width + (x // 16) % width]
            return scene["atlases"][2][band][tile * 256 + (y % 16) * 16 + x % 16]

        # The ROM writes H=$F01D and V=$01C0. The scanline trace's HDMA
        # decoder reports H=25. The low band is transparent in the entire
        # aperture at both offsets, preserving BG1/2 ordering when folded.
        aperture = original(124, 6, 41, 0)
        for horizontal in (25, 29):
            for y in range(47):
                left, right = aperture[(y + 1) * 2 : (y + 2) * 2]
                self.assertFalse(
                    any(bg3_pixel(0, x + horizontal, y + 449) for x in range(left, right + 1))
                )

        # At FF9A the real source script keeps BG3 scroll at (0,0). The
        # visible main plane is opaque wherever it admits the sub screen.
        aperture = original(124, 6, 39, 0)
        for y in range(32, 192):
            left, right = aperture[(y + 1) * 2 : (y + 2) * 2]
            self.assertTrue(
                all(
                    bg3_pixel(0, x, y + 1) or bg3_pixel(1, x, y + 1)
                    for x in range(8, 248)
                    if not left <= x <= right
                )
            )

    def test_complete_mode1_tables_are_original_instructions(self):
        source = (ROOT / "tests/test_field_sequence.c").read_text()
        section = array_text(source, "source_mode1")
        fixtures = re.findall(r"\{(\d+),(\d+),(\d+),0x([0-9a-f]+)u\}", section)
        self.assertEqual(len(fixtures), 10)
        for x, y, r, digest in fixtures:
            self.assertEqual(table_hash(original(int(x), int(y), int(r), 1)), int(digest, 16))


if __name__ == "__main__":
    unittest.main(verbosity=2)
