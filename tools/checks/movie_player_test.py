"""Play the movie cartridge in headless mGBA and check it against the encoder.

Every decoded picture must equal the encoder's reconstruction byte for byte,
and the screen must equal the colour conversion of the picture shown. The sound
leaving the emulator must follow the source without drifting. Timing comes from
the cartridge's own cycle counters.
"""

from __future__ import annotations

import argparse
import ctypes
import json
import os
import struct
from pathlib import Path

import numpy as np

import toolpath  # noqa: F401
from emulator_test import symbol
from encode_movie import colour_table
from gba_oracle import GbaOracle
from snes_oracle import AUDIO_BATCH, write_png

ROOT = Path(__file__).resolve().parents[2]
PICTURE_BYTES = 240 * 216
PICTURE_STRIDE = PICTURE_BYTES + 9 * 15 + 1 + 9 * 2 + 2
PICTURES = 4
CYCLES_PER_PICTURE = 4 * 280896
SOUND_REFILL = 780  # samples of the longest refill, the one before the first VBlank
SOUND_OPENING = 12  # VBlanks in which starting the sound could pop
OPENING_EXCESS = 1000  # full scale is 32,768
SOUND_MATCH = 0.7  # the least correlation of any second with the source
FIELDS = (
    "decoded",
    "shown",
    "clock",
    "late_vblanks",
    "late_pictures",
    "dropped",
    "convert_cycles",
    "sound_cycles",
    "convert_total",
    "finished",
)


FAULTS = ("pictures_wrong", "screens_wrong", "refreshes_torn", "late_pictures", "dropped")


def converted(picture: np.ndarray, colours: np.ndarray) -> np.ndarray:
    """src/movie/movie_convert.s in numpy: 240x134 RGB555."""
    pattern = [[0, 4, 2, 6], [4, 2, 6, 0], [2, 6, 0, 4], [6, 0, 4, 2]]
    dither = np.tile(np.array(pattern, np.uint16), (34, 60))[:134]
    level = picture[:134] + dither >> 3
    chroma = picture[144:211].repeat(2, 0)
    orange, green = chroma[:, :120].repeat(2, 1), chroma[:, 120:].repeat(2, 1)
    odd = np.indices(level.shape).sum(0) & 1
    return colours[orange >> 3, green >> 3, level, odd]


