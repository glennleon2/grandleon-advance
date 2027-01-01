"""Prepare the Theater's ten movies and link them into the game.

A movie is encoded again only when something it is made from has changed.
Encoding decodes the DS movie at full resolution first; those large frames are
removed once the movie is written.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from threading import Lock

import cv2
import numpy as np

import host
import movie_caption
import movie_decoder
from encode_movie import COLOURS, PATTERNS, build_encoder, colour_table, encode, packed_offsets

ROOT = Path(__file__).resolve().parents[1]
MOVIES = ROOT / "build/movie"
SOURCES = MOVIES / "src"
DS_MOVIES = ROOT / "build/generated/nds/nitrofs/movie"
# By DS movie number: the table at 0219B5B4 in overlay 17.
NAMES = (
    "op_ds",
    "enosp1_ds",
    "enosp2_ds",
    "m1_ds",
    "m2_ds",
    "m3_ds",
    "m4_ds",
    "m5_ds",
    "m6_ds",
    "m7_ds",
)
SETTINGS = dict(step=18, coarse_step=27, rate_weight=0.15, passes=2, work_weight=0.3)
# The pictures that lose the most detail get more bytes, by a lower rate weight, until no
# stretch falls far below the rest; docs/movie-playback.md has the measurements. In op_ds
# Magus on the cliff and the rain over the prison bridge are dark and in motion. While the
# camera climbs to his face there is no time to decode it all, so the face leads. The
# closing logo stands still on white, where any error left in the white would show.
HARD_SCENES = {
    "op_ds": (
        "225-234:0.15 250-254:0.12 275-279:0.15 295-304:0.05 305-324:0.07 340-349:0.15 "
        "580-584:0.22 605-659:0.15 660-684:0.07 685-704:0.05 875-909:0.09 1040-1049:0.15 "
        "1435-1439:0.22 1455-1474:0.15 1475-1484:0.12 1485-1499:0.22 1556-1607:0.05 "
        "1608-1632:0.05:80-0-160-96:6 1633-1640:0.05 1745-1769:0.09 1770-1779:0.07 "
        "1795-1819:0.05 1864-2011:0.05 2050-2059:0.15 2262-2344:0.01"
    ),
    "enosp1_ds": (
        "200-259:0.05 395-429:0.09 485-499:0.09 500-509:0.07 560-584:0.07 760-764:0.12 "
        "1165-1169:0.12 1340-1354:0.09 1355-1364:0.07 1395-1424:0.09 1470-1474:0.05 "
        "1475-1489:0.07 1490-1499:0.05 1500-1514:0.07 1515-1519:0.05 1520-1534:0.07 "
        "1535-1574:0.05 1575-1594:0.09 1645-1659:0.09 1660-1709:0.05 1770-1794:0.09 "
        "2040-2059:0.09 2060-2074:0.12 2155-2184:0.12"
    ),
    "m1_ds": "150-159:0.09 220-249:0.09",
    "m2_ds": "70-99:0.09 180-204:0.09 230-244:0.12",
    "m3_ds": (
        "145-154:0.09 275-289:0.07 290-329:0.05 380-384:0.12 430-434:0.09 535-539:0.12 "
        "615-619:0.12 675-679:0.09 695-699:0.12 935-939:0.12"
    ),
    "m5_ds": "300-314:0.12 315-324:0.09",
    "m7_ds": "45-49:0.12 145-169:0.12 170-189:0.09 240-249:0.12 555-559:0.12",
}
# One fine step for easy and busy pictures alike; the higher weight pays for it.
FINE = dict(step=14, coarse_step=14, rate_weight=0.32)
MOVIE_SETTINGS = {
    name: FINE | dict(scenes=tuple(scenes.split())) for name, scenes in HARD_SCENES.items()
}
MOVIES_AT_ONCE = 6
DECODER_LOCK = Lock()
ENCODER_FILES = (
    ROOT / "tools/MovieEncode.cs",
    ROOT / "tools/encode_movie.py",
    ROOT / "tools/movie_patterns.py",
    COLOURS,
    PATTERNS,
)


def settings(name: str) -> dict:
    return SETTINGS | MOVIE_SETTINGS.get(name, {})


def digest(path: Path) -> str:
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def decode_source(name: str) -> bool:
    """Decode a DS movie's frames and sound; False when they were there already."""
    if (SOURCES / name).exists():
        return False
    with DECODER_LOCK:
        decoder, _ = movie_decoder.build_decoder()
    SOURCES.mkdir(parents=True, exist_ok=True)
    partial = SOURCES / f"{name}.part"
    shutil.rmtree(partial, ignore_errors=True)
    subprocess.run(
        [*host.csharp_command(decoder), str(DS_MOVIES / f"{name}.mods"), str(partial)], check=True
    )
    if name == movie_caption.MOVIE:
        movie_caption.patch(partial)
    partial.rename(SOURCES / name)
    return True


