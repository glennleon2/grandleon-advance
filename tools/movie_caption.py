"""Change the sword's name in the second ending movie's caption to the Grandleon.

The DS movie enosp2_ds ends a caption with "the Masamune.", typed over a still
shot from picture 326 and faded out by picture 382. The word is lifted off by
restoring the picture behind it, and "Grandleon." is set in the same face with
the same dark edge, typing and fade.

The two words' coverage masks are kept in data/movie-caption-words.png, so a
build needs no font. `--draw-words` draws them again from Palatino Bold, at the
size, position and softness that fit the movie's own lettering.
"""

from __future__ import annotations

import argparse
from pathlib import Path

import cv2
import numpy as np
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
WORDS = ROOT / "data/movie-caption-words.png"  # the old word above the new one
MOVIE = "enosp2_ds"
WIDTH, HEIGHT = 256, 192

LEFT, RIGHT, TOP, BOTTOM = 150, 246, 68, 92  # the word's area in the DS picture
BOX = np.s_[TOP:BOTTOM, LEFT:RIGHT]
WORD_LEFT = 157.8
BASELINE = 83.15
FONT_SIZE, SOFTNESS, TRACKING = 13.0, 0.377, -0.112
INK = np.array([242, 246, 242], np.float32)
INK_GAIN = 1.0

BEFORE_WORD = (324, 325)  # the shot has stopped and the word is not typed yet
AFTER_SWORD = (366, 367)  # the sword is gone and the fade has not begun
FADE_REFERENCE = 367
FADE_END = 382
# Right edge of the typed part of the old word, by picture.
TYPED = {
    326: 160.0,
    327: 174.5,
    328: 174.5,
    329: 183.5,
    330: 199.0,
    331: 199.0,
    332: 207.0,
    333: 222.5,
    334: 222.5,
}
# How the hilt has moved since BEFORE_WORD: x, y, and degrees about HILT.
HILT = (185, 80)
HILT_MOVES = {
    348: (-4, 0, 1),
    349: (-4, 0, 1),
    350: (-5, 0, 1),
    351: (-3, 0, 2),
    352: (-3, 0, 2),
    353: (-1, 0, 1),
    354: (-1, 1, 2),
    355: (-1, 1, 2),
    356: (-1, 1, 2),
}
# The blade behind the word: its edges at row BLADE_ROW, its slant in pixels a
# row, and the clear rows above and below that its stripes are drawn between.
BLADE_ROW = 78
BLADES = {
    357: (159.5, 187, -0.15, None, 85),
    358: (159.5, 187, -0.15, None, 85),
    359: (156.5, 183, -0.14, None, 85),
    360: (169, 197, -0.25, 72, 85),
    361: (169, 197, -0.25, 72, 85),
    362: (174, 202, -0.32, 72, 85),
    363: (177.5, 206, -0.2, 72, 85),
    364: (177.5, 206, -0.2, 72, 85),
    365: (140, 182, -0.55, 72, 85),
}


def draw_word(text: str) -> np.ndarray:
    """The word's coverage of each pixel of the area, 0 to 1."""
    fine, em = 6, 64
    font = ImageFont.truetype("C:/Windows/Fonts/palab.ttf", em)
    scale = FONT_SIZE / em
    line = Image.new("L", (900, 110))
    pen, x = ImageDraw.Draw(line), 10.0
    for index, letter in enumerate(text):
        pen.text((x, 80), letter, font=font, fill=255, anchor="ls")
        following = font.getlength(text[index + 1]) if index + 1 < len(text) else 0
        x += font.getlength(text[index : index + 2]) - following + TRACKING / scale
    place = np.float32(
        [
            [scale * fine, 0, (WORD_LEFT - LEFT - 10 * scale) * fine],
            [0, scale * fine, (BASELINE - TOP - 80 * scale) * fine],
        ]
    )
    rows, columns = BOTTOM - TOP, RIGHT - LEFT
    large = cv2.warpAffine(
        np.asarray(line, np.float32) / 255,
        place,
        (columns * fine, rows * fine),
        flags=cv2.INTER_AREA,
    )
    large = cv2.GaussianBlur(large, (0, 0), SOFTNESS * fine)
    return large.reshape(rows, fine, columns, fine).mean((1, 3))


def draw_words() -> None:
    masks = np.concatenate([draw_word("Masamune."), draw_word("Grandleon.")])
    Image.fromarray(np.rint(masks * 255).astype(np.uint8)).save(WORDS)


def read_words() -> tuple[np.ndarray, np.ndarray]:
    masks = np.asarray(Image.open(WORDS), np.float32) / 255
    return masks[: BOTTOM - TOP], masks[BOTTOM - TOP :]


def edge(word: np.ndarray) -> np.ndarray:
    """The dark edge around a word's letters."""
    soft = cv2.GaussianBlur(word, (0, 0), 0.9)
    return np.clip(soft / soft.max() * 1.5, 0, 1)


def set_word(behind: np.ndarray, word: np.ndarray, typed: np.ndarray) -> np.ndarray:
    ink = (np.clip(word * INK_GAIN, 0, 1) * typed)[..., None]
    shade = (edge(word) * typed)[..., None]
    return behind * (1 - shade) * (1 - ink) + INK * ink


