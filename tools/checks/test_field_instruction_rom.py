"""Execute original field result, facing, mask, shift and warp instructions."""

import unittest

import toolpath  # noqa: F401
from snes_leaf import ROM, ScreenLeaf


class InstructionLeaf(ScreenLeaf):
    def read(self, address, width=16):
        if 0xFF20 <= address < 0x10000:
            return int.from_bytes(ROM[address : address + width // 8], "little")
        if 0x10000 <= address < 0x10028:
            return super().read(address - 0x10000, width)
        return super().read(address, width)


def instruction(opcode, operands=()):
    cpu = InstructionLeaf()
    cpu.bank = 0xC0
    cpu.p = 0x20
    cpu.y = 0x20
    cpu.write(0x6D, 6)
    cpu.bank7f[0x2022 : 0x2022 + len(operands)] = bytes(operands)
    entry = int.from_bytes(ROM[0x5D6E + opcode * 2 : 0x5D70 + opcode * 2], "little")
    return cpu, entry


class OriginalFieldInstructions(unittest.TestCase):
    def test_result_loads_are_words_and_global_load_consumes_three_bytes(self):
        for value in (0, 0x100, 0xA501, 0xFFFF):
            for opcode, operands, address, pc in (
                (0x19, (4,), 0x7F0208, 0x22),
                (0x1C, (0x6E, 0), 0x7F006E, 0x23),
            ):
                cpu, entry = instruction(opcode, operands)
                cpu.write(address, value)
                cpu.run(entry)
                self.assertEqual((cpu.read(0x7F0A86), cpu.x, cpu.p & 1), (value, pc, 1))
                self.assertEqual(cpu.read(address), value)

    def test_case_compares_only_the_low_result_byte(self):
        for value, pc in ((0xA501, 0x23), (0xA500, 0x29)):
            cpu, entry = instruction(0x1A, (1, 7))
            cpu.write(0x7F0A86, value)
            cpu.run(entry)
            self.assertEqual((cpu.x, cpu.p & 1), (pc, 1))

    def test_facing_commands_reset_the_target_timer_and_end_the_visit(self):
        for opcode in (0x0F, 0x17, 0x1B, 0x1D, 0x1E, 0x1F, 0x25, 0x26, 0xA6, 0xA7):
            target = 8 if opcode in (0x1E, 0x1F, 0x25, 0x26) else 6
            operands = (8,) if target == 8 else (3,) if opcode in (0xA6, 0xA7) else ()
            cpu, entry = instruction(opcode, operands)
            cpu.write(0x7F0206, 2)
            cpu.write(0x1601 + target, 7, 8)
            cpu.run(entry)
            self.assertEqual((cpu.read(0x1601 + target, 8), cpu.p & 1), (0, 0))
            self.assertEqual(cpu.x, 0x21 + len(operands))

    def test_masks_retain_the_table_index_instead_of_wrapping_at_eight(self):
        for opcode, table in ((0x63, 0xFF20), (0x64, 0xFF28)):
            for index in range(256):
                cpu, entry = instruction(opcode, (index, 4))
                cpu.write(0x7F0208, 0x5AA5)
                cpu.run(entry)
                address = table + index
                mask = ROM[address] if address < 0x10000 else cpu.read(address - 0x10000, 8)
                expected = 0xA5 | mask if opcode == 0x63 else 0xA5 & mask
                self.assertEqual(cpu.read(0x7F0208), 0x5A00 | expected)

    def test_shift_zero_runs_the_full_byte_counter_cycle(self):
        for count in (0, 1, 7, 8, 255):
            cpu, entry = instruction(0x6F, (count, 4))
            cpu.write(0x7F0208, 0x5AFF)
            cpu.run(entry)
            expected = 0xFF >> count if 0 < count < 8 else 0
            self.assertEqual(cpu.read(0x7F0208), 0x5A00 | expected)

    def test_faded_warp_arms_the_field_exit_and_parks_on_the_opcode(self):
        cpu, entry = instruction(0xE0, (0x71, 0, 7, 9))
        cpu.run(entry)
        self.assertEqual((cpu.read(0x12), cpu.read(0x14), cpu.read(0x17, 8)), (113, 0x907, 0x80))
        self.assertEqual((cpu.read(0x19, 8), cpu.x, cpu.p & 1), (15, 0x20, 0))


if __name__ == "__main__":
    unittest.main(verbosity=2)
