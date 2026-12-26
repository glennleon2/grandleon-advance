"""Micro-execute the original field plane writer, independent of the C port."""

from __future__ import annotations

import unittest

import toolpath  # noqa: F401
from extract_assets import read_rom


def source_plane_commit(rom, previous, plane, ignore):
    """C0:9D52..9D6A, D=1D00, 8-bitA/X after SEP10.

    Stop at the next source service rather than translating its conveyor code.
    The body reads the real cartridge instructions on every run.
    """
    memory = bytearray(65536)
    memory[0x155] = previous
    memory[0x1D6A] = plane
    memory[0x1D6C] = ignore
    memory[0x1D6E] = 0x12
    memory[0x1D6F] = 0x34
    memory[0x197] = 4
    a = x = 0
    zero = False
    pc = 0x9D52
    for _ in range(24):
        if pc == 0x9D6A:
            return memory[0x155], memory[0x0C04], memory[0x0C05]
        op = rom[pc]
        pc += 1
        if op == 0xE2:
            if rom[pc] != 0x10:
                raise AssertionError("Unexpected source register-width mask")
            pc += 1
        elif op == 0xA5:
            a = memory[0x1D00 + rom[pc]]
            pc += 1
            zero = a == 0
        elif op == 0xD0:
            offset = rom[pc]
            pc += 1
            if not zero:
                pc += offset if offset < 128 else offset - 256
        elif op in (0x8D, 0xAE, 0x9D):
            address = rom[pc] | rom[pc + 1] << 8
            pc += 2
            if op == 0x8D:
                memory[address] = a
            elif op == 0xAE:
                x = memory[address]
            else:
                memory[(address + x) & 65535] = a
        else:
            raise AssertionError(f"Unrecognized original opcode{op:02X} at{pc - 1:04X}")
    raise AssertionError("Original plane writer exceeded its bounded body")


class OriginalPlaneWriter(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rom = read_rom()

    def test_plane_three_is_committed_with_the_priority_bytes(self):
        for previous in range(4):
            for plane in range(4):
                self.assertEqual(
                    source_plane_commit(self.rom, previous, plane, 0), (plane, 0x12, 0x34)
                )

    def test_ignore_plane_retains_all_three_bytes(self):
        for previous in range(4):
            for plane in range(4):
                self.assertEqual(
                    source_plane_commit(self.rom, previous, plane, 1), (previous, 0, 0)
                )


if __name__ == "__main__":
    unittest.main(verbosity=2)
