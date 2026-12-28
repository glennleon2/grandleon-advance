"""Verify the developer checkpoint UI using ordinary GBA controller input.

The cartridge owns all state preparation. This frontend only reads game RAM,
video and battery data; it never injects events, positions, HP or story flags.
Isolated checkpoint coverage does not establish an uninterrupted story route.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import struct
import subprocess

import toolpath  # noqa: F401
import host
from cartridge import GAME, GAME_ELF, GAME_SYMBOLS
from checkpoints import CATALOG_PATH, KINDS, load_catalog, prepare_named_save
from early_scene_test import SceneProbe
from emulator_test import ROOT, emulator_lock, symbol
from gba_oracle import GbaOracle

A, B, SELECT, START, RIGHT, LEFT, UP, DOWN, R, L = (1 << i for i in range(10))
DEVELOPER_MAGIC = 0x4445564D
READY, FAILED = 2, 3


def symbol_span(name, elf_path=None):
    """Read the linked object's exact size; never guess C structure offsets."""
    result = subprocess.run(
        [
            str(host.arm_tool("nm")),
            "-S",
            "--defined-only",
            str(elf_path or GAME_ELF),
        ],
        check=True,
        capture_output=True,
        text=True,
    )
    for line in result.stdout.splitlines():
        fields = line.split()
        if len(fields) == 4 and fields[3] == name:
            address, size = int(fields[0], 16), int(fields[1], 16)
            if not 0x02000000 <= address < address + size <= 0x02040000:
                raise ValueError(f"{name} is outside EWRAM")
            return address, size
    raise ValueError(f"Cannot find linked size for {name}")


def compiled_catalog(rom_path=None, symbol_path=None):
    """Decode the actual cartridge's immutable checkpoint records, not generated C.

    CtCheckpoint is44 bytes in the ARM ABI; patch and step records are4/6.
    Every pointer is range checked against this exact ROM before dereference.
    """
    rom_path = Path(rom_path or GAME)
    symbol_path = Path(symbol_path or GAME_SYMBOLS)
    rom = rom_path.read_bytes()

    def read(address, size):
        offset = address - 0x08000000
        if offset < 0 or offset + size > len(rom):
            raise ValueError("Compiled checkpoint pointer outside cartridge")
        return rom[offset : offset + size]

    def string(address):
        data = read(address, min(2048, 0x08000000 + len(rom) - address))
        end = data.find(b"\0")
        if end < 0:
            raise ValueError("Unterminated compiled checkpoint string")
        return data[:end].decode("latin-1")

    count = struct.unpack("<I", read(symbol(symbol_path, "ct_checkpoint_count"), 4))[0]
    if not 1 <= count <= 255:
        raise ValueError("Invalid compiled checkpoint count")
    table = symbol(symbol_path, "ct_checkpoints")
    rows = []
    kinds = {v: k for k, v in KINDS.items()}
    for index in range(count):
        values = struct.unpack("<III4H7BxIIH4B2x", read(table + index * 44, 44))
        row = dict(
            zip(
                (
                    "scene",
                    "x",
                    "y",
                    "previous_scene",
                    "facing",
                    "story",
                    "previous_x",
                    "previous_y",
                    "era",
                    "plane",
                    "rng",
                ),
                values[3:14],
            )
        )
        row.update(zip(("id", "label", "description"), (string(address) for address in values[:3])))
        patches, steps, timeout, patch_count, step_count, intro, level = values[14:]
        row.update(timeout=timeout, intro=bool(intro), level=level, global_={}, system={}, steps=[])
        for p in range(patch_count):
            offset, space, value = struct.unpack("<HBB", read(patches + p * 4, 4))
            if space not in (1, 2):
                raise ValueError("Invalid compiled checkpoint patch space")
            row["global_" if space == 1 else "system"][str(offset)] = value
        row["global"] = row.pop("global_")
        for s in range(step_count):
            keys, frames, kind = struct.unpack("<HHBx", read(steps + s * 6, 6))
            if kind not in kinds:
                raise ValueError("Invalid compiled checkpoint input kind")
            row["steps"].append(dict(keys=keys, frames=frames, kind=kinds[kind]))
        roster = [row["system"].get(str(0x2980 + i), 128) for i in range(9)]
        row["party"] = [pc for pc in roster[:3] if pc < 7]
        if any(pc < 7 for pc in roster[3:]):
            row["reserve"] = [pc for pc in roster[3:] if pc < 7]
        rows.append(row)
    raw = dict(
        version=1,
        baseline=dict(
            description="Exact immutable checkpoint records decoded from the tested cartridge.",
            global_={},
            system={},
        ),
        checkpoints=rows,
    )
    raw["baseline"]["global"] = raw["baseline"].pop("global_")
    return raw, dict(
        count=count,
        record_bytes=44,
        table_address=hex(table),
        rom_sha256=hashlib.sha256(rom).hexdigest(),
        symbol_sha256=hashlib.sha256(symbol_path.read_bytes()).hexdigest(),
        authority="Actual compiled cartridge bytes and linked symbol addresses; no generated-source assumptions",
    )


