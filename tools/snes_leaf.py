"""Bounded 65816 interpreter that runs routines of the original ROM.

Each leaf executes the ROM's own opcodes on isolated scratch memory, so a test
fixture comes from the original program and not from a retyped formula. The
subclasses add the memory windows the field, event and sequence code uses.
"""

from __future__ import annotations

import sys

from extract_assets import read_rom
from lz import lz_decompress

ROM = read_rom()


class Leaf:
    def __init__(self):
        self.mem = bytearray(65536)
        self.a = self.x = self.y = 0
        self.pc = 0
        self.p = 0x20  # M8, X16, decimal disabled
        self.s = 0x1FF
        self.bank = 0xC1
        self.db = 0x7E
        self.dp = 0

    def read(self, a, width=16):
        if a > 0xFFFF:
            bank, off = a >> 16, a & 0xFFFF
            if bank >= 0xC0:
                i = (bank - 0xC0) * 65536 + off
                return ROM[i] | (ROM[i + 1] << 8 if width == 16 else 0)
            if bank not in (0, 0x7E):
                raise RuntimeError("unsupported data bank", hex(a))
            a = off
        return self.mem[a & 0xFFFF] | (self.mem[(a + 1) & 0xFFFF] << 8 if width == 16 else 0)

    def write(self, a, v, width=16, hardware=False):
        if a >> 16 == 0x7E:
            a &= 65535
        if a > 0xFFFF:
            raise RuntimeError("unexpected long write", hex(a))
        self.mem[a & 0xFFFF] = v & 255
        if a == 0x4203 and (self.db == 0 or hardware):
            product = self.mem[0x4202] * (v & 255)
            self.mem[0x4216] = product & 255
            self.mem[0x4217] = product >> 8
        if width == 16:
            self.mem[(a + 1) & 0xFFFF] = v >> 8 & 255

    def nz(self, v, width):
        self.p = (
            self.p & ~0x82
            | (2 if v & ((1 << width) - 1) == 0 else 0)
            | (0x80 if v & (1 << (width - 1)) else 0)
        )

    def aset(self, v):
        width = 8 if self.p & 0x20 else 16
        self.a = self.a & 0xFF00 | v & 255 if width == 8 else v & 65535
        self.nz(self.a, width)

    def push(self, v, width):
        if width == 16:
            self.push(v >> 8, 8)
        self.mem[self.s] = v & 255
        self.s = self.s - 1 & 65535

    def pop(self, width):
        self.s = self.s + 1 & 65535
        v = self.mem[self.s]
        return v | self.pop(8) << 8 if width == 16 else v

    def next(self, width=8):
        i = (self.bank - 0xC0) * 65536 + self.pc
        v = ROM[i]
        self.pc = self.pc + 1 & 65535
        if width == 16:
            v |= self.next() << 8
        return v

    def run(self, pc, stop=None, observe=None):
        self.pc = pc
        self.push(0xFFFE, 16)
        stops = (stop,) if isinstance(stop, int) else stop or ()
        for step in range(200000):
            if self.pc in stops or self.pc == 0xFFFF:
                return self
            if observe is not None:
                observe(self)
            ip = self.pc
            op = self.next()
            width = 8 if self.p & 0x20 else 16
            iw = 8 if self.p & 0x10 else 16
            mask = (1 << width) - 1
            imask = (1 << iw) - 1
            av = self.a & mask
            # Common operand families: immediate, DP, absolute, absolute X/Y,
            # long, long X. All data ABS operands use the original DBR7E.
            modes = {
                0xA9: ("lda", "imm"),
                0xA5: ("lda", "dp"),
                0xB5: ("lda", "dpx"),
                0xAD: ("lda", "abs"),
                0xBD: ("lda", "x"),
                0xB9: ("lda", "y"),
                0xAF: ("lda", "long"),
                0xBF: ("lda", "longx"),
                0x85: ("sta", "dp"),
                0x8D: ("sta", "abs"),
                0x9D: ("sta", "x"),
                0x99: ("sta", "y"),
                0x8F: ("sta", "long"),
                0x9F: ("sta", "longx"),
                0x69: ("adc", "imm"),
                0x65: ("adc", "dp"),
                0x6D: ("adc", "abs"),
                0x7D: ("adc", "x"),
                0x79: ("adc", "y"),
                0xE9: ("sbc", "imm"),
                0xE5: ("sbc", "dp"),
                0xED: ("sbc", "abs"),
                0xFD: ("sbc", "x"),
                0xF9: ("sbc", "y"),
                0xFF: ("sbc", "longx"),
                0xE7: ("sbc", "indlong"),
                0xF7: ("sbc", "indlongy"),
                0xC9: ("cmp", "imm"),
                0xC5: ("cmp", "dp"),
                0xCD: ("cmp", "abs"),
                0xDD: ("cmp", "x"),
                0xD9: ("cmp", "y"),
                0xDF: ("cmp", "longx"),
                0x29: ("and", "imm"),
                0x25: ("and", "dp"),
                0x2D: ("and", "abs"),
                0x3D: ("and", "x"),
                0x09: ("ora", "imm"),
                0x05: ("ora", "dp"),
                0x0D: ("ora", "abs"),
                0x1D: ("ora", "x"),
                0x19: ("ora", "y"),
                0x49: ("eor", "imm"),
                0x45: ("eor", "dp"),
                0x4D: ("eor", "abs"),
                0x5D: ("eor", "x"),
                0x89: ("bit", "imm"),
                0x24: ("bit", "dp"),
                0x2C: ("bit", "abs"),
                0xA7: ("lda", "indlong"),
                0xB7: ("lda", "indlongy"),
                0x17: ("ora", "indlongy"),
                0xB2: ("lda", "ind"),
                0x92: ("sta", "ind"),
                0x72: ("adc", "ind"),
                0xD2: ("cmp", "ind"),
                0x75: ("adc", "dpx"),
                0x95: ("sta", "dpx"),
                0xCF: ("cmp", "long"),
                0x6F: ("adc", "long"),
                0x7F: ("adc", "longx"),
                0xB1: ("lda", "indy"),
                0x91: ("sta", "indy"),
                0x11: ("ora", "indy"),
                0x71: ("adc", "indy"),
            }
            if op in modes:
                kind, mode = modes[op]
                if mode == "imm":
                    v = self.next(width)
                else:
                    addr = self.next(
                        8 if mode in ("dp", "dpx", "ind", "indy", "indlong", "indlongy") else 16
                    )
                    if mode in ("dp", "dpx", "ind", "indy", "indlong", "indlongy"):
                        addr = (addr + self.dp) & 65535
                    if mode == "ind":
                        addr = self.read(addr)
                    if mode == "indy":
                        addr = (self.db << 16) | ((self.read(addr) + self.y) & 65535)
                    if mode in ("indlong", "indlongy"):
                        addr = self.read(addr) | (self.read((addr + 2) & 65535, 8) << 16)
                        if mode == "indlongy":
                            addr = (addr + self.y) & 0xFFFFFF
                    if mode.startswith("long"):
                        addr |= self.next() << 16
                    if mode in ("x", "dpx", "longx"):
                        addr += self.x
                    elif mode == "y":
                        addr += self.y
                    v = self.read(addr, width)
                if kind == "lda":
                    self.aset(v)
                elif kind == "sta":
                    self.write(addr, self.a, width, hardware=mode == "long" and addr < 0x10000)
                elif kind in ("adc", "sbc"):
                    total = av + v + (self.p & 1) if kind == "adc" else av - v - (1 - (self.p & 1))
                    carry = total > mask if kind == "adc" else total >= 0
                    self.p = self.p & ~1 | carry
                    self.aset(total)
                elif kind == "cmp":
                    self.p = self.p & ~1 | (av >= v)
                    self.nz(av - v, width)
                elif kind == "and":
                    self.aset(av & v)
                elif kind == "ora":
                    self.aset(av | v)
                elif kind == "eor":
                    self.aset(av ^ v)
                else:
                    self.p = self.p & ~2 | (2 if not av & v else 0)
                    if mode != "imm":
                        self.p = self.p & ~0xC0 | ((v >> (width - 8)) & 0xC0)
            elif op in (0xA2, 0xA6, 0xAE, 0xBE, 0xA0, 0xA4, 0xAC, 0xBC):
                reg = "y" if op in (0xA0, 0xA4, 0xAC, 0xBC) else "x"
                if op in (0xA2, 0xA0):
                    v = self.next(iw)
                else:
                    addr = self.next(8 if op in (0xA6, 0xA4) else 16)
                    if op in (0xA6, 0xA4):
                        addr = (addr + self.dp) & 65535
                    if op == 0xBE:
                        addr = addr + self.y & 65535
                    elif op == 0xBC:
                        addr = addr + self.x & 65535
                    v = self.read(addr, iw)
                setattr(self, reg, v)
                self.nz(v, iw)
            elif op in (0x86, 0x8E, 0x84, 0x8C, 0x64, 0x74, 0x9C, 0x9E):
                addr = self.next(8 if op in (0x86, 0x84, 0x64, 0x74) else 16)
                if op in (0x86, 0x84, 0x64, 0x74):
                    addr = (addr + self.dp) & 65535
                if op in (0x74, 0x9E):
                    addr = addr + self.x & 65535
                self.write(
                    addr,
                    self.x if op in (0x86, 0x8E) else self.y if op in (0x84, 0x8C) else 0,
                    iw if op in (0x86, 0x8E, 0x84, 0x8C) else width,
                )
            elif op in (0x04, 0x0C, 0x14, 0x1C):  # TSB/TRB, Z tests the original value.
                addr = self.next(8 if op in (0x04, 0x14) else 16)
                if op in (0x04, 0x14):
                    addr = (addr + self.dp) & 65535
                v = self.read(addr, width)
                self.p = self.p & ~2 | (2 if not v & av else 0)
                self.write(addr, v | av if op in (0x04, 0x0C) else v & ~av, width)
            elif op in (0x0A, 0x4A, 0x2A, 0x6A, 0x06, 0x46, 0x26, 0x66, 0x4E):
                accum = op & 15 == 10
                addr = None if accum else self.next(16 if op == 0x4E else 8)
                if addr is not None and op != 0x4E:
                    addr = (addr + self.dp) & 65535
                v = av if accum else self.read(addr, width)
                oldc = self.p & 1
                left = op in (0x0A, 0x2A, 0x06, 0x26)
                rotate = op in (0x2A, 0x6A, 0x26, 0x66)
                self.p = self.p & ~1 | ((v >> (width - 1)) if left else v & 1)
                v = (
                    (v << 1 | (oldc if rotate else 0)) & mask
                    if left
                    else (v >> 1 | (oldc << (width - 1) if rotate else 0))
                )
                if accum:
                    self.aset(v)
                else:
                    self.write(addr, v, width)
                    self.nz(v, width)
            elif op in (0x1A, 0x3A, 0xE6, 0xC6, 0xEE, 0xCE, 0xFE, 0xDE):
                accum = op in (0x1A, 0x3A)
                addr = None if accum else self.next(8 if op in (0xE6, 0xC6) else 16)
                if op in (0xE6, 0xC6):
                    addr = (addr + self.dp) & 65535
                if op in (0xFE, 0xDE):
                    addr = addr + self.x & 65535
                v = av if accum else self.read(addr, width)
                v = v + (1 if op in (0x1A, 0xE6, 0xEE, 0xFE) else -1) & mask
                if accum:
                    self.aset(v)
                else:
                    self.write(addr, v, width)
                    self.nz(v, width)
            elif op in (0xE8, 0xCA, 0xC8, 0x88):
                reg = "x" if op in (0xE8, 0xCA) else "y"
                v = getattr(self, reg) + (1 if op in (0xE8, 0xC8) else -1) & imask
                setattr(self, reg, v)
                self.nz(v, iw)
            elif op in (0xE0, 0xC0, 0xE4, 0xC4, 0xEC, 0xCC):
                v = (
                    self.next(iw)
                    if op in (0xE0, 0xC0)
                    else self.read(
                        self.next(16 if op in (0xEC, 0xCC) else 8)
                        + (self.dp if op in (0xE4, 0xC4) else 0),
                        iw,
                    )
                )
                reg = self.x if op in (0xE0, 0xE4, 0xEC) else self.y
                self.p = self.p & ~1 | (reg >= v)
                self.nz(reg - v, iw)
            elif op in (0xAA, 0xA8, 0x8A, 0x98, 0xBB, 0x9B):
                if op in (0x8A, 0x98):
                    self.aset(self.x if op == 0x8A else self.y)
                else:
                    reg = "x" if op in (0xAA, 0xBB) else "y"
                    v = (self.a if op in (0xAA, 0xA8) else self.y if op == 0xBB else self.x) & imask
                    setattr(self, reg, v)
                    self.nz(v, iw)
            elif op == 0x7B:
                self.a = self.dp
                self.nz(self.dp, 16)
            elif op == 0x5B:
                self.dp = self.a
                self.nz(self.dp, 16)
            elif op == 0x0B:
                self.push(self.dp, 16)
            elif op == 0x2B:
                self.dp = self.pop(16)
                self.nz(self.dp, 16)
            elif op == 0xF4:
                self.push(self.next(16), 16)
            elif op in (0x87, 0x97):
                ptr = (self.next() + self.dp) & 65535
                addr = self.read(ptr) | (self.read((ptr + 2) & 65535, 8) << 16)
                if op == 0x97:
                    addr = (addr + self.y) & 0xFFFFFF
                self.write(addr, self.a, width)
            elif op == 0x54:  # MVN: copies count+1 bytes; source/dest may overlap.
                dest = self.next()
                source = self.next()
                for _ in range(self.a + 1):
                    self.write(dest * 65536 + self.y, self.read(source * 65536 + self.x, 8), 8)
                    self.x = (self.x + 1) & 65535
                    self.y = (self.y + 1) & 65535
                self.a = 65535
                self.db = dest
            elif op == 0x8B:
                self.push(self.db, 8)  # PHB, used by original hardware multiply
            elif op == 0x4B:
                self.push(self.bank, 8)  # PHK, original sequence code's data-bank setup
            elif op == 0xAB:
                self.db = self.pop(8)
                self.nz(self.db, 8)
            elif op == 0xEB:
                self.a = self.a >> 8 | (self.a & 255) << 8
                self.nz(self.a, 8)
            elif op in (0x18, 0x38):
                self.p = self.p & ~1 | (op == 0x38)
            elif op in (0xC2, 0xE2):
                v = self.next()
                self.p = self.p & ~v if op == 0xC2 else self.p | v
                if self.p & 0x10:
                    self.x &= 255
                    self.y &= 255
            elif op in (0x08, 0x48, 0xDA, 0x5A):
                self.push(
                    self.p
                    if op == 0x08
                    else self.a
                    if op == 0x48
                    else self.x
                    if op == 0xDA
                    else self.y,
                    8 if op == 0x08 else width if op == 0x48 else iw,
                )
            elif op in (0x28, 0x68, 0xFA, 0x7A):
                v = self.pop(8 if op == 0x28 else width if op == 0x68 else iw)
                if op == 0x28:
                    self.p = v
                elif op == 0x68:
                    self.aset(v)
                else:
                    setattr(self, "x" if op == 0xFA else "y", v)
                    self.nz(v, iw)
            elif op == 0x20:
                dest = self.next(16)
                self.push(self.pc - 1, 16)
                self.pc = dest
            elif op == 0x22:  # JSL, source revive10 calls FD/B438's stat loader.
                dest = self.next(16) | self.next() << 16
                self.push(self.bank, 8)
                self.push(self.pc - 1, 16)
                self.bank = dest >> 16
                self.pc = dest & 65535
            elif op == 0xFC:  # JSR (absolute,X), table resides in the program bank
                table = self.next(16)
                dest = self.read(self.bank * 65536 + ((table + self.x) & 65535))
                self.push(self.pc - 1, 16)
                self.pc = dest
            elif op == 0x7C:
                table = self.next(16)
                self.pc = self.read(self.bank * 65536 + ((table + self.x) & 65535))
            elif op == 0x4C:
                self.pc = self.next(16)
            elif op == 0x6C:
                self.pc = self.read(self.next(16))
            elif op == 0x60:
                self.pc = self.pop(16) + 1 & 65535
            elif op == 0x6B:
                self.pc = self.pop(16) + 1 & 65535
                self.bank = self.pop(8)
            elif op == 0xEA:
                pass  # NOP, e.g. the field's hardware-multiply wait
            elif op == 0x82:  # BRL, signed16 relative to the following instruction.
                rel = self.next(16)
                self.pc = (self.pc + (rel if rel < 32768 else rel - 65536)) & 65535
            elif op in (0x10, 0x30, 0x50, 0x70, 0x80, 0x90, 0xB0, 0xD0, 0xF0):
                rel = self.next()
                take = {
                    0x10: not self.p & 128,
                    0x30: self.p & 128,
                    0x50: not self.p & 64,
                    0x70: self.p & 64,
                    0x80: True,
                    0x90: not self.p & 1,
                    0xB0: self.p & 1,
                    0xD0: not self.p & 2,
                    0xF0: self.p & 2,
                }[op]
                if take:
                    self.pc = self.pc + (rel if rel < 128 else rel - 256) & 65535
            else:
                raise RuntimeError(
                    "unsupported original opcode", hex(self.bank * 65536 + ip), hex(op)
                )
        raise RuntimeError("original leaf exceeded instruction bound", hex(self.pc))


