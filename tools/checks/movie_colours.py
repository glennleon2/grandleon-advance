"""Fit the movies' colour scale to the colours they use.

The player's colour table has 32 steps each for Co and Cg. Even steps waste
most of them on colours no movie shows, so stored chroma follows a curve whose
slope is the cube root of the colour density, the least-error spacing for a
fixed number of steps. This writes data/movie-colours.json: for each axis the
curve, as the chroma at evenly spaced stored values, and each step's mean.
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path

import numpy as np

import toolpath  # noqa: F401
from encode_movie import SOURCE_HEIGHT, SOURCE_WIDTH, scaled_planes

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "data/movie-colours.json"
STEPS = 31  # the curve spans; stored chroma stops at 248, where step 31 begins
PICTURES = 40  # sampled from each movie
EVEN_SHARE = 0.05  # of the steps, spread evenly so that no colour is out of reach


def fit(values: np.ndarray) -> dict:
    edges = np.arange(-128, 129)
    density = np.histogram(values, edges)[0].astype(float)
    density = np.convolve(density, np.ones(5) / 5, "same")
    slope = np.cbrt(density / density.sum())
    slope = (1 - EVEN_SHARE) * slope / slope.sum() + EVEN_SHARE / len(slope)
    curve = np.concatenate([[0], np.cumsum(slope)]) * STEPS
    limits = np.interp(np.arange(STEPS + 1), curve, edges)
    means = []
    for low, high in zip(limits, limits[1:]):
        inside = values[(values >= low) & (values < high)]
        means.append(float(inside.mean()) if len(inside) else (low + high) / 2)
    return dict(limits=[round(float(v), 3) for v in limits], means=[round(v, 3) for v in means])


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("sources", type=Path, nargs="+", help="full-resolution movie exports")
    a = parser.parse_args()
    orange, green = [], []
    for source in a.sources:
        frames = np.memmap(source / "frames.rgb", np.uint8, "r").reshape(
            -1, SOURCE_HEIGHT, SOURCE_WIDTH, 3
        )
        for number in np.linspace(0, len(frames) - 1, PICTURES).astype(int):
            _, co, cg = scaled_planes(frames[number])
            orange.append(co.ravel())
            green.append(cg.ravel())
    OUT.write_text(
        json.dumps(dict(co=fit(np.concatenate(orange)), cg=fit(np.concatenate(green)))) + "\n"
    )


if __name__ == "__main__":
    main()
