"""Original FF:FA7B pack table includes the low-WRAM vehicle records."""

import unittest
import toolpath  # noqa: F401
from snes_leaf import ROM


class OriginalVehicleSave(unittest.TestCase):
    def test_vehicle_records_are_distinct_from_configuration(self):
        raw = ROM[0x3FFA7B:0x3FFAA3]
        records = [
            (
                int.from_bytes(raw[i : i + 2], "little"),
                raw[i + 2],
                int.from_bytes(raw[i + 3 : i + 5], "little"),
            )
            for i in range(0, 40, 5)
        ]
        self.assertEqual(records[5:7], [(0x27E, 0, 2), (0x290, 0, 17)])
        self.assertEqual(sum(row[2] for row in records[:5]), 0x803)
        self.assertEqual(sum(row[2] for row in records), 0x834)


if __name__ == "__main__":
    unittest.main(verbosity=2)
