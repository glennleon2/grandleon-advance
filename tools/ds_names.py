"""Chrono Trigger DS names in place of the SNES names.

The renames are an intended divergence from the ROM, recorded in
docs/source-divergences.md and listed in data/ds-name-changes.json:

- name tables (items, techs, enemies) are renamed by index, after checking
  that the ROM still holds the expected SNES name there;
- running text from the SNES ROM (dialogue, descriptions, location and
  chapter names) is renamed phrase by phrase, whole words only;
- locations are renamed whole, from the overworld labels to the maps' titles;
- the Masamune and its spirits Masa and Mune become the Grandleon and
  Gran and Leon in every text, DS bonus text included;
- Ozzie, Flea and Slash become Vynega, Mayoné and Soizo, and the Slasher the
  Soyabane, in every text. The table names the phrases where "Slash" is a
  sword stroke and stays.

Every extractor that turns ROM text into game strings goes through here,
so one table decides each name.
"""

from __future__ import annotations

import functools
import json
import re
from pathlib import Path
from dialogue_restoration import restore_terms

ROOT = Path(__file__).resolve().parents[1]
DATA = ROOT / "data/ds-name-changes.json"

# A name stands apart from the letters and digits around it; a phrase that
# ends in punctuation ("Power +") may run into a number. A trailing "s"
# keeps a plural ("Tonics" becomes "Potions"). A dialogue pause ends in two
# count letters, which are not part of the word after them.
_BEFORE = r"(?:(?<![A-Za-z0-9])|(?<=[\x03\x05][A-P]{2}))"
_AFTER = r"(?:(?<![A-Za-z0-9])|(?![A-Za-z0-9]))"


@functools.lru_cache(maxsize=None)
def _data() -> dict:
    return json.loads(DATA.read_text(encoding="utf-8"))


def _norm(name: str) -> str:
    return re.sub(r"[^a-z0-9]", "", name.lower())


def _alternation(names) -> str:
    return "|".join(re.escape(name) for name in sorted(names, key=len, reverse=True))


@functools.lru_cache(maxsize=None)
def _phrase_pattern() -> re.Pattern:
    return re.compile(_BEFORE + "(" + _alternation(_data()["phrases"]) + ")(s?)" + _AFTER)


@functools.lru_cache(maxsize=None)
def _grandleon_words() -> dict:
    """Each spirit name in its title, upper and lower case forms."""
    words = {}
    for old, new in _data()["grandleon"].items():
        words[old] = new
        words[old.upper()] = new.upper()
        words[old.lower()] = new.lower()
    return words


@functools.lru_cache(maxsize=None)
def _grandleon_pattern() -> re.Pattern:
    phrases = _data()["grandleon_phrases"]
    words = _grandleon_words()
    return re.compile(
        "(" + _alternation(phrases) + ")|" + _BEFORE + "(" + _alternation(words) + ")" + _AFTER
    )


def grandleon(text: str) -> str:
    """The Masamune, Masa and Mune under their Grandleon names."""
    phrases = _data()["grandleon_phrases"]
    words = _grandleon_words()

    def replace(match: re.Match) -> str:
        if match.group(1):
            return phrases[match.group(1)]
        return words[match.group(2)]

    return _grandleon_pattern().sub(replace, text)


@functools.lru_cache(maxsize=None)
def _characters_pattern() -> re.Pattern:
    kept, names = _data()["characters_kept"], _data()["characters"]
    return re.compile(
        _BEFORE + "(?:" + _alternation(kept) + "|(" + _alternation(names) + "))" + _AFTER
    )


def rename_characters(text: str) -> str:
    """Ozzie, Flea, Slash and the Slasher under their names in this game."""
    names = _data()["characters"]
    return _characters_pattern().sub(lambda match: names[match[1]] if match[1] else match[0], text)


def _finish(text: str) -> str:
    """The steps every text shares. A restored term is found by its DS names."""
    return rename_characters(restore_terms(grandleon(text)))


def rename_text(text: str) -> str:
    """Running text from the SNES ROM under the DS names."""
    phrases = _data()["phrases"]

    def replace(match: re.Match) -> str:
        return phrases[match.group(1)] + match.group(2)

    return _finish(_phrase_pattern().sub(replace, text))


def rename_place(name: str) -> str:
    """A location, or a room of one ("Lab 32 - West"), under its DS name."""
    place, dash, room = name.partition(" - ")
    return rename_text(_data()["places"].get(place, place) + dash + room)


def rename_ds_text(text: str) -> str:
    """Text the DS ROM supplies already uses the DS names of the SNES phrases."""
    return _finish(text)


def enemy_parts() -> dict[int, str]:
    """The DS names of enemies the SNES table leaves blank, by index."""
    return {int(key): name for key, name in _data()["enemy_parts"].items()}


def snes_name(name: str) -> str:
    """Restore spaces and abbreviated words in the fixed-width CC tables."""
    expanded = {
        "Spincut": "Spin Cut",
        "DoublevBomb": "Double Bomb",
        "Grand Dream": "Mastermune",
        "R'bow Helm": "Rainbow Helm",
        "SilverErng": "Silver Earring",
        "Gold Erng": "Gold Earring",
        "PrismSpecs": "Prism Spectacles",
        "C. Trigger": "Chrono Trigger",
        "OzziePants": "Ozzie's Pants",
        "Mammon M.": "Mammon Machine",
        "T'pole": "Tadpole",
    }
    return expanded.get(name, re.sub(r"(?<=[a-z])(?=[A-Z0-9])", " ", name))


def rename_table(table: str, names: list[str]) -> list[str]:
    """A ROM name table ('item', 'tech' or 'enemy') with the DS names.

    A name may carry a leading icon tag such as "<SWORD>", which is kept.
    The ROM's own name must match the recorded SNES name, so a changed
    extractor cannot rename the wrong entry.
    """
    renames = _data()["tables"][table]
    out = list(names)
    for key, (snes, ds) in renames.items():
        index = int(key)
        if index >= len(out):
            raise ValueError(f"{table} name {index} is outside the table")
        name = out[index]
        tag = re.match(r"^(<[A-Z]+>|\s*)", name).group(1)
        if _norm(name[len(tag) :]) != _norm(snes):
            raise ValueError(f"{table} name {index} is {name!r}, not {snes!r}")
        out[index] = tag + ds
    return [_finish(name) for name in out]
