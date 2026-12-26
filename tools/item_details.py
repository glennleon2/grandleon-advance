"""The one-line item descriptions of the menus and shops.

An item without an effect text shows its longer Chrono Trigger DS description
(msg/big/item_mes2.msg), whose names follow the same rules as every other DS
text. For the others data/item-lines.json joins that description and the
effect in one line, so nothing is said twice. Each is one line in the
proportional window font.
"""

from __future__ import annotations

import functools
import json

import ds_names
import make_small_font
from extract_nds_assets import ROOT

# Text columns between the frames of the 224-pixel help window.
LINE_PIXELS = 208
UNUSED = "Dummy"
NO_ITEM = 0xFFFF  # item_discovery_map's mark for an empty SNES slot


def pixel_width(value: str) -> int:
    """The width small_text_width gives, plus the last letter's spacing."""
    return sum(len(make_small_font.GLYPHS[c][0]) + 1 for c in value)


@functools.lru_cache(maxsize=1)
def _entries() -> list:
    return json.loads((ROOT / "build/generated/nds/items.json").read_text(encoding="utf-8"))[
        "entries"
    ]


@functools.lru_cache(maxsize=1)
def written_lines() -> dict:
    """The joined lines of data/item-lines.json by item name."""
    return json.loads((ROOT / "data/item-lines.json").read_text(encoding="utf-8"))


def item_line(name: str, details: str, effect: str) -> str:
    """The one line shown for an item with these source texts."""
    line = written_lines().get(name)
    if line is None:
        if effect.strip():
            raise ValueError(f"{name} has an effect but no line in data/item-lines.json")
        line = details
    if pixel_width(line) > LINE_PIXELS:
        raise ValueError(f"The line of {name} does not fit")
    return line


def item_details(linear: int) -> str:
    """The description of a DS item by its linear name index; '' for NO_ITEM."""
    if linear == NO_ITEM:
        return ""
    record = _entries()[linear].get("details")
    value = ds_names.rename_ds_text(record["text"]) if record else ""
    if value == UNUSED:
        raise ValueError(f"DS item {linear} is an unused entry")
    if pixel_width(value) > LINE_PIXELS:
        raise ValueError(f"DS item {linear} description does not fit one line")
    return value
