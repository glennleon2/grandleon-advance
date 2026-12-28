"""The interiors of the 1999 A.D. locations.

No release has rooms for this era. data/rooms-1999.json gives each location
the map of a room the ROM already has, its own people and dialogue, a song
and one exit. This module assembles each room into an ordinary field event
program, so the scene loader, the event VM and the text box run it like any
other. See docs/world-1999.md.
"""

from __future__ import annotations

import functools
import json

import world_1999
from dialogue_restoration import character_names
from extract_assets import ROOT

DATA_PATH = ROOT / "data/rooms-1999.json"

# A dialogue table no ROM script names; the ROM ends its text far below it.
TEXT_TABLE = 0x3FFF00
SNES_BANK = 0xC00000
FUNCTIONS = 16
ACTIVATE = 1
SHOPS = 24
SHOP_CALL = 0x80

# Event opcodes, by the names of docs/event-services.md's sources.
END, PARK, HIDE = 0x00, 0xB2, 0xB0
TEXT_TABLE_SET, TEXT_BOTTOM = 0xB8, 0xBB
NPC_LOAD, TILE_COORDS = 0x82, 0x8B
FACING_SET, FACE_PARTY = 0xA6, 0xA9
PIXEL_COORDS, LOOP_ANIMATION = 0x8D, 0xAA
# E4 copies map tiles; the flags take the three layers' tiles, not the floor's properties.
COPY_TILES, COPY_PICTURE = 0xE4, 0xC7
# A dome's wall screen: the sprite the rooms' own scripts place, and its lit picture.
SCREEN_SPRITE, SCREEN_ON, SUBPIXELS = 0x7F, 2, 16
SPECIAL_DIALOG, RESTORE_PARTY = 0xC8, 0xF8
PARTY_LOADS = (0x57, 0x5C, 0x62, 0x6A, 0x68, 0x6C, 0x6D)
FACINGS = {"up": 0, "down": 1, "left": 2, "right": 3}


class Program:
    """One room's event program under construction."""

    def __init__(self, messages):
        self.messages = messages
        self.body = bytearray()
        self.functions = []

    def function(self, *code):
        at = len(self.body)
        self.body += bytes(code)
        return at

    def message(self, text):
        self.messages.append(text)
        return len(self.messages) - 1

    def add_object(self, setup, activate=None):
        start = self.function(*setup)
        empty = len(self.body) - 2  # the END of a parked setup
        entry = [start] + [empty] * (FUNCTIONS - 1)
        if activate:
            entry[ACTIVATE] = self.function(*activate)
        self.functions.append(entry)

    def talk(self, item):
        """The activate function: turn, speak, serve, turn back."""
        code = []
        pages = item["text"]
        if "sprite" in item:
            code += [FACE_PARTY, 0]
        if item.get("rest"):
            code += [TEXT_BOTTOM, self.message("\f".join(pages[:-1])), RESTORE_PARTY]
            code += [TEXT_BOTTOM, self.message(pages[-1])]
        else:
            code += [TEXT_BOTTOM, self.message("\f".join(pages))]
        if "shop" in item:
            if not 0 <= item["shop"] < SHOPS:
                raise ValueError("1999 A.D. room names an unknown shop")
            code += [SPECIAL_DIALOG, SHOP_CALL + item["shop"]]
        if "sprite" in item:
            code += [FACING_SET, FACINGS[item["facing"]]]
        return code + [END]

    def add_room_object(self, item):
        setup = []
        if "sprite" in item:
            setup += [NPC_LOAD, int(item["sprite"], 16)]
        setup += [TILE_COORDS, *item["at"]]
        if "sprite" in item:
            setup += [FACING_SET, FACINGS[item["facing"]]]
        talk = self.talk(item)
        self.add_object(setup + [END, PARK], talk)
        if "counter" in item:
            # A person behind a counter also answers from its front.
            self.add_object([TILE_COORDS, *item["counter"], END, PARK], talk[2:-3] + [END])
        if "screen" in item:
            self.add_screen(item["screen"], talk)

    def add_screen(self, screen, talk):
        """The moving picture of a wall screen; pressed, it speaks for its console."""
        at = [byte for part in screen for byte in (part * SUBPIXELS).to_bytes(2, "little")]
        setup = [NPC_LOAD, SCREEN_SPRITE, PIXEL_COORDS, *at, LOOP_ANIMATION, SCREEN_ON]
        self.add_object(setup + [END, PARK], talk)


def assemble(room, messages):
    program = Program(messages)
    table = (TEXT_TABLE + SNES_BANK).to_bytes(3, "little")
    covers = []
    for x, y, width, height, to_x, to_y in room.get("covers", ()):
        covers += [COPY_TILES, x, y, x + width - 1, y + height - 1, to_x, to_y, COPY_PICTURE]
    program.add_object([TEXT_TABLE_SET, *table, *covers, END, PARK])
    for load in PARTY_LOADS:
        program.add_object([load, END, HIDE])
    for item in room["objects"]:
        program.add_room_object(item)
    return program


@functools.lru_cache(maxsize=1)
def build():
    """(rooms, messages): each room with its assembled program."""
    rooms = json.loads(DATA_PATH.read_text(encoding="utf-8"))["rooms"]
    places = world_1999.load()["places"]
    if [room["place"] for room in rooms] != [place["name"] for place in places]:
        raise ValueError("1999 A.D. rooms and entrances disagree")
    messages = []
    built = [dict(room, program=assemble(room, messages)) for room in rooms]
    if len(messages) > 256:
        raise ValueError("1999 A.D. dialogue exceeds one text table")
    return built, messages


def text_records():
    """{(table, index): text} for the event text catalogue."""
    return {(TEXT_TABLE, index): character_names(text) for index, text in enumerate(build()[1])}


def generate_c(carray):
    """The room table of src/field/visit_rooms.h."""
    source = ['#include "visit_rooms.h"\n']
    rows = []
    places = world_1999.load()["places"]
    for index, (room, place) in enumerate(zip(build()[0], places)):
        program = room["program"]
        source.append(
            carray(
                f"visit_functions_{index}",
                "uint16_t",
                [pointer for entry in program.functions for pointer in entry],
            )
        )
        source.append(carray(f"visit_body_{index}", "uint8_t", list(program.body)))
        exit_x, exit_y, width = room["exit"]
        arrival_x, arrival_y = room["arrival"]
        world_x, world_y = world_1999.door_foot(place)
        tone = ",".join(map(str, room["tone"]))
        rows.append(
            f"{{{room['scene']},{room['song']},{exit_x},{exit_y},{width},{arrival_x},{arrival_y},"
            f"{world_x},{world_y},{{{tone}}},{{{room['scene']},0,{len(program.body)},{len(program.functions)},"
            f"visit_functions_{index},visit_body_{index}}}}}"
        )
    source.append("const CtVisitRoom ct_visit_rooms[] = {\n" + ",\n".join(rows) + "\n};\n")
    source.append(
        "const unsigned ct_visit_room_count = sizeof(ct_visit_rooms) / sizeof(ct_visit_rooms[0]);\n"
    )
    return "".join(source)
