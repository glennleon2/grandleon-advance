"""Exercise expanded story entries through the cartridge's own debug menu.

Normal controller input owns every state change. RAM, video and FRAM are read
only. These explicitly prepared checkpoints do not establish a continuous
New Game route. A report retains failures as well as the exact ROM identity.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import struct

import toolpath  # noqa: F401
from cartridge import GAME_SYMBOLS
from checkpoints import load_catalog
from early_scene_test import SceneProbe
from emulator_test import ROOT, emulator_lock, symbol
from gba_oracle import GbaOracle
from stack_probe import stack_usage

A, B, SELECT, START, RIGHT, LEFT, UP, DOWN = (1 << i for i in range(8))
STORY_IDS = (
    "present-castle",
    "trial",
    "prison",
    "prison-office",
    "bangor-dome",
    "future-world",
    "arris-dome",
    "proto-dome",
    "factory",
    "end-of-time",
)


def run(identifiers=STORY_IDS, frames=240):
    checks, results = [], []
    catalog = load_catalog()
    by_id = {row["id"]: (i, row) for i, row in enumerate(catalog)}
    symbols = GAME_SYMBOLS
    with emulator_lock(wait_seconds=60), GbaOracle() as oracle:
        probe = SceneProbe(oracle, symbol(symbols, "g_boot_debug"))
        developer = symbol(symbols, "g_developer_debug")
        present = symbol(symbols, "g_present_debug")
        history = symbol(symbols, "g_present_history")
        costs = symbol(symbols, "g_frame_costs")
        probe.initialize()
        before_battery = oracle.battery_save()

        def ui():
            return struct.unpack("<8I", oracle.read(developer, 32))

        def press(keys):
            oracle.tick(keys)
            oracle.tick(0)

        def check(condition, label):
            if not condition:
                raise AssertionError(label)
            checks.append(label)

        for identifier in identifiers:
            index, row = by_id[identifier]
            result = dict(id=identifier, prepared_entry=row, visited=[], captures=[])
            try:
                if not ui()[1]:
                    press(START | SELECT)
                check(ui()[1] == 1, identifier + ": developer menu opens")
                for _ in range(len(catalog) + 1):
                    cursor = ui()[2]
                    if cursor == index:
                        break
                    press(DOWN if cursor < index else UP)
                check(ui()[2] == index, identifier + ": named preset selected through D-pad")
                press(A)
                check(
                    not ui()[1] and ui()[4] == 2, identifier + ": native checkpoint loader succeeds"
                )
                check(probe.clean()[25] == row["scene"], identifier + ": original scene is active")
                last_commit = int.from_bytes(oracle.read(present, 4), "little")
                performance = dict(
                    commits=0,
                    peak_work_plus_irq=0,
                    peak_steady_work_plus_irq=0,
                    maximum_commit_gap=0,
                    maximum_steady_commit_gap=0,
                )
                warm = 16
                for tick in range(frames):
                    state = probe.clean()
                    if not result["visited"] or result["visited"][-1] != state[25]:
                        result["visited"].append(state[25])
                        warm = 16
                    view = oracle.opening(state)
                    if state[28] & 256:
                        if not state[28] & 512:
                            press(A)
                        else:
                            oracle.tick(0)
                    else:
                        oracle.tick(0)
                    serial = int.from_bytes(oracle.read(present, 4), "little")
                    count = (serial - last_commit) & 0xFFFFFFFF
                    check(count <= 32, identifier + ": commit ring retains every sampled frame")
                    for offset in range(1, count + 1):
                        slot = (last_commit + offset) & 31
                        vector = struct.unpack("<5I", oracle.read(costs + slot * 20, 20))
                        gap = int.from_bytes(oracle.read(history + slot * 4, 4), "little")
                        total = vector[0] + vector[3]
                        performance["commits"] += 1
                        performance["peak_work_plus_irq"] = max(
                            performance["peak_work_plus_irq"], total
                        )
                        performance["maximum_commit_gap"] = max(
                            performance["maximum_commit_gap"], gap
                        )
                        if not warm:
                            performance["peak_steady_work_plus_irq"] = max(
                                performance["peak_steady_work_plus_irq"], total
                            )
                            performance["maximum_steady_commit_gap"] = max(
                                performance["maximum_steady_commit_gap"], gap
                            )
                    last_commit = serial
                    if warm:
                        warm -= 1
                    # A successful scripted UI request may change boot phase;
                    # no live script or object pointer is forced by the test.
                    if probe.boot()[1] != 5:
                        break
                    if view[0] != 1:
                        raise AssertionError("Invalid opening debug mailbox")
                final = probe.clean()
                check(not final[26], identifier + ": entry scripts stay within implemented opcodes")
                output = ROOT / "build/previews" / f"story-{identifier}.png"
                oracle.screenshot(output)
                result.update(
                    passed=True,
                    final=oracle.status(),
                    captures=[str(output)],
                    performance=performance,
                    stack=stack_usage(oracle),
                )
                view = oracle.opening(final)
                print(
                    json.dumps(dict(id=identifier, passed=True, visited=result["visited"])),
                    flush=True,
                )
            except (AssertionError, RuntimeError) as error:
                result.update(passed=False, error=str(error), status=oracle.status())
                print(json.dumps(dict(id=identifier, passed=False, error=str(error))), flush=True)
            results.append(result)
        check(
            oracle.battery_save() == before_battery,
            "Story checkpoints never write FRAM automatically",
        )
        report = dict(
            passed=all(row["passed"] for row in results),
            checks=checks,
            cases=results,
            identity=oracle.system,
            rom_matches_current_file=hashlib.sha256(oracle.rom_path.read_bytes()).hexdigest()
            == oracle.system["rom_sha256"],
            scope="Prepared native debug checkpoints, source entry scripts and ordinary dialogue inputs; no continuous story reachability claim",
        )
    path = ROOT / "build/story-checkpoint-report.json"
    path.write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(dict(passed=report["passed"], checks=len(checks), report=str(path))))
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--checkpoints", default=",".join(STORY_IDS))
    parser.add_argument("--frames", type=int, default=240)
    args = parser.parse_args()
    raise SystemExit(0 if run(tuple(args.checkpoints.split(",")), args.frames)["passed"] else 1)
