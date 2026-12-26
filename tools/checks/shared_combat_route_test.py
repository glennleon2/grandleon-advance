"""Command Confuse against Gato through ordinary controls in actual mGBA.

Only a serialized FRAM fixture is prepared before boot. Game/graphics memory
is read-only, and the fixture's stats/techs are explicitly unearned.
"""

from __future__ import annotations

import hashlib
import json
import struct
from pathlib import Path

import toolpath  # noqa: F401
from cartridge import GAME_SYMBOLS
from battle_route_test import BattleProbe, A, RIGHT, DOWN, RUNNING, VICTORY
from checkpoints import SYSTEM
from early_scene_test import edit_save_body, SceneFixture, SceneProbe, prepare_save
from emulator_test import ROOT, emulator_lock, symbol
from gba_oracle import GbaOracle
from stack_probe import stack_usage


def run():
    seed = (ROOT / "build/test-fixtures/three-files.fram").read_bytes()
    prepared, provenance = prepare_save(
        seed, SceneFixture("prepared-confuse-gato", 6, 128, 180, story=8, era=0)
    )
    data = bytearray(prepared)
    with edit_save_body(data) as body:
        # Original native save schema; explicit fixture resources, not earned levels.
        struct.pack_into("<HHHH", body, SYSTEM + 0x603, 999, 999, 99, 99)
        body[SYSTEM + 0x60B] = 20
        body[SYSTEM + 0x612] = 20
        body[SYSTEM + 0x830] = 8
        body[SYSTEM + 0x837] = 255
    prepared = bytes(data)
    provenance["fixture_battery_sha256"] = hashlib.sha256(prepared).hexdigest()
    provenance["prepared_resources"] = (
        "Crono999HP/99MP, power20, level20, all eight learned techs; unearned loadout"
    )
    checks = []
    captures = []

    def check(condition, label):
        if not condition:
            raise AssertionError(label)
        checks.append(label)

    with emulator_lock(wait_seconds=60):
        with GbaOracle() as oracle:
            oracle.load_battery_save(prepared)
            sym = GAME_SYMBOLS
            field = SceneProbe(oracle, symbol(sym, "g_boot_debug"))
            field.start_menu()
            before = oracle.battery_save()
            oracle.tick(A)
            oracle.tick(0, 4)
            check(field.clean()[25] == 6, "Cold Continue loads the prepared original Gato field")
            oracle.tick(RIGHT, 8)
            oracle.tick(64, 10)
            oracle.tick(A)
            for _ in range(1500):
                if oracle.state()[5] == 5:
                    break
                if field.dialogue():
                    field.confirm_page()
                else:
                    oracle.tick(0)
            check(oracle.state()[5] == 5, "Original Gato challenge requests native combat")
            battle = BattleProbe(oracle, check)
            battle.wait(lambda b: b[1] == RUNNING and b[16] >> 24 == 1, 1800, "Crono becomes ready")
            strikes = battle.animation[9]
            completed = battle.animation[10]
            battle.edge(A)
            battle.edge(RIGHT)
            battle.edge(A)
            check(
                battle.battle[6] == 3 and (battle.battle[31] >> 8) & 255 == 8,
                "Tech list contains all eight prepared abilities",
            )
            for _ in range(3):
                battle.edge(DOWN)
            battle.edge(A)
            check(battle.battle[6] == 1, "Confuse opens ordinary enemy targeting")
            battle.edge(A)
            check(battle.battle[8] == 1, "Confirm dispatches a real native action")
            seen = set()
            script = symbol(sym, "g_battle_script_debug")
            for _ in range(1800):
                battle.tick(0)
                words = struct.unpack("<2I", oracle.read(script, 8))
                if battle.animation[9] > strikes and battle.animation[9] not in seen:
                    seen.add(battle.animation[9])
                    oracle.tick(0, 2)
                    battle.sample()
                    path = ROOT / "build/previews" / f"confuse-hit-{len(seen)}.png"
                    oracle.screenshot(path)
                    captures.append(str(path))
                check(not words[0] >> 24, "Confuse animation contains no unsupported opcode")
                if battle.battle[1] == VICTORY:
                    break
            check(
                battle.battle[1] == VICTORY,
                "Confuse defeats Gato through its original action script",
            )
            check(
                battle.animation[9] - strikes == 4, "Original four SHOW sets display four strikes"
            )
            check(battle.animation[10] - completed == 1, "Four strikes close one action")
            vm = oracle.opening()[31]
            mp = int.from_bytes(oracle.read(vm + 0x2607, 2), "little")
            check(mp == 87, "Confuse spends12MP once")
            (ROOT / "build/re/confuse-performance.json").write_text(
                json.dumps(dict(maxima=battle.maxima, records=battle.records), indent=2) + "\n"
            )
            check(
                battle.maxima["net_plus_irq_cycles"] < 280896,
                f"Observed Confuse work and IRQ stay inside one GBA frame: {battle.maxima}",
            )
            check(
                battle.maxima["frame_delta"] <= 1,
                "Every observed Confuse display commits in one frame",
            )
            for _ in range(1400):
                if oracle.state()[5] != 5:
                    break
                battle.tick(A if _ % 16 == 0 else 0)
            check(
                oracle.state()[5] != 5,
                "Ordinary A closes victory and returns to the source field event",
            )
            check(
                oracle.battery_save() == before,
                "The prepared route does not overwrite battery saves",
            )
            stack = stack_usage(oracle)
            check(
                stack["canary_present"] and stack["remaining_bytes"] > 0,
                "Confuse and nested audio IRQ remain inside the reserved application stack",
            )
            report = dict(
                passed=True,
                checks=checks,
                rom_sha256=oracle.system["rom_sha256"],
                identity=oracle.system,
                provenance=provenance,
                captures=captures,
                strikes=4,
                actions=1,
                mp_after=mp,
                maxima=battle.maxima,
                stack=stack,
                route_source_sha256=hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
                scope="Prepared Crono loadout; original Gato challenge, normally commanded Confuse, victory and field handoff; no earned story claim",
            )
    path = ROOT / "build/shared-combat-route-report.json"
    path.write_text(json.dumps(report, indent=2) + "\n")
    print(
        json.dumps(dict(passed=True, checks=len(checks), maxima=report["maxima"], report=str(path)))
    )
    return report


if __name__ == "__main__":
    run()
