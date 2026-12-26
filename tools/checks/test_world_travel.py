"""Original C2:32CD instruction fixtures for all eight world trigger packets."""

import unittest

import toolpath  # noqa: F401
from extract_assets import read_rom
from extract_world_travel import era_data
from test_world_operations_rom import WorldLeaf

FIXTURES = (
    0xD4A96216,
    0x046881C8,
    0xD1BCC0FD,
    0x6BEB7D85,
    0xC240FD0C,
    0xDAF59762,
    0xC240FD0C,
    0x9BF92C9C,
)


class OriginalWorldTravel(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rom = read_rom()

    def test_original_instruction_scans_every_encoded_trigger_cell(self):
        for era, expected in enumerate(FIXTURES):
            data = era_data(self.rom, era)
            self.assertEqual(data["decoded_bytes"], data["consumed_bytes"])
            digest = 2166136261
            for table, records in enumerate(data["records"]):
                stride = 7 if table == 0 else 3
                for at in range(0, len(records), stride):
                    cell = int.from_bytes(records[at : at + 2], "little") & 0x3F7F
                    cpu = WorldLeaf()
                    for kind, base in enumerate((0x7E00, 0x8300, 0x8180)):
                        raw = data["records"][kind]
                        cpu.mem[base : base + len(raw)] = raw
                        cpu.write(0x1B38 + kind, data["counts"][kind], 8)
                    cpu.write(0, cell)
                    cpu.run(0x32CD)
                    for address in (0x1B32, 0x1B34, 0x1B36):
                        value = cpu.read(address)
                        for byte in (value & 255, value >> 8):
                            digest = ((digest ^ byte) * 16777619) & 0xFFFFFFFF
            self.assertEqual(digest, expected, f"World {era} source scanner fixture")


if __name__ == "__main__":
    unittest.main(verbosity=2)
