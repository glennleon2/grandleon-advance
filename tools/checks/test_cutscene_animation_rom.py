"""Execute the original field animation selectors, independent of the port.

The verified USA ROM and its 65816 instructions are the authority. Scratch RAM
belongs only to the bounded CPU leaf harness; no live emulator is patched.
"""

import unittest

import toolpath  # noqa: F401
from snes_leaf import FieldLeaf


OBJECT = 6


def actor(mode=0, action=0, phase=3, timer=7, kind=1, vx=16, vy=0):
    cpu = FieldLeaf()
    cpu.bank = 0xC0
    cpu.p = 0x30  # Field code: 8-bit accumulator/index, decimal clear.
    cpu.write(0x6D, OBJECT, 8)
    cpu.y = OBJECT
    for address, value in (
        (0x1780, mode),
        (0x1680, action),
        (0x1681, phase),
        (0x1601, timer),
        (0x1100, kind),
        (0x1900, vx),
        (0x1980, vy),
    ):
        cpu.write(address + OBJECT, value, 8)
    return cpu


def result(cpu):
    return tuple(cpu.read(address + OBJECT, 8) for address in (0x1780, 0x1680, 0x1681, 0x1601))


class OriginalFieldAnimation(unittest.TestCase):
    def test_dispatched_follower_drains_pending_trail_with_locked_leader(self):
        # C0:A26B reads the velocity-ring gap, not the leader's explore or
        # input-lock flags. Its stationary threshold is16. Stop before the
        # shared facing/animation tail after the next velocity was copied.
        for explore, input_lock in ((1, 0), (0, 0), (1, 0x80), (0, 0x80)):
            cpu = actor()
            cpu.write(0x99, OBJECT, 8)
            cpu.write(0xAB, 50, 8)
            cpu.write(0xAC, 25, 8)
            cpu.write(0x11F, explore, 8)
            cpu.write(0x162, input_lock, 8)
            cpu.write(0x1D32, 0, 8)
            cpu.write(0x1D33, 0, 8)
            cpu.bank7f[0x0C00 + 26] = 0
            cpu.bank7f[0x0C80 + 26] = 0xF0
            cpu.run(0xA26B, 0xA2CB)
            self.assertEqual(cpu.read(0xAC, 8), 26)
            self.assertEqual(
                (cpu.read(0x1900 + OBJECT, 8), cpu.read(0x1980 + OBJECT, 8)), (0, 0xF0)
            )

    def test_camera_seek_arms_waits_then_releases_the_original_pc(self):
        for state, pc, carry, next_state in ((0, 0x20, 0, 1), (1, 0x20, 0, 1), (2, 0x23, 1, 0)):
            cpu = actor()
            cpu.y = 0x20
            cpu.bank7f[0x2022:0x2024] = bytes((0, 2))
            cpu.write(0x1D00, state, 8)
            cpu.write(0x1F, 1, 8)
            cpu.run(0x3E30)
            self.assertEqual((cpu.x, cpu.p & 1, cpu.read(0x1D00, 8)), (pc, carry, next_state))
            if not state:
                self.assertEqual(
                    (cpu.read(0x1D02, 8), cpu.read(0x1D03, 8), cpu.read(0x1F, 8)), (0, 4, 0)
                )

    def test_held_assembly_advances_then_yields_the_original_visit(self):
        for mode in range(4):
            cpu = actor(mode=mode, action=0x17)
            cpu.y = 0x20
            cpu.bank7f[0x2022] = 0x49
            cpu.run(0x2F71)
            self.assertEqual(cpu.x, 0x22)
            self.assertEqual(cpu.p & 1, 0)
            self.assertEqual(cpu.read(0x1301 + OBJECT, 8), 0x49)
            self.assertEqual(cpu.read(0x1780 + OBJECT, 8), 3)

    def test_held_assembly_does_not_replace_interrupted_action_base(self):
        for base in (0xFF, 0, 1, 0x17):
            cpu = actor(mode=2, action=base)
            cpu.write(0x1781 + OBJECT, 0x17, 8)
            cpu.y = 0x20
            cpu.bank7f[0x2022] = 0x53
            cpu.run(0x2F71)
            self.assertEqual(cpu.read(0x1680 + OBJECT, 8), base)

    def test_visibility_handlers_advance_then_yield(self):
        for entry, value in ((0x4CD5, 1), (0x4CE0, 0), (0x4CE6, 0x80)):
            cpu = actor()
            cpu.y = 0x20
            cpu.run(entry)
            self.assertEqual((cpu.x, cpu.p & 1), (0x21, 0))
            self.assertEqual(cpu.read(0x1A81 + OBJECT, 8), value)

    def test_automatic_motion_selects_walk_run_and_idle(self):
        for kind in range(7):
            for vx, vy, expected in (
                (0, 0, 0),
                (15, 0, 1),
                (16, 15, 1),
                (16, 16, 6),
                (0xF0, 0xF0, 6),
                (0xE0, 0, 6),
            ):
                if kind >= 4 and expected == 6:
                    expected = 1
                with self.subTest(kind=kind, vx=vx, vy=vy):
                    cpu = actor(action=0x2A, kind=kind, vx=vx, vy=vy)
                    cpu.run(0x5614)
                    self.assertEqual(result(cpu), (0, expected, 0, 0))

    def test_same_automatic_action_preserves_its_animation_phase(self):
        for action, velocity in ((0, 0), (1, 16), (6, 32)):
            cpu = actor(action=action, vx=velocity)
            cpu.run(0x5614)
            self.assertEqual(result(cpu), (0, action, 3, 7))

    def test_explicit_loop_or_once_is_not_replaced_by_scripted_walk(self):
        for mode in (1, 2):
            for action in (0, 1, 6, 0x26):
                cpu = actor(mode=mode, action=action)
                cpu.run(0x5614)
                self.assertEqual(result(cpu), (mode, action, 3, 7))

    def test_held_assembly_releases_to_retained_loop_without_restarting(self):
        for saved in (0, 1, 6, 0x26):
            cpu = actor(mode=3, action=saved)
            cpu.run(0x5614)
            self.assertEqual(result(cpu), (1, saved, 3, 7))
        cpu = actor(mode=3, action=0xFF)
        cpu.run(0x5614)
        self.assertEqual(result(cpu), (0, 1, 0, 0))

    def test_arrival_changes_only_automatic_action(self):
        for mode in range(4):
            for action in (0, 1, 6):
                cpu = actor(mode=mode, action=action)
                cpu.run(0x568B)
                expected = (0, 0, 0, 0) if not mode and action else (mode, action, 3, 7)
                self.assertEqual(result(cpu), expected)

    def test_field_controller_does_not_manufacture_script_loop_ownership(self):
        # The B0/AF dispatch C0:3002 calls the follower controllers A26B/A2CE.
        # They route into these same shared walk/run/idle selector leaves.
        # Unlike AA/B3/B4, none of these writes $1780 to claim a script loop.
        for mode in range(4):
            for start, expected in ((0xA171, 1), (0xA18C, 6), (0xA1E9, 0)):
                with self.subTest(mode=mode, leaf=hex(start)):
                    cpu = actor(mode=mode, action=0x26)
                    cpu.write(0x1D32, 16, 8)
                    cpu.run(start)
                    self.assertEqual(result(cpu), (mode, expected, 0, 0))
                    cpu.run(start)
                    self.assertEqual(result(cpu), (mode, expected, 0, 0))

    def test_field_controller_same_action_does_not_restart_animation(self):
        for start, action in ((0xA171, 1), (0xA18C, 6), (0xA1E9, 0)):
            cpu = actor(action=action)
            cpu.write(0x1D32, 16, 8)
            cpu.run(start)
            self.assertEqual(result(cpu), (0, action, 3, 7))

    def test_finite_action_after_held_assembly_retains_the_base_action(self):
        # Execute the actual AB/B7 entry leaves up to their repeat-counter
        # write. The separately tested completion leaves start immediately
        # after that counter's zero write. No emulated script is substituted.
        # $1680 retains the previous action; $1301 is the held assembly;
        # $1781 owns the finite action while $1780 is2.
        for start, stop, finish in ((0x2ED8, 0x2EFA, 0x2EBA), (0x2F40, 0x2F6A, 0x2F21)):
            for saved in (0xFF, 0, 1, 0x17):
                with self.subTest(handler=hex(start), saved=saved):
                    cpu = actor(mode=3, action=saved)
                    cpu.y = 0x20
                    cpu.bank7f[0x2022:0x2024] = bytes((0x13, 2))
                    cpu.write(0x1301 + OBJECT, 0x53, 8)
                    cpu.run(start, stop)
                    self.assertEqual(result(cpu), (2, saved, 0, 0))
                    self.assertEqual(cpu.read(0x1781 + OBJECT, 8), 0x13)
                    self.assertEqual(cpu.read(0x1301 + OBJECT, 8), 0x53)
                    cpu.a = 0
                    cpu.run(finish)
                    self.assertEqual(
                        result(cpu), (0, 0, 0, 0) if saved == 0xFF else (1, saved, 0, 0)
                    )
                    self.assertEqual(cpu.read(0x1301 + OBJECT, 8), 0x53)


if __name__ == "__main__":
    unittest.main(verbosity=2)
