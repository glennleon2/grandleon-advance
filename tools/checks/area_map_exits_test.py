"""Every exit of every room that touches floor on the area map has its green line.

    python tools/checks/area_map_exits_test.py

Visits each room through the game's own exit fade, opens its map with every quarter seen,
and reads the drawn picture. Needs the debug build (tools/build.py).
"""

from __future__ import annotations

import ctypes
import struct
import sys
import tempfile
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import battle_field_regression as field
from checkpoints import load_catalog
from emulator_test import symbol
from gba_oracle import GbaOracle

ROOT = Path(__file__).resolve().parents[2]
ROM = ROOT / "build/Grandleon Advance (USA).gba"
START_CHECKPOINT = "north-cape"
WORKERS = 6
A, UP, DOWN, START_SELECT = 1, 64, 128, 12
FLOOR, INK, GREEN = 16, 17, 23  # colours of the map's picture (render_area_map.inc)
SCREEN_WIDTH, SCREEN_HEIGHT, TITLE_ROWS = 240, 160, 16
MAP_LEFT, MAP_TOP, MAP_WIDTH, MAP_HEIGHT = 6, 22, 228, 132
MAP_MAX_TILES, MAX_CELL = 64, 8
SECOND_BANK_SCENES = 496
DREAM_SCENES = range(501, 620)
# A door that is shut, or a secret, until the room's script opens it: (scene, exit).
SHUT = {(109, 10), (357, 3)}

STRUCTS = {
    "s_size": "sizeof(CtOpeningScene)",
    "s_exits": "(unsigned)&((CtOpeningScene*)0)->exits",
    "s_world": "(unsigned)&((CtOpeningScene*)0)->world_map",
    "e_size": "sizeof(CtOpeningExit)",
}
WORLD_FIELDS = {
    "w_scene": "scene",
    "w_exit_scene": "exit_scene",
    "w_exit_x": "exit_x",
    "w_exit_y": "exit_y",
    "w_exit_facing": "exit_facing",
    "w_exit_fading": "exit_fading",
    "w_explored": "area_explored",
    "w_opening": "map_opening",
    "w_closing": "map_closing",
    "w_restoring": "map_restoring",
    "w_light": "map_light",
    "w_page": "map_page",
    "w_return": "map_return_brightness",
}


def file_offset(address):
    return address & 0x1FFFFFF


def offsets():
    field.LAYOUT.update(STRUCTS)
    for key, member in WORLD_FIELDS.items():
        field.LAYOUT[key] = f"(unsigned)&((WorldState*)0)->{member}"
    return field.layout(ROM)


def read_scenes(off):
    """Each room's camera box and exits, from the cartridge."""
    rom, sym, scenes = ROM.read_bytes(), ROM.with_suffix(".sym"), {}
    for table, count in (("ct_opening_scenes", 479), ("ct_dream_field_scenes", 65)):
        start = file_offset(symbol(sym, table))
        for index in range(count):
            at = start + index * off["s_size"]
            values = struct.unpack_from("<8H", rom, at)
            if table == "ct_dream_field_scenes" and values[0] not in DREAM_SCENES:
                break
            if struct.unpack_from("<I", rom, at + off["s_world"])[0]:
                continue
            exits = file_offset(struct.unpack_from("<I", rom, at + off["s_exits"])[0])
            scenes[values[0]] = {
                "box": values[1:5],
                "exits": [
                    struct.unpack_from("<7H2B", rom, exits + n * off["e_size"])
                    for n in range(values[7])
                ],
            }
    return scenes


def arrivals(scenes):
    """Where the exits of other rooms put the party: scene -> (x, y, facing)."""
    places = {}
    for scene in scenes.values():
        for exit_ in scene["exits"]:
            target = exit_[4] + (SECOND_BANK_SCENES if exit_[8] else 0)
            places.setdefault(target, []).append(exit_[5:8])
    return places


def enter_field(oracle, sym):
    """Start the checkpoint that the visits leave from; returns the saved state."""
    names = [row["id"] for row in load_catalog()]
    menu = symbol(sym, "g_developer_debug")
    wanted = names.index(START_CHECKPOINT)

    def status():
        return struct.unpack("<8I", oracle.read(menu, 32))

    for _ in range(128):
        try:
            oracle.state()
            break
        except RuntimeError:
            oracle.run(1)
    oracle.tick(START_SELECT)
    while status()[1] != 1:
        oracle.tick(0)
    while status()[2] != wanted:
        oracle.tick(DOWN if status()[2] < wanted else UP)
        oracle.tick(0)
    oracle.tick(A)
    while status()[1] or status()[4] != 2:
        oracle.tick(0)
    oracle.tick(0, 60)
    size = oracle.lib.retro_serialize_size()
    state = ctypes.create_string_buffer(size)
    assert oracle.lib.retro_serialize(state, size)
    return state.raw


