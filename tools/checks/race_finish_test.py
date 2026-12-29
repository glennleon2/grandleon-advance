"""The Lab 32 race on the cartridge, to its end: lost, won in both modes, and a win skipped.

The jet bike is started by walking to it. Johnny is set back just before the line for a win,
since he otherwise closes on an unsteered bike. Every race must return to its
room.
"""

import argparse

import json
import struct
from concurrent.futures import ProcessPoolExecutor
from functools import partial
from pathlib import Path

import toolpath  # noqa: F401
import area_map_exits_test as rooms
from cartridge import GAME, ROOT
from emulator_test import symbol
from gba_oracle import GbaOracle

A, RIGHT, UP = 1, 16, 64
BOOT_PLAY, BOOT_SEQUENCE = 5, 11
MEETING_FRAMES, RACE_FRAMES, ROOM_FRAMES = 1900, 3600, 300
# The global that makes the bike start selector 09 instead of 00.
STORY_MODE = (0x136, 0x80)
PLAYER, JOHNNY, RESULT = 0x51, 0x76, 0x380
LAST_STRETCH, SETBACK = 0x7E800, 0x1000
WON, LOST = 1, 2
# A win puts the party at the east end of Lab 32, a loss back at the west.
ROOMS = {WON: 225, LOST: 223}
CASES = {
    "lost": (False, False, False, LOST),
    "won": (False, True, False, WON),
    "won-story": (True, True, False, WON),
    "won-skipped": (False, True, True, WON),
}


def pulse(oracle, frames, held=0):
    for frame in range(frames):
        oracle.run(1, held | (A if frame % 30 < 4 else 0))


def walk(oracle, position, key, done):
    for _ in range(150):
        if done(struct.unpack("<2h", oracle.read(position, 4))):
            return
        oracle.run(1, key)


def start_race(oracle, off, world, story):
    """Meet Johnny, then walk round to the bike and press A."""
    position = world + off["w_px"]
    pulse(oracle, 600, RIGHT)
    pulse(oracle, MEETING_FRAMES - 600)
    walk(oracle, position, RIGHT, lambda at: at[0] >= 664)
    walk(oracle, position, UP, lambda at: at[1] <= 150)
    walk(oracle, position, RIGHT, lambda at: at[0] >= 696)
    oracle.run(90, UP)
    if story:
        flag = world + off["w_global"] + STORY_MODE[0]
        oracle.write(flag, bytes([oracle.read(flag, 1)[0] | STORY_MODE[1]]))
    pulse(oracle, 600)


def finish_race(oracle, world, phase, win, skip):
    """Ride to the end; returns the result and the frames from it to the room."""
    moved, result, since = not win, 0, 0
    for _ in range(RACE_FRAMES):
        if oracle.read(phase, 1)[0] != BOOT_SEQUENCE:
            break
        low = oracle.read(world, RESULT + 1)
        player = struct.unpack_from("<I", low, PLAYER)[0]
        if not moved and LAST_STRETCH <= player < 0x80000:
            oracle.write(world + JOHNNY, struct.pack("<I", player - SETBACK))
            moved = True
        result = result or low[RESULT]
        since += bool(result)
        oracle.run(1, A if skip and since > 60 else 0)
    return result, since


def race(rom, out, name):
    story, win, skip, expected = CASES[name]
    rooms.ROM = rom
    rooms.START_CHECKPOINT = "jetbike-race"
    rooms.WORLD_FIELDS |= {"w_px": "player.x", "w_global": "events.global"}
    off, sym = rooms.offsets(), rom.with_suffix(".sym")
    world, phase = symbol(sym, "g_world"), symbol(sym, "boot_phase")
    with GbaOracle(rom, directory=ROOT / "build/oracle/race-finish" / name) as oracle:
        oracle.load_battery_save(bytes(32768))
        rooms.enter_field(oracle, sym)
        start_race(oracle, off, world, story)
        started = oracle.read(phase, 1)[0] == BOOT_SEQUENCE
        result, frames = finish_race(oracle, world, phase, win, skip)
        oracle.run(ROOM_FRAMES)
        room = struct.unpack("<I", oracle.read(world + off["w_scene"], 4))[0]
        returned = (
            oracle.read(phase, 1)[0] == BOOT_PLAY
            and struct.unpack("<H", oracle.read(room, 2))[0] == ROOMS[expected]
        )
        oracle.screenshot(out / f"{name}.png")
    passed = started and returned and result == expected
    return dict(race=name, result=result, frames=frames, returned=returned, passed=passed)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=GAME)
    parser.add_argument("--out", type=Path, default=ROOT / "build/previews/race-finish")
    a = parser.parse_args()
    a.out.mkdir(parents=True, exist_ok=True)
    with ProcessPoolExecutor(len(CASES)) as pool:
        report = list(pool.map(partial(race, a.rom, a.out), CASES))
    print(json.dumps(report))
    if not all(row["passed"] for row in report):
        raise SystemExit("A race did not end in its room")


if __name__ == "__main__":
    main()
