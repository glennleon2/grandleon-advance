"""Convert a decoded DS movie into the native GBA movie format.

Needs a full-resolution export from tools/checks/nds_movies.py. The picture is the 256x144 area inside the DS letterbox, scaled to
240x135. Sound becomes 15,768 Hz mono, 264 samples per GBA VBlank, and each
picture lasts exactly four VBlanks, so sound and pictures share one clock.
"""

from __future__ import annotations

import argparse
import json
import subprocess
import threading
import wave
from pathlib import Path

import numpy as np
from PIL import Image

import host
from movie_patterns import match_movie

ROOT = Path(__file__).resolve().parents[1]
PATTERNS = ROOT / "build/movie/patterns.bin"  # written by tools/movie_patterns.py
ENCODER = ROOT / "build/tools/MovieEncode.exe"
SOURCE_WIDTH, SOURCE_HEIGHT = 256, 192
PICTURE_TOP, PICTURE_ROWS = 23, 144
WIDTH, HEIGHT, CODED_ROWS = 240, 135, 144
SAMPLES_PER_FRAME = 4 * 264
LUMA_SCALE = 247 / 255
COLOURS = ROOT / "data/movie-colours.json"  # written by tools/checks/movie_colours.py
CHROMA_STEP = 8  # stored values to one colour table step
OFFSET_DITHER = (0.75, 0.25)  # of pixels whose x + y is even, and odd
OFFSET_BIAS = 0.125  # what the dither and the scale of luma leave out
UNUSED_BIT = 0x8000  # the bit of a mode 3 pixel that shows nothing


# Matching keeps every processor busy by itself, so movies encoded side by side take turns.
MATCHING = threading.Lock()


def build_encoder() -> None:
    source = ROOT / "tools/MovieEncode.cs"
    if not ENCODER.exists() or ENCODER.stat().st_mtime < source.stat().st_mtime:
        host.compile_csharp(ENCODER, "-r:System.Core.dll", source)


