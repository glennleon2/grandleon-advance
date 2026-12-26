"""Regenerate shape verdict fixtures by micro-executing original ROM instructions.

This bounded 65816 leaf executor only supports opcodes present in C0:9AD3.
It reads the verified local USA ROM; no game content is written into source.
"""

import re
import toolpath  # noqa: F401
from extract_assets import ROOT, read_rom

r = read_rom()


def emulate(shape, x, y, b1=0, b2=1):
    ram = bytearray(0x10000)
    ram[0x1D58] = shape * 4
    ram[0x1D5A] = b1
    ram[0x1D5C] = b2
    ram[0x1D66] = x
    ram[0x1D68] = y
    pc = 0x9AD3
    a = xx = yy = 0
    c = z = n = 0

    def nz(v):
        return v == 0, (v >> 7) & 1

    for tick in range(200):
        op = r[pc]
        pc += 1
        if op in (0x64, 0xA5, 0x85, 0x65, 0xE5, 0x45):
            addr = 0x1D00 + r[pc]
            pc += 1
            if op == 0x64:
                ram[addr] = 0
            elif op == 0x85:
                ram[addr] = a
            elif op == 0xA5:
                a = ram[addr]
                z, n = nz(a)
            elif op == 0x45:
                a ^= ram[addr]
                z, n = nz(a)
            elif op == 0x65:
                v = a + ram[addr] + c
                c = v > 255
                a = v & 255
                z, n = nz(a)
            else:
                v = a - ram[addr] - (1 - c)
                c = v >= 0
                a = v & 255
                z, n = nz(a)
        elif op in (0x29, 0xC9, 0x49, 0x09, 0xA9):
            v = r[pc]
            pc += 1
            if op == 0x29:
                a &= v
            elif op == 0x49:
                a ^= v
            elif op == 0x09:
                a |= v
            elif op == 0xA9:
                a = v
            else:
                c = a >= v
                z, n = nz((a - v) & 255)
                continue
            z, n = nz(a)
        elif op == 0xBF:
            addr = r[pc] | r[pc + 1] << 8 | (r[pc + 2] - 0xC0) << 16
            pc += 3
            a = r[addr + xx]
            z, n = nz(a)
        elif op == 0x4A:
            c = a & 1
            a >>= 1
            z, n = nz(a)
        elif op == 0x3A:
            a = (a - 1) & 255
            z, n = nz(a)
        elif op == 0xAA:
            xx = a
            z, n = nz(xx)
        elif op == 0xA8:
            yy = a
            z, n = nz(yy)
        elif op == 0x88:
            yy = (yy - 1) & 255
            z, n = nz(yy)
        elif op == 0x18:
            c = 0
        elif op == 0x38:
            c = 1
        elif op in (0xF0, 0xD0, 0x30, 0x10, 0x90, 0x80):
            v = r[pc]
            pc += 1
            if (
                op == 0x80
                or (op == 0xF0 and z)
                or (op == 0xD0 and not z)
                or (op == 0x30 and n)
                or (op == 0x10 and not n)
                or (op == 0x90 and not c)
            ):
                pc += v if v < 128 else v - 256
        elif op == 0x82:
            v = r[pc] | r[pc + 1] << 8
            pc += 2
            pc += v if v < 32768 else v - 65536
        elif op == 0x60:
            return ram[0x1D6A] == 0
        else:
            raise Exception(hex(pc - 1), hex(op))
    raise Exception("budget")


if __name__ == "__main__":
    allhash = 2166136261
    hashes = []
    for shape in range(32):
        h = 2166136261
        for y in range(16):
            for x in range(16):
                h = ((h ^ emulate(shape, x * 16, y * 16)) * 16777619) & 0xFFFFFFFF
        hashes.append(h)
    expected = (
        (ROOT / "tests/test_collision.c")
        .read_text()
        .split("original_shape_hash[32] = {", 1)[1]
        .split("};", 1)[0]
    )
    fixtures = [int(v, 16) for v in re.findall(r"0x([0-9a-f]+)u", expected)]
    assert hashes == fixtures, (hashes, fixtures)
    print("Original ROM machine-code shape fixtures: 8192 pixel verdicts, 32 hashes match.")
