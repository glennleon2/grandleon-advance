"""Execute the original FF83 brightness leaves, including its first lookup.

The setup's last SNES quotient is explicitly staged in isolated hardware
scratch; original EF23 performs the multiply/shift and leaves the real B.
No live game or cartridge state is modified.
"""

import unittest
import toolpath  # noqa: F401
from snes_leaf import Leaf, ROM


class Gate83Original(unittest.TestCase):
    def test_original_setup_multiplier_leaves_nonzero_accumulator_high(self):
        c = Leaf()
        c.bank = 0xFD
        c.db = 0
        c.p = 0x20
        c.a = 0xFF
        c.write(0x4214, 65535 // 240)
        c.run(0xEF23)
        self.assertEqual(c.read(0x0C), 0x43F)
        self.assertEqual(c.a, 0x3F00)
        self.assertEqual(ROM[0x3DDDF5 + (c.a & 0xFF00)], 0x17)

    def test_original_pulse_updates_phase_before_lookup_for_all767_iterations(self):
        phase = 0
        first = []
        for tick in range(1, 768):
            c = Leaf()
            c.bank = 0xFD
            c.db = 0
            c.p = 0x20
            c.a = 0x3F00 if tick == 1 else 0
            c.write(0x35, phase)
            # Start after the vblank wait and stop after INIDISP was written.
            c.run(0xDB27, 0xDB3E)
            phase = (phase + 0x98) & 0x1FFF
            self.assertEqual(c.read(0x35), phase)
            index = 0x3F00 if tick == 1 else phase >> 8
            self.assertEqual(c.x, index)
            self.assertEqual(c.read(0x2100, 8), ROM[0x3DDDF5 + index])
            if tick <= 8:
                first.append(c.read(0x2100, 8) & 15)
        self.assertEqual(first, [7, 14, 14, 12, 12, 10, 8, 8])


if __name__ == "__main__":
    unittest.main(verbosity=2)
