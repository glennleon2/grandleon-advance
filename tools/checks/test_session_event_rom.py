"""Bounded original65816 execution for the expanded field families.

Only isolated scratch RAM is changed. The local verified SNES ROM remains
unchanged; neither emulator state nor native fixtures supply the answers.
"""

import unittest
import toolpath  # noqa: F401
from extract_events import display_seeds
from snes_leaf import ROM, ScreenLeaf


def screen_leaf(operands):
    c = ScreenLeaf()
    c.bank = 0xC0
    c.p = 0x20
    c.y = 0x20
    c.bank7f[0x2022 : 0x2022 + len(operands)] = bytes(operands)
    return c


class PolygonLeaf(ScreenLeaf):
    def read(self, address, width=16):
        if address < 65536 and address >= 0x1700 and self.db == 0x7F:
            address |= 0x7F0000
        return super().read(address, width)

    def write(self, address, value, width=16, hardware=False):
        if address < 65536 and address >= 0x1700 and self.db == 0x7F:
            address |= 0x7F0000
        return super().write(address, value, width, hardware)


def original_polygon(xy):
    c = PolygonLeaf()
    c.bank = 0xC3
    c.p = 0x20
    c.mem[0x360:0x368] = bytes(xy)
    c.write(0x350, 0x17C8)
    c.write(0x352, 0x7F, 8)
    for row in range(256):
        c.write(0x7F17C8 + row * 2, 1)
    c.run(0x0EFA)
    return bytes(c.bank7f[0x17C8 : 0x17C8 + 448])


