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
# A visit can come as soon as the party has the Epoch (story point $AE). A shop
# keeps to what the Dark Ages sell then until $D2, when the Last Village's shop
# (scene 426) opens after the Ocean Palace.
IF_STORY_BEFORE, JUMP, AFTER_OCEAN_PALACE = 0x18, 0x10, 0xD2
STATE_ADDRESS = 0x7E2E70
STATE_BYTES = 16
STATE_LOCAL = 0x7E
# src/field/visit_rooms.h: the chests' numbers, whose bits fill one state byte.
FIRST_CHEST, CHESTS = 344, 8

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
# The static bit keeps an enemy, such as a machine on display, out of any battle.
ENEMY_LOAD, FIRST_ENEMY, STATIC_ENEMY = 0x83, 3, 0x80
PARTY_SIZE, SLEEP, AWAKE, SINK, CLIMB = 3, 3, 6, 7, 8
# The ways down. A lift follows the Arris Dome's (ROM script 39, functions 0:1 and 1:3):
# the party gathers on the pad, its surroundings are redrawn in front, and it sinks.
# A wall hatch opens as the generator's (ROM script 358) before the party climbs in.
WALK_OUT, LIFT, DOORWAY = 0, 1, 2
WAYS = {"lift": LIFT, "hatch": DOORWAY, "arch": DOORWAY}
LEAD_TILE, IF_LOCAL, LOCAL_X, LOCAL_Y, NOT_LESS, NOT_MORE = 0x22, 0x12, 0x0A, 0x0B, 4, 5
JUMP_BACK, GATHER, HALF_TILE, CALL_WAY = 0x11, 0xD9, 0x80, 0x30
SOUND, LIFT_SOUND, HATCH_SOUND = 0xE8, 0x6D, 0x56
REDRAW_TILES, BOTH_LAYERS = 0xE5, 0xC3
# The third layer alone: the glow around a candle.
GLOW_LAYER = 4
# The ROM closes most floor of scenes 249 and 257 to walkers of its own (tile
# property bit 0). A patrol ignores that and still stops at another body.
MOVE_RULES, MEET_BODIES = 0x0D, 2
# Both layers and the collision, as scene 228 lifts the laser barrier before its
# rising belt (E4 at its first object: 50,59..52,59 to 14,18).
OPEN_BARRIER = 0x3B
# The collision alone. It includes the plane, so whoever stands on a closed tile is
# drawn under the floor's upper layer.
COLLISION = 0x38
# "Obtained ..." with its fanfare, as Mom's allowance (ROM script 323), and the
# branch taken when someone is not in the active party.
GIVE_ITEM, ITEM_FANFARE, IF_IN_PARTY = 0xCA, 0xB0, 0xD2
STAND_STILL, LIFT_WAIT, SINKING, SINK_FRAMES, SUNK = 0x00, 0x10, 0x10, 0x60, 0x18
HATCH_WAIT, CLIMB_SPEED, CLIMB_FRAMES, CLIMBED = 0x10, 0x20, 0x20, 0x0C
# src/field/visit_rooms.h: the location whose column names one of the room's exits.
LEAVE, EXIT_SCENE = 0xE0, 0x01FF
# A walk away from a bed: slowly out of it, then at the party's own pace.
RISE_SPEED, FLOOR_SPEED = 0x10, 0x20
HEADING_DOWN, HEADING_UP = 0x40, 0xC0
WALK_TO, CALL_OBJECT, CALL_OBJECT_AND_FINISH, STAND_READY = 0x96, 0x02, 0x04, 3
PATROL_SPEED, PATROL_PAUSE, READY_SPEED = 0x10, 0x20, 0x30
PARTY_LOADS = (0x57, 0x5C, 0x62, 0x6A, 0x68, 0x6C, 0x6D)
FACINGS = {"up": 0, "down": 1, "left": 2, "right": 3}


# An enemy's records in ROM bank CC, and the places of the values a strength names.
STATS, STAT_BYTES = 0x0C4700, 23
REWARDS, REWARD_BYTES = 0x0C5E00, 7
STAT_FIELDS = {
    "hp": (0, 2),
    "level": (2, 1),
    "speed": (9, 1),
    "magic": (10, 1),
    "hit": (11, 1),
    "evade": (12, 1),
    "magic_defense": (13, 1),
    "attack": (14, 1),
    "defense": (15, 1),
}
REWARD_FIELDS = {"exp": (0, 2), "gold": (2, 2), "tech_points": (6, 1)}


