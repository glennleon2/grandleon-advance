"""Play every original ending to its last picture and save its completion data.

    python tools/checks/completion_data_test.py [pictures-folder]

Each ending starts in the throne room (scene 82) or its own last scenes with an ending marked
as earned. A button at the last picture has to open the save page, which has to add the ending
to the second file, keep that file's place in the story, and lead to the title. Needs the
debug build (tools/build.py).
"""

from __future__ import annotations

import struct
import sys
import tempfile
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import area_map_exits_test as rooms
from early_scene_test import records
from emulator_test import symbol
from extras_save import SLOT_BYTES, SLOT_FIELD, SYSTEM, prepared_save
from gba_oracle import GbaOracle

A, B, START, UP, DOWN = 1, 2, 8, 64, 128
WORKERS = 8
PULSE, PULSE_LENGTH, STEP = 40, 4, 4
LONGEST = 40000  # frames; the longest ending takes about 25,000
SAVE_PAGE, LIST, CONFIRM, SAVED = 7, 2, 3, 4  # WorldState.menu and CtCompletionPrompt
THRONE_ROOM, MOON_FLAG, SEQUENCE_WAIT = 82, 0xDD, 2300
ENDINGS_AT, LAST_ENDING = 0xF5C, 12  # in a file's $7E:2000 span
CREDITS_CHECKPOINT, FIELD_CHECKPOINT = "staff-credits", "north-cape"
# Name: the story counter that scene 82 branches on, or the scene to start in.
STORIES = {
    "Good Night": 0x40,
    "The Legendary Hero": 0x60,
    "The Unknown Past": 0x70,
    "People of the Times": 0x80,
    "The Oath": 0x86,
    "Dino Age": 0x90,
    "What the Prophet Seeks": 0x9F,
    "Memory Lane": 0xA5,
}
SCENES = {"The Successor of Guardia": 87, "Reunion": 88}
CREDITS = "Beyond Time"  # what the credits checkpoint leads to
SEQUENCES = {CREDITS: 0x2E, "the full credits": 0x2A, "The Dream Team": 0x2D}
EPILOGUE = "Dream's Epilogue"  # returns to the title by itself
TO_TITLE = 6  # EventVm.special_active
MENU_ROWS = 10
FIELDS = {
    "c_global": "events.global",
    "c_system": "events.system",
    "c_special": "events.special_active",
    "c_operand": "events.special_arg",
    "c_menu": "menu",
    "c_prompt": "name_prompt",
}


def two_files():
    """Two files of different progress, neither with an ending."""
    battery = bytearray(prepared_save(story=7, everything=False))
    second = bytearray(prepared_save(story=9, everything=False)[:SLOT_BYTES])
    second[SLOT_FIELD] = 1
    battery[SLOT_BYTES : 2 * SLOT_BYTES] = second
    return bytes(battery)


class Ending:
    def __init__(self, oracle, symbols, offsets):
        self.o, self.symbols, self.offsets, self.frame = oracle, symbols, offsets, 0
        self.world = symbol(symbols, "g_world")

    def byte(self, name, offset=0):
        try:
            return self.o.read(self.world + self.offsets[name] + offset, 1)[0]
        except ValueError:  # an overlay is borrowing the memory
            return 0

    def set(self, name, value, offset=0):
        self.o.write(self.world + self.offsets[name] + offset, bytes([value]))

    def static(self, name):
        return self.o.read(symbol(self.symbols, name), 1)[0]

    def press(self, key):
        self.o.run_keys(key, 2)
        self.o.run_keys(0, 12)

    def start(self, name):
        self.o.write(symbol(self.symbols, "completion_due"), b"\1")
        self.set("c_system", 1 << (LAST_ENDING - 1) % 8, 0x2000 + ENDINGS_AT + 1)
        if name == CREDITS:
            return
        if name == EPILOGUE:
            self.set("c_special", TO_TITLE)
            return
        if name in SEQUENCES:
            for _ in range(0, SEQUENCE_WAIT, PULSE):  # the room before the credits
                self.o.run_keys(A, PULSE_LENGTH)
                self.o.run_keys(0, PULSE - PULSE_LENGTH)
            self.set("c_operand", SEQUENCES[name])
            self.set("c_special", 9)
            return
        scene = SCENES.get(name, THRONE_ROOM)
        if name in STORIES:
            self.set("c_global", STORIES[name])
            self.set("c_global", self.byte("c_global", MOON_FLAG) & ~2, MOON_FLAG)
        for field, kind, value in (
            ("w_exit_scene", "H", scene),
            ("w_exit_x", "h", 120),
            ("w_exit_y", "h", 100),
            ("w_exit_facing", "B", 0),
            ("w_exit_fading", "B", 1),
        ):
            self.o.write(self.world + self.offsets[field], struct.pack("<" + kind, value))

    def page_open(self):
        return self.static("completion_leaves") == 1 and self.byte("c_menu") == SAVE_PAGE


