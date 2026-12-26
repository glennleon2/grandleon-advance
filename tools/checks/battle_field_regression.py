"""Replay sewer and Lab 16 encounters and isolate multipart hit-flash rendering."""

import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess

import toolpath  # noqa: F401
import host
from cartridge import GAME
from checkpoints import get_checkpoint
from emulator_test import ROOT, emulator_lock, symbol
from gba_oracle import GbaOracle
from native_layout import ElfLayout
from stage_pacing import enter_checkpoint, poke
from test_battle_wall_rom import source_properties

LAYOUT = {
    "unit_size": "sizeof(CtBattleUnit)",
    "unit_actor": "(unsigned)&((CtBattleUnit*)0)->actor",
    "unit_id": "(unsigned)&((CtBattleUnit*)0)->id",
    "unit_present": "(unsigned)&((CtBattleUnit*)0)->present",
    "unit_flash": "(unsigned)&((CtBattleUnit*)0)->flash",
    "unit_flash_id": "(unsigned)&((CtBattleUnit*)0)->flash_id",
    "unit_mode": "(unsigned)&((CtBattleUnit*)0)->movement.mode",
    "battle": "(unsigned)&((WorldState*)0)->battle",
    "actors": "(unsigned)&((EventVm*)0)->actors",
    "actor_size": "sizeof(EventActor)",
    "arena": "(unsigned)&((CtBattle*)0)->arena_x",
}


def layout(rom):
    elf = rom.with_suffix(".elf")
    ElfLayout(elf).verify_cartridge(rom.read_bytes())
    expression = 'printf "CTA_LAYOUT' + " %u" * len(LAYOUT) + '\\n", ' + ", ".join(LAYOUT.values())
    result = subprocess.run(
        [
            str(host.arm_tool("gdb")),
            "-nx",
            "-batch",
            "-q",
            str(elf),
            "-ex",
            expression,
        ],
        check=True,
        capture_output=True,
        text=True,
    )
    match = re.search(r"CTA_LAYOUT ([0-9 ]+)", result.stdout)
    if not match:
        raise AssertionError(result.stdout + result.stderr)
    return dict(zip(LAYOUT, map(int, match[1].split())))


def combatants(oracle, addresses, offsets):
    battle = addresses["g_world"] + offsets["battle"]
    vm = oracle.opening()[31]
    result = []
    for seat in range(11):
        data = oracle.read(battle + seat * offsets["unit_size"], offsets["unit_size"])
        if not data[offsets["unit_present"]]:
            continue
        actor = data[offsets["unit_actor"]]
        raw = oracle.read(
            vm + offsets["actors"] + actor * offsets["actor_size"], offsets["actor_size"]
        )
        result.append(
            dict(
                seat=seat,
                id=data[offsets["unit_id"]],
                actor=actor,
                mode=data[offsets["unit_mode"]],
                xy=list(struct.unpack_from("<hh", raw)),
            )
        )
    return result


def wait_battle(oracle, addresses, checkpoint):
    for _ in range(get_checkpoint(checkpoint)["timeout"] + 200):
        state = oracle.state()
        ui = struct.unpack("<8I", oracle.read(addresses["g_developer_debug"], 32))
        phase = int.from_bytes(oracle.read(addresses["g_battle_debug"] + 4, 4), "little")
        if state[26] or ui[4] == 3 or phase == 5:
            raise AssertionError((checkpoint, oracle.status(), ui))
        if phase == 2 and ui[4] == 2:
            return
        oracle.tick(0)
    raise AssertionError((checkpoint, "No running battle", oracle.status()))


def terrain_grid(oracle, addresses, offsets):
    battle = addresses["g_world"] + offsets["battle"]
    x, y = struct.unpack("<hh", oracle.read(battle + offsets["arena"], 4))
    records = source_properties(212)
    expected = []
    for row in range(16):
        for column in range(16):
            border = row < 2 or row >= 13 or column < 2 or column >= 14
            record = records[((y >> 4) + row) * 64 + (x >> 4) + column]
            expected.append(0xC0 if border else (record[1] & 0x80) | ((record[2] & 0x80) >> 1))
    actual = oracle.read(addresses["g_battle_grid"], 256)
    return dict(
        arena=[x, y],
        mismatches=sum(a != b for a, b in zip(actual, expected)),
        source_wall_cells=sum(bool(value & 0x80) for value in expected),
        actual_sha256=hashlib.sha256(actual).hexdigest(),
        expected_sha256=hashlib.sha256(bytes(expected)).hexdigest(),
    )


