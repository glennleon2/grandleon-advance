"""Compare Golem Boss's countdown, attack reactions, defeat and field return.

The original reference is a prepared SRAM encounter, not an earned Blackbird
route. Native system bytes are seeded once before staging. Both combats and
their exits then use ordinary controller inputs and read-only observation.
Attack modes additionally exercise fear reactions and early player defeat.
"""

import argparse
import json
from pathlib import Path
import struct

import toolpath  # noqa: F401
from cartridge import GAME
from roms import snes_rom
import battle_field_regression
from battle_route_test import A, FRAME_CYCLES, RUNNING, VICTORY, BattleProbe
from boss_snes_reference import sample
from combat_inventory import inventory_enemy
from emulator_test import ROOT, emulator_lock, symbol
from extract_assets import read_rom
from gba_oracle import GbaOracle
from golem_boss_source_reference import record as record_reference
from r_series_route_test import require
from snes_oracle import SnesOracle
from stage_pacing import enter_checkpoint, poke

PASSIVE_LIMIT = 14000
RETURN_LIMIT = 12000
PRESS_PERIOD = 20
ENEMY_SEAT = 3
EXTRA_LAYOUT = {
    "unit_ai_pc": "(unsigned)&((CtBattleUnit*)0)->ai.pc",
    "box": "(unsigned)&((CtBattle*)0)->box",
}


def resources(system):
    """Read persistent rewards and level growth from the original system layout."""
    sheets = [
        system[0x600 + character * 80 : 0x600 + (character + 1) * 80] for character in range(7)
    ]
    return dict(
        gold=int.from_bytes(system[0xC53:0xC56], "little"),
        xp=[int.from_bytes(sheet[0x13:0x16], "little") for sheet in sheets],
        tp=[int.from_bytes(sheet[0x16:0x19], "little") for sheet in sheets],
        levels=[sheet[18] for sheet in sheets],
        next_xp=[int.from_bytes(sheet[0x2B:0x2D], "little") for sheet in sheets],
        max_hp=[int.from_bytes(sheet[5:7], "little") for sheet in sheets],
        max_mp=[int.from_bytes(sheet[9:11], "little") for sheet in sheets],
    )


def source_episode(reference, directory, mode="passive"):
    oracle = SnesOracle(snes_rom())
    try:
        oracle.load(reference / "prepared-source-encounter.state")
        initial_resources = resources(oracle.wram()[0x2000:0x3000])
        memory = oracle.lib.retro_get_memory_data(2)
        edges = []
        previous = None
        hp_zero = None
        for frame in range(PASSIVE_LIMIT):
            oracle.run(1, ["A"] if mode != "passive" and frame % 6 == 0 else [])
            row = sample(memory)
            key = (row["battle"], row["ai_cursors"][0], row["hp"][ENEMY_SEAT])
            if key != previous:
                edges.append(dict(frame=frame, battle=key[0], pc=key[1], hp=key[2]))
                previous = key
            if not key[2] and hp_zero is None:
                hp_zero = frame
            if frame > 200 and not row["battle"]:
                break
        require(hp_zero is not None, "Original encounter reaches zero boss HP")
        if mode == "early-defeat":
            require(edges[-1]["pc"] < 0xC81A, "Original player defeat precedes scripted departure")
        else:
            require(edges[-1]["pc"] == 0xC81A, "Original normal program reaches its departure end")
        for frame in range(RETURN_LIMIT):
            oracle.run(1, ["A"] if frame % PRESS_PERIOD == 0 else [])
            if oracle.status()["scene"] != 363:
                break
        require(oracle.status()["scene"] == 271, "Original return reaches scene 271")
        oracle.save(directory / "source-field-return")
        return dict(
            identity=oracle.system,
            edges=edges,
            hp_zero=hp_zero,
            final=oracle.status(),
            initial_resources=initial_resources,
            final_resources=resources(oracle.wram()[0x2000:0x3000]),
        )
    finally:
        oracle.close()


