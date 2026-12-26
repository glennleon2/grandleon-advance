"""OriginalC3/ending instruction fixtures in isolated scratch RAM.

The unchanged verified ROM supplies the executable overlay. Audio posts are
the race leaf harness's explicit mailbox boundaries; no live game, emulator
state, save or cartridge is patched.
"""

import unittest

import toolpath  # noqa: F401
from snes_leaf import OverlayLeaf, get, put


class OriginalEndingSequence(unittest.TestCase):
    def test_palette6439_steps_components_and_obeys_the_frame_mask(self):
        c = OverlayLeaf()
        c.dp = 0
        c.p = 0x20
        c.mem[0x643E] = 15
        for a, v in (
            (0x360, 0xB574),
            (0x362, 0x2200),
            (0x364, 2),
            (0x366, 2),
            (0xB574, 0x7FFF),
            (0xB576, 0),
            (0x2200, 0),
            (0x2202, 0x7FFF),
            (8, 16),
        ):
            put(c.mem, a, v)
        c.run(0x6439)
        self.assertEqual((get(c.mem, 0x2200), get(c.mem, 0x2202), c.mem[0x366]), (0x421, 0x7BDE, 1))
        put(c.mem, 8, 17)
        c.dp = 0
        c.run(0x6439)
        self.assertEqual((get(c.mem, 0x2200), c.mem[0x366]), (0x421, 1))
        put(c.mem, 8, 32)
        c.dp = 0
        c.run(0x6439)
        self.assertEqual((get(c.mem, 0x2200), c.mem[0x366]), (0x842, 0))

    def test_signed_multiply33d6_matches_exact_original_products(self):
        values = (0, 1, 0x7FFF, 0x8000, 0xFFFF)

        def signed(v):
            return v - 65536 if v & 0x8000 else v

        for a in values:
            for b in values:
                c = OverlayLeaf()
                c.dp = 0xA00
                c.p = 0
                put(c.mem, 0xAF0, a)
                put(c.mem, 0xAF2, b)
                c.run(0x33D6)
                self.assertEqual(
                    get(c.mem, 0xAF4) | (get(c.mem, 0xAF6) << 16),
                    signed(a) * signed(b) & 0xFFFFFFFF,
                )

    def test_loss_reset_waits_for_pad_then_exactly128_decrements(self):
        c = OverlayLeaf()
        c.p = 0
        put(c.mem, 0x399, 128)
        c.run(0x63D5)
        self.assertEqual(get(c.mem, 0x399), 128)
        put(c.mem, 2, 0x80)
        c.run(0x63D5)
        self.assertEqual(c.audio[-1][:2], b"\x81\x40")
        self.assertEqual(c.result, 0x63F5)
        self.assertIn(0x3495, [get(c.mem, 0x920 + i) for i in range(0, 32, 2)])
        for _ in range(127):
            c.run(0x63F5)
        self.assertEqual(get(c.mem, 0x399), 1)
        c.run(0x63F5, 0x63FA)
        self.assertEqual(get(c.mem, 0x399), 0)
        self.assertEqual(c.mem[0x63FA:0x63FE], bytes((0x5C, 0x00, 0xFF, 0x00)))

    def test_source_sprite0dbc_and_text64ca_have_real_oam_positions(self):
        c = OverlayLeaf()
        c.p = 0
        put(c.mem, 0x11, 0)
        put(c.mem, 0x13, 0x900)
        c.mem[0x15] = 10
        c.mem[0x17] = 20
        c.mem[0x6640:0x6644] = bytes((0x82, 0x3C, 3, 4))
        c.x = 0x6640
        c.bank = 0xC3
        c.run(0x0DBC)
        self.assertEqual(c.mem[0x700:0x704], bytes((13, 24, 0x82, 0x3C)))
        self.assertEqual(get(c.mem, 0x11), 4)
        c = OverlayLeaf()
        c.p = 0x20
        c.mem[0x64D6] = 20
        c.mem[0x64DA] = 30
        c.mem[0x6525] = 0x3E
        c.mem[0x662F + 0x41] = 9
        c.mem[0x664F + 0x41] = 7
        c.mem[0x6000:0x6002] = bytes((0x41, 0x40))
        put(c.mem, 0x13, 0x900)
        c.x = 0x6000
        c.run(0x64CA)
        self.assertEqual(c.mem[0x700:0x704], bytes((20, 30, 7, 0x3E)))
        self.assertEqual((get(c.mem, 0x11), c.mem[0x900] & 0x80), (4, 0x80))


if __name__ == "__main__":
    unittest.main(verbosity=2)
