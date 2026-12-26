"""Independent ROM fixtures for overlapping SNES OBJ priorities.

The order below is the pinned original 8x8 dissolve matrix observed in SNES
VRAM and reproduced by CD:010A.  The test reads the original sprite chips,
offsets and graphics, rather than the port's dissolve asset generator.  Layer
selectors follow C0:CD4F/CD6B/CD87/CDA3, as used by the original field OBJ
builder.  Coordinates are relative to the actor's foot.
"""

import unittest

import toolpath  # noqa: F401
from extract_assets import read_rom
from extract_opening_assets import sprites

ORDER = (
    31,
    19,
    6,
    26,
    13,
    1,
    20,
    8,
    27,
    15,
    2,
    22,
    9,
    29,
    16,
    4,
    23,
    11,
    30,
    18,
    5,
    25,
    12,
    0,
    19,
    7,
    26,
    14,
    1,
    21,
    8,
    28,
    15,
    3,
    22,
    10,
    29,
    17,
    4,
    24,
    11,
    31,
    18,
    6,
    25,
    13,
    0,
    20,
    7,
    27,
    14,
    2,
    21,
    9,
    28,
    16,
    3,
    23,
    10,
    30,
    17,
    5,
    24,
    12,
)


def original_layers(rom, sprite_id, assembly, point):
    """Return (last-present step, color, selector, source unit) front first."""
    _, graphics, _, assemblies = sprites.parse_tables(rom)
    header = sprites.read_header(rom, sprite_id)
    tiles = list(
        sprites.decode_tiles(sprites.read_sprite_graphics(rom, graphics, header["bitmap"]), 4)
    )
    chips, offsets, units = sprites.assembly_frame(rom, assemblies, header, assembly)
    size_class = header["size"] & 3
    result = []
    for unit in range(units):
        x0, y0 = offsets[unit]
        selector = (
            int((y0 & 255) >= 0xE8) if size_class == 0 else int(unit >= 4) if size_class < 3 else 2
        )
        for quad, (dx, dy) in sprites.CHIP_LOCAL.items():
            x, y = point[0] - x0 - dx, point[1] - y0 - dy
            if not (0 <= x < 8 and 0 <= y < 8):
                continue
            word = chips[unit * 4 + quad]
            tile = word & 0x7FF
            if tile >= len(tiles):
                continue
            sx = 7 - x if word & 0x4000 else x
            sy = 7 - y if word & 0x8000 else y
            color = tiles[tile][sy * 8 + sx]
            if color:
                result.append((ORDER[y * 8 + x], color, selector, unit))
    return result


class OriginalDissolvePriority(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rom = read_rom()

    def test_underlay_changes_color_and_priority(self):
        layers = original_layers(self.rom, 350, 0, (-9, -10))
        self.assertEqual(layers, [(3, 4, 0, 1), (31, 6, 1, 3)])
        expected = [(4, 0)] * 3 + [(6, 1)] * 28 + [None]
        self.assertEqual(
            [
                next(((c, p) for last, c, p, _ in layers if last >= step), None)
                for step in range(1, 33)
            ],
            expected,
        )

    def test_same_color_still_changes_priority(self):
        layers = original_layers(self.rom, 268, 3, (6, -16))
        self.assertEqual(layers, [(6, 12, 1, 0), (30, 12, 0, 2)])
        expected = [(12, 1)] * 6 + [(12, 0)] * 24 + [None] * 2
        self.assertEqual(
            [
                next(((c, p) for last, c, p, _ in layers if last >= step), None)
                for step in range(1, 33)
            ],
            expected,
        )


if __name__ == "__main__":
    unittest.main()
