"""Execute the original room-control reset and literal actor writes."""

import toolpath  # noqa: F401
import unittest

from event_audit import load_program
from test_battle_math_rom import ROM
from test_field_instruction_rom import instruction
from test_session_event_rom import ScreenLeaf


class FieldControlSource(unittest.TestCase):
    def test_room_load_discards_busy_flags_and_contact(self):
        cpu = ScreenLeaf()
        cpu.bank = 0xC0
        cpu.dp = 0x100
        cpu.p = 0x20
        for address in (0x138, 0x150, 0x151, 0x153, 0x154, 0x162, 0x1EB):
            cpu.write(address, 0xFF, 8)
        cpu.run(0x0B92)
        for address in (0x138, 0x150, 0x151, 0x153, 0x154, 0x162):
            self.assertEqual(cpu.read(address, 8), 0, hex(address))
        self.assertEqual(cpu.read(0x1EB, 8), 0x80)
        self.assertEqual(cpu.read(0x163, 8), 0x80)

    def test_literal_facing_and_pose_writes_keep_animation_timer(self):
        for scene, pc, address, value in (
            (226, 0x092D, 0x1606, 2),
            (273, 0x034C, 0x1618, 3),
            (275, 0x05DE, 0x1602, 1),
            (280, 0x0154, 0x168C, 0x19),
            (289, 0x0076, 0x1602, 1),
        ):
            _, _, body = load_program(ROM, scene)
            raw = body[pc : pc + 5]
            self.assertEqual(raw, bytes((0x4A, address & 255, address >> 8, 0x7E, value)))
            cpu, entry = instruction(raw[0], raw[1:])
            timer = 0x1601 + (address & 0x7E)
            cpu.write(timer, 7, 8)
            cpu.run(entry)
            self.assertEqual(cpu.read(address, 8), value)
            self.assertEqual(cpu.read(timer, 8), 7)


if __name__ == "__main__":
    unittest.main()