def scaled_planes(rgb: np.ndarray) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """The movie area at the coded size: luma, and Co and Cg at half resolution."""
    crop = Image.fromarray(rgb[PICTURE_TOP : PICTURE_TOP + PICTURE_ROWS])
    small = np.asarray(crop.resize((WIDTH, HEIGHT), Image.Resampling.LANCZOS), dtype=np.float32)
    small = np.concatenate([small, np.repeat(small[-1:], CODED_ROWS - HEIGHT, 0)])
    red, green, blue = small[..., 0], small[..., 1], small[..., 2]

    def halved(plane: np.ndarray) -> np.ndarray:
        return plane.reshape(CODED_ROWS // 2, 2, WIDTH // 2, 2).mean((1, 3))

    return (
        (red + 2 * green + blue) / 4,
        halved((red - blue) / 2),
        halved((2 * green - red - blue) / 4),
    )


def picture(rgb: np.ndarray, scales: dict) -> bytes:
    """One coded picture: 144 luma rows, then 72 rows of Co beside Cg."""
    luma, orange, green = scaled_planes(rgb)
    chroma = [
        np.interp(
            plane, scales[name]["limits"], np.arange(len(scales[name]["limits"])) * CHROMA_STEP
        )
        - 0.5
        for name, plane in (("co", orange), ("cg", green))
    ]
    planes = np.concatenate([luma * LUMA_SCALE, np.concatenate(chroma, 1)])
    return np.clip(np.rint(planes), 0, 247).astype(np.uint8).tobytes()


def sound(path: Path, frames: int) -> bytes:
    """Mono PCM resampled so that one picture is exactly 1,056 samples."""
    with wave.open(str(path)) as source:
        pcm = (
            np.frombuffer(source.readframes(source.getnframes()), "<i2")
            .reshape(-1, source.getnchannels())
            .mean(1)
        )
        rate = source.getframerate()
    wanted = frames * SAMPLES_PER_FRAME
    length = round(frames / 15 * rate)
    pcm = np.pad(pcm, (0, max(0, length - len(pcm))))[:length]
    spectrum = np.fft.rfft(pcm)[: wanted // 2 + 1]
    out = (
        np.fft.irfft(np.pad(spectrum, (0, wanted // 2 + 1 - len(spectrum))), wanted)
        * wanted
        / length
    )
    return np.clip(np.rint(out), -32768, 32767).astype("<i2").tobytes()


def colour_offsets() -> np.ndarray:
    """What each colour adds to a pixel's level: [Co >> 3][Cg >> 3][parity][red, green, blue].

    A level is (luma + dither) >> 3. The offsets are rounded up for one half of the
    pixels and down for the other, a checkerboard of `parity`, so that a colour
    between two offsets shows as their mean.
    """
    scales = json.loads(COLOURS.read_text())
    orange, green = (
        np.array(scales[name]["means"] + scales[name]["means"][-1:]) for name in ("co", "cg")
    )
    orange, green = orange[:, None], green[None, :]
    exact = np.stack(np.broadcast_arrays(orange - green, green, -orange - green), -1) * 31 / 255
    return np.floor(exact[:, :, None] + OFFSET_BIAS + np.array(OFFSET_DITHER)[:, None]).astype(int)


def colour_table() -> bytes:
    """Clamped colours for movie_convert: [Co >> 3][Cg >> 3][level][parity]."""
    levels = colour_offsets()[:, :, None] + np.arange(32)[:, None, None]
    red, green, blue = np.moveaxis(np.clip(levels, 0, 31), -1, 0)
    return (UNUSED_BIT | red | green << 5 | blue << 10).astype("<u2").tobytes()


def packed_offsets() -> bytes:
    """The offsets as movie_convert adds them: the even pixel's in the low half of a word."""
    offsets = colour_offsets()
    # The unused top bit keeps a half with negative offsets from borrowing from the other.
    halves = UNUSED_BIT + offsets[..., 0] + (offsets[..., 1] << 5) + (offsets[..., 2] << 10)
    return (halves[:, :, 0] | halves[:, :, 1] << 16).astype("<u4").tobytes()


def colour_limits() -> bytes:
    """The lowest and highest level each colour can add without clamping, by parity."""
    offsets = colour_offsets()
    lowest = np.clip(-offsets.min(-1), 0, 32)
    highest = np.clip(31 - offsets.max(-1), 0, 31)
    return np.stack([lowest, highest], -1).astype(np.uint8).tobytes()


def write_pictures(source: Path, pictures: Path) -> Path:
    """Convert a movie's frames to `pictures`, unless that is up to date."""
    if not pictures.exists() or pictures.stat().st_mtime < max(
        Path(__file__).stat().st_mtime, COLOURS.stat().st_mtime
    ):
        frames = np.memmap(source / "frames.rgb", np.uint8, "r").reshape(
            -1, SOURCE_HEIGHT, SOURCE_WIDTH, 3
        )
        scales = json.loads(COLOURS.read_text())
        partial = pictures.with_suffix(".part")
        with partial.open("wb") as target:
            for frame in frames:
                target.write(picture(frame, scales))
        partial.replace(pictures)
    return pictures


def encode(
    source: Path,
    out: Path,
    step: int,
    coarse_step: int,
    rate_weight: float,
    passes: int,
    work_weight: float,
    keep: bool,
    scenes: tuple[str, ...] = (),
) -> dict:
    """Encode a decoded movie. `scenes` are picture ranges with settings of their own, written
    "first-last:rate weight" and optionally ":left-top-right-bottom:gain" for an area to favour."""
    out.parent.mkdir(parents=True, exist_ok=True)
    pictures, samples, codes, limits = (
        out.with_suffix(suffix) for suffix in (".ycc", ".s16", ".pat", ".limits")
    )
    write_pictures(source, pictures)
    if not codes.exists() or codes.stat().st_mtime < max(
        pictures.stat().st_mtime, PATTERNS.stat().st_mtime
    ):
        with MATCHING:
            match_movie(pictures, PATTERNS, codes)
    frames = pictures.stat().st_size // (WIDTH * CODED_ROWS * 3 // 2)
    samples.write_bytes(sound(source / "audio.wav", frames))
    limits.write_bytes(colour_limits())
    command = [
        *host.csharp_command(ENCODER),
        str(pictures),
        str(samples),
        str(PATTERNS),
        str(codes),
        str(limits),
        str(out),
        f"{step},{coarse_step}",
        ",".join((str(rate_weight), *scenes)),
        str(passes),
        str(work_weight),
    ]
    if keep:
        command.append(str(out.with_suffix(".rec")))
    result = json.loads(subprocess.check_output(command, text=True))
    result.update(
        movie=source.name, step=step, coarse_step=coarse_step, file_bytes=out.stat().st_size
    )
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--step", type=int, default=18)
    parser.add_argument(
        "--coarse-step",
        type=int,
        default=27,
        help="step of pictures that must be cut to fit the decoder",
    )
    parser.add_argument("--rate-weight", type=float, default=0.15)
    parser.add_argument("--passes", type=int, default=2)
    parser.add_argument(
        "--work-weight",
        type=float,
        default=0.3,
        help="distortion charged per thousand decoder cycles, in squared steps",
    )
    parser.add_argument("--keep-reconstruction", action="store_true")
    a = parser.parse_args()
    build_encoder()
    print(
        json.dumps(
            encode(
                a.source,
                a.out,
                a.step,
                a.coarse_step,
                a.rate_weight,
                a.passes,
                a.work_weight,
                a.keep_reconstruction,
            )
        )
    )