class OriginalExpandedEvents(unittest.TestCase):
    def test_location_graphics_header_selects_the_bg3_mask(self):
        for scene in range(512):
            c = screen_leaf(())
            c.dp = 0x100
            c.s = 0xFFF
            c.write(0x1FE, scene * 14)
            c.run(0x6DCF, (0x6DD9, 0x6E26))
            self.assertEqual(c.read(0x1BB, 8), int(ROM[0x360002 + scene * 14] == 0xFF))

    def test_map_display_seeds_match_location_load(self):
        # Exercise the original TM/TS bit packing for every source byte.
        for absent in (0, 1):
            for screens in range(256):
                c = screen_leaf(())
                c.dp = 0x100
                c.write(0x1BB, absent, 8)
                c.write(0xB504, screens, 8)
                c.write(0xB505, screens ^ 0x5A, 8)
                c.run(0xA40B, 0xA459)
                mask = 0x13 if absent else 0x17
                tm, ts = c.mem[0xBD7:0xBD9]
                self.assertEqual(
                    (tm, ts),
                    (
                        ((screens & 7) | ((screens & 8) << 1)) & mask,
                        (((screens & 0x70) >> 4) | ((screens & 0x80) >> 3)) & mask,
                    ),
                )
                self.assertEqual(c.mem[0xBDF:0xBE1], bytes((screens ^ 0x5A,)) * 2)
        seeds = {scene: (tm, ts, math) for scene, tm, ts, math in display_seeds(ROM)}
        self.assertEqual(
            [seeds[scene] for scene in (76, 80, 87, 334)],
            [(0x13, 0, 0), (0x13, 4, 0x42), (4, 0x13, 0x24), (0x13, 4, 0x13)],
        )
        self.assertEqual(
            [seeds[scene][:2] for scene in (251, 397, 169, 172)],
            [(0x13, 0), (0x13, 0), (0x13, 4), (0x17, 0)],
        )

    def test_effect_staging_wait_depends_on_the_saved_arena_bg3(self):
        for main in range(32):
            for sub in range(32):
                c = screen_leaf(())
                c.bank = 0xCD
                c.write(0x2C66, main, 8)
                c.write(0x2C67, sub, 8)
                c.run(0x0F16, (0x0F20, 0x0F28))
                self.assertEqual(c.pc, 0x0F20 if (main | sub) & 4 else 0x0F28)
        c = screen_leaf(())
        c.bank = 0xCD
        c.run(0x0F23, 0x0F25)
        self.assertEqual(c.a & 255, 15)

    def test_clearing_f1_restores_map_blend(self):
        for original in (0, 0x13, 0x24, 0x42, 0xBF):
            c = screen_leaf((0,))
            c.dp = 0x100
            c.write(0x121, 0xD5, 8)
            c.write(0xBDF, original, 8)
            c.write(0xBE0, 0x97, 8)
            c.run(0x3D07)
            self.assertEqual(c.mem[0x121:0x123], b"\xe0\xe0")
            self.assertEqual(c.mem[0xBDF:0xBE1], bytes((original,)) * 2)

    def test_scripted_equipment_strip_preserves_ayla_weapon_and_restores_hp(self):
        for character in range(7):
            c = ScreenLeaf()
            c.bank = 0xC2
            c.dp = 0x400
            c.p = 0x30
            base = 0x2600 + character * 80
            c.write(0x4C0, character, 8)
            c.write(0x4C9, 0, 8)
            c.write(base + 5, 300)
            c.write(base + 3, 12)
            for offset, value in ((0x29, 61), (0x28, 0x60), (0x27, 0x80), (0x2A, 0xA0)):
                c.write(base + offset, value, 8)
            c.run(0x8D8F)
            self.assertEqual(
                tuple(c.read(base + o, 8) for o in (0x29, 0x28, 0x27, 0x2A)),
                (61 if character == 5 else 0, 0x5A, 0x7B, 0x94),
            )
            self.assertEqual(c.read(base + 3), 300)
            self.assertEqual(sum(c.mem[0x2500:0x2600]), 0)

    def test_scripted_equipment_returns_old_item_and_spends_new_when_held(self):
        for new, gear, old in (
            (0x3D, 0x29, 0x3C),
            (0x60, 0x28, 0x61),
            (0x80, 0x27, 0x81),
            (0xA0, 0x2A, 0xA1),
        ):
            for held in (0, 1):
                c = ScreenLeaf()
                c.bank = 0xC2
                c.dp = 0x400
                c.p = 0x30
                base = 0x2740
                c.write(0x4C0, 4, 8)
                c.write(0x4C9, new, 8)
                c.write(base + 5, 300)
                c.write(base + gear, old, 8)
                if held:
                    c.write(0x2400, new, 8)
                    c.write(0x2500, 1, 8)
                c.run(0x8D8F)
                self.assertEqual(c.read(base + gear, 8), new)
                items = {
                    c.read(0x2400 + i, 8): c.read(0x2500 + i, 8)
                    for i in range(256)
                    if c.read(0x2500 + i, 8)
                }
                self.assertEqual(items, {old: 1})
                self.assertEqual(c.read(base + 3), 375 if new == 0xA0 else 300)

    def test_original_quad_raster_fixtures(self):
        fixtures = (
            ((20, 20, 20, 180, 200, 180, 200, 20), 0xCDB76118),
            ((20, 20, 200, 20, 200, 180, 20, 180), 0x7CB74D60),
            ((128, 0, 0, 112, 128, 223, 255, 112), 0x58D1888A),
            ((0, 0, 0, 223, 255, 223, 255, 0), 0x494719B5),
            ((50, 50, 50, 50, 50, 50, 50, 50), 0x8474FC45),
            ((72, 80, 80, 80, 251, 126, 251, 126), 0x6857EF15),
            ((255, 255, 0, 200, 50, 0, 200, 5), 0x926BFB45),
            ((5, 30, 40, 210, 180, 190, 220, 5), 0x28A77966),
        )
        for xy, expected in fixtures:
            h = 2166136261
            for byte in original_polygon(xy):
                h = ((h ^ byte) * 16777619) & 0xFFFFFFFF
            self.assertEqual(h, expected)

    def test_local_byte_add_preserves_both_high_bytes_and_wraps(self):
        for source, target in ((0, 0), (255, 1), (128, 200), (231, 231)):
            c = screen_leaf((4, 7))
            c.write(0x7F0208, source | 0xA500)
            c.write(0x7F020E, target | 0x5A00)
            c.run(0x6A45)
            self.assertEqual(
                (c.x, c.p & 1, c.read(0x7F0208), c.read(0x7F020E)),
                (0x23, 1, source | 0xA500, ((source + target) & 255) | 0x5A00),
            )

    def test_direct_jump_preserves_velocity_high_bytes_and_yields(self):
        c = screen_leaf((0xF0, 0x10, 3, 4))
        c.write(0x6D, 6)
        c.write(0x1906, 0x1200)
        c.write(0x1986, 0xFD00)
        c.run(0x4E25)
        self.assertEqual((c.x, c.p & 1), (0x20, 0))
        self.assertEqual(
            (c.read(0x1906), c.read(0x1986), c.read(0x1B87, 8), c.read(0x1A07, 8)),
            (0x12F0, 0xFD10, 3, 4),
        )
        self.assertEqual((c.read(0x1A86, 8), c.read(0x1B86, 8)), (1, 1))
        c.y = 0x20
        c.run(0x4E25)
        self.assertEqual((c.x, c.p & 1), (0x20, 0))
        c.write(0x1A07, 0, 8)
        c.y = 0x20
        c.run(0x4E25)
        self.assertEqual((c.x, c.p & 1, c.read(0x1A86, 8), c.read(0x1B86, 8)), (0x25, 1, 0, 0))

    def test_coordinate_ticket_completes_without_reaching_target(self):
        c = screen_leaf((20, 30, 3))
        c.write(0x6D, 6)
        c.write(0x1A86, 1, 8)
        c.write(0x1A07, 0, 8)
        c.write(0x1806, 0x580)
        c.write(0x1886, 0x6FF)
        c.run(0x4FEA)
        self.assertEqual((c.x, c.p & 1, c.read(0x1A86, 8)), (0x24, 1, 0))
        self.assertEqual((c.read(0x1806), c.read(0x1886)), (0x580, 0x6FF))

    def test_eight_channel_seed_matches_snes_divider(self):
        pairs = ((10, 20), (20, 10), (0, 255), (255, 0), (37, 37), (2, 3), (3, 2), (128, 127))
        for duration in (0, 1, 3, 255):
            c = screen_leaf((duration, *[n for pair in pairs for n in pair]))
            c.run(0x3F26)
            self.assertEqual(
                (c.x, c.p & 1, c.read(0x39, 8), c.read(0x7F1CE8, 8)), (0x32, 0, 6, duration)
            )
            for i, (start, target) in enumerate(pairs):
                magnitude = abs(target - start) * 256
                delta = (magnitude // duration if duration else 65535) if magnitude else 0
                if target < start:
                    delta = -delta & 65535
                self.assertEqual(c.read(0x7F1CE9 + 2 * i), start * 256)
                self.assertEqual(c.read(0x7F1CF9 + 2 * i), delta)

    def test_line_countdown_publishes_vertices_and_only_zeroes_x_deltas(self):
        for count in (0, 1, 255):
            c = screen_leaf(())
            c.write(0x7F1CE8, count, 8)
            for i in range(8):
                c.write(0x7F1CE9 + i * 2, (10 + i) * 256)
                c.write(0x7F1CF9 + i * 2, 31 + i)
            # Stop before the separate polygon rasterizer; its exact input
            # and all state writes before it remain original execution.
            c.run(0x2409, 0x24A3)
            self.assertEqual(c.read(0x7F1CE8, 8), max(0, count - 1))
            self.assertEqual(tuple(c.read(0x360 + i, 8) for i in range(8)), tuple(range(10, 18)))
            self.assertEqual((c.read(0xBDB, 8), c.read(0xBDE, 8)), (0x20, 0x12))
            self.assertEqual(c.bank7f[0x1522:0x1524], b"\x17\x17")
            for i in range(8):
                self.assertEqual(c.read(0x7F1CF9 + i * 2), 0 if not count and not i % 2 else 31 + i)


if __name__ == "__main__":
    unittest.main(verbosity=2)
