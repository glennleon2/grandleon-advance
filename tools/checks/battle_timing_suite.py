"""Run bounded SNES parity and GBA frame-budget checks for the current build.

Build the playable cartridge first with tools/build.py.
This script does not modify ROMs or save files.
It exits nonzero for test errors or measured SNES differences; a successful
performance test is not a claim that all enemies or scenes have been covered.
"""

import hashlib
import json
import subprocess
import sys
from pathlib import Path
import toolpath  # noqa: F401
from cartridge import GAME, GAME_SYMBOLS

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "build" / "battle-timing-suite"
PYTHON = sys.executable


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    playable = GAME
    if not playable.is_file() or not GAME_SYMBOLS.is_file():
        raise SystemExit("Build the playable cartridge and symbols first.")
    rom = digest(playable)

    jobs = [
        ("wait_snes", ["tools/checks/test_battle_wait_move_snes.py"]),
        ("wait_gba", ["tools/checks/test_battle_wait_move_gba.py"]),
        ("wait_playable", ["tools/checks/test_battle_wait_move_live.py"]),
        (
            "battle_trace",
            [
                "tools/checks/battle_trace.py",
                "--scenario",
                "blue-imps-idle",
                "--require-parity",
            ],
        ),
        ("status_a7", ["tools/checks/status_a7_compare.py"]),
        (
            "playable_route",
            [
                "tools/checks/gba_route_test.py",
                "--capture-only",
                "blue-imp-battle,blue-imp-hit,blue-imp-enemy-dissolve,blue-imp-victory",
            ],
        ),
        ("large_enemy", ["tools/checks/dissolve_timing_test.py"]),
        (
            "large_enemy_cache_flush",
            ["tools/checks/dissolve_timing_test.py", "--invalidate-age", "24", "--flush-cache"],
        ),
    ]
    results = {}
    for name, args in jobs:
        print(f"Running {name}...", flush=True)
        run = subprocess.run([PYTHON, *args], cwd=ROOT, capture_output=True, text=True)
        output = run.stdout + run.stderr
        (OUT / f"{name}.log").write_text(output, encoding="utf-8")
        # A strict trace mismatch is an expected, separately reported result;
        # any other nonzero exit means the comparison itself failed to run.
        difference = (
            name == "battle_trace" and run.returncode == 1 and "COMPARISON FAILURES:" in output
        )
        results[name] = {
            "status": "difference" if difference else "passed" if run.returncode == 0 else "error",
            "exit_code": run.returncode,
            "log": str(OUT / f"{name}.log"),
        }
        if digest(playable) != rom:
            results[name]["status"] = "error"
            results[name]["reason"] = "playable cartridge changed during the suite"
            break
        if run.returncode and not difference:
            break
    status_file = ROOT / "build/re/status-a7-comparison.json"
    if results.get("status_a7", {}).get("status") == "passed":
        status = json.loads(status_file.read_text())
        if status["rom_sha256"] != rom:
            results["status_a7"]["status"] = "error"
            results["status_a7"]["reason"] = "status capture used a different cartridge"
        else:
            snes, gba = status["snes"]["spans"], status["gba"]["spans"]
            results["status_a7"]["snes_spans"] = snes
            results["status_a7"]["gba_spans"] = gba
            if not snes or not gba:
                results["status_a7"]["status"] = "error"
                results["status_a7"]["reason"] = (
                    "no status action was captured on one or both machines"
                )
            elif snes != gba:
                results["status_a7"]["status"] = "difference"
    report = {
        "rom_sha256": rom,
        "scope": "First battle and controlled A7/110-tile fixtures; not all encounters",
        "results": results,
    }
    (OUT / "report.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report, indent=2))
    if any(item["status"] != "passed" for item in results.values()):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