def run(rom, out, baseline=False):
    out.mkdir(parents=True, exist_ok=True)
    offsets = layout(rom)
    symbols = rom.with_suffix(".sym")
    names = (
        "g_world",
        "g_developer_debug",
        "g_battle_debug",
        "g_battle_grid",
        "palette_sprite",
        "actor_palettes",
        "g_scene_load_profile",
        "g_present_debug",
        "g_frame_costs",
    )
    addresses = {name: symbol(symbols, name) for name in names}
    results = []
    checkpoints = (
        ("lab16-west", "boss-mother-brain")
        if baseline
        else ("boss-krawlie", "lab16-west", "boss-mother-brain")
    )
    for checkpoint in checkpoints:
        with GbaOracle(rom, directory=out / (checkpoint + "-frontend")) as oracle:
            enter_checkpoint(oracle, addresses["g_developer_debug"], checkpoint)
            if checkpoint == "lab16-west":
                oracle.tick(0, 10)
                for keys, frames in (
                    (16, 8),
                    (16, 32),
                    (64, 16),
                    (16, 16),
                    (64, 16),
                    (16, 128),
                    (64, 128),
                    (16, 32),
                    (64, 16),
                ):
                    oracle.tick(keys, frames)
                    if int.from_bytes(oracle.read(addresses["g_battle_debug"] + 4, 4), "little"):
                        break
            wait_battle(oracle, addresses, checkpoint)
            units = combatants(oracle, addresses, offsets)
            case = dict(
                checkpoint=checkpoint,
                status=oracle.status(),
                units=units,
                load_cycles=list(
                    struct.unpack("<6I", oracle.read(addresses["g_scene_load_profile"], 24))
                ),
            )
            if checkpoint == "boss-krawlie":
                assert oracle.state()[25] == 236 and any(
                    unit["id"] == 4 for unit in units if unit["seat"] >= 3
                )
            if checkpoint == "lab16-west":
                case["grid"] = terrain_grid(oracle, addresses, offsets)
                if not baseline:
                    assert case["grid"]["mismatches"] == 0, case["grid"]
                peak = 0
                for update in range(600):
                    oracle.tick(0)
                    serial = int.from_bytes(oracle.read(addresses["g_present_debug"], 4), "little")
                    cost = struct.unpack(
                        "<5I", oracle.read(addresses["g_frame_costs"] + (serial & 31) * 20, 20)
                    )
                    peak = max(peak, cost[0] + cost[3])
                    assert not oracle.state()[26]
                case["peak_work_and_irq_cycles"] = peak
                case["units_after_idle"] = combatants(oracle, addresses, offsets)
            oracle.tick(0, 3)
            oracle.screenshot(out / (checkpoint + ".png"))
            if checkpoint == "boss-mother-brain":
                primary = next(unit for unit in units if unit["id"] == 190)
                body = next(unit for unit in units if unit["id"] == 191)
                battle = addresses["g_world"] + offsets["battle"]
                base = battle + primary["seat"] * offsets["unit_size"]
                poke(oracle, base + offsets["unit_flash"], b"\x0c")
                poke(oracle, base + offsets["unit_flash_id"], b"\x00")
                oracle.tick(0, 3)
                count = int.from_bytes(oracle.read(addresses["actor_palettes"], 4), "little")
                keys = struct.unpack(
                    "<" + "I" * count, oracle.read(addresses["palette_sprite"], count * 4)
                )
                colors = {}
                for part in (primary, body):
                    key = 0x20000 | part["actor"]
                    if key in keys:
                        colors[str(part["id"])] = oracle.read(
                            0x05000200 + keys.index(key) * 32, 32
                        ).hex()
                case["flash_palettes"] = colors
                case["flash_fixture"] = (
                    "Only the named actor flash counter/selector are changed in isolated emulator RAM."
                )
                if not baseline:
                    assert len(colors) == 2 and colors["190"] == colors["191"], colors
                oracle.screenshot(out / (checkpoint + "-flash.png"))
            results.append(case)
    report = dict(
        rom_sha256=hashlib.sha256(rom.read_bytes()).hexdigest(), layout=offsets, cases=results
    )
    (out / "report.json").write_text(json.dumps(report, indent=2) + "\n")
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=GAME)
    parser.add_argument("--out", type=Path, default=ROOT / "build/battle-field-regression")
    parser.add_argument("--baseline", action="store_true")
    args = parser.parse_args()
    with emulator_lock(wait_seconds=240):
        print(json.dumps(run(args.rom, args.out, args.baseline), indent=2))