def native_episode(rom, reference, directory, mode="passive"):
    previous_layout = battle_field_regression.LAYOUT.copy()
    try:
        battle_field_regression.LAYOUT.update(EXTRA_LAYOUT)
        offsets = battle_field_regression.layout(rom)
    finally:
        battle_field_regression.LAYOUT.clear()
        battle_field_regression.LAYOUT.update(previous_layout)
    symbols = rom.with_suffix(".sym")
    battle_address = symbol(symbols, "g_battle_debug")
    battle_state = symbol(symbols, "g_world") + offsets["battle"]
    cursor = battle_state + ENEMY_SEAT * offsets["unit_size"] + offsets["unit_ai_pc"]
    with GbaOracle(rom) as oracle:
        enter_checkpoint(oracle, symbol(symbols, "g_developer_debug"), "boss-golem-boss")
        memory = (reference / "prepared-source-room.wram").read_bytes()
        vm = oracle.opening()[31]
        poke(oracle, vm + 0x2000, memory[0x2000:0x3000])
        poke(oracle, vm + 0x27, memory[0x27:0x28])
        initial_resources = resources(oracle.read(vm + 0x2000, 4096))
        edges = []
        previous = None
        intro = None
        hp_zero = None
        probe = None
        for frame in range(PASSIVE_LIMIT):
            keys = A if mode != "passive" and frame % 6 == 0 else 0
            if probe:
                probe.tick(keys)
            else:
                oracle.tick(keys)
            battle = struct.unpack("<32I", oracle.read(battle_address, 128))
            key = (
                battle[1],
                int.from_bytes(oracle.read(cursor, 2), "little"),
                oracle.read(battle_state + offsets["box"], 1)[0],
                battle[19] & 65535,
            )
            if key != previous:
                edges.append(dict(frame=frame, phase=key[0], pc=key[1], box=key[2], hp=key[3]))
                previous = key
            if battle[1] == 1 and intro is None:
                intro = frame
            if battle[1] == RUNNING and probe is None:
                probe = BattleProbe(oracle, require, symbols=symbols)
            if probe and not key[3] and hp_zero is None:
                hp_zero = frame
            if probe and battle[1] != RUNNING:
                break
        require(probe is not None and battle[1] == VICTORY, "Native passive route ends in victory")
        require(hp_zero is not None, "Native encounter reaches zero boss HP")
        messages = [
            edge["box"]
            for index, edge in enumerate(edges)
            if edge["box"] and (not index or edge["box"] != edges[index - 1]["box"])
        ]
        for frame in range(RETURN_LIMIT):
            probe.tick(A if frame % PRESS_PERIOD == 0 else 0)
            if oracle.state()[25] != 363:
                break
        require(oracle.state()[25] == 271, "Native return reaches scene 271")
        require(probe.maxima["frame_delta"] <= 1, "Passive fight misses no display commits")
        require(
            probe.maxima["net_plus_irq_cycles"] <= FRAME_CYCLES, "Passive fight holds frame budget"
        )
        oracle.screenshot(directory / "native-field-return.png")
        return dict(
            identity=oracle.system,
            edges=edges,
            messages=messages,
            intro=intro,
            hp_zero=hp_zero,
            maxima=probe.maxima,
            final=oracle.status(),
            initial_resources=initial_resources,
            final_resources=resources(oracle.read(vm + 0x2000, 4096)),
        )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=GAME)
    parser.add_argument("--reference", type=Path, default=ROOT / "build/boss-golem-boss-source")
    parser.add_argument("--out", type=Path, default=ROOT / "build/golem-boss-route")
    parser.add_argument("--mode", choices=("passive", "attacks", "early-defeat"), default="passive")
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    if not (args.reference / "prepared-reference.json").exists():
        record_reference(args.reference)
    metadata = json.loads((args.reference / "prepared-reference.json").read_text())
    require(
        metadata["prepared_reference"]
        and not metadata["post_boot_memory_writes"]
        and not metadata["source"]["rom_patches"],
        "Source fixture is explicitly prepared and unpatched",
    )
    program = inventory_enemy(read_rom(), 0xF3)
    normal = next(section for section in program["sections"] if section["mode"] == "normal")
    expected = []
    for action in normal["actions"]:
        data = bytes.fromhex(action["hex"])
        if data[0] == 0x0F:
            expected.append(data[1])
        elif data[0] == 0x0D and data[2]:
            expected.append(data[2])
    source = source_episode(args.reference, args.out, args.mode)
    with emulator_lock(wait_seconds=60):
        native = native_episode(args.rom.resolve(), args.reference, args.out, args.mode)
    normal_messages = [message for message in native["messages"] if message != 0xDC]
    require(
        normal_messages == expected, "Every original countdown and fear message appears in order"
    )
    if args.mode != "passive":
        require(0xDC in native["messages"], "Attacks exercise the original fear reaction")
        require(
            native["messages"].index(0xDC) > native["messages"].index(0xDB),
            "Fear reactions begin after the original turn-count flag",
        )
    rom = read_rom()
    reward_offset = program["rewards"]["rom_offset"]
    expected_gold = (
        int.from_bytes(rom[reward_offset + 2 : reward_offset + 4], "little")
        if args.mode == "early-defeat"
        else 0
    )
    for name, episode in [("Original", source), ("Native", native)]:
        before, after = episode["initial_resources"], episode["final_resources"]
        require(
            after["gold"] - before["gold"] == expected_gold,
            f"{name} gold distinguishes player defeat from scripted departure",
        )
        if args.mode != "early-defeat":
            require(after["xp"] == before["xp"], f"{name} scripted departure awards no experience")
    require(
        source["initial_resources"] == native["initial_resources"],
        "Reward fixtures start identically",
    )
    require(
        source["final_resources"] == native["final_resources"],
        "Original and native gold, all seven XP/TP totals and level growth match",
    )
    timing_delta = native["hp_zero"] - native["intro"] - source["hp_zero"]
    report = dict(
        scope=f"Prepared {args.mode} route; complete effect-frame parity unverified",
        mode=args.mode,
        source=source,
        native=native,
        expected_messages=expected,
        departure_timing_delta=timing_delta,
        full_phase_parity=False,
    )
    (args.out / "report.json").write_text(json.dumps(report, indent=2) + "\n")
    print(
        json.dumps(
            dict(
                messages=len(expected),
                departure_timing_delta=timing_delta,
                peak_cycles=native["maxima"]["net_plus_irq_cycles"],
                native_scene=native["final"]["scene"],
                source_scene=source["final"]["scene"],
            )
        )
    )


if __name__ == "__main__":
    main()