def rise_frames(bed):
    return sum(frames for _, frames in bed["rise"])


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

    @staticmethod
    def state_address(index):
        if not 0 <= index < STATE_BYTES:
            raise ValueError("1999 A.D. state exceeds its saved allocation")
        return list((STATE_ADDRESS + index).to_bytes(3, "little"))

    def condition(self, condition, body):
        """Execute a short block when one saved state matches its value."""
        index, value = condition[:2]
        comparison = condition[2] if len(condition) > 2 else 0
        if len(body) + 1 > 255:
            raise ValueError("1999 A.D. conditional block exceeds its branch")
        return [
            0x48,
            *self.state_address(index),
            STATE_LOCAL,
            0x12,
            STATE_LOCAL,
            value,
            comparison,
            len(body) + 1,
            *body,
        ]

    def action(self, item):
        """A conversation or interaction, with ordinary saved event writes."""
        code = []
        if item.get("text"):
            code += [TEXT_BOTTOM, self.message("\f".join(item["text"]))]
        if "notice" in item:
            code += [TEXT_BOTTOM, self.message(item["notice"])]
        for reward in item.get("reward", ()):
            code += [GIVE_ITEM, reward]
        if "notice" in item:
            code += [SOUND, ITEM_FANFARE]
        for index, value in item.get("set", ()):
            code += [0x4A, *self.state_address(index), value]
        return code

    @staticmethod
    def open_case(item, operation):
        """The open picture of a locked exhibit, drawn over the closed one."""
        x, y = item["opens"]["from"]
        return [operation, x, y, x, y, *item["at"], BOTH_LAYERS]

    def function(self, *code):
        at = len(self.body)
        self.body += bytes(code)
        return at

    def message(self, text):
        if text in self.messages:
            return self.messages.index(text)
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
        """The seven party members, who share the functions of a night in the beds
        and of the ways down."""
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
            code += [PAUSE, ASLEEP, STOP_ANIMATION, WALK_SPEED, RISE_SPEED]
            code += [WALK, *bed["rise"][0], WALK_SPEED, FLOOR_SPEED]
            for heading, frames in bed["rise"][1:]:
                code += [WALK, heading, frames]
            wait = max(map(rise_frames, beds)) - rise_frames(bed)
            code += [PAUSE, wait] if wait else []
            night.append((SLEEP + place, code + [*hide, END]))
        sink = [LOOP_ANIMATION, STAND_STILL, PAUSE, LIFT_WAIT, WALK_SPEED, SINKING]
        climb = [STOP_ANIMATION, WALK_SPEED, CLIMB_SPEED]
        night.append((SINK, [*sink, WALK, HEADING_DOWN, SINK_FRAMES, END]))
        night.append((CLIMB, [*climb, WALK, HEADING_UP, CLIMB_FRAMES, END]))
        shared = [(number, self.function(*code)) for number, code in night]
        for load in PARTY_LOADS:
            self.add_object([load, END, HIDE], others=shared)
        for at in blankets:
            setup = [TILE_COORDS, *at, NPC_LOAD, BLANKET_SPRITE, DRAW_PRIORITY, BEHIND]
            self.add_object([*setup, HIDDEN, END, PARK])

    def way(self, index, edge):
        """The party's descent by one of the room's exits, and the exit itself."""
        x, y, width, _ = edge["at"]
        kind = edge["way"]
        spot = [x, y | HALF_TILE] if kind == "lift" else [x, y]
        if width > 1:
            spot[0] = x + 1 | HALF_TILE
        code = [CONTROLS, 0, GATHER, *spot * PARTY_SIZE, PARTY_FOLLOW, CONTROLS, 0]
        redraw = []
        if "cover" in edge:
            redraw = [REDRAW_TILES, *edge["cover"]["from"], *edge["cover"]["to"], BOTH_LAYERS]
        if kind == "lift":
            code += [*redraw, SOUND, LIFT_SOUND]
            function, rest = SINK, SUNK
        else:
            code += [SOUND, HATCH_SOUND, *redraw, PAUSE, HATCH_WAIT] if redraw else []
            function, rest = CLIMB, CLIMBED
        for place in range(PARTY_SIZE):
            code += [CALL, place * 2, CALL_WAY + function]
        return code + [PAUSE, rest, LEAVE, *EXIT_SCENE.to_bytes(2, "little"), index, 0]

    def watch_ways(self, room):
        """The controller's loop: the lead's tile, against each way down."""
        ways = [(k, edge) for k, edge in enumerate(room.get("exits", ())) if "way" in edge]
        if not ways:
            return []
        code = [PAUSE, 1, LEAD_TILE, 0, LOCAL_X, LOCAL_Y]
        for index, edge in ways:
            x, y, width, _ = edge["at"]
            body = self.way(index, edge)
            for local, value, comparison in (
                (LOCAL_Y, y, 0),
                (LOCAL_X, x + width - 1, NOT_MORE),
                (LOCAL_X, x, NOT_LESS),
            ):
                body = [IF_LOCAL, local, value, comparison, len(body) + 1, *body]
            code += body
        return code + [JUMP_BACK, len(code) + 1]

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

    @staticmethod
    def shop(stock):
        """Open the shop that suits the story so far."""
        if not all(0 <= stock[when] < SHOPS for when in ("first", "later")):
            raise ValueError("1999 A.D. room names an unknown shop")
        first, later = ([SPECIAL_DIALOG, SHOP_CALL + stock[when]] for when in ("first", "later"))
        first += [JUMP, len(later) + 1]
        return [IF_STORY_BEFORE, AFTER_OCEAN_PALACE, len(first) + 1, *first, *later]

    def talk(self, item):
        """The activate function: turn, speak, serve, turn back."""
        code = []
        pages = item["text"]
        if "sprite" in item:
            code += [FACE_PARTY, 0]
        for action in item.get("actions", ()):
            branch = self.action(action)
            if "party" in action:
                branch = self.open_case(item, REDRAW_TILES) + branch
            if "sprite" in item:
                branch += [FACING_SET, FACINGS[item["facing"]]]
            branch += [END]
            for condition in reversed(action.get("when", ())):
                branch = self.condition(condition, branch)
            if "party" in action:
                branch = [IF_IN_PARTY, action["party"], len(branch) + 1, *branch]
            code += branch
        if "rest" in item:
            question = f"{item['rest']}\n  Yes.\n  No."
            code += [TEXT_BOTTOM, self.message("\f".join(pages[:-1]))]
            code += [CHOICE_BOTTOM, self.message(question), FIRST_TWO_LINES]
            night = self.night + [TEXT_BOTTOM, self.message(pages[-1])]
            code += [IF_CHOICE, YES, len(night) + 1, *night]
        else:
            code += [TEXT_BOTTOM, self.message("\f".join(pages))]
        if "shop" in item:
            code += self.shop(item["shop"])
        if "sprite" in item:
            code += [FACING_SET, FACINGS[item["facing"]]]
        return code + [END]

    def add_room_object(self, item):
        setup = []
        if "sprite" in item:
            setup += [NPC_LOAD, int(item["sprite"], 16)]
        elif "enemy" in item:
            setup += [ENEMY_LOAD, item["enemy"], STATIC_ENEMY | FIRST_ENEMY]
        setup += [TILE_COORDS, *item["at"]]
        if "sprite" in item:
            setup += [FACING_SET, FACINGS[item["facing"]]]
        if "opens" in item:
            opened = self.open_case(item, COPY_TILES)
            setup += self.condition([item["opens"]["state"], 1], opened)
        talk = self.talk(item)
        self.add_object(setup + [END, PARK], talk)
        if "counter" in item:
            # A person behind a counter also answers from its front, and a wide machine
            # from its other half.
            answer = talk[2:-3] + [END] if "sprite" in item else talk
            self.add_object([TILE_COORDS, *item["counter"], END, PARK], answer)
        if "screen" in item:
            self.add_screen(item["screen"], talk)

    def add_encounter(self, encounter):
        """One visible, optional formation; a victory clears it permanently."""
        state = encounter["state"]
        write = [0x4A, *self.state_address(state), 1]
        defeated = (1 << len(encounter["enemies"])) - 1
        # FD:AAB0 publishes fallen formation slots at $7F:01EE. An escape
        # acknowledges D8 too, but leaves the surviving enemies' bits clear.
        first = len(self.functions)
        ready = [CONTROLS, 0]
        for slot in range(len(encounter["enemies"])):
            last = slot == len(encounter["enemies"]) - 1
            call = CALL_OBJECT_AND_FINISH if last else CALL_OBJECT
            ready += [call, (first + slot) * 2, CALL_WAY + STAND_READY]
        battle = [0xD8, 0, 0, CONTROLS, 1]
        battle += [0x16, 0xEE, defeated, 0x80, len(write) + 1, *write, END]
        battle = ready + battle
        battle = self.condition([state, 0], battle) + [END]
        # C1 battle teardown parks defeated enemy threads. The room controller
        # owns the return from D8 so its victory write can still execute.
        self.functions[0][3] = self.function(*battle)
        for slot, enemy in enumerate(encounter["enemies"]):
            setup = self.condition([state, 1], [HIDE, END, PARK])
            setup += [
                ENEMY_LOAD,
                enemy["id"],
                slot + FIRST_ENEMY,
                TILE_COORDS,
                *enemy["at"],
                FACING_SET,
                FACINGS[enemy.get("facing", "down")],
                END,
            ]
            setup[-1:] = [MOVE_RULES, MEET_BODIES, END]
            patrol = [WALK_SPEED, PATROL_SPEED]
            for spot in (*enemy["walk"], enemy["at"]):
                patrol += [WALK_TO, *spot, PAUSE, PATROL_PAUSE]
            setup += [*patrol, JUMP_BACK, len(patrol) + 1, END, PARK]
            stand = self.function(WALK_SPEED, READY_SPEED, WALK_TO, *enemy["at"], END)
            self.add_object(setup, [0x02, 0, 0x13, END], [(STAND_READY, stand)])
            self.functions[-1][2] = self.functions[-1][ACTIVATE]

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


