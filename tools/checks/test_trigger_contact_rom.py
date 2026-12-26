"""Original C0/9923 contact leaves: coordinate objects share the source probe.

Scratch CPU/RAM belong only to the bounded test harness. The verified local ROM
owns every executed instruction; live game/emulator state is never patched.
"""

import unittest

import toolpath  # noqa: F401
from snes_leaf import FieldLeaf


def contact(probe_x, probe_y, mode=7, active=0x80, party=False):
    c = FieldLeaf()
    c.bank = 0xC0
    c.p = 0x30
    c.bank7f[0x2000] = 3
    c.write(0x197, 6 if party else 2, 8)
    c.write(0x199, 0x80, 8)
    c.write(0x19B, 0x80, 8)
    c.write(0x0F06, active, 8)
    c.write(0x1106, mode, 8)
    c.write(0x1B07, 0, 8)
    c.write(0x1806, 408 * 16)
    c.write(0x1886, 272 * 16 - 1)
    c.write(0x66, probe_x)
    c.write(0x68, probe_y)
    # The shared10C2 tail is outside this isolated leaf; stop before it.
    c.run(0x9923, 0x10C2)
    return c


class OriginalTriggerContact(unittest.TestCase):
    def test_coordinate_kind_uses_the_same_probe_as_a_loaded_npc(self):
        for mode in (3, 4, 5, 6, 7):
            c = contact(400 * 16, 259 * 16 - 1, mode)
            self.assertEqual(c.read(0x1EB, 8), 6)
            self.assertFalse(c.p & 1)  # Coordinate objects do not block movement.
        center = contact(392 * 16, 263 * 16 - 1)
        self.assertEqual((center.pc, center.read(0x1EB, 8)), (0xFFFF, 0x80))

    def test_activation_removal_and_party_gates_still_exclude_coordinate_objects(self):
        for options in (dict(active=0), dict(mode=0x80), dict(party=True)):
            c = contact(400 * 16, 259 * 16 - 1, **options)
            self.assertEqual((c.pc, c.read(0x1EB, 8)), (0xFFFF, 0x80))


if __name__ == "__main__":
    unittest.main(verbosity=2)