def play(job):
    name, pictures = job
    rooms.WORLD_FIELDS |= FIELDS
    symbols = rooms.ROM.with_suffix(".sym")
    rooms.START_CHECKPOINT = CREDITS_CHECKPOINT if name in SEQUENCES else FIELD_CHECKPOINT
    with tempfile.TemporaryDirectory() as folder, GbaOracle(rooms.ROM, directory=folder) as o:
        o.run_keys = lambda keys, frames: o.run(frames, keys)
        o.load_battery_save(two_files())
        rooms.enter_field(o, symbols)
        ending = Ending(o, symbols, rooms.offsets())
        ending.start(name)
        frame, shot = 0, Path(folder) / "last.png"
        while not ending.page_open():
            if frame % PULSE == 0:
                o.screenshot(shot)
            o.run(STEP, A if frame % PULSE < PULSE_LENGTH else 0)
            frame += STEP
            if frame > LONGEST:
                return name, frame, ["the page never opened"]
        o.run(20)
        faults = save_and_leave(ending)
        if pictures:
            Path(pictures).mkdir(parents=True, exist_ok=True)
            (Path(pictures) / f"{name}.png").write_bytes(shot.read_bytes())
        return name, frame, faults


def field_menu(_):
    """The Dream Project has no last picture: its menu's Save offers the page."""
    rooms.WORLD_FIELDS |= FIELDS
    rooms.START_CHECKPOINT = FIELD_CHECKPOINT
    symbols = rooms.ROM.with_suffix(".sym")
    with tempfile.TemporaryDirectory() as folder, GbaOracle(rooms.ROM, directory=folder) as o:
        o.run_keys = lambda keys, frames: o.run(frames, keys)
        o.load_battery_save(two_files())
        rooms.enter_field(o, symbols)
        game = Ending(o, symbols, rooms.offsets())
        o.write(symbol(symbols, "completion_due"), b"\1")
        game.press(START)
        o.run(60)
        for _ in range(MENU_ROWS):
            game.press(UP)
            game.press(A)
            if game.byte("c_menu") == SAVE_PAGE:
                break
            game.press(B)
        if game.byte("c_menu") != SAVE_PAGE or game.byte("c_prompt") != LIST:
            return "The Dream Project", 0, ["the menu's Save did not offer the page"]
        game.press(B)
        left = game.byte("c_menu") == 1
        return "The Dream Project", 0, [] if left else ["the page did not lead back"]


def save_and_leave(ending):
    """Add the ending to the second file, go back to the title and look at both files."""
    faults, before = [], {row["slot"]: row for row in slots(ending.o.battery_save())}
    ending.press(DOWN)
    ending.press(A)
    if ending.byte("c_prompt") != CONFIRM:
        faults.append("the file was not asked about")
    ending.press(A)
    ending.o.run(60)
    if ending.byte("c_prompt") != SAVED:
        faults.append("nothing was saved")
    ending.press(B)
    ending.o.run(60)
    if ending.byte("c_menu") or ending.static("completion_due"):
        faults.append("the page did not lead to the title")
    after = {row["slot"]: row for row in slots(ending.o.battery_save())}
    earned = SYSTEM + ENDINGS_AT + 1
    if not after[1]["body"][earned] & 1 << (LAST_ENDING - 1) % 8:
        faults.append("the second file has no ending")
    if after[1]["body"][: SYSTEM + 0xF00] != before[1]["body"][: SYSTEM + 0xF00]:
        faults.append("the second file's progress changed")
    if after[0]["body"] != before[0]["body"]:
        faults.append("the first file changed")
    return faults


def slots(battery):
    """The newest record of each file."""
    newest = {}
    for record in records(battery):
        slot = record["header"][SLOT_FIELD]
        if slot not in newest or record["generation"] > newest[slot]["generation"]:
            newest[slot] = record | {"slot": slot}
    return newest.values()


def main():
    pictures = sys.argv[1] if len(sys.argv) > 1 else None
    names = [*SEQUENCES, *STORIES, *SCENES, EPILOGUE]
    failed = 0
    with ProcessPoolExecutor(WORKERS) as pool:
        menu = pool.submit(field_menu, None)
        endings = pool.map(play, [(name, pictures) for name in names])
        for name, frame, faults in (*endings, menu.result()):
            failed += bool(faults)
            print(f"{name}: {', '.join(faults) or 'saved'} (frame {frame})")
    return failed


if __name__ == "__main__":
    raise SystemExit(main())
