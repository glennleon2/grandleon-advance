"""Periodic edge repair for the Blackbird's opaque cloud backdrop."""

from __future__ import annotations

import hashlib

BLACKBIRD_SCENE = 366
CLOUD_PERIOD = 128
CLOUD_TILE = 64
CLOUD_COLUMN_DROP = 32
CLOUD_SOURCE_SHA256 = "3135e8f7cbdcf84da9773448b139e9ec418faaf8e80bfaf30d3879746811a113"
CLOUD_PALETTE = (
    0,
    31710,
    30654,
    30653,
    29596,
    29564,
    28506,
    27449,
    26359,
    24211,
    22027,
    23018,
    0,
    0,
    0,
    32767,
)


def rgb555(color):
    return tuple(color >> shift & 31 for shift in (0, 5, 10))


def _joins(source):
    """The brightness steps across the joins of the 64x64 tile the texture is built from.

    The right column of tiles sits half a tile lower than the left one, so the vertical
    joins run every 64 pixels and the horizontal ones alternate between the columns.
    """
    import numpy as np

    steps = np.zeros_like(source)
    for x in range(0, CLOUD_PERIOD, CLOUD_TILE):
        across = source[:, x - 1] - source[:, x]
        steps[:, x] += across
        steps[:, x - 1] -= across
        columns = slice(x, x + CLOUD_TILE)
        first = CLOUD_COLUMN_DROP if x else 0
        for y in range(first, CLOUD_PERIOD, CLOUD_TILE):
            down = source[y - 1, columns] - source[y, columns]
            steps[y, columns] += down
            steps[y - 1, columns] -= down
    return steps


def seamless_texture(indices):
    """Remove the lighting discontinuity at every tile join while retaining cloud detail.

    Solve the join discrepancy on a periodic grid, subtract its smooth
    component, and quantize back to the source palette. Unlike strip blending,
    this does not leave a straight blurred band along the tile edges.
    """
    import numpy as np

    if len(indices) != CLOUD_PERIOD * CLOUD_PERIOD or 0 in indices:
        raise ValueError("Unexpected opaque Blackbird cloud texture")
    source = np.array([rgb555(CLOUD_PALETTE[index]) for index in indices], dtype=float).reshape(
        CLOUD_PERIOD, CLOUD_PERIOD, 3
    )
    boundary = _joins(source)
    y, x = np.meshgrid(np.arange(CLOUD_PERIOD), np.arange(CLOUD_PERIOD), indexing="ij")
    laplacian = (
        2 * np.cos(2 * np.pi * x / CLOUD_PERIOD) + 2 * np.cos(2 * np.pi * y / CLOUD_PERIOD) - 4
    )
    laplacian[0, 0] = 1
    smooth = np.fft.fft2(boundary, axes=(0, 1)) / laplacian[:, :, None]
    smooth[0, 0] = 0
    periodic = source - np.fft.ifft2(smooth, axes=(0, 1)).real
    used = np.array(sorted(set(indices)), dtype=np.uint8)
    colors = np.array([rgb555(CLOUD_PALETTE[index]) for index in used])
    distance = ((periodic[:, :, None, :] - colors) ** 2).sum(axis=3)
    return used[distance.argmin(axis=2)].tobytes()


def source_texture(frame, regs, map_entry, pixels):
    """Read the repeated 16x16 tile block from scene 366's BG2 map."""
    screen = regs[8]
    base = (regs[0x0B] >> 4) << 13
    if regs[5] & 0x20:
        raise ValueError("Unexpected Blackbird cloud tile size")
    entries = [[map_entry(frame.vram, screen, x, y) for x in range(16)] for y in range(16)]
    texture = bytearray(CLOUD_PERIOD * CLOUD_PERIOD)
    for y in range(32):
        for x in range(64):
            if map_entry(frame.vram, screen, x, y) != entries[y % 16][x % 16]:
                raise ValueError("Blackbird cloud map is no longer periodic")
    for y, row in enumerate(entries):
        for x, entry in enumerate(row):
            if entry >> 10 & 7 != 4:
                raise ValueError("Changed Blackbird cloud palette binding")
            tile = pixels(frame.vram, base + (entry & 1023) * 32, 4)
            for py in range(8):
                for px in range(8):
                    sx = px ^ (7 if entry & 0x4000 else 0)
                    sy = py ^ (7 if entry & 0x8000 else 0)
                    texture[(y * 8 + py) * CLOUD_PERIOD + x * 8 + px] = tile[sy * 8 + sx]
    if hashlib.sha256(texture).hexdigest() != CLOUD_SOURCE_SHA256:
        raise ValueError("Changed Blackbird cloud source texture")
    return bytes(texture)


def _texture_corners(metatiles, layer, width):
    """Yield (tile x, tile y, chip, flip x, flip y) over one repeat of a layer's grid."""
    period = CLOUD_PERIOD // 16
    for index, value in enumerate(layer):
        if value != layer[index // width % period * width + index % width % period]:
            raise ValueError("Blackbird cloud map is no longer periodic")
    for y in range(period):
        for x in range(period):
            for corner, (chip, _, flip_x, flip_y, _) in enumerate(metatiles[layer[y * width + x]]):
                yield x * 2 + corner % 2, y * 2 + corner // 2, chip, flip_x, flip_y


def _tile_offsets(tile_x, tile_y, flip_x, flip_y):
    """Texture offsets of a tile's 64 pixels, in the chip's unflipped order."""
    return [
        (tile_y * 8 + (y ^ (7 if flip_y else 0))) * CLOUD_PERIOD
        + tile_x * 8
        + (x ^ (7 if flip_x else 0))
        for y in range(8)
        for x in range(8)
    ]


def repair_chips(chips, metatiles, layer, width):
    """Return scene 366's chips with its BG2 cloud tiles replaced by the periodic repair.

    The room's grid and metatiles stay as they are: each cloud chip fills the same
    place in the repaired texture everywhere it appears, which is checked here.
    """
    corners = list(_texture_corners(metatiles, layer, width))
    texture = bytearray(CLOUD_PERIOD * CLOUD_PERIOD)
    for tile_x, tile_y, chip, flip_x, flip_y in corners:
        for offset, color in zip(_tile_offsets(tile_x, tile_y, flip_x, flip_y), chips[chip]):
            texture[offset] = color
    if hashlib.sha256(texture).hexdigest() != CLOUD_SOURCE_SHA256:
        raise ValueError("Changed Blackbird cloud source texture")
    repaired = seamless_texture(bytes(texture))
    replaced = {}
    for tile_x, tile_y, chip, flip_x, flip_y in corners:
        pixels = [repaired[offset] for offset in _tile_offsets(tile_x, tile_y, flip_x, flip_y)]
        if replaced.setdefault(chip, pixels) != pixels:
            raise ValueError("A Blackbird cloud chip needs two different repairs")
    return [replaced.get(index, pixels) for index, pixels in enumerate(chips)]


def tile_pixels(texture, cell, entry):
    """Return a repaired tile in the source entry's unflipped orientation."""
    x = cell % 16 * 8
    y = (cell // 32) % 16 * 8
    return [
        texture[
            (y + (py ^ (7 if entry & 0x8000 else 0))) * CLOUD_PERIOD
            + x
            + (px ^ (7 if entry & 0x4000 else 0))
        ]
        for py in range(8)
        for px in range(8)
    ]
