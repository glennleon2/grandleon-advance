"""Arris Dome's hidden switches on the cartridge: hold L and R, then press A.

The scripts of rooms 216 and 217 test both shoulder buttons in the function that A calls.
Each switch is thrown by button presses alone, and neither shoulder button may open the
menu on the way.
"""

import argparse
import ctypes
import json
import struct
from pathlib import Path

import toolpath  # noqa: F401
import area_map_exits_test as rooms
from cartridge import GAME, ROOT
from emulator_test import symbol
from gba_oracle import GbaOracle

A, UP, R, L = 1, 64, 256, 512
FACING_UP = 0
ARRIVAL_FRAMES = 200
# Global byte and bit: the rat has told of the switches; what each switch sets.
CLUE = (0xEC, 0x40)
SWITCHES = [
    (216, (38, 35), (0xA4, 0x20)),
    (216, (41, 35), (0xA4, 0x40)),
    (217, (22, 5), (0xA4, 0x80)),
]


def visit(oracle, off, world, saved, scene, tile):
    """Enter a room on the tile below a switch, facing it."""
    oracle.lib.retro_unserialize(ctypes.create_string_buffer(saved, len(saved)), len(saved))
    x, y = tile
    for key, form, value in (
        ("w_exit_scene", "H", scene),
        ("w_exit_x", "h", x * 16 + 8),
        ("w_exit_y", "h", (y + 1) * 16 + 15),
        ("w_exit_facing", "B", FACING_UP),
        ("w_exit_fading", "B", 1),
    ):
        oracle.write(world + off[key], struct.pack("<" + form, value))
    oracle.run(ARRIVAL_FRAMES)


def throw(oracle, off, world, target):
    """Hold L, add R, press A; returns what each press did."""
    menu, flags = world + off["w_menu"], world + off["w_global"]
    clue = flags + CLUE[0]
    oracle.write(clue, bytes([oracle.read(clue, 1)[0] | CLUE[1]]))
    oracle.write(flags + target[0], bytes([oracle.read(flags + target[0], 1)[0] & ~target[1]]))
    oracle.run(12, UP)
    opened = []
    for keys, frames in ((L, 20), (L | R, 20), (L | R | A, 6), (L | R, 150)):
        oracle.run(frames, keys)
        opened.append(oracle.read(menu, 1)[0])
    return opened, bool(oracle.read(flags + target[0], 1)[0] & target[1])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=GAME)
    parser.add_argument("--out", type=Path, default=ROOT / "build/previews/shoulder-switches")
    a = parser.parse_args()
    a.out.mkdir(parents=True, exist_ok=True)
    rooms.ROM = a.rom
    rooms.WORLD_FIELDS |= {"w_menu": "menu", "w_global": "events.global"}
    off, sym = rooms.offsets(), a.rom.with_suffix(".sym")
    world = symbol(sym, "g_world")
    report, good = [], True
    with GbaOracle(a.rom, directory=ROOT / "build/oracle/shoulder-switches") as oracle:
        oracle.load_battery_save(bytes(32768))
        saved = rooms.enter_field(oracle, sym)
        for scene, tile, target in SWITCHES:
            visit(oracle, off, world, saved, scene, tile)
            opened, thrown = throw(oracle, off, world, target)
            oracle.screenshot(a.out / f"{scene}-{tile[0]}.png")
            report.append(dict(scene=scene, tile=tile, menu=opened, thrown=thrown))
            good &= thrown and not any(opened)
    print(json.dumps(report))
    if not good:
        raise SystemExit("A shoulder switch did not work")


if __name__ == "__main__":
    main()
