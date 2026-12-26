"""Execute original battle scheduling, missed-effect setup and restoration."""

import unittest

import toolpath  # noqa: F401
from snes_leaf import Leaf


class BossScheduler(unittest.TestCase):
    def test_missed_action_skips_effect_setup_except_tech_37(self):
        for tech in (3, 0x0D, 0x1B, 0x37, 0x43, 0x86):
            for flags in (0, 0x40):
                for effect in (0x08, 0x45, 0x72, 0xFF):
                    cpu = Leaf()
                    cpu.write(0xAE93, tech, 8)
                    cpu.write(0xAE94, flags, 8)
                    cpu.write(0x987C, effect, 8)
                    cpu.run(0x4844, (0x485B, 0x0018))
                    expected = effect != 0xFF and (flags == 0 or tech == 0x37)
                    loaded = [cpu.a & 255] if cpu.bank == 0xCD else []
                    self.assertEqual(loaded, [effect] if expected else [])
                    self.assertEqual(cpu.read(0x987C, 8), effect)

    def test_pass_increment_retains_history_and_wraps(self):
        for previous in (0, 1, 3, 78, 150, 254, 255):
            cpu = Leaf()
            cpu.write(0x27, previous, 8)
            cpu.run(0x8120, 0x8124)
            self.assertEqual(cpu.read(0x27, 8), (previous + 1) & 255)

    def test_effect_cleanup_restores_the_arena_before_idle(self):
        for effect in (0x3F, 0x72, 0x7B):
            for arena_kind, expected in ((1, 21), (0x81, 5)):
                cpu = Leaf()
                cpu.bank = 0xCD
                cpu.write(0xCCA2, effect, 8)
                cpu.write(0x99D2, arena_kind, 8)
                cpu.write(0xCCEA, 1, 8)
                waits = []
                transfers = []

                def service(machine):
                    if machine.pc == 0x3ED2:
                        transfers.append(machine.read(0x53))
                    elif machine.pc == 0x3E75:
                        waits.append(1)
                    elif machine.pc == 0x3E3B:
                        waits.append(machine.a & 255)
                    elif machine.pc not in (0x0CF6, 0x0E23, 0x0E61):
                        return
                    machine.pc = (machine.pop(16) + 1) & 65535

                cpu.run(0x0453, 0x04A6, observe=service)
                self.assertEqual(transfers, [0x0F80])
                self.assertEqual((sum(transfers) + 0x3FF) // 0x400 + sum(waits), expected)
                self.assertEqual(cpu.read(0xCCA2), 0)
                self.assertEqual(cpu.read(0xCCEA, 8), 0)

    def test_channel_offer_uses_the_retained_pass_parity(self):
        for phase in (0, 1, 3, 4, 78, 79, 150, 151, 255):
            cpu = Leaf()
            cpu.write(0x27, phase, 8)
            cpu.mem[0xB163:0xB16E] = bytes((3, 0, 6, 5, 10, 4, 1, 9, 8, 2, 7))
            cpu.write(0xB03D, 0x81, 8)
            cpu.run(0x82A2, 0x8313)
            self.assertEqual(cpu.read(0xB185, 8), phase & 1)
            self.assertEqual(cpu.read(0xB186), phase & 1)


if __name__ == "__main__":
    unittest.main()
