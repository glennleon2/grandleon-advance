"""Original65816 world-script leaves; scratch RAM only, verified USA ROM.

The same instructions own the native map-write, copy, record and mosaic
fixtures. No live emulator save or source ROM is modified.
"""

import unittest
import toolpath  # noqa: F401
from extract_world_travel import descriptor, packet
from snes_leaf import ROM, StoryLeaf


class WorldLeaf(StoryLeaf):
    def __init__(self):
        super().__init__()
        self.bank = 0xC2
        self.db = 0
        self.p = 0
        self.wmaddress = 0

    def write(self, address, value, width=16, hardware=False):
        if address >> 16 == 0x7F:
            at = address & 65535
            self.bank7f[at] = value & 255
            if width == 16:
                self.bank7f[(at + 1) & 65535] = value >> 8 & 255
            return
        if address == 0x2180:
            for shift in range(0, width, 8):
                super().write(self.wmaddress & 65535, value >> shift, 8)
                self.wmaddress = (self.wmaddress + 1) & 0x1FFFF
            return
        super().write(address, value, width, hardware)
        if address in (0x2181, 0x2182, 0x2183):
            self.wmaddress = self.read(0x2181) | (self.read(0x2183, 8) & 1) << 16


def original(operands):
    c = WorldLeaf()
    c.bank7f[0x400 : 0x400 + len(operands)] = bytes(operands)
    c.write(0x58, 0x400)
    c.write(0x5A, 0x7F, 8)
    return c