def run(
    base_save=None, catalog_path=CATALOG_PATH, rom_path=None, output_dir=None, skip_magus=False
):
    rom_path = Path(rom_path or GAME)
    output_dir = Path(output_dir or ROOT / "build")
    (output_dir / "previews").mkdir(parents=True, exist_ok=True)
    catalog_path = Path(catalog_path)
    catalog = load_catalog(catalog_path)
    excluded = {
        index for index, entry in enumerate(catalog) if skip_magus and entry["scene"] == 172
    }
    by_id = {entry["id"]: index for index, entry in enumerate(catalog)}
    checks, captures, loaded = [], [], set()

    def check(condition, label):
        if not condition:
            raise AssertionError(label)
        checks.append(label)

    with emulator_lock(wait_seconds=240):
        symbols = rom_path.with_suffix(".sym")
        actual, compiled_identity = compiled_catalog(rom_path=rom_path, symbol_path=symbols)
        # Compiled rows are already flattened: story replay and vehicle records
        # were applied by validation before generation, so compare them directly.
        actual_rows = [
            dict(
                row,
                reserve=row.get("reserve", []),
                **{key: {int(k): v for k, v in row[key].items()} for key in ("global", "system")},
            )
            for row in actual["checkpoints"]
        ]
        expected_rows = [dict(row, system={**row["system"], **row["vehicle"]}) for row in catalog]
        check(
            len(catalog) == len(actual_rows),
            "Selected catalog count matches the immutable compiled cartridge table",
        )
        fields = (
            "id",
            "label",
            "description",
            "scene",
            "x",
            "y",
            "previous_scene",
            "facing",
            "story",
            "previous_x",
            "previous_y",
            "era",
            "plane",
            "rng",
            "timeout",
            "intro",
            "level",
            "party",
            "reserve",
            "global",
            "system",
            "steps",
        )
        for row, compiled in zip(expected_rows, actual_rows):
            check(
                all(row.get(field, []) == compiled.get(field, []) for field in fields),
                row["id"]
                + ": every catalog string, parameter, persistent patch and input step matches compiled ROM bytes",
            )
        ui_address = symbol(symbols, "g_developer_debug")
        boot_address = symbol(symbols, "g_boot_debug")
        battle_address = symbol(symbols, "g_battle_debug")
        flame_count_address = symbol(symbols, "stage_flame_count")
        world_address, world_size = symbol_span("g_world", rom_path.with_suffix(".elf"))
        with GbaOracle(rom_path) as o:
            # A patterned chip catches even a single unintended persistent
            # write. An explicit real battery image can be supplied as well.
            initial_chip = (
                Path(base_save).read_bytes()
                if base_save
                else bytes((index * 37 + 11) & 255 for index in range(32768))
            )
            o.load_battery_save(initial_chip)
            for _ in range(128):
                try:
                    o.state()
                    break
                except RuntimeError:
                    o.run(1)
            else:
                raise AssertionError("Cartridge did not initialize its debug mailbox")

            def ui():
                words = struct.unpack("<8I", o.read(ui_address, 32))
                if words[0] != DEVELOPER_MAGIC:
                    raise AssertionError(
                        "Missing developer UI mailbox; build without --no-debug-menu"
                    )
                return words

            def boot():
                return struct.unpack("<16I", o.read(boot_address, 64))

            def battle():
                return struct.unpack("<32I", o.read(battle_address, 128))

            def world():
                # Extras music-heard bits track the audio host, not game state.
                data = bytearray(o.read(world_address, world_size))
                music = o.opening()[31] + 0x2FF0 - world_address
                data[music : music + 9] = bytes(9)
                # EventVm.audio_ports: the sound driver's outputs; music plays on.
                data[0x60CD:0x60CF] = bytes(2)
                return bytes(data)

            def wait_for(predicate, label, limit=100):
                for _ in range(limit):
                    if predicate():
                        return
                    o.tick(0)
                raise AssertionError(f"{label}; status={o.status()}, ui={ui()}")

            def press(keys):
                o.tick(keys)

            def open_menu():
                press(START | SELECT)
                wait_for(lambda: ui()[1] == 1, "Start+Select did not open developer menu")
                check(
                    o.state()[5] == 10 and boot()[1] == 8,
                    "Developer UI has its own mode and boot phase",
                )

            def choose(index):
                for _ in range(len(catalog) + 1):
                    current = ui()[2]
                    if current == index:
                        return
                    press(DOWN if current < index else UP)
                raise AssertionError("Cannot select checkpoint with the D-pad")

            def wait_ready(index):
                entry = catalog[index]
                limit = int(entry.get("timeout", 1000)) + 100
                for _ in range(limit):
                    state, developer = o.state(), ui()
                    if state[26] or developer[4] == FAILED:
                        raise AssertionError(
                            f"Checkpoint {entry['id']} failed: {o.status()}, ui={developer}"
                        )
                    if not developer[1] and developer[4] == READY:
                        check(boot()[1] == 5, f"{entry['id']}: checkpoint enters native gameplay")
                        check(developer[3] == index, f"{entry['id']}: last-loaded index recorded")
                        check(state[25] == entry["scene"], f"{entry['id']}: original scene loaded")
                        loaded.add(index)
                        return
                    o.tick(0)
                raise AssertionError(f"Checkpoint {entry['id']} never became ready")

            def capture(label):
                o.tick(0, 2)
                path = output_dir / "previews" / f"emulator-debug-{label}.png"
                o.screenshot(path)
                captures.append(str(path))

            def persistent_view():
                state, view = o.state(), o.opening()
                vm = view[31]
                return (
                    state[25],
                    tuple(state[6:8]),
                    o.read(vm + 0x4000, 512),
                    o.read(vm + 0x2000, 0xFF0),
                )  # 2FF0: Extras music-heard bits, not preset state

            open_menu()
            check(
                ui()[5] == len(catalog), "UI and shared catalog contain the same checkpoint count"
            )
            check(ui()[3] == 0xFFFFFFFF, "Cold boot has no last-loaded checkpoint")
            old_boot = ui()[7]
            check(old_boot <= 2, "Chord opens during cold startup without replaying the title")
            capture("cold-menu")
            press(B)
            check(
                not ui()[1] and boot()[1] == old_boot,
                "Cancel restores the interrupted startup phase",
            )
            o.tick(0, 180)
            check(boot()[1] == 2, "Normal title continues after cancelling the cold-start menu")

            open_menu()
            o.tick(0, 2)
            title_menu_pixels = o.video
            check(
                len(set(title_menu_pixels[3])) > 3,
                "Developer menu renders visible text and panel colors",
            )
            press(B)
            o.tick(0, 30)
            check(boot()[1] == 2, "Cancelling the title menu restores title animation")
            open_menu()
            o.tick(0, 2)
            check(
                o.video == title_menu_pixels,
                "Reopening from title restores the complete menu image and palette",
            )
            capture("title-reopened")
            accent_index = next(
                index for index, entry in enumerate(catalog) if entry["label"] == "Boss: Mayoné"
            )
            choose(accent_index)
            o.tick(0, 12)
            press(DOWN)
            o.tick(0, 12)
            capture("description-accent-cleared")
            scrolled_menu_pixels = o.video
            press(B)
            o.tick(0, 8)
            open_menu()
            o.tick(0, 12)
            check(
                o.video == scrolled_menu_pixels,
                "Description redraw clears the previous name's accent above the text origin",
            )
            choose(0)
            press(UP)
            check(ui()[2] == len(catalog) - 1, "Up wraps to the last checkpoint")
            press(DOWN)
            check(ui()[2] == 0, "Down wraps to the first checkpoint")
            press(R)
            check(ui()[2] == min(6, len(catalog) - 1), "R advances six checkpoint rows")
            press(L)
            check(ui()[2] == 0, "L returns six checkpoint rows")
            o.tick(DOWN, 12)
            check(ui()[2] == 1, "Held direction selects once until released")
            field_index = by_id["fair"]
            choose(field_index)
            check(
                ui()[3] == 0xFFFFFFFF, "No checkpoint is marked loaded after title-only navigation"
            )
            press(START)
            wait_ready(field_index)
            check(
                ui()[3] == field_index,
                "Start loads the selected row when no checkpoint was loaded before",
            )
            o.tick(0, 4)
            fresh = persistent_view()
            capture("fair")
            press(RIGHT)
            open_menu()
            field_resume = persistent_view()
            frozen = world()
            choose((field_index + 1) % len(catalog))
            o.tick(0, 30)
            check(
                world() == frozen,
                "Field world remains byte-identical while navigating developer UI",
            )
            press(B)
            check(not ui()[1] and o.state()[5] != 10, "B resumes field play")
            check(
                persistent_view() == field_resume,
                "Cancelling field menu preserves scene, position, story and party resources",
            )

            open_menu()
            choose((field_index + 1) % len(catalog))
            press(START)
            wait_ready(field_index)
            o.tick(0, 4)
            check(
                persistent_view() == fresh,
                "Start resets the last loaded checkpoint even when another row is selected",
            )

            for name in ("gato", "blue-imps"):
                index = by_id[name]
                open_menu()
                choose(index)
                press(A)
                wait_ready(index)
                state, vector = o.state(), battle()
                check(
                    state[5] == 5 and vector[1] in (1, 2),
                    f"{name}: ordinary source event preparation enters a real native encounter",
                )
                check(
                    bool(vector[10] & 7) and bool(vector[10] & 0x7F8),
                    f"{name}: original party and enemy combatants are present",
                )
                capture(name)
                open_menu()
                frozen = world()
                original_scene, original_position = o.state()[25], o.state()[6:8]
                original_actions = battle()[3:5]
                choose((index + 1) % len(catalog))
                o.tick(0, 30)
                check(
                    world() == frozen,
                    f"{name}: battle state freezes byte-for-byte in developer menu",
                )
                press(B)
                check(
                    not ui()[1] and o.state()[5] == 5,
                    f"{name}: cancelling developer menu returns to the encounter",
                )
                check(
                    o.state()[25] == original_scene and o.state()[6:8] == original_position,
                    f"{name}: battle cancellation preserves original map and player position",
                )
                # No command is committed during the frozen menu interval.
                check(
                    all(after >= before for before, after in zip(original_actions, battle()[3:5])),
                    f"{name}: cancelling retains battle action history",
                )

            # The remaining presets all enter through original map/event
            # initialization; record each one separately from the battle routes.
            for index, entry in enumerate(catalog):
                if index in loaded or index in excluded:
                    continue
                open_menu()
                choose(index)
                press(A)
                wait_ready(index)
                capture(entry["id"])
                state, view = o.state(), o.opening()
                check(
                    not state[26] and not view[30],
                    f"{entry['id']}: original initializer runs without VM fault or content frontier",
                )
                if entry["id"] == "boss-dream-devourer":
                    check(
                        not o.read(flame_count_address, 1)[0],
                        "The Dream Devourer's stage has none of the Magus room's flames",
                    )
            check(
                loaded == set(range(len(catalog))) - excluded,
                "Every selected checkpoint loads through the visible developer menu",
            )

            mobility = None
            if "cathedral-save" in by_id:
                # Record this independently of menu-loading correctness. The
                # earlier compiled672px preset overlaps the save-circle body;
                # the working source fixes the approach to656 for a later build.
                index = by_id["cathedral-save"]
                open_menu()
                choose(index)
                press(A)
                wait_ready(index)
                o.tick(0, 32)
                start = list(o.state()[6:8])
                attempts = []
                for key in (UP, LEFT, RIGHT, DOWN):
                    o.tick(key, 8)
                    o.tick(0, 2)
                    position = list(o.state()[6:8])
                    attempts.append(dict(keys=key, position=position))
                    if position != start:
                        break
                mobility = dict(
                    checkpoint="cathedral-save",
                    start=start,
                    attempts=attempts,
                    can_walk_away=any(attempt["position"] != start for attempt in attempts),
                )
                capture("cathedral-save-mobility")

            check(
                o.battery_save() == initial_chip,
                "Opening, cancelling, loading and resetting checkpoints leave every battery byte unchanged",
            )
            check(
                hashlib.sha256(o.rom_path.read_bytes()).hexdigest() == o.system["rom_sha256"],
                "Tested cartridge still matches the launch hash",
            )
            report = dict(
                passed=len(checks),
                checks=checks,
                captures=captures,
                catalog=[entry["id"] for entry in catalog],
                excluded_encounters=[catalog[index]["id"] for index in sorted(excluded)],
                catalog_path=str(catalog_path.resolve()),
                catalog_sha256=hashlib.sha256(catalog_path.read_bytes()).hexdigest(),
                compiled_catalog=compiled_identity,
                checkpoint_mobility=mobility,
                known_checkpoint_limitations=(
                    [
                        "Compiled cathedral-save atY672 overlaps the original save-circle NPC; source approach is corrected toY656 pending a later build."
                    ]
                    if mobility and not mobility["can_walk_away"]
                    else []
                ),
                battery_sha256=hashlib.sha256(initial_chip).hexdigest(),
                rom_sha256=o.system["rom_sha256"],
                core_sha256=o.system["core_sha256"],
                input="Ordinary controller buttons only; live game state and video read only",
                scope="Developer scenario loading, reset, cancel and original battle entry; not story progression",
            )
        # A new emulator consumes the host export through genuine Continue.
        # mGBA's libretro core is process-global, so the first instance must
        # close before constructing this second one.
        canonical, provenance = prepare_named_save("gato")
        with GbaOracle(rom_path) as saved:
            saved.load_battery_save(canonical)
            probe = SceneProbe(saved, boot_address)
            probe.start_menu()
            saved.tick(A)
            saved.tick(0, 4)
            state, view = probe.clean(), saved.opening()
            vm = view[31]
            check(
                state[25] == catalog[by_id["gato"]]["scene"],
                "Canonical exported Gato save cold-boots through genuine Continue",
            )
            check(
                saved.read(vm + 0x2980, 3) == bytes((0, 1, 128)),
                "Canonical Continue restores Crono and Marle without stale roster members",
            )
            check(
                view[2] == 8 and view[7] == 400,
                "Canonical Continue restores catalog story and fresh new-game gold",
            )
            body = canonical[24 : 24 + 4704]
            for character in range(2):
                offset = 0x603 + character * 80
                check(
                    saved.read(vm + 0x2000 + offset, 8) == body[608 + offset : 608 + offset + 8],
                    f"Canonical Continue restores member{character} HP/MP from original new-game sheets",
                )
            check(
                saved.battery_save() == canonical,
                "Loading the canonical exported fixture leaves its FRAM journal unchanged",
            )
            saved.tick(0, 2)
            path = output_dir / "previews/emulator-debug-canonical-continue.png"
            saved.screenshot(path)
            captures.append(str(path))
            report["canonical_continue"] = provenance
        report["passed"] = len(checks)
        path = output_dir / "debug-menu-test-report.json"
        path.write_text(json.dumps(report, indent=2) + "\n")
        print(
            json.dumps(dict(passed=len(checks), report=str(path), rom_sha256=report["rom_sha256"]))
        )
        return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--base-save", type=Path, help="Optional native 32 KiB battery image to preserve"
    )
    parser.add_argument(
        "--catalog",
        type=Path,
        default=CATALOG_PATH,
        help="Catalog JSON to compare byte-for-byte with the compiled checkpoint table",
    )
    parser.add_argument("--rom", type=Path, help="Cartridge with matching ELF and symbol files")
    parser.add_argument("--out", type=Path, help="Directory for replay report and captures")
    parser.add_argument(
        "--skip-magus",
        action="store_true",
        help="Omit the redesigned scene-172 encounter; still verify its compiled catalog bytes",
    )
    args = parser.parse_args()
    run(args.base_save, args.catalog, args.rom, args.out, args.skip_magus)
