"""Execute Mad Bat's condition1A from the original cartridge instructions."""

from __future__ import annotations

import unittest

import toolpath  # noqa: F401
from extract_assets import read_rom


def mad_bat_condition(rom, enemy_ids, caller=0):
    memory = bytearray(65536)
    pointer = 0x9B57
    if rom[0x0C0000 + pointer : 0x0C0000 + pointer + 4] != bytes.fromhex("1a 50 01 00"):
        raise AssertionError("Original Mad Bat condition identity changed")
    memory[0xB1D2:0xB1D4] = pointer.to_bytes(2, "little")
    memory[0xB252] = caller
    memory[0xAEC6] = len(enemy_ids)
    memory[0xAF02 : 0xAF02 + 8] = bytes(enemy_ids).ljust(8, b"\xff")
    a = x = 0
    zero = carry = False
    pc = 0x19656

    def word(at):
        return memory[at] | memory[at + 1] << 8

    for _ in range(500):
        op = rom[pc]
        pc += 1
        if op in (0xAE, 0x8E, 0xAD, 0xBD, 0x8D):
            address = int.from_bytes(rom[pc : pc + 2], "little")
            pc += 2
            if op == 0xAE:
                x = word(address)
            elif op == 0x8E:
                memory[address : address + 2] = x.to_bytes(2, "little")
            elif op == 0x8D:
                memory[address] = a
            else:
                a = memory[(address + (x if op == 0xBD else 0)) & 65535]
                zero = a == 0
        elif op == 0xE8:
            x = (x + 1) & 65535
            zero = x == 0
        elif op == 0xBF:
            address = int.from_bytes(rom[pc : pc + 3], "little")
            pc += 3
            a = rom[address - 0xC00000 + x]
            zero = a == 0
        elif op == 0x85:
            memory[rom[pc]] = a
            pc += 1
        elif op == 0xA5:
            a = memory[rom[pc]]
            pc += 1
            zero = a == 0
        elif op == 0x7B:
            a = 0
            zero = True  # TDC with the source condition dispatch's D=0.
        elif op == 0xAA:
            x = a
            zero = x == 0
        elif op == 0x8A:
            a = x & 255
            zero = a == 0
        elif op in (0xC9, 0xC5, 0xCD):
            if op == 0xC9:
                value = rom[pc]
                pc += 1
            elif op == 0xC5:
                value = memory[rom[pc]]
                pc += 1
            else:
                value = memory[int.from_bytes(rom[pc : pc + 2], "little")]
                pc += 2
            zero = a == value
            carry = a >= value
        elif op in (0xD0, 0xF0, 0x80):
            displacement = rom[pc]
            pc += 1
            if op == 0x80 or (op == 0xD0 and not zero) or (op == 0xF0 and zero):
                pc += displacement if displacement < 128 else displacement - 256
        elif op == 0xA9:
            a = rom[pc]
            pc += 1
            zero = a == 0
        elif op == 0x20:
            target = int.from_bytes(rom[pc : pc + 2], "little")
            if target != 0x8C3E:
                raise AssertionError(f"Unexpected original call{target:04X}")
            return True  # The actual source commit entry was reached.
        elif op == 0x60:
            return not bool(memory[0xAF24])
        else:
            raise AssertionError(f"Unsupported original opcode{op:02X} at{pc - 1:06X}")
    raise AssertionError("Original condition exceeded its bounded body")


class MadBatOriginalCondition(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rom = read_rom()

    def test_own_id_is_excluded_and_literal_section_never_commits(self):
        for roster in (
            (80,),
            (80, 80),
            (80, 80, 80),
            (80, 75),
            (75, 80),
            (80, 255, 72),
            (255, 80, 80),
            (80, 255, 255, 75, 80),
        ):
            for caller, enemy_id in enumerate(roster):
                if enemy_id == 80:
                    with self.subTest(roster=roster, caller=caller):
                        self.assertFalse(mad_bat_condition(self.rom, roster, caller))


if __name__ == "__main__":
    unittest.main(verbosity=2)