def visit(oracle, sym, off, state, scene, place):
    """The picture of a scene's map, or None if the game did not get there."""
    world, cycles = symbol(sym, "g_world"), symbol(sym, "g_area_map_cycles")

    def write(name, kind, value):
        oracle.write(world + off[name], struct.pack("<" + kind, value))

    oracle.lib.retro_unserialize(ctypes.create_string_buffer(state, len(state)), len(state))
    before = oracle.read(world + off["w_scene"], 4)
    x, y, facing = place
    write("w_exit_scene", "H", scene)
    write("w_exit_x", "h", x)
    write("w_exit_y", "h", y)
    write("w_exit_facing", "B", facing)
    write("w_exit_fading", "B", 1)
    for _ in range(160):
        oracle.run(1)
        if oracle.read(world + off["w_scene"], 4) != before:
            break
    oracle.run(30)
    pointer = struct.unpack("<I", oracle.read(world + off["w_scene"], 4))[0]
    if struct.unpack("<H", oracle.read(pointer, 2))[0] != scene:
        return None
    oracle.write(world + off["w_explored"], b"\xff" * 240)
    oracle.write(cycles, bytes(4))
    for name in ("w_restoring", "w_closing", "w_light", "w_page"):
        write(name, "B", 0)
    write("w_return", "B", 15)
    write("w_opening", "B", 1)
    for _ in range(60):
        oracle.run(1)
        if oracle.read(cycles, 4) != bytes(4):
            return oracle.read(symbol(sym, "menu_cache"), SCREEN_WIDTH * SCREEN_HEIGHT)
    return None


def unmarked(picture, scene):
    """The exits beside drawn floor that have no green within a tile."""
    x, y, width, height = scene["box"]
    left, top = x >> 4, y >> 4
    columns = max(1, min(MAP_MAX_TILES, (x + width + 15) // 16 - left))
    rows = max(1, min(MAP_MAX_TILES, (y + height + 15) // 16 - top))
    cell = max(1, min(MAX_CELL, MAP_WIDTH // columns, MAP_HEIGHT // rows))
    map_left = MAP_LEFT + (MAP_WIDTH - columns * cell) // 2
    map_top = MAP_TOP + (MAP_HEIGHT - rows * cell) // 2
    for index, exit_ in enumerate(scene["exits"]):
        x0 = map_left + ((exit_[0] >> 4) - left - 1) * cell
        x1 = map_left + (((exit_[0] + exit_[2] + 15) >> 4) - left + 1) * cell
        y0 = map_top + ((exit_[1] >> 4) - top - 1) * cell
        y1 = map_top + (((exit_[1] + exit_[3] + 15) >> 4) - top + 1) * cell
        pixels = [
            picture[row * SCREEN_WIDTH + column]
            for row in range(max(TITLE_ROWS, y0), min(SCREEN_HEIGHT, y1))
            for column in range(max(0, x0), min(SCREEN_WIDTH, x1))
        ]
        if GREEN not in pixels and (FLOOR in pixels or INK in pixels):
            yield index


def check_rooms(job):
    """Failures and the number of rooms seen for every WORKERS-th room."""
    part, off = job
    sym, scenes = ROM.with_suffix(".sym"), read_scenes(off)
    places, failures = arrivals(scenes), []
    todo = [number for number, scene in scenes.items() if scene["exits"]][part::WORKERS]
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as directory:
        with GbaOracle(ROM, directory=directory) as oracle:
            oracle.load_battery_save(bytes(32768))
            state = enter_field(oracle, sym)
            for number in todo:
                x, y, width, height = scenes[number]["box"]
                tries = places.get(number, [])[:3] or [(x + width // 2, y + height // 2, 1)]
                drawn = (visit(oracle, sym, off, state, number, place) for place in tries)
                picture = next((each for each in drawn if each), None)
                if not picture:
                    failures.append(f"scene {number}: its map did not open")
                    continue
                for index in unmarked(picture, scenes[number]):
                    if (number, index) not in SHUT:
                        failures.append(f"scene {number}: exit {index} has no mark")
    return failures, len(todo)


def main():
    off = offsets()
    with ProcessPoolExecutor(WORKERS) as pool:
        results = list(pool.map(check_rooms, [(part, off) for part in range(WORKERS)]))
    failures = [line for lines, _ in results for line in lines]
    print("\n".join(failures))
    print(f"{sum(count for _, count in results)} rooms, {len(failures)} without a mark")
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
