"""Verify the native Factory encounter, six robot eliminations and field return.

The checkpoint prepares the powered Factory entry. Afterwards ordinary walking,
dialogue, attacks and Potion menus drive the original events and combat.
This proves native completion, not matched complete SNES phase parity.
"""

import argparse
import hashlib
import json
from pathlib import Path
import struct

import toolpath  # noqa: F401
from cartridge import GAME
from battle_route_test import A, FRAME_CYCLES, RUNNING, VICTORY, BattleProbe
from cathedral_dungeon_route_test import QuestRunner
from checkpoints import get_checkpoint
from emulator_test import ROOT, emulator_lock, symbol
from gba_oracle import GbaOracle
from stage_pacing import enter_checkpoint

ROBOT_SEATS = (3, 4, 7, 8, 9, 10)
COMBAT_LIMIT = 22000
FIELD_RETURN_LIMIT = 12000
ATTACK_PERIOD = 6
DIALOGUE_PERIOD = 20


def require(condition, description):
    if not condition:
        raise AssertionError(description)


def replay(rom, directory):
    directory.mkdir(parents=True, exist_ok=True)
    symbols = rom.with_suffix(".sym")
    debug = symbol(symbols, "g_developer_debug")
    battle_address = symbol(symbols, "g_battle_debug")
    entry = get_checkpoint("boss-r-series")
    with GbaOracle(rom) as oracle:
        enter_checkpoint(oracle, debug, entry["id"])
        for waited in range(entry["timeout"] + 200):
            oracle.tick(0)
            battle = struct.unpack("<32I", oracle.read(battle_address, 128))
            ready = struct.unpack("<8I", oracle.read(debug, 32))[4] == 2
            require(not oracle.state()[26], "Factory entry has no runtime fault")
            if battle[1] == RUNNING and ready:
                break
        else:
            raise TimeoutError("Factory route did not reach R-Series")
        runner = QuestRunner(oracle, capture_prefix="r-series", symbols=symbols)
        probe = BattleProbe(oracle, require, symbols=symbols)
        counts = []
        for frame in range(COMBAT_LIMIT):
            battle = probe.battle
            count = sum(bool(battle[16 + seat] & 65535) for seat in ROBOT_SEATS)
            if not counts or count != counts[-1]["count"]:
                counts.append(dict(frame=frame, count=count))
            if battle[1] != RUNNING:
                break
            if not runner.heal_battle(probe):
                probe.tick(A if frame % ATTACK_PERIOD == 0 else 0)
        require(probe.battle[1] == VICTORY, "R-Series ends in victory")
        require(
            [row["count"] for row in counts] == list(range(6, -1, -1)),
            "All six robot eliminations are observed",
        )
        for frame in range(FIELD_RETURN_LIMIT):
            state = oracle.state()
            view = oracle.opening(state)
            if state[25] == 498 and not state[28] & 257 and view[28] & 1:
                break
            probe.tick(A if frame % DIALOGUE_PERIOD == 0 else 0)
        else:
            raise TimeoutError("Original post-battle script did not return field control")
        require(view[2] == 0x42, "Post-battle story advances to the original return state")
        require(probe.maxima["frame_delta"] <= 1, "No missed display commits")
        require(probe.maxima["net_plus_irq_cycles"] <= FRAME_CYCLES, "Frame budget holds")
        require(not oracle.state()[26], "Victory route has no runtime fault")
        require(
            hashlib.sha256(rom.read_bytes()).hexdigest() == oracle.system["rom_sha256"],
            "Cartridge remains unchanged during capture",
        )
        oracle.screenshot(directory / "field-return.png")
        report = dict(
            scope="Native victory; not matched complete SNES phase parity",
            identity=oracle.system,
            entry_wait=waited,
            alive_counts=counts,
            heals=runner.heals,
            maxima=probe.maxima,
            final=oracle.status(),
        )
        (directory / "report.json").write_text(json.dumps(report, indent=2) + "\n")
        return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=GAME)
    parser.add_argument("--out", type=Path, default=ROOT / "build/r-series-route")
    args = parser.parse_args()
    with emulator_lock(wait_seconds=60):
        print(json.dumps(replay(args.rom.resolve(), args.out.resolve()), indent=2))


if __name__ == "__main__":
    main()
