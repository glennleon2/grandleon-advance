"""The interiors of the 1999 A.D. locations.

No release has rooms for this era. data/rooms-1999.json gives each location
its own people and dialogue, a song and one exit, on the map of a room the ROM
already has or, for a small dome, a room of tools/visit_maps.py's shared map. This module assembles each room into an ordinary field event
program, so the scene loader, the event VM and the text box run it like any
other. See docs/world-1999.md.
"""

from __future__ import annotations

import functools
import json

import visit_maps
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
# E4 copies map tiles; the flags take the walls' layer (BG2) alone, so what stands
# before a wall stays, and not the floor's properties.
COPY_TILES, COPY_WALL = 0xE4, 0xC2
# A dome's wall screen: the sprite the rooms' own scripts place, and its lit picture.
SCREEN_SPRITE, SCREEN_ON, SUBPIXELS = 0x7F, 2, 16
TILE = 16
SPECIAL_DIALOG, RESTORE_PARTY = 0xC8, 0xF8
# A night in a room's beds follows the castle's (ROM script 244): the choice, the
# lullaby in the dark, the party under the beds' blankets, and the walk away from them.
CHOICE_BOTTOM, IF_CHOICE, FIRST_TWO_LINES, YES = 0xC0, 0x1A, 0x06, 1
SHOW_OBJECT, HIDE_OBJECT, HIDDEN = 0x7C, 0x7D, 0x91
CONTROLS, BYTE_SET, MENU_LOCK = 0xE3, 0x4A, (0x10, 0x01, 0x00)
SONG, LULLABY, BRIGHTNESS, DARK, LIGHT = 0xEA, 0x2B, 0xF0, 0x01, 0xF1
PAUSE, FALLING_ASLEEP, ASLEEP = 0xAD, 0x08, 0x60
SCROLL, PARTY_FOLLOW = 0xE7, 0xDA
CALL, CALL_AND_FINISH, CALL_PRIORITY = 0x05, 0x07, 0x40
DRAW_PRIORITY, FRONT, BEHIND = 0x8E, 0x33, 0x00
IN_BED, ON_THE_FLOOR = 0x28, 0x08
STOP_ANIMATION, WALK_SPEED, WALK = 0xAE, 0x89, 0x92
BLANKET_SPRITE, FIRST_BLANKET = 0x96, 8
PARTY_SIZE, SLEEP, AWAKE = 3, 3, 6
PARTY_LOADS = (0x57, 0x5C, 0x62, 0x6A, 0x68, 0x6C, 0x6D)
FACINGS = {"up": 0, "down": 1, "left": 2, "right": 3}


def subpixels(at):
    """The operands of a position in pixels."""
    return [byte for part in at for byte in (part * SUBPIXELS).to_bytes(2, "little")]


class Program:
    """One room's event program under construction."""

    def __init__(self, messages):
        self.messages = messages
        self.body = bytearray()
        self.functions = []
        self.night = []

    def function(self, *code):
        at = len(self.body)
        self.body += bytes(code)
        return at

    def message(self, text):
        self.messages.append(text)
        return len(self.messages) - 1

    def add_object(self, setup, activate=None, others=()):
        start = self.function(*setup)
        empty = len(self.body) - 2  # the END of a parked setup
        entry = [start] + [empty] * (FUNCTIONS - 1)
        if activate:
            entry[ACTIVATE] = self.function(*activate)
        for number, at in others:
            entry[number] = at
        self.functions.append(entry)

    def add_party(self, beds):
        """The seven party members, who share the functions of a night in the beds."""
        night, blankets = [], []
        for place, bed in enumerate(beds):
            show = hide = []
            if "blanket" in bed:
                blanket = (FIRST_BLANKET + len(blankets)) * 2
                show, hide = [SHOW_OBJECT, blanket], [HIDE_OBJECT, blanket]
                blankets.append(bed["blanket"])
            pose = IN_BED if "blanket" in bed else ON_THE_FLOOR
            # One function from bed to floor: a member between functions follows the lead.
            code = [PIXEL_COORDS, *subpixels(bed["at"]), DRAW_PRIORITY, FRONT]
            code += [FACING_SET, FACINGS["down"], LOOP_ANIMATION, pose, *show]
            code += [PAUSE, ASLEEP, STOP_ANIMATION, WALK_SPEED, SUBPIXELS]
            for heading, frames in bed["rise"]:
                code += [WALK, heading, frames]
            night.append((SLEEP + place, code + [*hide, END]))
        shared = [(number, self.function(*code)) for number, code in night]
        for load in PARTY_LOADS:
            self.add_object([load, END, HIDE], others=shared)
        for at in blankets:
            setup = [TILE_COORDS, *at, NPC_LOAD, BLANKET_SPRITE, DRAW_PRIORITY, BEHIND]
            self.add_object([*setup, HIDDEN, END, PARK])

    def sleep(self, room):
        """The night itself, for the resident who offers the beds."""
        code = [CONTROLS, 0, BYTE_SET, *MENU_LOCK, 1, RESTORE_PARTY, SONG, LULLABY]
        code += [BRIGHTNESS, DARK, PAUSE, FALLING_ASLEEP, SCROLL, *room["bed_view"]]
        for place in reversed(range(PARTY_SIZE)):
            code += [CALL, place * 2, CALL_PRIORITY + SLEEP + place]
        # The lead's empty function starts once the night's has ended.
        code += [BRIGHTNESS, LIGHT, CALL_AND_FINISH, 0, CALL_PRIORITY + AWAKE]
        code += [PARTY_FOLLOW, CONTROLS, 1, BYTE_SET, *MENU_LOCK, 0]
        return code + [SONG, room["song"]]

    def talk(self, item):
        """The activate function: turn, speak, serve, turn back."""
        code = []
        pages = item["text"]
        if "sprite" in item:
            code += [FACE_PARTY, 0]
        if "rest" in item:
            question = f"{item['rest']}\n  Yes.\n  No."
            code += [TEXT_BOTTOM, self.message("\f".join(pages[:-1]))]
            code += [CHOICE_BOTTOM, self.message(question), FIRST_TWO_LINES]
            night = self.night + [TEXT_BOTTOM, self.message(pages[-1])]
            code += [IF_CHOICE, YES, len(night) + 1, *night]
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

    def add_screen(self, screen, talk=None):
        """The moving picture of a wall screen; pressed, it speaks for its console if it has one."""
        setup = [
            NPC_LOAD,
            SCREEN_SPRITE,
            PIXEL_COORDS,
            *subpixels(screen),
            LOOP_ANIMATION,
            SCREEN_ON,
        ]
        self.add_object(setup + [END, PARK], talk)


