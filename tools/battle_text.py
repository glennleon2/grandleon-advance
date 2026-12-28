"""Full words and sentence case for the lines of the battle's top window.

The SNES item and tech descriptions and battle messages shorten words to fit
its fixed-width font. The port's proportional font has room for most of them
in full (data/battle-text-words.json). The same file lists the lines whose
capitals differ from the source, and the lines an enemy speaks.
"""

from __future__ import annotations

import functools
import json
import re
from pathlib import Path

from item_details import LINE_PIXELS, pixel_width

DATA = Path(__file__).resolve().parents[1] / "data/battle-text-words.json"
# src/render/render_battle_hud.inc: a message window is at most the screen wide, 13
# pixels of it padding. Descriptions also appear in the narrower help window.
MESSAGE_PIXELS = 240 - 13
DESCRIPTION_PIXELS = LINE_PIXELS


@functools.lru_cache(maxsize=1)
def _data() -> dict:
    return json.loads(DATA.read_text(encoding="utf-8"))


def _words() -> dict:
    return _data()["words"]


@functools.lru_cache(maxsize=1)
def _letter_case() -> dict:
    return {line.lower(): line for line in _data()["letter_case"]}


@functools.lru_cache(maxsize=1)
def _pattern() -> re.Pattern:
    phrases = "|".join(re.escape(word) for word in sorted(_words(), key=len, reverse=True))
    return re.compile(r"(?<![A-Za-z0-9])(?:" + phrases + r")(?![A-Za-z0-9])")


def full_words(value: str, line_pixels: int) -> str:
    """`value` without abbreviations, or unchanged if that exceeds one line."""
    full = _pattern().sub(lambda match: _words()[match.group()], value)
    return full if pixel_width(full) <= line_pixels else value


def letter_case(line: str) -> str:
    """`line` with capitals only on names and at the start of a sentence."""
    return _letter_case().get(line.lower(), line)


def spoken(line: str) -> str:
    """The words of a line an enemy speaks, in quotes; any other line unchanged.

    The battle shows a quoted line behind its speaker's name
    (battle_message_text), since several enemies share one line. Words that already
    hold quotes are speech followed by a note, and stay as written.
    """
    words = _data()["spoken"].get(line)
    if words is None:
        return line
    return words if '"' in words else f'"{words}"'
