"""Verify the mover mode table and centre-aim handler against the SNES ROM."""

from pathlib import Path
import unittest
import toolpath  # noqa: F401
from roms import snes_rom
from snes_leaf import Leaf

ROOT = Path(__file__).resolve().parents[2]


class EnemyMoverRom(unittest.TestCase):
    def test_target_orbit_does_not_read_the_ellipse_direction(self):
        for ellipse_direction in (0, 1):
            cpu = Leaf()
            for address, value in [
                (0x9C, 0),
                (0x1D0F, 33),
                (0x1D26, 94),
                (0xA03C, 33),
                (0xA053, 94),
                (0x1D0D, 46),
                (0x1D24, 137),
                (0x9752, 1),
                (0xA2B5, 0x0F),
                (0xA61D, ellipse_direction),
                (0xA5F4, 0),
                (0xA5E4, 40),
                (0xA5EC, 105),
                (0xA5FC, 32),
            ]:
                cpu.write(address, value, 8)
            cpu.run(0x3BC2)
            self.assertEqual(cpu.read(0x9786, 8), 18)
            self.assertEqual(cpu.read(0x98A7, 8), 1)
            self.assertEqual(cpu.read(0xA61D, 8), ellipse_direction)
            self.assertEqual(cpu.read(0xA5F4, 8), 0)

    def test_script_shake_changes_sprite_offsets_without_moving_the_battle_foot(self):
        cpu = Leaf()
        cpu.bank = 0xCF
        for address, value in [
            (0x1D0C, 159),
            (0x1D23, 145),
            (0xAB13, 8),
            (0xAB29, 1),
            (0xAB34, 2),
            (0xAB3F, 1),
            (0xAB1E, 3),
            (0xA5AA, 0),
        ]:
            cpu.write(address, value, 8)
        cpu.run(0xF3BA)
        self.assertEqual((cpu.read(0x1D0C, 8), cpu.read(0x1D23, 8)), (159, 145))
        self.assertEqual((cpu.read(0xA4A4, 8), cpu.read(0xA4AF, 8)), (2, 0))

    def test_slash_diagonal_segment_uses_the_integer_battle_foot(self):
        cpu = Leaf()
        cpu.bank = 0xCF
        for address, value in [
            (0x98A7, 1),
            (0x9819, 1),
            (0x9742, 1),
            (0x98C2, 2),
            (0x9737, 6),
            (0x98AF, 136),
            (0x98B7, 127),
            (0x9786, 0x60),
        ]:
            cpu.write(address, value, 8)
        cpu.run(0xF978)
        self.assertEqual((cpu.read(0x1D0F, 8), cpu.read(0x1D26, 8)), (130, 132))
        self.assertEqual(cpu.read(0x98A7, 8), 0)

    def test_mode_dispatch_and_centre_handler(self):
        rom = snes_rom().read_bytes()
        self.assertEqual(rom[0x0CFBAB + 0x19 : 0x0CFBAB + 0x20], bytes([8, 0, 2, 1, 1, 2, 2]))
        self.assertEqual(
            rom[0x014021:0x014058],
            bytes.fromhex(
                "a6 9c bd 0f 1d 9d af 98 85 d3 bd 26 1d 9d b7 98 85 d4 "
                "a9 80 85 d5 a9 70 85 d6 20 22 02 a6 9c 9d 86 97 aa "
                "bf 00 f7 c0 a6 9c 9d de 96 a9 01 9d a7 98 e8 e8 e8 86 80 60"
            ),
        )

    def test_stepper_gate_is_independent_of_wait_menu_gate(self):
        rom = snes_rom().read_bytes()
        # C1:3714 returns when the Wait-menu flag $99E0 is set.
        self.assertEqual(rom[0x13714:0x1371B], bytes.fromhex("ad e0 99 d0 21 7b aa"))
        # CF:EFAF gates the NMI stepper on action $A013 and effect $A0FD,
        # not $99E0, then jumps to CF:F978's active-segment divider.
        self.assertEqual(
            rom[0xFEFAF:0xFEFBD], bytes.fromhex("ad 13 a0 d0 09 ad fd a0 f0 01 60 4c 78 f9")
        )
        self.assertEqual(
            rom[0xFF978:0xFF98C],
            bytes.fromhex("a2 07 00 86 c6 a6 c6 bd a7 98 f0 4a de 19 98 d0 45 bd 42 97"),
        )


if __name__ == "__main__":
    unittest.main()
