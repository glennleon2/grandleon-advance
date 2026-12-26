"""The movies' pattern dictionary, and matching pictures against it.

Pictures that change all at once have no time for transform coding. Their
blocks can instead be copied from a dictionary of brightness patterns in the
cartridge and raised by a base value. tools/train_movie_patterns.py writes the
dictionary. It holds four sets: 2,048 luma and 2,048 chroma patterns of 4x4
pixels, then 512 of each of 8x8 pixels.

A 4x4 code is base / 8 << 11 | pattern, an 8x8 code is base / 2 << 9 | pattern.
"""

from __future__ import annotations

import os
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np

WIDTH, LUMA_ROWS, PICTURE_ROWS = 240, 144, 216
PIXEL_MAX = 247
SMALL, LARGE = 2048, 512
SMALL_STEP, LARGE_STEP = 8, 2
CHUNK = 16  # pictures to a worker process
WORKERS = 8
BLOCKS_AT_ONCE = 128  # keeps the matcher's tables in the processor's cache


def tiles(plane: np.ndarray, size: int) -> np.ndarray:
    """All size x size blocks of a picture plane in raster order, one a row."""
    rows, columns = plane.shape
    split = plane.reshape(rows // size, size, columns // size, size)
    return split.swapaxes(1, 2).reshape(-1, size * size).astype(np.float32)


class Matcher:
    """Finds the best pattern and base for every block of a plane."""

    def __init__(self, patterns: np.ndarray, step: int, shift: int) -> None:
        self.size = int(round(patterns.shape[1] ** 0.5))
        self.patterns = patterns.astype(np.float32)
        self.means = self.patterns.mean(1)
        self.shapes = self.patterns - self.means[:, None]
        self.norms = (self.shapes**2).sum(1)
        self.limits = np.floor((PIXEL_MAX - self.patterns.max(1)) / step)
        self.step, self.shift = step, shift

    def codes(self, plane: np.ndarray) -> np.ndarray:
        blocks = tiles(plane, self.size)
        parts = [
            self.best(blocks[i : i + BLOCKS_AT_ONCE]) for i in range(0, len(blocks), BLOCKS_AT_ONCE)
        ]
        return np.concatenate(parts).reshape(plane.shape[0] // self.size, -1)

    def best(self, blocks: np.ndarray) -> np.ndarray:
        wanted = (blocks.mean(1, keepdims=True) - self.means) / self.step
        base = np.clip(np.rint(wanted), 0, self.limits)
        error = (
            self.norms
            - 2 * blocks @ self.shapes.T
            + blocks.shape[1] * ((wanted - base) * self.step) ** 2
        )
        best = error.argmin(1)
        return base[np.arange(len(best)), best].astype(np.uint16) << self.shift | best.astype(
            np.uint16
        )


class Dictionary:
    def __init__(self, path: Path) -> None:
        data = np.fromfile(path, np.uint8)
        small, large = np.split(data, [2 * SMALL * 16])
        self.small = [Matcher(half.reshape(-1, 16), SMALL_STEP, 11) for half in np.split(small, 2)]
        self.large = [Matcher(half.reshape(-1, 64), LARGE_STEP, 9) for half in np.split(large, 2)]

    def match(self, picture: np.ndarray) -> bytes:
        """The codes of each 16x16 block: 6 for its 8x8 blocks, then 24 for their quarters."""
        luma, chroma = picture[:LUMA_ROWS], picture[LUMA_ROWS:]
        rows, columns = LUMA_ROWS // 16, WIDTH // 16
        found = np.empty((rows, columns, 30), np.uint16)
        for first, matchers, edge in ((0, self.large, 1), (6, self.small, 2)):
            # `edge` codes lie along one side of an 8x8 block.
            bright, colour = matchers[0].codes(luma), matchers[1].codes(chroma)
            for block in range(6):
                for part in range(edge * edge):
                    y, x = part // edge, part % edge
                    if block < 4:
                        picked = bright[
                            (block >> 1) * edge + y :: 2 * edge, (block & 1) * edge + x :: 2 * edge
                        ]
                    else:
                        side = colour[:, (block - 4) * 15 * edge :][:, : 15 * edge]
                        picked = side[y::edge, x::edge]
                    found[..., first + block * edge * edge + part] = picked
        return found.astype("<u2").tobytes()


def match_chunk(job: tuple[Path, Path, int]) -> bytes:
    pictures, patterns, first = job
    dictionary = Dictionary(patterns)
    movie = np.memmap(pictures, np.uint8, "r").reshape(-1, PICTURE_ROWS, WIDTH)
    return b"".join(dictionary.match(picture) for picture in movie[first : first + CHUNK])


def match_movie(pictures: Path, patterns: Path, out: Path) -> None:
    """Write the best codes of every picture, for tools/MovieEncode.cs."""
    count = pictures.stat().st_size // (WIDTH * PICTURE_ROWS)
    jobs = [(pictures, patterns, first) for first in range(0, count, CHUNK)]
    partial = out.with_suffix(".pat.part")
    # Read by each worker as it loads numpy: the workers are the parallelism.
    os.environ["OPENBLAS_NUM_THREADS"] = "1"
    with ProcessPoolExecutor(WORKERS) as pool, partial.open("wb") as target:
        for codes in pool.map(match_chunk, jobs):
            target.write(codes)
    partial.replace(out)
