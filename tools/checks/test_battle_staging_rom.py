"""Execute original C0:0617 eligibility instructions with isolated scratch RAM.

The unchanged ROM is the authority. Direct-page operands use the leaf
executor's normalized DP cells, as in its other field micro-execution suites.
No live game, ROM, or emulator memory is patched.
"""

import unittest
import toolpath  # noqa: F401
from snes_leaf import FieldLeaf


class OriginalBattleStaging(unittest.TestCase):
    def test_battle_cleanup_pauses_enemy_without_removing_its_object_kind(self):
        c = FieldLeaf()
        c.bank = 0xC0
        c.p = 0x30
        c.a = 6
        c.x = 0
        c.write(0x1006, 3, 8)
        c.write(0x1106, 5, 8)
        c.write(0x1A87, 1, 8)
        c.write(0x29C6, 0, 8)
        c.run(0x07EC)
        self.assertEqual((c.read(0x1006, 8), c.read(0x1106, 8), c.read(0x1A87, 8)), (0x83, 5, 0))

    def test_call_and_wait_skips_a_cadence_paused_enemy(self):
        c = FieldLeaf()
        c.bank = 0xC0
        c.p = 0x20
        c.y = 0x20
        c.bank7f[0x2022:0x2024] = bytes((6, 0x33))
        c.write(0x1106, 5, 8)
        c.write(0x1006, 0x83, 8)
        c.write(0x1C06, 3, 8)
        c.run(0x6109)
        self.assertEqual((c.x, c.p & 1, c.bank7f[0x980]), (0x23, 1, 0))

    def test_solo_battle_return_restores_field_control_before_resuming_events(self):
        c = FieldLeaf()
        c.bank = 0xC0
        c.p = 0x30
        c.write(0x99, 0x80, 8)
        c.write(0x1F, 0, 8)
        c.run(0x0355, 0x035D)
        self.assertEqual(c.read(0x1F, 8), 1)
        # With a follower, the source takes the call arm first; the return
        # block's arrival barrier owns the later restoration.
        c = FieldLeaf()
        c.bank = 0xC0
        c.p = 0x30
        c.write(0x99, 6, 8)
        c.write(0x1F, 0, 8)
        c.run(0x0355, 0x0368)
        self.assertEqual(c.read(0x1F, 8), 0)

    def test_eligible_list_uses_original_camera_window_kind_and_display_gates(self):
        for tx, ty in ((0, 0), (8, 0), (30, 40)):
            c = FieldLeaf()
            c.bank = 0xC0
            c.p = 0x30
            c.bank7f[0x2000] = 10
            c.write(0x1D0A, tx * 2, 8)
            c.write(0x1D0E, ty * 2, 8)
            # object, relative tile, kind, drawn byte, force-display bit.
            cases = (
                (1, 1, 1, 5, 0x80, 0),
                (2, 14, 13, 6, 0x80, 0),
                (3, 0, 1, 5, 0x80, 0),
                (4, 15, 1, 5, 0x80, 0),
                (5, 1, 0, 5, 0x80, 0),
                (6, 1, 14, 5, 0x80, 0),
                (7, 1, 1, 4, 0x80, 0),
                (8, 1, 1, 5, 0, 0),
                (9, 2, 2, 5, 0, 0x80),
            )
            for obj, x, y, kind, drawn, force in cases:
                c.write(0x1801 + obj * 2, (tx + x) & 255, 8)
                c.write(0x1881 + obj * 2, (ty + y) & 255, 8)
                c.write(0x1100 + obj * 2, kind, 8)
                c.write(0xF00 + obj * 2, drawn, 8)
                c.write(0x1A81 + obj * 2, force, 8)
            c.run(0x0617)
            self.assertEqual(list(c.mem[0x19D:0x1A1]), [18, 4, 2, 0x80])

    def test_eligible_list_retains_twelve_objects_including_hidden_forms(self):
        c = FieldLeaf()
        c.bank = 0xC0
        c.p = 0x30
        c.bank7f[0x2000] = 15
        for obj in range(1, 15):
            c.write(0x1801 + obj * 2, 4, 8)
            c.write(0x1881 + obj * 2, 4, 8)
            c.write(0x1100 + obj * 2, 5, 8)
            c.write(0xF00 + obj * 2, 0 if obj == 7 else 0x80, 8)
            c.write(0x1A81 + obj * 2, 0x80 if obj == 7 else 0, 8)
        c.run(0x0617)
        self.assertEqual(list(c.mem[0x19D:0x1AA]), list(range(28, 4, -2)) + [0x80])

    def test_combatant_attribute_survives_the_end_of_an_action(self):
        for action_open in (0, 1):
            for attribute in (0x20, 0x30):
                c = FieldLeaf()
                c.bank = 0xCF
                c.db = 0x7E
                c.p = 0x20
                c.y = 0
                c.write(0xA013, action_open, 8)
                c.write(0xA5E3, attribute, 8)
                c.write(0x9F46, 0, 8)
                c.run(0xEAAD, 0xEAB6)
                self.assertEqual(c.read(0x703, 8), attribute)


if __name__ == "__main__":
    unittest.main(verbosity=2)