def shown_lines(oracle: GbaOracle) -> np.ndarray:
    """The picture area of the emulator's real video output, as RGB555."""
    width, height, pitch, data = oracle.video
    if oracle.pixel_format == 2:
        pixels = np.frombuffer(data, "<u2").reshape(height, pitch // 2)[12:146, :width]
        return pixels >> 11 | (pixels >> 6 & 31) << 5 | (pixels & 31) << 10
    pixels = np.frombuffer(data, "<u4").reshape(height, pitch // 4)[12:146, :width]
    return (pixels >> 19 & 31 | (pixels >> 11 & 31) << 5 | (pixels >> 3 & 31) << 10).astype(
        np.uint16
    )


def save_picture(path: Path, screen: np.ndarray) -> None:
    full = np.zeros((160, 240, 3), np.uint8)
    for channel in range(3):
        full[12:146, :, channel] = (screen >> 5 * channel & 31) * 255 // 31
    write_png(path, 240, 160, full.tobytes())


def differs(report: dict) -> bool:
    """True when the cartridge did not show and play what the encoder made."""
    sound = report["sound"]
    return (
        any(report[fault] for fault in FAULTS)
        or sound["match_worst"] < SOUND_MATCH
        or sound["opening_excess"] > OPENING_EXCESS
    )


def movie_loaded(oracle: GbaOracle, symbols: Path) -> bool:
    """True while the movie's code, rather than the game's, is in IWRAM."""
    size = 256
    code = symbol(symbols, "movie_decode_picture") & ~1
    stored = symbol(symbols, "_movie_code_src") + code - symbol(symbols, "_movie_code")
    return oracle.read(code, size) == oracle.read(stored, size)


class SoundTap:
    """Collect the left channel of everything the emulator plays."""

    def __init__(self, oracle: GbaOracle) -> None:
        self.parts: list[np.ndarray] = []
        self.callback = AUDIO_BATCH(self.take)
        oracle.lib.retro_set_audio_sample_batch(self.callback)

    def take(self, data: int, count: int) -> int:
        self.parts.append(np.frombuffer(ctypes.string_at(data, count * 4), "<i2")[::2].copy())
        return count

    def compare(self, source: np.ndarray, vblanks: int, started: int) -> dict:
        """Match one-second pieces of the output to the source at 15,768 Hz. The movie
        took the console over in VBlank `started`; what came before is the menu's."""
        heard = np.concatenate(self.parts).astype(float)
        per_vblank = len(heard) / vblanks
        at = np.arange(int(vblanks * 264)) * per_vblank / 264
        smooth = np.convolve(
            heard, np.ones(round(per_vblank / 264)) / round(per_vblank / 264), "same"
        )
        heard = np.interp(at, np.arange(len(smooth)), smooth)
        second, reach = 15768, 16000
        pieces = [
            (start, source[start : start + second].astype(float))
            for start in range(0, len(source) - second, second)
        ]
        pieces = [(start, piece) for start, piece in pieces if piece.std() >= 100]
        lags = []
        for start, piece in pieces:
            around = heard[start : start + second + reach]
            size = 1 << 16
            spectrum = np.fft.rfft(around, size) * np.conj(np.fft.rfft(piece - piece.mean(), size))
            lags.append(int(np.fft.irfft(spectrum, size)[: max(1, len(around) - second)].argmax()))
        # One lag must serve the whole movie: a drift would ruin the later matches.
        lag = int(np.median(lags))
        matches = [
            max(
                float(np.corrcoef(piece, heard[at : at + second])[0, 1])
                for at in range(start + lag - 2, start + lag + 3)
            )
            for start, piece in pieces
        ]
        # From the menu's last VBlank on, nothing louder than the movie may come before or
        # at its opening.
        opening = SOUND_OPENING * 264
        pop = (
            np.abs(heard[max(started - 1, 0) * 264 : lag + opening]).max()
            - np.abs(source[: opening + 264].astype(float)).max()
        )
        return dict(
            seconds=len(pieces),
            opening_excess=round(float(pop)),
            lag_samples=lag,
            match_mean=round(float(np.mean(matches)), 3),
            match_worst=round(min(matches), 3),
        )


def check_playback(
    oracle: GbaOracle,
    symbols: Path,
    movie: str,
    captures: tuple[int, ...] = (),
    in_game: bool = False,
) -> dict:
    """Follow a movie that is about to start until it ends. `in_game`: a menu
    starts it on the key already held, and its memory is the game's before and after."""
    base = ROOT / "build/movie"
    expected = np.fromfile(base / f"{movie}.rec", np.uint8).reshape(-1, 216, 240)
    pictures = len(expected)
    colours = np.frombuffer(colour_table(), "<u2").reshape(32, 32, 32, 2)
    status_at, pictures_at = symbol(symbols, "g_movie_status"), symbol(symbols, "g_movie_pictures")
    checked = wrong = screens = wrong_screens = torn = torn_lines = vblanks = 0
    # Skip the tail in which a picture's conversion may still be running.
    settled_for = previous_shown = 0
    status, started = None, 0
    tap = SoundTap(oracle)
    while vblanks < pictures * 8 + 240:
        oracle._run_one()
        vblanks += 1
        if in_game:
            if not movie_loaded(oracle, symbols):
                if status is None:
                    continue
                break
            if status is None:
                started = vblanks - 1
            oracle.keys = 0
        status = dict(zip(FIELDS, struct.unpack("<10I", oracle.read(status_at, 40))))
        while checked < status["decoded"]:
            assert status["decoded"] - checked < PICTURES, (
                "a picture was overwritten before its check"
            )
            slot = np.frombuffer(
                oracle.read(pictures_at + checked % PICTURES * PICTURE_STRIDE, PICTURE_BYTES),
                np.uint8,
            )
            wrong += not np.array_equal(slot.reshape(216, 240), expected[checked])
            checked += 1
        settled_for = settled_for + 1 if status["shown"] == previous_shown else 0
        previous_shown = status["shown"]
        if status["shown"] and not status["finished"]:
            # A refresh may show the last picture or the one being converted, never both.
            video, n = shown_lines(oracle), status["shown"] - 1
            options = [
                converted(expected[k], colours) & 0x7FFF
                for k in range(max(0, n - 1), min(pictures, n + 2))
            ]
            lines = min(int((video != o).any(1).sum()) for o in options) if n else 0
            torn += lines > 0
            torn_lines = max(torn_lines, lines)
            if lines and os.environ.get("MOVIE_TEARS"):
                best = min(options, key=lambda o: (video != o).any(1).sum())
                rows = np.flatnonzero((video != best).any(1))
                print("torn", n, status["clock"], len(rows), rows[0], rows[-1])
        if settled_for == 1 and status["shown"]:
            screen = np.frombuffer(oracle.read(0x06000000 + 12 * 480, 134 * 480), "<u2").reshape(
                134, 240
            )
            screens += 1
            rows = np.argwhere(
                (screen != converted(expected[status["shown"] - 1], colours)).any(1)
            ).ravel()
            wrong_screens += len(rows) > 0
            if len(rows):
                print("wrong screen", status, rows[0], rows[-1])
        if status["shown"] - 1 in captures and settled_for == 1:
            save_picture(base / f"{movie}-{status['shown'] - 1:04d}.png", screen)
        cost = np.frombuffer(
            oracle.read(symbol(symbols, "g_movie_decode_cycles"), 4 * pictures), "<u4"
        )
        if status["finished"]:
            break
    else:
        raise TimeoutError(f"The movie did not finish: {status}")
    assert status["shown"] == pictures, f"the movie stopped early: {status}"
    order = np.sort(cost)
    result = dict(
        movie=movie,
        pictures=pictures,
        vblanks=vblanks,
        pictures_checked=checked,
        pictures_wrong=int(wrong),
        screens_checked=screens,
        screens_wrong=int(wrong_screens),
        refreshes_torn=int(torn),
        torn_lines=torn_lines,
        sound=tap.compare(np.fromfile(base / f"{movie}.s16", "<i2"), vblanks, started),
        decode_cycles=dict(
            mean=int(cost.mean()),
            median=int(order[pictures // 2]),
            p95=int(order[int(pictures * 0.95)]),
            maximum=int(order[-1]),
            slowest=int(cost.argmax()),
        ),
        mean_load=round(
            float(
                (
                    (int(cost.sum()) + status["convert_total"]) / pictures
                    + 4 * status["sound_cycles"] * 264 / SOUND_REFILL
                )
                / CYCLES_PER_PICTURE
            ),
            3,
        ),
        **{k: status[k] for k in FIELDS[3:9]},
    )
    return result


def run(movie: str, captures: list[int]) -> dict:
    base = ROOT / "build/movie"
    symbols = base / f"{movie}-player.sym"
    # Anything here would share an address with a movie's own memory (gba.ld).
    assert symbol(symbols, "_sbss") == symbol(symbols, "_ebss"), (
        "the player keeps data outside MOVIE_RAM"
    )
    with GbaOracle(
        rom=base / f"{movie}-player.gba", directory=ROOT / "build/oracle/movie" / movie
    ) as oracle:
        result = check_playback(oracle, symbols, movie, tuple(captures))
    (base / f"{movie}-playback.json").write_text(json.dumps(result, indent=2) + "\n")
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--movie", default="m1_ds")
    parser.add_argument("--capture", type=int, action="append", default=[])
    a = parser.parse_args()
    report = run(a.movie, a.capture)
    print(json.dumps(report, indent=2))
    if differs(report):
        raise SystemExit("The cartridge differs from the encoder.")
