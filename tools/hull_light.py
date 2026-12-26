"""The Blackbird's lit hull: which part of each line takes the subscreen's cloud.

Scene 366 adds BG3's drifting cloud (subscreen) to BG1's hull only; BG2's opaque
sky takes no light. GBA alpha blends two neighbouring layers, so BG3 has to stand
between the hull and the sky, and a window keeps it off the open sky. The hull is
symmetric about one column, so a half width per line describes that window.
"""

from __future__ import annotations

HULL_CENTRE = 264
HULL_TOP = 32
HULL_ROWS = 200


def half_widths(grid, atlases, width):
    """Half the solid run of BG1 pixels around HULL_CENTRE, for each hull line."""

    def solid(x, y):
        tile = grid[(y >> 4) * width + (x >> 4)] * 256 + (y & 15) * 16 + (x & 15)
        return any(atlas[tile] for atlas in atlases)

    halves = []
    for y in range(HULL_TOP, HULL_TOP + HULL_ROWS):
        half = 0
        while (
            half < HULL_CENTRE
            and HULL_CENTRE + half < width * 16
            and solid(HULL_CENTRE - half - 1, y)
            and solid(HULL_CENTRE + half, y)
        ):
            half += 1
        halves.append(half)
    if max(halves) > 255:
        raise ValueError("A hull line is wider than its stored half width")
    return halves


def lit(halves, x, y):
    row = y - HULL_TOP
    return 0 <= row < HULL_ROWS and -halves[row] <= x - HULL_CENTRE < halves[row]
