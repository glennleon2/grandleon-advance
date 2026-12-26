"""Verify the tile DMA tables and writable clock against original FD code."""

import struct
import unittest

import toolpath  # noqa: F401
from field_tiles import records
from snes_leaf import Leaf, ROM


class TileDmaLeaf(Leaf):
    def __init__(self, selector):
        super().__init__()
        self.bank = 0xFD
        self.db = 0
        self.s = 0x1FFF
        self.tables = bytearray(b"\xa5" * 384)
        self.transfers = []
        self.selector = selector

    def read(self, address, width=16):
        if address == 0xF60001:
            return self.selector
        if address >> 16 == 0x7F:
            offset = (address & 65535) - 0x400
            return int.from_bytes(self.tables[offset : offset + width // 8], "little")
        return super().read(address, width)

    def write(self, address, value, width=16, hardware=False):
        super().write(address, value, width, hardware)
        if address in (0x217F, 0x2180):
            self.tables[self.port] = (value >> (8 if address == 0x217F else 0)) & 255
            self.port += 1
        if address == 0x420B and value & 0x80:
            self.transfers.append(
                (self.read(0x2116), self.read(0x4372), self.read(0x4374, 8), self.read(0x4375))
            )

    def load(self):
        self.port = 0
        self.run(0xDE98)

    def visit(self):
        self.transfers.clear()
        self.bank, self.s = 0xFD, 0x1FFF
        self.run(0xE022)
        return self.transfers


class FieldTileDma(unittest.TestCase):
    def test_all_source_tables_and_dma(self):
        for selector in range(64):
            original = TileDmaLeaf(selector)
            original.load()
            active = {}
            for index, (slot, dest, rates, sources) in enumerate(records(ROM, selector)):
                rates = rates * (8 // len(rates))
                sources = sources * (8 // len(sources))
                self.assertEqual(
                    struct.unpack_from("<16H", original.tables, index * 32), rates + sources
                )
                active[slot] = dest, rates, sources
            self.assertEqual(
                original.tables[len(active) * 32 :], b"\xa5" * (384 - len(active) * 32)
            )
            clock = [0] * 12
            for tick in range(1, 41):
                if tick in (1, 21):
                    # Same writable first rate that event scripts freeze/change.
                    original.tables[0:2] = struct.pack("<H", 0 if tick == 1 else 512)
                transfers = []
                first = 6 if tick & 1 else 0
                for slot in range(first, first + 6):
                    if slot not in active:
                        continue
                    dest, rates, sources = active[slot]
                    phase = (clock[slot] >> 9) & 7
                    rate = original.read(0x7F0400 + slot * 32 + phase * 2)
                    clock[slot] = (clock[slot] + rate) & 65535
                    transfers.append((dest, sources[phase], 0x7F, 128))
                self.assertEqual(original.visit(), transfers, (selector, tick))
                self.assertEqual([original.read(0x5B0 + 5 * k) for k in range(12)], clock)


if __name__ == "__main__":
    unittest.main()