def assemble(room, messages):
    program = Program(messages)
    table = (TEXT_TABLE + SNES_BANK).to_bytes(3, "little")
    covers = []
    for x, y, width, height, to_x, to_y in room.get("covers", ()):
        covers += [COPY_TILES, x, y, x + width - 1, y + height - 1, to_x, to_y, COPY_WALL]
    program.add_object([TEXT_TABLE_SET, *table, *covers, END, PARK])
    beds = room.get("beds", ())
    program.add_party(beds)
    if beds:
        program.night = program.sleep(room)
    for item in room["objects"]:
        program.add_room_object(item)
    for screen in room.get("screens", ()):
        program.add_screen(screen)
    return program


def moved(room, left, top):
    """A room whose positions count from its own corner, placed on its map."""

    def cell(at, *rest):
        return [at[0] + left, at[1] + top, *rest]

    room = dict(room)
    room["exit"] = cell(room["exit"], room["exit"][2])
    room["arrival"] = cell(room["arrival"])
    room["objects"] = [
        dict(item, **{key: cell(item[key]) for key in ("at", "counter") if key in item})
        for item in room["objects"]
    ]
    room["screens"] = [[x + left * TILE, y + top * TILE] for x, y in room["screens"]]
    if "beds" in room:
        room["bed_view"] = cell(room["bed_view"])
        room["beds"] = [
            dict(bed, at=[bed["at"][0] + left * TILE, bed["at"][1] + top * TILE])
            | ({"blanket": cell(bed["blanket"])} if "blanket" in bed else {})
            for bed in room["beds"]
        ]
    return room


def with_maps(rooms):
    """The rooms with a scene each: the ROM's named by the data, the small domes' shared one."""
    interiors = visit_maps.interiors()
    placed = []
    for room in rooms:
        if "scene" not in room:
            interior = interiors.pop(room["place"])
            left, top = interior.pop("at")
            area = [left, top, *interior.pop("size")]
            room = moved(dict(room, scene=visit_maps.SCENE, area=area, **interior), left, top)
        placed.append(room)
    if interiors:
        raise ValueError(f"Dome interiors without a room: {sorted(interiors)}")
    return placed


@functools.lru_cache(maxsize=1)
def build():
    """(rooms, messages): each room with its assembled program."""
    rooms = with_maps(json.loads(DATA_PATH.read_text(encoding="utf-8"))["rooms"])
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


def colour_mask(colours):
    """The map colours as one bit each, 128 in all."""
    mask = bytearray(16)
    for colour in colours:
        mask[colour >> 3] |= 1 << (colour & 7)
    return list(mask)


def generate_c(carray, rom):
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
        display = visit_maps.display_colour(rom, room["scene"])
        area = ",".join(map(str, room.get("area", (0, 0, 0, 0))))
        tone, shell_tone = (
            ",".join(map(str, room.get(key, room["tone"]))) for key in ("tone", "shell_tone")
        )
        rows.append(
            f"{{{room['scene']},{room['song']},{exit_x},{exit_y},{width},{arrival_x},{arrival_y},"
            f"{world_x},{world_y},{{{tone}}},{{{shell_tone}}},{display},{{{area}}},{{{room['scene']},0,{len(program.body)},{len(program.functions)},"
            f"visit_functions_{index},visit_body_{index}}}}}"
        )
    mask = ",".join(map(str, colour_mask(visit_maps.shell_colours(rom))))
    source.append(f"const uint8_t ct_visit_shell_colours[16] = {{{mask}}};\n")
    source.append("const CtVisitRoom ct_visit_rooms[] = {\n" + ",\n".join(rows) + "\n};\n")
    source.append(
        "const unsigned ct_visit_room_count = sizeof(ct_visit_rooms) / sizeof(ct_visit_rooms[0]);\n"
    )
    return "".join(source)
