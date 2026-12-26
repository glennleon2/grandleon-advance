"""Check priority-aware dissolve tile transitions against SNES cell stacks."""

import unittest
import toolpath  # noqa: F401
from extract_dissolve_deltas import (
    read_rom,
    sprites,
    sprite_data,
    pack_sprite,
    dissolve_tables,
)
from dissolve_priority import priority_layers, priority_layout, priority_frame_changes


class PriorityDissolve(unittest.TestCase):
    def test_source_priority_for_revealed_underlays(self):
        rom = read_rom()
        tables = sprites.parse_tables(rom)
        order = dissolve_tables(rom)["order"]
        for sid, frame, point in (
            (350, 0, (-9, -10)),
            (268, 3, (6, -16)),
            (403, 0, None),
            (456, 5, None),
        ):
            sp = sprite_data(rom, sid)
            obj = pack_sprite(sp)
            dense = sp["assembly_frames"][frame]
            layers = priority_layers(rom, sid, frame, order, tables)
            mapping, original, pieces, total = priority_layout(layers, sp, obj, dense)
            raw, counts, _, _ = priority_frame_changes(layers, sp, obj, dense)
            start, end = obj["tile_start"][dense : dense + 2]
            raster = bytearray(
                obj["tiles"][start * 32 : end * 32] + bytes((total - (end - start)) * 32)
            )
            self.assertEqual(len(raster), total * 32)

            def get(pos):
                return (raster[pos // 2] >> ((pos & 1) * 4)) & 15

            def put(pos, c):
                i = pos // 2
                shift = (pos & 1) * 4
                raster[i] = (raster[i] & ~(15 << shift)) | (c << shift)

            cursor = 0
            for step in range(1, 33):
                pos = 0
                for _ in range(counts[step - 1]):
                    v = shift = 0
                    while True:
                        b = raw[cursor]
                        cursor += 1
                        v |= (b & 127) << shift
                        shift += 7
                        if not b & 128:
                            break
                    pos += v >> 1
                    color = 0
                    if v & 1:
                        color = raw[cursor]
                        cursor += 1
                    put(pos, color)
                for coord, stack in layers.items():
                    expected = next(
                        ((c, sel) for threshold, c, sel in stack if threshold >= step), None
                    )
                    visible = [
                        (get(mapping[(coord, sel)]), sel)
                        for sel in range(3)
                        if (coord, sel) in mapping and get(mapping[(coord, sel)])
                    ]
                    self.assertEqual(
                        visible,
                        [] if expected is None else [expected],
                        (sid, frame, coord, step, stack, visible),
                    )
            self.assertEqual(cursor, len(raw))


if __name__ == "__main__":
    unittest.main()