class OriginalWorldOperations(unittest.TestCase):
    def test_tile_write_uses_all_six_source_bases(self):
        for layer, base in enumerate((0x4000, 0x5800, 0x7000, 0x6000, 0x6800, 0x7000), 1):
            c = original((7, layer, 3, 1, 0xA7))
            c.run(0x116B)
            self.assertEqual(c.read(base + 99, 8), 0xA7)
            self.assertEqual(c.a, 5)

    def test_cross_layer_rectangle_advances_both_source_rows(self):
        c = original((0x4F, 1, 2, 4, 2, 5, 9, 4, 3))
        for row in range(3):
            for col in range(4):
                c.write(0x4000 + (4 + row) * 96 + 2 + col, 10 * row + col, 8)
        c.run(0x1B2F)
        self.assertEqual(
            [list(c.mem[0x5800 + (9 + r) * 96 + 5 : 0x5800 + (9 + r) * 96 + 9]) for r in range(3)],
            [[0, 1, 2, 3], [10, 11, 12, 13], [20, 21, 22, 23]],
        )
        self.assertEqual(
            (c.read(0x10), c.read(0x13), c.read(0, 8), c.read(1, 8), c.read(2, 8), c.a),
            (0x4000 + 7 * 96 + 2, 0x5800 + 12 * 96 + 5, 4, 0, 0, 9),
        )

    def test_copy_overlap_is_forward_and_zero_width_is256(self):
        c = original((0x4F, 1, 0, 0, 1, 1, 0, 8, 1))
        c.mem[0x4000:0x4009] = bytes(range(1, 10))
        c.run(0x1B2F)
        self.assertEqual(list(c.mem[0x4000:0x4009]), [1] * 9)
        c = original((0x4F, 1, 0, 0, 2, 0, 20, 0, 1))
        source = bytes((i * 17 + 29) & 255 for i in range(256))
        c.mem[0x4000:0x4100] = source
        c.run(0x1B2F)
        self.assertEqual(bytes(c.mem[0x5800 + 20 * 96 : 0x5800 + 20 * 96 + 256]), source)
        self.assertEqual((c.read(0, 8), c.read(2, 8)), (0, 0))

    def test_record_flags_keep_low_seven_bits_and_exact_record_stride(self):
        for kind, base, stride in ((0, 0x7E00, 7), (1, 0x8300, 3), (2, 0x8180, 3)):
            for index in (0, 3, 127, 255):
                c = original((0x44, kind, index))
                address = base + index * stride
                c.write(address, 0x35, 8)
                c.run(0x1A52)
                self.assertEqual(
                    (c.read(address, 8), c.read(0x10), c.read(0x12, 8)), (0xB5, address, 0x7E)
                )
                c.bank7f[0x400] = 0x45
                c.run(0x1AAC)
                self.assertEqual(c.read(address, 8), 0x35)

    def test_blackbird_and_lavos_handoffs_write_field_story_bytes(self):
        script = packet(ROM, 0x6FFE0, descriptor(ROM, 6)[22])
        for pc, suffix in (
            (0x0AAB, "13 00 00 02 34 4f 7c 15 ad 1b 08 05 6b 00 08 09 52"),
            (0x0C7B, "13 00 00 04 34 4f 7c 13 00 00 06 34 48 7c 15 ad 1b 10 05 d3 01 07 0a 52"),
            (0x0E9E, "13 00 00 06 34 4f 7c 15 ad 1b 20 05 d3 01 07 0a 52"),
        ):
            with self.subTest(pc=hex(pc)):
                expected = bytes.fromhex(suffix)
                self.assertEqual(script[pc - 0x400 : pc - 0x400 + len(expected)], expected)
        for entry, target in ((0x7C48, 0xCE), (0x7C4F, 0xDA)):
            for value in (0, 2, 4, 6, 255):
                with self.subTest(entry=hex(entry), value=value):
                    cpu = WorldLeaf()
                    cpu.p = 0x20
                    cpu.write(0, 0xA500 | value)
                    cpu.bank7f[target - 1 : target + 2] = b"\x3c\x59\xa7"
                    cpu.run(entry)
                    self.assertEqual(
                        cpu.bank7f[target - 1 : target + 2], bytes((0x3C, value, 0xA7))
                    )

    def test_fractional_bg3_drift_consumes_camera_motion(self):
        for era, script_pc, entry, positions in (
            (2, 0x0449, 0x7702, ((3, 6, 0x8931), (0, 8, 0x1262), (0xFFFC, 10, 0x9B93))),
            (
                4,
                0x045B,
                0x77F2,
                ((0xFFF5, 0xFFFA, 0xADF4), (0xFFE4, 0xFFF0, 0x5BE8), (0xFFD3, 0xFFE6, 0x09DC)),
            ),
        ):
            with self.subTest(era=era):
                script = packet(ROM, 0x6FFE0, descriptor(ROM, era)[22])
                self.assertEqual(
                    script[script_pc - 0x400 : script_pc - 0x400 + 3],
                    bytes((0x35, entry & 255, entry >> 8)),
                )
                cpu = WorldLeaf()
                block = 0xC30
                cpu.write(0x4E, block)
                cpu.write(0x24, 2)
                cpu.write(0x2A, 7)
                cpu.write(0x1BF1, 5)
                cpu.write(0x1BF3, 0xFFFD)
                cpu.write(0x294, 0x10, 8)
                cpu.p = 0x20
                cpu.run(entry)
                self.assertEqual(
                    tuple(cpu.read(a) for a in (0x24, 0x2A, 0x1BF1, 0x1BF3, block + 2)),
                    (2, 7, 5, 0xFFFD, 0),
                )
                cpu.write(0x294, 0, 8)
                for x, y, frac in positions:
                    cpu.p = 0x20
                    cpu.run(entry)
                    self.assertEqual(
                        tuple(cpu.read(a) for a in (0x24, 0x2A, block + 0x12, 0x1BF1, 0x1BF3)),
                        (x, y, frac, 0, 0),
                    )

    def test_world_five_nudges_only_bg1_every_fourth_visit(self):
        script = packet(ROM, 0x6FFE0, descriptor(ROM, 5)[22])
        at = 0x0439 - 0x0400
        self.assertEqual(script[at : at + 3], bytes.fromhex("35 49 78"))
        cpu = WorldLeaf()
        block = 0xC30
        cpu.write(0x4E, block)
        cpu.write(0x20, 0x302)
        cpu.write(0x22, 0x400)
        for visit in range(1, 8):
            cpu.p = 0x20
            cpu.run(0x7849)
            self.assertEqual(
                (cpu.read(0x20), cpu.read(0x22), cpu.read(block + 0x22, 8), cpu.p & 1),
                (0x302 + visit // 4, 0x400, visit, 0),
            )

    def test_mosaic_instant_and_timed_lifecycle(self):
        for up in (False, True):
            for rate in (0, 1, 3):
                c = original((0x2A if up else 0x2B, 5, rate))
                block = 0xC30
                c.write(0x4E, block)
                c.write(block + 7, 0x400)
                c.write(block + 9, 0x7F, 8)
                c.write(0x1F, 2 if up else 0xF2, 8)
                sizes = []
                for frame in range(100):
                    c.x = block
                    c.p = 0x20
                    c.run(0x21F8 if up else 0x2194)
                    sizes.append(c.read(0x1F, 8))
                    if c.p & 1:
                        break
                    c.write(block + 3, c.read(block + 3) + 1)
                self.assertLess(frame, 100)
                self.assertEqual(sizes[-1], 0xF7 if up else 7)
                self.assertEqual(frame, 0 if not rate else rate * (15 if up else 16))
                if rate:
                    self.assertEqual(sizes[0], 7 if up else 0xF7)


if __name__ == "__main__":
    unittest.main(verbosity=2)
