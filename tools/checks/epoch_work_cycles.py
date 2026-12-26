"""Test-only 65816 bus-clock accounting for the bounded Epoch NMI paths.

Uses native-mode timing: instruction and data bus accesses plus six-clock
internal cycles. DMA, refresh and HDMA are accounted separately. This does not
execute instructions and is not a runtime asset or a cartridge component.
"""

import toolpath  # noqa: F401
from snes_leaf import ROM


def cost(c):
    op = c.opcode()
    m = 1 if c.p & 0x20 else 2
    x = 1 if c.p & 0x10 else 2
    fetch = 8 if c.bank in (0, 0x7E) else 6

    def operand(n=2):
        memory = c.mem if c.bank == 0x7E or (c.bank == 0 and c.pc < 0x2000) else ROM
        at = c.pc if memory is c.mem or c.bank == 0 else (c.bank - 0xC0) * 65536 + c.pc
        return int.from_bytes(memory[at + 1 : at + 1 + n], "little")

    def access(address, width):
        bank = address >> 16
        off = address & 65535
        if bank in (0x7E, 0x7F) or off < 0x2000:
            return width * 8
        if bank & 0x40 == 0:
            return width * (12 if 0x4000 <= off < 0x4200 else 6)
        return width * 6

    def clocks(cycles, length, stack=0, pointer=0, address=None, width=0, twice=False):
        data = stack + pointer + width * (2 if twice else 1)
        bus = 8 * (stack + pointer)
        if width:
            bus += access(address, width) * (2 if twice else 1)
        return (cycles - length - data) * 6 + length * fetch + bus

    dpread = (0xA5, 0x85, 0x65, 0xE5, 0xC5, 0x25, 0x05, 0x45, 0x24, 0x64)
    if op in dpread:
        return clocks(2 + m + bool(c.dp & 255), 2, address=(c.dp + operand(1)) & 65535, width=m)
    if op in (0xA4, 0xA6, 0x84, 0x86, 0xC4, 0xE4):
        return clocks(2 + x + bool(c.dp & 255), 2, address=(c.dp + operand(1)) & 65535, width=x)
    if op in (0xB5, 0x95, 0x75, 0x74):
        return clocks(
            3 + m + bool(c.dp & 255), 2, address=(c.dp + operand(1) + c.x) & 65535, width=m
        )
    if op in (0xA9, 0x69, 0xE9, 0x29, 0x09, 0x49, 0xC9, 0x89):
        return (1 + m) * fetch
    if op in (0xA2, 0xA0, 0xC0, 0xE0):
        return (1 + x) * fetch
    if op in (0xAD, 0x8D, 0x6D, 0xED, 0xCD, 0x2D, 0x0D, 0x4D, 0x2C, 0x9C):
        return clocks(3 + m, 3, address=(c.db << 16) | operand(), width=m)
    if op in (0xAE, 0xAC, 0x8E, 0x8C, 0xEC, 0xCC):
        return clocks(3 + x, 3, address=(c.db << 16) | operand(), width=x)
    if op in (0xBD, 0xB9, 0x9D, 0x99, 0x7D, 0x79, 0xDD, 0xD9, 0x1D, 0x9E):
        index = c.y if op in (0xB9, 0x99, 0x79, 0xD9) else c.x
        extra = op in (0x9D, 0x99, 0x9E) or x == 2 or (operand() & 255) + index > 255
        return clocks(
            3 + m + bool(extra), 3, address=(c.db << 16) | ((operand() + index) & 65535), width=m
        )
    if op in (0xAF, 0x8F, 0x6F, 0xCF, 0xEF):
        return clocks(4 + m, 4, address=operand(3), width=m)
    if op in (0xBF, 0x9F, 0x7F, 0xFF, 0xDF):
        return clocks(4 + m, 4, address=(operand(3) + c.x) & 0xFFFFFF, width=m)
    if op in (0xB2, 0x92, 0x72, 0xD2, 0xB1, 0x91, 0x71, 0x11):
        ptr = (operand(1) + c.dp) & 65535
        off = c.mem[ptr] | c.mem[(ptr + 1) & 65535] << 8
        indexed = op in (0xB1, 0x91, 0x71, 0x11)
        extra = indexed and (op == 0x91 or x == 2 or (off & 255) + c.y > 255)
        return clocks(
            4 + m + bool(extra) + bool(c.dp & 255),
            2,
            pointer=2,
            address=(c.db << 16) | ((off + (c.y if indexed else 0)) & 65535),
            width=m,
        )
    if op in (0xA7, 0xB7, 0x87, 0x97, 0x17, 0xE7, 0xF7):
        ptr = (operand(1) + c.dp) & 65535
        address = int.from_bytes(c.mem[ptr : ptr + 3], "little")
        if op in (0xB7, 0x97, 0x17, 0xF7):
            address = (address + c.y) & 0xFFFFFF
        return clocks(5 + m + bool(c.dp & 255), 2, pointer=3, address=address, width=m)
    if op in (0x06, 0x26, 0x46, 0x66, 0xC6, 0xE6):
        return clocks(
            3 + 2 * m + bool(c.dp & 255),
            2,
            address=(operand(1) + c.dp) & 65535,
            width=m,
            twice=True,
        )
    if op in (0xEE, 0xCE, 0x4E, 0xFE, 0xDE):
        return clocks(
            4 + 2 * m + (op in (0xFE, 0xDE)),
            3,
            address=(c.db << 16) | ((operand() + (c.x if op in (0xFE, 0xDE) else 0)) & 65535),
            width=m,
            twice=True,
        )
    if op in (0x10, 0x30, 0x50, 0x70, 0x80, 0x90, 0xB0, 0xD0, 0xF0):
        taken = {
            0x10: not c.p & 128,
            0x30: c.p & 128,
            0x50: not c.p & 64,
            0x70: c.p & 64,
            0x80: 1,
            0x90: not c.p & 1,
            0xB0: c.p & 1,
            0xD0: not c.p & 2,
            0xF0: c.p & 2,
        }[op]
        return clocks(2 + bool(taken), 2)
    if op == 0x54:
        return clocks(7, 3, pointer=2)  # both bytes use WRAM in these leaves
    if op in (0xC2, 0xE2):
        return clocks(3, 2)
    if op == 0xEB:
        return clocks(3, 1)
    if op in (0x08, 0x8B, 0x4B):
        return clocks(3, 1, stack=1)
    if op in (0x28, 0xAB):
        return clocks(4, 1, stack=1)
    if op in (0x48, 0xDA, 0x5A):
        return clocks(2 + (m if op == 0x48 else x), 1, stack=m if op == 0x48 else x)
    if op in (0x68, 0xFA, 0x7A):
        return clocks(3 + (m if op == 0x68 else x), 1, stack=m if op == 0x68 else x)
    if op == 0x0B:
        return clocks(4, 1, stack=2)
    if op == 0x2B:
        return clocks(5, 1, stack=2)
    if op == 0xF4:
        return clocks(5, 3, stack=2)
    if op == 0x20:
        return clocks(6, 3, stack=2)
    if op == 0x22:
        return clocks(8, 4, stack=3)
    if op == 0xFC:
        return clocks(8, 3, stack=2, pointer=2)
    if op == 0x60:
        return clocks(6, 1, stack=2)
    if op == 0x6B:
        return clocks(6, 1, stack=3)
    if op == 0x40:
        return clocks(7, 1, stack=4)
    if op == 0x4C:
        return 3 * fetch
    if op == 0x5C:
        return 4 * fetch
    if op == 0x6C:
        return clocks(5, 3, pointer=2)
    if op == 0x7C:
        return clocks(6, 3, pointer=2)
    if op in (
        0x18,
        0x38,
        0x58,
        0x0A,
        0x4A,
        0x2A,
        0x6A,
        0x1A,
        0x3A,
        0xE8,
        0xCA,
        0xC8,
        0x88,
        0xAA,
        0xA8,
        0x8A,
        0x98,
        0xBB,
        0x9B,
        0x7B,
        0x5B,
        0xEA,
    ):
        return clocks(2, 1)
    raise ValueError("Uncosted Epoch instruction", hex(c.bank), hex(c.pc), hex(op))