def floor_copies(room, copies):
    """The map's copies without those that would lay floor over the room's own chests."""
    chests = [chest["at"] for chest in room.get("chests", ())]
    return [copy for copy in copies if copy["to"] not in chests]


def treasures(room):
    """(x, y, item, opened bit) of the room's chests."""
    rows = []
    for chest in room.get("chests", ()):
        if not 0 <= chest["flag"] < CHESTS:
            raise ValueError("1999 A.D. chest names a bit outside its saved state")
        rows.append((*chest["at"], int(chest["item"], 16), FIRST_CHEST + chest["flag"]))
    return rows


def assemble(room, messages, wall_copies=()):
    program = Program(messages)
    table = (TEXT_TABLE + SNES_BANK).to_bytes(3, "little")
    covers = []
    for x, y, width, height, to_x, to_y in room.get("covers", ()):
        covers += [
            COPY_TILES,
            x,
            y,
            x + width - 1,
            y + height - 1,
            to_x,
            to_y,
            COPY_WALL,
        ]
    wall_copies = [*wall_copies, *room.get("copies", ())]
    if len(room.get("covers", ())) + len(wall_copies) > 32:
        raise ValueError("1999 A.D. wall copies exceed the entry effect queue")
    for copy in wall_copies:
        if copy["mask"] not in (0x41, 0x82, 0xC3, GLOW_LAYER, OPEN_BARRIER, COLLISION):
            raise ValueError("1999 A.D. wall copies must preserve collision")
        covers += [COPY_TILES, *copy["from"], *copy["to"], copy["mask"]]
    watch = program.watch_ways(room)
    program.add_object([TEXT_TABLE_SET, *table, *covers, END, *watch, END, PARK])
    beds = room.get("beds", ())
    program.add_party(beds)
    if beds:
        program.night = program.sleep(room)
    for item in room["objects"]:
        program.add_room_object(item)
    for screen in room.get("screens", ()):
        program.add_screen(screen)
    if "encounter" in room:
        program.add_encounter(room["encounter"])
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
    room["exits"] = [
        dict(edge, at=cell(edge["at"], *edge["at"][2:]))
        | ({"cover": dict(edge["cover"], to=cell(edge["cover"]["to"]))} if "cover" in edge else {})
        for edge in room.get("exits", ())
    ]
    if "encounter" in room:
        room["encounter"] = dict(
            room["encounter"],
            enemies=[
                dict(enemy, at=cell(enemy["at"]), walk=[cell(at) for at in enemy["walk"]])
                for enemy in room["encounter"]["enemies"]
            ],
        )
    if "beds" in room:
        room["bed_view"] = cell(room["bed_view"])
        room["beds"] = [
            dict(bed, at=[bed["at"][0] + left * TILE, bed["at"][1] + top * TILE])
            | ({"blanket": cell(bed["blanket"])} if "blanket" in bed else {})
            for bed in room["beds"]
        ]
    return room


