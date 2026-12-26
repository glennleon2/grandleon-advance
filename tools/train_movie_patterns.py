"""Train the pattern dictionary on the busy pictures of the movies themselves."""

from __future__ import annotations

import argparse
from pathlib import Path

import numpy as np

from encode_movie import PATTERNS, write_pictures
from movie_patterns import LARGE, LUMA_ROWS, PICTURE_ROWS, PIXEL_MAX, SMALL, WIDTH, tiles

BUSY_CHANGE = 18  # mean change of a pixel since the picture before
SAMPLES = 150000
ROUNDS = 12


def nearest(blocks: np.ndarray, centres: np.ndarray) -> np.ndarray:
    norms = (centres**2).sum(1)
    parts = [
        (norms - 2 * blocks[i : i + 8192] @ centres.T).argmin(1)
        for i in range(0, len(blocks), 8192)
    ]
    return np.concatenate(parts)


def train(blocks: np.ndarray, count: int, random: np.random.Generator) -> np.ndarray:
    """`count` patterns for the blocks' shapes, each starting at 0, as bytes."""
    shapes = blocks - blocks.mean(1, keepdims=True)
    shapes = shapes[random.permutation(len(shapes))[:SAMPLES]]
    weight = (shapes**2).sum(1) + 1
    centres = shapes[
        random.choice(len(shapes), count, replace=False, p=weight / weight.sum())
    ].copy()
    for _ in range(ROUNDS):
        owner = nearest(shapes, centres)
        members = np.bincount(owner, minlength=count)
        sums = np.stack(
            [np.bincount(owner, shapes[:, i], count) for i in range(shapes.shape[1])], 1
        )
        centres = (sums / np.maximum(members, 1)[:, None]).astype(np.float32)
        lost = members == 0
        centres[lost] = shapes[random.choice(len(shapes), int(lost.sum()))]
    return np.clip(np.rint(centres - centres.min(1, keepdims=True)), 0, PIXEL_MAX).astype(np.uint8)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "sources", type=Path, nargs="+", help="full-resolution exports of all movies"
    )
    a = parser.parse_args()
    random = np.random.default_rng(1)
    busy = []
    for source in a.sources:
        movie = np.memmap(
            write_pictures(source, PATTERNS.parent / f"{source.name}.ycc"), np.uint8, "r"
        ).reshape(-1, PICTURE_ROWS, WIDTH)
        thin = movie[:, :LUMA_ROWS:4, ::4].astype(np.int16)
        change = np.abs(np.diff(thin, axis=0)).mean((1, 2))
        busy += [movie[number + 1] for number in np.flatnonzero(change > BUSY_CHANGE)[::2]]
    print(len(busy), "busy pictures")
    sets = []
    for size, count in ((4, SMALL), (8, LARGE)):
        for area in (slice(0, LUMA_ROWS), slice(LUMA_ROWS, PICTURE_ROWS)):
            blocks = np.concatenate(
                [tiles(picture[area], size)[random.integers(0, 4) :: 4] for picture in busy]
            )
            sets.append(train(blocks, count, random).tobytes())
    PATTERNS.write_bytes(b"".join(sets))


if __name__ == "__main__":
    main()
