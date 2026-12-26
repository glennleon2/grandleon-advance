"""Original assembly-unit priority ownership survives native GBA packing."""

from __future__ import annotations

import unittest

import toolpath  # noqa: F401
import extract_opening_assets as opening


class SpritePriority(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rom = opening.read_rom()

    def test_a_unit_at_minus_twenty_four_keeps_one_priority_across_the_old_split(self):
        # Crono's original assembly39 starts with a unit at(-4,-24). Its
        # unsignedY=E8 takes0C01 for every pixel, including rows above-16.
        pixels, selectors, size, origin = opening.sprite_priority_frame(self.rom, 0, 39)
        region = [
            selectors[(origin + y) * size + origin + x]
            for y in range(-24, -16)
            for x in range(-4, 12)
            if pixels[(origin + y) * size + origin + x]
        ]
        self.assertTrue(region)
        self.assertEqual(set(region), {1})

    def test_class_one_uses_unit_index_even_when_the_lower_group_sits_high(self):
        # Sprite422's assembly4 unit6 at(-16,-20) is in the second group; its Y
        # does not turn it into an upper-priority unit as a row split did.
        pixels, selectors, size, origin = opening.sprite_priority_frame(self.rom, 422, 4)
        region = [
            selectors[(origin + y) * size + origin + x]
            for y in range(-20, -16)
            for x in range(-16, 0)
            if pixels[(origin + y) * size + origin + x]
        ]
        self.assertTrue(region)
        self.assertEqual(set(region), {1})

    def test_original_rasters_and_source_priority_ownership_are_both_retained(self):
        for sprite, frame in ((0, 0), (0, 39), (0, 124), (157, 0), (422, 0), (402, 0)):
            with self.subTest(sprite=sprite, frame=frame):
                actual, ownership, size, origin = opening.sprite_priority_frame(
                    self.rom, sprite, frame
                )
                original, _, expected_size, expected_origin = opening.sprites.compose_frame(
                    self.rom, sprite, frame
                )
                # The legacy preview clips at (-40,-40)..(55,55). Compare
                # that overlap, without treating its bounds as game data.
                for y in range(expected_size):
                    for x in range(expected_size):
                        sx, sy = x - expected_origin + origin, y - expected_origin + origin
                        value = actual[sy * size + sx] if 0 <= sx < size and 0 <= sy < size else 0
                        self.assertEqual(
                            value, original[y * expected_size + x], (sprite, frame, x, y)
                        )
                self.assertTrue(
                    all(
                        (selector == 255) == (color == 0)
                        for color, selector in zip(actual, ownership)
                    )
                )

    def test_gato_head_survives_signed_assembly_offsets_outside_the_preview_canvas(self):
        # Enemy0x92's field sprite is402. Its idle units reach above -40,
        # so comparing only against sprites.compose_frame masked this bug.
        source = opening.sprite_data(self.rom, 402)
        for frame in (0, 1, 2, 3, 4):
            with self.subTest(frame=frame):
                expected = self.source_pixels(402, frame)
                self.assertLess(min(y for x, y in expected), -40)
                pixels, _, size, origin = opening.sprite_priority_frame(self.rom, 402, frame)
                actual = {
                    (i % size - origin, i // size - origin): value
                    for i, value in enumerate(pixels)
                    if value
                }
                self.assertEqual(actual, expected)
                dense = source["assembly_frames"][frame]
                raster = source["frames"][dense]
                packed = {
                    (
                        i % source["width"] - source["anchor_x"],
                        i // source["width"] - source["anchor_y"],
                    ): value
                    for i, value in enumerate(raster)
                    if value
                }
                self.assertEqual(packed, expected)

    def test_lavos_event_only_assemblies_keep_the_open_eye(self):
        for sprite in (458, 491, 492):
            source = opening.sprite_data(self.rom, sprite)
            for assembly in (5, 6):
                with self.subTest(sprite=sprite, assembly=assembly):
                    frame = source["assembly_frames"][assembly]
                    self.assertNotEqual(frame, source["assembly_frames"][0])
                    actual = {
                        (
                            i % source["width"] - source["anchor_x"],
                            i // source["width"] - source["anchor_y"],
                        ): value
                        for i, value in enumerate(source["frames"][frame])
                        if value
                    }
                    self.assertEqual(actual, self.source_pixels(sprite, assembly))

    def source_pixels(self, sprite, frame):
        """Unbounded source-coordinate oracle, independent of preview bounds."""
        _, graphics, _, assemblies = opening.sprites.parse_tables(self.rom)
        header = opening.sprites.read_header(self.rom, sprite)
        tiles = list(
            opening.maps.decode_tiles(
                opening.sprites.read_sprite_graphics(self.rom, graphics, header["bitmap"]), 4
            )
        )
        chips, offsets, units = opening.sprites.assembly_frame(self.rom, assemblies, header, frame)
        result = {}
        for unit in range(units):
            ox, oy = offsets[unit]
            for corner in range(4):
                word = chips[unit * 4 + corner]
                if word & 1023 >= len(tiles):
                    continue
                tile = tiles[word & 1023]
                for row in range(8):
                    for column in range(8):
                        value = tile[
                            (7 - row if word & 0x8000 else row) * 8
                            + (7 - column if word & 0x4000 else column)
                        ]
                        if value:
                            result.setdefault(
                                (ox + (corner & 1) * 8 + column, oy + (corner >> 1) * 8 + row),
                                value,
                            )
        return result

    def test_packed_priority_bits_reconstruct_source_units_without_cutting_pixels(self):
        for sprite in (0, 157, 422, 402, 505):
            source = opening.sprite_data(self.rom, sprite)
            packed = opening.pack_sprite(source)
            for frame, expected in enumerate(source["priority_frames"]):
                actual = bytearray([255]) * len(expected)
                for x, y, attr, _, mask, _ in packed["pieces"][
                    packed["piece_start"][frame] : packed["piece_start"][frame + 1]
                ]:
                    shape, size = attr >> 2 & 3, attr & 3
                    width = ((8, 16, 32, 64), (16, 32, 32, 64), (8, 8, 16, 32))[shape][size]
                    height = ((8, 16, 32, 64), (8, 8, 16, 32), (16, 32, 32, 64))[shape][size]
                    selector = 2 if attr & 64 else int(bool(attr & 128))
                    for row in range(height):
                        opaque = (
                            packed["masks"][mask + row * 2]
                            | packed["masks"][mask + row * 2 + 1] << 32
                        )
                        for column in range(width):
                            if opaque >> column & 1:
                                actual[(y + row) * source["width"] + x + column] = selector
                self.assertEqual(actual, expected, (sprite, frame))

    def test_a_stage_scaled_idle_loop_keeps_the_same_piece_edges(self):
        # Magus's two idle poses differ in the cape only. Equal edges make the
        # stage's scaling drop the same rows and columns of his body in both.
        for sprite in opening.STAGE_SCALED_SPRITES:
            source = opening.sprite_data(self.rom, sprite)
            packed = opening.pack_sprite(source)
            self.assertEqual([len(group) for group in source["shared_cuts"]], [2] * 4)
            for group in source["shared_cuts"]:
                layouts = {
                    tuple(
                        piece[:4]
                        for piece in packed["pieces"][
                            slice(*packed["piece_start"][frame : frame + 2])
                        ]
                    )
                    for frame in group
                }
                self.assertEqual(len(layouts), 1, (sprite, group))


if __name__ == "__main__":
    unittest.main(verbosity=2)