def with_lift_covers(room, covers):
    """A small dome whose lifts know their covers, and where to draw them."""
    edges = []
    for edge in room.get("exits", ()):
        if edge.get("way") == "lift":
            x, y = edge["at"][:2]
            left, top = covers.pop((x, y))
            right, bottom = left + visit_maps.COVER_WIDTH - 1, top + visit_maps.COVER_HEIGHT - 1
            edge = dict(edge, cover={"from": [left, top, right, bottom], "to": [x - 1, y]})
        edges.append(edge)
    if covers:
        raise ValueError(f"{room['place']} has a lift that leads nowhere")
    return dict(room, exits=edges)


def with_maps(rooms):
    """The rooms with a scene each: the ROM's named by the data, the small domes' shared one."""
    interiors = visit_maps.interiors()
    placed = []
    for room in rooms:
        room = dict(room)
        if "scene" not in room:
            interior = interiors.pop(room["place"])
            left, top = interior.pop("at")
            covers = interior.pop("lifts")
            area = [left, top, *interior.pop("size")]
            room = with_lift_covers(room, covers)
            room = moved(dict(room, scene=visit_maps.SCENE, area=area, **interior), left, top)
        placed.append(room)
    if interiors:
        raise ValueError(f"Dome interiors without a room: {sorted(interiors)}")
    by_name = {room["place"]: room for room in placed}
    for room in placed:
        edges = []
        for edge in room.get("exits", ()):
            target = by_name.get(edge.get("to"))
            if target and target["scene"] == visit_maps.SCENE:
                arrival = [a + b for a, b in zip(edge["arrival"], target["area"][:2])]
                edge = dict(edge, arrival=arrival)
            edges.append(edge)
        room["exits"] = edges
    return placed