def train_patterns() -> None:
    """The dictionary is trained on all ten movies, so they are all decoded for it."""
    if PATTERNS.exists():
        return
    for name in NAMES:
        decode_source(name)
    subprocess.run(
        [
            sys.executable,
            str(ROOT / "tools/train_movie_patterns.py"),
            *(str(SOURCES / name) for name in NAMES),
        ],
        check=True,
    )


def prepare(name: str) -> Path:
    """The up-to-date encoded movie."""
    movie, stamp = MOVIES / f"{name}.ctm", MOVIES / f"{name}.stamp.json"
    made_from = dict(
        settings=json.loads(json.dumps(settings(name))),
        source=digest(DS_MOVIES / f"{name}.mods"),
        encoder={path.name: digest(path) for path in ENCODER_FILES},
    )
    if name == movie_caption.MOVIE:
        made_from["caption"] = {
            path.name: digest(path) for path in (Path(movie_caption.__file__), movie_caption.WORDS)
        }
    if movie.exists() and stamp.exists():
        known = json.loads(stamp.read_text())
        if known["made_from"] == made_from and known["movie"] == digest(movie):
            return movie
    decoded_here = decode_source(name)
    print(f"Encoding {name}", flush=True)
    encode(SOURCES / name, movie, keep=True, **settings(name))
    stamp.write_text(json.dumps(dict(made_from=made_from, movie=digest(movie)), indent=2) + "\n")
    if decoded_here:
        shutil.rmtree(SOURCES / name)
    movie.with_suffix(".ycc").unlink(missing_ok=True)
    return movie


def prepare_all(names: tuple[str, ...]) -> list[Path]:
    """Every movie up to date, a few encoded side by side. The longest start first."""
    build_encoder()
    first = sorted(names, key=lambda name: -(DS_MOVIES / f"{name}.mods").stat().st_size)
    with ThreadPoolExecutor(MOVIES_AT_ONCE) as pool:
        ready = dict(zip(first, pool.map(prepare, first)))
    return [ready[name] for name in names]


def included(symbol: str, path: Path) -> list[str]:
    return [".align 2", f".global {symbol}", f"{symbol}:", f'.incbin "{path.resolve().as_posix()}"']


def sword_caption() -> bytes:
    """The original ink and the footprint of both words at the movie player's scale."""
    old, new = movie_caption.read_words()

    def scaled(mask):
        frame = np.zeros((192, 256), np.float32)
        frame[movie_caption.BOX] = mask
        return cv2.resize(frame[23:167], (240, 135), interpolation=cv2.INTER_AREA)[44:60, 146:216]

    ink = np.rint(29 * scaled(old)).astype(np.uint8)
    # Zero skips the pixel. One is the dark outline, including old lettering outside the new ink.
    pixels = np.where(scaled(np.maximum(old, new)) > 0.02, ink + 1, 0)
    stretch = (movie_caption.word_right(new) - movie_caption.WORD_LEFT) / (
        movie_caption.word_right(old) - movie_caption.WORD_LEFT
    )
    edges = []
    for right in movie_caption.TYPED.values():
        extended = movie_caption.WORD_LEFT + (right - movie_caption.WORD_LEFT) * stretch
        edges.extend((round(right * 15 / 16) - 146, round(max(right, extended) * 15 / 16) - 146))
    return bytes(edges) + pixels.tobytes()


def write_assembly(out: Path, movies: list[Path], single: bool) -> None:
    """Assembler source with the movies and the tables they share."""
    colours = MOVIES / "colours.bin"
    colours.write_bytes(colour_table())
    offsets = MOVIES / "offsets.bin"
    offsets.write_bytes(packed_offsets())
    lines = ['.section .rodata.movie, "a", %progbits']
    if single:
        lines += included("ct_movie_file", movies[0])
    else:
        caption = MOVIES / "sword-caption.bin"
        caption.write_bytes(sword_caption())
        lines += included("ct_sword_caption", caption)
        for number, movie in enumerate(movies):
            lines += included(f"ct_theater_movie_{number}", movie)
        lines += [".align 2", ".global ct_theater_movies", "ct_theater_movies:"]
        lines += [f".word ct_theater_movie_{number}" for number in range(len(movies))]
    lines += included("ct_movie_colours", colours) + included("ct_movie_patterns", PATTERNS)
    # Added to every pixel, so it is copied to IWRAM with the player's code.
    lines += ['.section .movie_fast.offsets, "a", %progbits'] + included(
        "ct_movie_offsets", offsets
    )
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text("\n".join(lines) + "\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True, help="assembler source to write")
    parser.add_argument("--movie", choices=NAMES, help="only this movie, for the standalone player")
    a = parser.parse_args()
    train_patterns()
    write_assembly(a.out, prepare_all((a.movie,) if a.movie else NAMES), bool(a.movie))
