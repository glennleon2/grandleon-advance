"""Check native iris fixtures by executing the original C3/0077 instructions.

Only the verified local USA ROM is read. The bounded65816 leaf interpreter uses
an isolated128KiB scratch image, never writes a live emulator, and creates no
ROMs, states or extracted asset files. Eight fixtures were also captured from
ordinary SNES controller play; eleven cover32px and clipped/offscreen circles.
"""

from __future__ import annotations
import re
import unittest
import toolpath  # noqa: F401
from c_source import array_text
from extract_assets import ROOT, read_rom

ROM = read_rom()


def original(cx, cy, radius, mode=0, initial=None):
    if any((not isinstance(v, int) or not 0 <= v <= 0xFF for v in (cx, cy, radius))):
        raise ValueError("Original iris parameters must be bytes")
    rom = ROM
    mem = bytearray(0x20000)
    base = 0x17C8

    def w(addr, v, width=16):
        mem[addr] = v & 0xFF
        if width == 16:
            mem[addr + 1] = v >> 8 & 0xFF

    def rd(addr, width=16):
        return mem[addr] | (mem[addr + 1] << 8 if width == 16 else 0)

    for off, v in [(0x350, cx), (0x352, cy), (0x354, radius), (0x356, base), (0x358, 0x7F)]:
        w(off, v)
    for yy in range(224):
        w(0x10000 + base + yy * 2, 1)
    if initial is not None:
        if len(initial) != 448:
            raise ValueError("Initial circle table must contain224 words")
        mem[0x10000 + base : 0x10000 + base + 448] = initial
    if not radius:
        return bytes(mem[0x10000 + base : 0x10000 + base + 448])
    pc = 0xAC
    a = radius
    x = y = 0
    c = z = n = 0
    m = 0
    if mode not in (0, 1, 0x80, 0x81):
        raise ValueError(
            "Only complete original circle modes0/1 and preserved variants are admitted"
        )
    stack = [mode]
    db = 0x10000

    def nz(v, width=16):
        return (v == 0, v >> width - 1 & 1)

    def aset(v):
        nonlocal a, z, n
        width = 8 if m else 16
        mask = (1 << width) - 1
        a = a & 0xFF00 | v & 0xFF if m else v & 0xFFFF
        z, n = nz(a & mask, width)

    def nextv(width):
        nonlocal pc
        v = rom[0x30000 + pc]
        pc += 1
        if width == 16:
            v |= rom[0x30000 + pc] << 8
            pc += 1
        return v

    for count in range(200000):
        if pc == 0x1BD:
            return bytes(mem[0x10000 + base : 0x10000 + base + 448])
        if not 0x00AC <= pc < 0x01E4:
            raise RuntimeError("Execution left original iris routine", hex(pc))
        ip = pc
        op = nextv(8)
        width = 8 if m else 16
        mask = (1 << width) - 1
        if op in (0xA9, 0x29, 0x49, 0x69, 0xC9, 0x89):
            v = nextv(width)
            av = a & mask
            if op == 0xA9:
                aset(v)
            elif op == 0x29:
                aset(av & v)
            elif op == 0x49:
                aset(av ^ v)
            elif op == 0x69:
                t = av + v + c
                c = t > mask
                aset(t)
            elif op == 0xC9:
                c = av >= v
                z, n = nz(av - v & mask, width)
            else:
                z = av & v == 0
        elif op in (0xA5, 0x85, 0x86, 0x84, 0xA4, 0xA6, 0x65, 0xE5, 0xE4, 0x46, 0xC6):
            addr = 0x300 + nextv(8)
            v = rd(addr, width)
            if op == 0xA5:
                aset(v)
            elif op == 0x85:
                w(addr, a, width)
            elif op == 0x86:
                w(addr, x)
            elif op == 0x84:
                w(addr, y)
            elif op == 0xA4:
                y = rd(addr)
                z, n = nz(y)
            elif op == 0xA6:
                x = rd(addr)
                z, n = nz(x)
            elif op == 0x65:
                t = (a & mask) + v + c
                c = t > mask
                aset(t)
            elif op == 0xE5:
                t = (a & mask) - v - (1 - c)
                c = t >= 0
                aset(t)
            elif op == 0xE4:
                v = rd(addr)
                c = x >= v
                z, n = nz(x - v & 0xFFFF)
            elif op == 0x46:
                c = v & 1
                v >>= 1
                w(addr, v, width)
                z, n = nz(v, width)
            else:
                v = v - 1 & mask
                w(addr, v, width)
                z, n = nz(v, width)
        elif op in (0xBD, 0x9D, 0x99):
            addr = db + (nextv(16) + (y if op == 0x99 else x) & 0xFFFF)
            if op == 0xBD:
                aset(rd(addr, width))
            else:
                w(addr, a, width)
        elif op == 0xA0:
            y = nextv(16)
            z, n = nz(y)
        elif op == 0x18:
            c = 0
        elif op == 0x38:
            c = 1
        elif op == 10:
            v = a & mask
            c = v >> width - 1 & 1
            aset(v << 1)
        elif op == 0x4A:
            v = a & mask
            c = v & 1
            aset(v >> 1)
        elif op == 0x1A:
            aset((a & mask) + 1)
        elif op == 0x3A:
            aset((a & mask) - 1)
        elif op == 0xAA:
            x = a
            z, n = nz(x)
        elif op == 0x98:
            aset(y)
        elif op == 0x8A:
            aset(x)
        elif op == 0xBB:
            x = y
            z, n = nz(x)
        elif op == 0x9B:
            y = x
            z, n = nz(y)
        elif op == 0x88:
            y = y - 1 & 0xFFFF
            z, n = nz(y)
        elif op == 0xC8:
            y = y + 1 & 0xFFFF
            z, n = nz(y)
        elif op == 0xCA:
            x = x - 1 & 0xFFFF
            z, n = nz(x)
        elif op == 0x48:
            stack.append(a & mask)
        elif op == 0x68:
            aset(stack.pop())
        elif op == 0x7A:
            y = stack.pop()
            z, n = nz(y)
        elif op in (0xC2, 0xE2):
            bits = nextv(8)
            if bits & 0x20:
                m = op == 0xE2
        elif op == 0x20:
            dest = nextv(16)
            stack.append(pc - 1)
            pc = dest
        elif op == 0x60:
            pc = stack.pop() + 1
        elif op == 0x4C:
            pc = nextv(16)
        elif op == 0x54:
            dest = nextv(8)
            src = nextv(8)
            for j in range(a + 1):
                mem[(dest - 0x7E) * 0x10000 + y & 0x1FFFF] = mem[
                    (src - 0x7E) * 0x10000 + x & 0x1FFFF
                ]
                x = x + 1 & 0xFFFF
                y = y + 1 & 0xFFFF
            a = 0xFFFF
            db = (dest - 0x7E) * 0x10000
        elif op in (0x80, 0xD0, 0xF0, 16, 0x30, 0xB0):
            rel = nextv(8)
            rel = rel if rel < 0x80 else rel - 256
            if (
                op == 0x80
                or (op == 0xD0 and (not z))
                or (op == 0xF0 and z)
                or (op == 16 and (not n))
                or (op == 0x30 and n)
                or (op == 0xB0 and c)
            ):
                pc += rel
        else:
            raise RuntimeError(hex(ip), hex(op))
    raise RuntimeError("budget")