@functools.lru_cache(maxsize=1)
def build():
    """(rooms, messages): each room with its assembled program."""
    data = json.loads(DATA_PATH.read_text(encoding="utf-8"))
    rooms = with_maps(data["rooms"])
    places = world_1999.load()["places"]
    if [room["place"] for room in rooms[: len(places)]] != [place["name"] for place in places]:
        raise ValueError("1999 A.D. rooms and entrances disagree")
    names = {room["place"] for room in rooms}
    if len(names) != len(rooms) or len(rooms) > 143:
        raise ValueError("1999 A.D. room names must be unique and fit location IDs")
    for room in rooms:
        for edge in room.get("exits", ()):
            if edge.get("to") is not None and edge["to"] not in names:
                raise ValueError("1999 A.D. exit names an unknown room")
    messages = []
    for room in rooms[: len(places)]:
        unchanged = dict(
            room,
            objects=[
                {key: value for key, value in item.items() if key != "actions"}
                for item in room["objects"]
            ],
        )
        unchanged.pop("encounter", None)
        assemble(unchanged, messages)
    built = [
        dict(
            room,
            program=assemble(
                room,
                messages,
                floor_copies(room, data.get("wall_copies", {}).get(str(room["scene"]), ()))
                if room.get("parent")
                else (),
            ),
        )
        for room in rooms
    ]
    chest_bits = [chest["flag"] for room in rooms for chest in room.get("chests", ())]
    if len(set(chest_bits)) != len(chest_bits):
        raise ValueError("1999 A.D. chests share a saved bit")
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