def typed_part(right_edge: float | None) -> np.ndarray:
    """1 left of the typing edge, 0 right of it, for each column."""
    if right_edge is None:
        return np.ones((1, RIGHT - LEFT), np.float32)
    return np.clip(right_edge - np.arange(LEFT, RIGHT), 0, 1).astype(np.float32)[None]


def word_right(word: np.ndarray) -> float:
    return LEFT + float(np.nonzero(word.max(0) > 0.1)[0][-1]) + 1


def without_sword(pictures: np.ndarray, cover: np.ndarray) -> np.ndarray:
    """The shot behind the word once the sword is gone."""
    shot = np.mean([pictures[n] for n in AFTER_SWORD], 0)
    mask = np.zeros((HEIGHT, WIDTH), np.uint8)
    mask[BOX] = cover
    return cv2.inpaint(np.rint(shot).astype(np.uint8), mask, 2, cv2.INPAINT_TELEA).astype(
        np.float32
    )


def moved_hilt(still: np.ndarray, bare: np.ndarray, move: tuple[int, int, int]) -> np.ndarray:
    x, y, degrees = move
    turn = cv2.getRotationMatrix2D(HILT, degrees, 1)
    turn[:, 2] += (x, y)
    matte = cv2.GaussianBlur((np.abs(still - bare).max(2) > 14).astype(np.float32), (0, 0), 0.6)
    matte = cv2.warpAffine(matte, turn, (WIDTH, HEIGHT))[..., None]
    return cv2.warpAffine(still, turn, (WIDTH, HEIGHT)) * matte + bare * (1 - matte)


def passing_blade(picture: np.ndarray, bare: np.ndarray, blade: tuple) -> np.ndarray:
    """Carry the blade's stripes across the word's rows, along its slant."""
    left, right, slant, above, below = blade
    out, columns = bare.copy(), np.arange(WIDTH, dtype=np.float32)

    def stripes(source: int, row: int) -> np.ndarray:
        at = columns + slant * (source - row)
        return np.stack([np.interp(at, columns, picture[source, :, c]) for c in range(3)], 1)

    for row in range(TOP, BOTTOM):
        line = stripes(below, row)
        if above is not None:
            share = np.clip((row - above) / (below - above), 0, 1)
            line = stripes(above, row) * (1 - share) + line * share
        shift = slant * (row - BLADE_ROW)
        inside = np.clip(np.minimum(columns - left - shift, right + shift - columns) + 0.5, 0, 1)[
            :, None
        ]
        out[row] = line * inside + bare[row] * (1 - inside)
    return out


def fade_level(picture: np.ndarray, reference: np.ndarray, old: np.ndarray) -> float:
    """How much of the caption is left, from the contrast of its own letters."""

    def detail(image: np.ndarray) -> np.ndarray:
        grey = image[BOX].mean(2)
        return (grey - cv2.GaussianBlur(grey, (0, 0), 2))[old > 0.02]

    wanted, found = detail(reference), detail(picture)
    return float(np.clip((wanted * found).sum() / (wanted * wanted).sum(), 0, 1))


def rename_sword(frames: np.ndarray) -> None:
    """Replace the word in a decoded movie's pictures, in place."""
    old, new = read_words()
    first = BEFORE_WORD[0]
    pictures = {n: frames[n].astype(np.float32) for n in range(first, FADE_END)}
    cover = (edge(old) > 0.04).astype(np.uint8)
    lifted = cv2.GaussianBlur(
        cv2.dilate(cover, np.ones((3, 3), np.uint8)).astype(np.float32), (0, 0), 0.5
    )[..., None]
    bare = without_sword(pictures, cover)
    still = np.mean([pictures[n] for n in BEFORE_WORD], 0)
    stretch = (word_right(new) - WORD_LEFT) / (word_right(old) - WORD_LEFT)

    def renamed(number: int) -> np.ndarray:
        if number in AFTER_SWORD:
            behind = bare
        elif number in BLADES:
            behind = passing_blade(pictures[number], bare, BLADES[number])
        elif number in HILT_MOVES:
            behind = moved_hilt(still, bare, HILT_MOVES[number])
        else:
            behind = still
        area = pictures[number][BOX] * (1 - lifted) + behind[BOX] * lifted
        typed = TYPED.get(number)
        return set_word(
            area,
            new,
            typed_part(None if typed is None else WORD_LEFT + (typed - WORD_LEFT) * stretch),
        )

    change = renamed(FADE_REFERENCE) - pictures[FADE_REFERENCE][BOX]
    for number in range(min(TYPED), FADE_END):
        if number <= FADE_REFERENCE:
            area = renamed(number)
        else:
            area = pictures[number][BOX] + change * fade_level(
                pictures[number], pictures[FADE_REFERENCE], old
            )
        frames[number][BOX] = np.clip(np.rint(area), 0, 255).astype(np.uint8)


def patch(decoded: Path) -> None:
    """Rename the sword in a full-resolution export of MOVIE."""
    frames = np.memmap(decoded / "frames.rgb", np.uint8, "r+").reshape(-1, HEIGHT, WIDTH, 3)
    rename_sword(frames)
    frames.flush()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "decoded", type=Path, nargs="?", help="decoded movie folder to change in place"
    )
    parser.add_argument("--draw-words", action="store_true")
    a = parser.parse_args()
    if a.draw_words:
        draw_words()
    if a.decoded:
        patch(a.decoded)