def table_hash(data):
    h = 0x811C9DC5
    for b in data:
        h = (h ^ b) * 0x1000193 & 0xFFFFFFFF
    return h


class OriginalIrisTests(unittest.TestCase):
    def test_original_route_table_fixtures(self):
        source = (ROOT / "tests/test_iris.c").read_text()
        table = array_text(source, "original")
        fixtures = [
            (int(r), int(h, 16)) for r, h in re.findall("\\{(\\d+),0x([0-9a-f]+)u\\}", table)
        ]
        self.assertEqual(len(fixtures), 8)
        for radius, expected in fixtures:
            with self.subTest(radius=radius):
                data = original(0x87, 0x37, radius)
                self.assertEqual(len(data), 448)
                self.assertEqual(table_hash(data), expected)

    def test_original_offscreen_table_fixtures(self):
        source = (ROOT / "tests/test_iris.c").read_text()
        table = array_text(source, "original_leaf")
        fixtures = [
            (int(x), int(y), int(r), int(h, 16))
            for x, y, r, h in re.findall("\\{(\\d+),(\\d+),(\\d+),0x([0-9a-f]+)u\\}", table)
        ]
        self.assertEqual(len(fixtures), 11)
        for x, y, radius, expected in fixtures:
            with self.subTest(x=x, y=y, radius=radius):
                self.assertEqual(table_hash(original(x, y, radius)), expected)

    def test_parameters_are_original_bytes(self):
        for parameters in [(-1, 0x37, 0x20), (0x87, 256, 0x20), (0x87, 0x37, 256)]:
            with self.subTest(parameters=parameters):
                with self.assertRaises(ValueError):
                    original(*parameters)


if __name__ == "__main__":
    unittest.main()
