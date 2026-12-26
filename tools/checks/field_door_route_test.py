"""Field doors open as the lead walks into them (C0:9D3F -> C0:0D3E).

The compiled Cathedral dungeon checkpoint starts four rows below an original
two-column, three-row door (metatiles FA/FC at cells 53/54, row 41). Only
ordinary controller input moves the party. The test reads the live layer-0
map through DWARF offsets of the exact ELF and checks each door cell stepped
to the next metatile, and that the door sound reached the audio queue.
"""

from __future__ import annotations

import json
import re
import struct
import subprocess

import toolpath  # noqa: F401
import host
from cartridge import GAME_ELF
from cathedral_dungeon_route_test import QuestRunner
from cathedral_treasure_route_test import debug_entry
from emulator_test import ROOT, emulator_lock, symbol
from gba_oracle import GbaOracle

UP = 1 << 6
OUTPUT = ROOT / "build/field-door-test-report.json"
DOOR_COLUMNS = (53, 54)
DOOR_ROWS = (39, 40, 41)
CLOSED_PROBED = {53: 0xFA, 54: 0xFC}
DOOR_SOUND = 0xEC | 0x19 << 8 | 0x53 << 16


def world_layout(elf):
    """The live layer-0 map pointer and scene record offsets from DWARF."""
    debugger = host.arm_tool("gdb")
    expression = (
        'printf "CTA_DOOR %u %u %u %u\\n", '
        "(unsigned)&((WorldState*)0)->tile_map, (unsigned)&((WorldState*)0)->scene, "
        "(unsigned)&((CtOpeningScene*)0)->layers, (unsigned)&((CtOpeningLayer*)0)->width"
    )
    result = subprocess.run(
        [str(debugger), "-nx", "-batch", "-q", str(elf), "-ex", expression],
        capture_output=True,
        text=True,
        timeout=30,
        check=True,
    )
    match = re.search(r"^CTA_DOOR (\d+) (\d+) (\d+) (\d+)$", result.stdout, re.MULTILINE)
    if not match:
        raise ValueError("Missing WorldState DWARF layout: " + result.stdout + result.stderr)
    return dict(zip(("tile_map", "scene", "layers", "width"), map(int, match.groups())))


def word(o, address):
    return struct.unpack("<I", o.read(address, 4))[0]


def door_cells(o, world, layout):
    scene = word(o, world + layout["scene"])
    width = struct.unpack("<H", o.read(scene + layout["layers"] + layout["width"], 2))[0]
    tiles = word(o, world + layout["tile_map"])
    cells = {}
    for y in DOOR_ROWS:
        for x in DOOR_COLUMNS:
            cells[f"{x},{y}"] = struct.unpack("<H", o.read(tiles + 2 * (y * width + x), 2))[0]
    return cells


def audio_trace(o, symbols):
    raw = struct.unpack("<17I", o.read(symbol(symbols, "g_audio_trace"), 68))
    return raw[0], raw[1:]


def run():
    report = dict(
        passed=False,
        scope="Compiled Cathedral dungeon checkpoint, controller walk into the FA/FC door; live reads only",
    )
    layout = world_layout(GAME_ELF)
    with emulator_lock(wait_seconds=600):
        with GbaOracle() as o:
            o.load_battery_save(bytes([255]) * 32768)
            q = QuestRunner(o, capture_prefix="field-door")
            world = symbol(q.symbols, "g_world")
            try:
                report["checkpoint"] = debug_entry(q)
                closed = door_cells(o, world, layout)
                report["closed"] = closed
                for x, metatile in CLOSED_PROBED.items():
                    if closed[f"{x},41"] & 0xFF != metatile:
                        raise AssertionError(
                            f"Door cell {x},41 is not the original closed metatile"
                        )
                q.capture("closed")
                sounds_before, _ = audio_trace(o, q.symbols)
                # Foot two rows below the door: the probe still sees row 42.
                q.nav.goto(864, 43 * 16 + 8, tolerance=2)
                if door_cells(o, world, layout) != closed:
                    raise AssertionError("Door opened before the lead reached the row below it")
                for _ in range(24):
                    q.o.tick(UP)
                opened = door_cells(o, world, layout)
                report["opened"] = opened
                for cell, value in closed.items():
                    if opened[cell] != (value & 0xFF00) | ((value + 1) & 0xFF):
                        raise AssertionError(f"Door cell {cell} did not step to its open metatile")
                count, ring = audio_trace(o, q.symbols)
                recent = [ring[i & 15] for i in range(sounds_before, count)][-16:]
                report["audio"] = [hex(value) for value in recent]
                if DOOR_SOUND not in [value & 0xFFFFFF for value in recent]:
                    raise AssertionError("The door sound was not requested")
                q.capture("open")
                for _ in range(60):
                    q.o.tick(UP)
                if door_cells(o, world, layout) != opened:
                    raise AssertionError("Walking through the open door changed it again")
                report["passed"] = True
            except Exception as error:
                report["error"] = str(error)
                q.capture("failure")
                raise
            finally:
                report.update(identity=o.system, final=o.status())
                OUTPUT.write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(dict(passed=True, report=str(OUTPUT))), flush=True)
    return report


if __name__ == "__main__":
    run()