class FieldLeaf(Leaf):
    """Original operand reads from isolated $7F scratch, without live WRAM."""

    def __init__(self):
        super().__init__()
        self.bank7f = bytearray(65536)

    def read(self, address, width=16):
        if address >> 16 == 0x7F:
            offset = address & 65535
            return self.bank7f[offset] | (
                self.bank7f[(offset + 1) & 65535] << 8 if width == 16 else 0
            )
        return super().read(address, width)


class StoryLeaf(FieldLeaf):
    def write(self, address, value, width=16, hardware=False):
        if address >> 16 == 0x7E:
            address &= 65535
        return super().write(address, value, width, hardware)


class ScreenLeaf(StoryLeaf):
    def write(self, address, value, width=16, hardware=False):
        if address >> 16 == 0x7F:
            at = address & 65535
            self.bank7f[at] = value & 255
            if width == 16:
                self.bank7f[(at + 1) & 65535] = value >> 8 & 255
            return
        super().write(address, value, width, hardware)
        if address == 0x4206:
            dividend = self.read(0x4204)
            divisor = value & 255
            super().write(0x4214, dividend // divisor if divisor else 65535)


# The program the C3 sequences run from 7E:3000.
OVERLAY = bytes(lz_decompress(ROM, 0x31313))


def seed_memory():
    w = bytearray(65536)
    w[0x3000 : 0x3000 + len(OVERLAY)] = OVERLAY
    return w


class OverlayLeaf(ScreenLeaf):
    def __init__(self, memory=None):
        super().__init__()
        self.mem = bytearray(seed_memory() if memory is None else memory)
        self.bank = 0x7E
        self.db = 0x7E
        self.dp = 0
        self.p = 0
        self.s = 0x6FF
        self.result = 0x485D
        self.audio = []

    def next(self, width=8):
        if width == 8 and self.bank == 0xC7 and self.pc == 4:
            self.audio.append(bytes(self.mem[0x1E00:0x1E04]))
            self.pc += 1
            return 0x6B
        if self.bank == 0x7E:
            if width == 8 and self.pc == 0x377E:
                self.audio.append(bytes(self.mem[0x1E00:0x1E03]))
                self.pc += 1
                return 0x60
            if width == 8 and self.pc in (0x39A7, 0x39B1):
                self.result = 0 if self.pc == 0x39A7 else self.x
                self.pc += 1
                return 0x60
            value = self.mem[self.pc]
            self.pc = (self.pc + 1) & 65535
            if width == 16:
                value |= self.next() << 8
            return value
        return super().next(width)

    def write(self, address, value, width=16, hardware=False):
        if address < 65536 and 0x2100 <= address <= 0x21FF:
            return
        return super().write(address, value, width, hardware)


def put(w, address, value):
    w[address] = value & 255
    w[(address + 1) & 65535] = value >> 8 & 255


def get(w, address):
    return w[address] | w[(address + 1) & 65535] << 8


class ProjectionLeaf(OverlayLeaf):
    """Data-bank7F and WRAM-port support for original scaler/tile walkers."""

    def __init__(self, memory=None, joy=0):
        super().__init__(memory)
        self.wmaddr = 0
        self.joy = joy

    def read(self, address, width=16):
        if address == 0x4218:
            return self.joy & ((1 << width) - 1)
        if address == 0x2180 and self.db != 0x7F:
            # Leaf's generic operand path reads before all stores. The
            # real STA does not read WMDATA: suppress that harness read.
            if sys._getframe(1).f_locals.get("kind") == "sta":
                return 0
            value = super().read(0x7E0000 + self.wmaddr, 8)
            self.wmaddr = (self.wmaddr + 1) & 0x1FFFF
            if width == 16:
                value |= self.read(address, 8) << 8
            return value
        if 0x200 <= address < 65536 and self.db == 0x7F and not self.dp <= address < self.dp + 256:
            address |= 0x7F0000
        return super().read(address, width)

    def write(self, address, value, width=16, hardware=False):
        if 0x2180 <= address <= 0x2183 and (self.db != 0x7F or hardware):
            for i in range(width // 8):
                reg = address + i
                b = value >> (8 * i) & 255
                if reg == 0x2180:
                    at = self.wmaddr
                    bank = self.bank7f if at & 65536 else self.mem
                    bank[at & 65535] = b
                    self.wmaddr = (at + 1) & 0x1FFFF
                elif reg == 0x2181:
                    self.wmaddr = (self.wmaddr & 0x1FF00) | b
                elif reg == 0x2182:
                    self.wmaddr = (self.wmaddr & 0x100FF) | (b << 8)
                elif reg == 0x2183:
                    self.wmaddr = (self.wmaddr & 65535) | ((b & 1) << 16)
            return
        if address == 0x4202 and width == 16 and hardware:
            super().write(address, value & 255, 8, True)
            super().write(address + 1, value >> 8, 8, True)
            return
        if (
            0x200 <= address < 65536
            and self.db == 0x7F
            and not self.dp <= address < self.dp + 256
            and not hardware
        ):
            address |= 0x7F0000
        return super().write(address, value, width, hardware)
