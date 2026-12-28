"""What the Extras guides say of 1999 A.D.

data/rooms-1999.json decides what the rooms sell, give and hold and whom the
party meets there, so the guides read it from the rooms themselves.
See docs/extras-viewers.md.
"""

from __future__ import annotations

import json
import re

import extras_text
import restored_items
import visit_rooms

ERA = "1999 A.D."
# The heading of each kind of source for one place and for several. An item the
# DS guide lists under "Found" has its chests and events there.
HEADINGS = {
    "shop": ("Shop:", "Shops:"),
    "chest": ("Chest:", "Chests:"),
    "event": ("Event:", "Events:"),
    "won": ("Won:", "Won:"),
}
FOUND = "Found:"
STARTING = "Starting equipment:"
FROM_ENEMIES = ("Won:", "Charm:", "Drop:")


def rooms():
    return visit_rooms.build()[0]


def species():
    """The enemies with a name and a record of this era, by ROM enemy ID."""
    data = json.loads(visit_rooms.DATA_PATH.read_text(encoding="utf-8"))
    return {row["enemy"]: row for row in data["species"]}


def encounters():
    """{Bestiary record: rooms} of everyone the party can fight."""
    records = {enemy: row["record"] for enemy, row in species().items()}
    found = {}
    for room in rooms():
        for enemy in room.get("encounter", {}).get("enemies", ()):
            places = found.setdefault(records.get(enemy["id"], enemy["id"]), [])
            if room["place"] not in places:
                places.append(room["place"])
    return found


def sold(rom, shop):
    """Everything a shop sells, before and after the Ocean Palace."""
    return [item for stock in shop.values() for item in restored_items.shop_items(rom, stock)]


def item_sources(rom):
    """{native item: {kind: rooms}} of what the rooms sell, hold and give."""
    found = {}

    def add(item, kind, place):
        places = found.setdefault(item, {}).setdefault(kind, [])
        if place not in places:
            places.append(place)

    for room in rooms():
        for chest in room.get("chests", ()):
            add(int(chest["item"], 16), "chest", room["place"])
        for person in room["objects"]:
            for item in sold(rom, person.get("shop", {})):
                add(item, "shop", room["place"])
            for action in person.get("actions", ()):
                for item in action.get("reward", ()):
                    add(item, "event", room["place"])
    return found


def place_of(kind, blocks):
    """Where a new heading goes: shops first, enemies' items last, the rest between."""
    if kind == "won":
        return len(blocks)
    if kind == "shop":
        return int(bool(blocks) and blocks[0][0] == STARTING)
    enemies = (i for i, block in enumerate(blocks) if block[0] in FROM_ENEMIES)
    return next(enemies, len(blocks))


def with_sources(text, sources):
    """An item's DS acquisition text with this era's places under their headings."""
    blocks = [block.split("\n") for block in re.split(r"\n(?=\S)", text) if block.strip()]
    for kind, places in sources.items():
        # The era stays in one piece at the end of a line.
        era = ERA.replace(" ", extras_text.KEPT_SPACE)
        line = f"   {places[0]}" + ("" if kind == "won" else f" ({era})")
        line += ", etc." if len(places) > 1 else ""
        names = (*HEADINGS[kind], FOUND) if kind != "shop" else HEADINGS[kind]
        block = next((block for block in blocks if block[0] in names), None)
        if block is None:
            blocks.insert(place_of(kind, blocks), [HEADINGS[kind][len(places) > 1], line])
        else:
            if block[0] == HEADINGS[kind][0]:
                block[0] = HEADINGS[kind][1]
            block.append(line)
    return "\n".join("\n".join(block) for block in blocks)


def with_places(text, places):
    """An enemy's DS places with the rooms of this era after them."""
    return "\n".join([*([text] if text else []), *(f"{ERA} - {place}" for place in places)])