def strengths():
    """{enemy: its strength and rewards in 1999 A.D.}"""
    data = json.loads(DATA_PATH.read_text(encoding="utf-8"))
    return {int(enemy): row for enemy, row in data["strength"].items()}


def strong_rows(rom, enemy, strength):
    """The enemy's CC:4700 and CC:5E00 rows with its strength in 1999 A.D."""
    at = STATS + enemy * STAT_BYTES
    stats = bytearray(rom[at : at + STAT_BYTES])
    at = REWARDS + enemy * REWARD_BYTES
    rewards = bytearray(rom[at : at + REWARD_BYTES])
    for name, value in strength.items():
        row, (offset, size) = (
            (stats, STAT_FIELDS[name]) if name in STAT_FIELDS else (rewards, REWARD_FIELDS[name])
        )
        row[offset : offset + size] = value.to_bytes(size, "little")
    return bytes(stats), bytes(rewards)


def visit_enemies(rom):
    """The C rows of ct_visit_enemies."""
    data = json.loads(DATA_PATH.read_text(encoding="utf-8"))
    species = {row["enemy"]: row for row in data["species"]}
    rows = []
    for enemy, strength in strengths().items():
        own = species.get(enemy)
        record, name = (own["record"], f'"{own["name"]}"') if own else (enemy, "0")
        stats, rewards = (
            "{" + ",".join(map(str, row)) + "}" for row in strong_rows(rom, enemy, strength)
        )
        rows.append(f"{{{record},{enemy},{stats},{rewards},{name}}}")
    return rows


def generate_c(carray, rom):
    """The room table of src/field/visit_rooms.h."""
    source = ['#include "visit_rooms.h"\n']
    rows = []
    places = {place["name"]: place for place in world_1999.load()["places"]}
    rooms = build()[0]
    room_ids = {room["place"]: index + 1 for index, room in enumerate(rooms)}
    for index, room in enumerate(rooms):
        place = places[room.get("parent", room["place"])]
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
        edges = room.get("exits", ())
        edge_name = "0"
        if edges:
            edge_name = f"visit_exits_{index}"
            edge_rows = []
            for edge in edges:
                destination = room_ids[edge["to"]] if edge.get("to") else 0
                values = [
                    *edge["at"],
                    destination,
                    *edge.get("arrival", (0, 0)),
                    FACINGS[edge.get("facing", "down")],
                    WAYS.get(edge.get("way"), WALK_OUT),
                ]
                edge_rows.append("{" + ",".join(map(str, values)) + "}")
            source.append(
                f"static const CtVisitExit {edge_name}[] = {{" + ",".join(edge_rows) + "};\n"
            )
        chests = treasures(room)
        chest_name = "0"
        if chests:
            chest_name = f"visit_treasures_{index}"
            source.append(
                f"static const CtOpeningTreasure {chest_name}[] = {{"
                + ",".join("{" + ",".join(map(str, chest)) + "}" for chest in chests)
                + "};\n"
            )
        rows.append(
            f"{{{room['scene']},{room['song']},{exit_x},{exit_y},{width},{arrival_x},{arrival_y},"
            f"{world_x},{world_y},{{{tone}}},{{{shell_tone}}},{display},{{{area}}},{{{room['scene']},0,{len(program.body)},{len(program.functions)},"
            f"visit_functions_{index},visit_body_{index}}},{len(edges)},{edge_name},"
            f"{len(chests)},{chest_name}}}"
        )
    mask = ",".join(map(str, colour_mask(visit_maps.shell_colours(rom))))
    source.append(f"const uint8_t ct_visit_shell_colours[16] = {{{mask}}};\n")
    source.append("const CtVisitRoom ct_visit_rooms[] = {\n" + ",\n".join(rows) + "\n};\n")
    source.append(
        "const unsigned ct_visit_room_count = sizeof(ct_visit_rooms) / sizeof(ct_visit_rooms[0]);\n"
    )
    enemies = visit_enemies(rom)
    source.append(
        "const CtVisitEnemy ct_visit_enemies[] = {" + ",".join(enemies) + "};\n"
        f"const unsigned ct_visit_enemy_count = {len(enemies)};\n"
    )
    return "".join(source)
