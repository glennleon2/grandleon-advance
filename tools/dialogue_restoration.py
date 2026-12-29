"""Source-keyed dialogue restorations and runtime character-name markers."""

from __future__ import annotations

import functools
import json
from pathlib import Path
import re

DATA = Path(__file__).resolve().parents[1] / "data/dialogue-restorations.json"
NAMES = ("Crono", "Marle", "Lucca", "Robo", "Frog", "Ayla", "Magus", "Epoch")
NAME_CODES = (*range(0x13, 0x1A), 0x20)
NAME_LETTERS = range(0x13, 0x1B)
WIDEST_NAME = "W" * 6
# Species, techniques and a gang that only share a word with a party member:
# what stands before and after the word there.
FIXED_TERMS = {
    "Frog": (
        r"(?<!Edible )(?<!Prehistoric )(?<!Tree )(?<!Bull )(?<!Devour )",
        r"(?! (?:King|Squash|Launcher|Flare)\b)",
    ),
    "Robo": ("", r"(?! (?:Punch|Cable|Laser|Pitch|Explosion|Tackle|Gang)\b)"),
}


@functools.lru_cache(maxsize=1)
def catalog():
    return json.loads(DATA.read_text(encoding="utf-8"))


def _rename_players(value, tokens):
    """Each placeholder and literal default name as its token in `tokens`."""
    for name, token in zip(NAMES, tokens):
        before, after = FIXED_TERMS.get(name, ("", ""))
        value = value.replace("{" + name + "}", token)
        value = re.sub(before + r"\b" + name + r"\b" + after, lambda match: token, value)
    return value


def name_letters(value):
    """Fixed text with each default name as the one letter src/event/name_letters.h expands."""
    return _rename_players(value, map(chr, NAME_LETTERS))


def widest_names(value):
    """`value` with the widest names a player can type, for layout checks."""
    return "".join(WIDEST_NAME if ord(c) in NAME_LETTERS else c for c in value)


def character_names(value):
    """Keep explicit placeholders and literal DS default names renameable."""
    value = _rename_players(value, ("\x01" + chr(code) for code in NAME_CODES))
    # The developer anecdote spells the hero Chrono. The item named
    # Chrono Trigger remains a fixed item title.
    value = re.sub(r"\bChrono\b(?! Trigger)", lambda match: "\x01\x13", value)
    if re.search(r"\{(?:" + "|".join(NAMES) + r")\}", value):
        raise ValueError("Unresolved character name placeholder")
    return value.replace("♥", "\x7f")


def restore(table, index, value):
    """Apply bounded wording and page-timing edits only at their verified DS message key."""
    for patch in (part for key in ("patches", "timing", "wording") for part in catalog()[key]):
        if (patch["table"], patch["index"]) != (table, index):
            continue
        old = patch["match"]
        if value.count(old) != 1:
            raise ValueError(f"Changed restoration source: {table}:{index}")
        value = value.replace(old, patch["replacement"])
    return character_names(value)


def restore_terms(value):
    """Keep restored garment, drink and temple labels consistent in menus."""
    for old, new in catalog()["terms"].items():
        value = value.replace(old, new)
    return value
