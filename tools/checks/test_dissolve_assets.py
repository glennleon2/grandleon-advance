import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import toolpath  # noqa: F401
from extract_dissolve_assets import frame_layers, encode_frame, dissolve_tables, read_rom
from storage_codec import encode, decode


class DissolveTests(unittest.TestCase):
    def test_overlap_and_packed_thresholds(self):
        rom = read_rom()
        order = dissolve_tables(rom)["order"]
        for sid, frame, point, expected in [
            (256, 12, (0, -13), [(19, 4), (28, 2)]),
            (350, 0, (-9, -10), [(3, 4), (31, 6)]),
        ]:
            layers = frame_layers(rom, sid, frame, order)
            self.assertEqual(layers[point], expected)
            x, y, w, h, packed, under = encode_frame(layers)
            for (px, py), stack in layers.items():
                pos = (py - y) * w + px - x
                bit = pos * 5
                value = int.from_bytes(packed[bit // 8 : bit // 8 + 2], "little") >> (bit % 8) & 31
                self.assertEqual(value, stack[0][0])
                records = [v for v in under if v & 65535 == pos]
                for step in range(33):
                    actual = (
                        stack[0][1]
                        if value >= step
                        else next(((v >> 21) & 15 for v in records if (v >> 16) & 31 >= step), 0)
                    )
                    expected_color = next((color for level, color in stack if level >= step), 0)
                    self.assertEqual(actual, expected_color)
            encoded = []
            for at in range(0, len(packed), 128):
                encoded.append(encode(packed[at : at + 128]))
            self.assertEqual(
                b"".join(decode(c, min(128, len(packed) - i * 128)) for i, c in enumerate(encoded)),
                packed,
            )


if __name__ == "__main__":
    unittest.main()
