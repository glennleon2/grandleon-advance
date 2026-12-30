"""Check a finished build: source comparisons, unit cartridges and replays.

    python tools/verify.py                 the checks every change needs
    python tools/verify.py --only units    one group: sources, units or replay
    python tools/verify.py --routes        also play the longer driven routes

Build the game, then its tests (tools/build.py, tools/build.py --tests) first.
"""

from __future__ import annotations

import argparse
import os
import re
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CHECKS = ROOT / "tools/checks"
LOGS = ROOT / "build/logs/checks"
SOURCE_JOBS = max(2, (os.cpu_count() or 4) * 5 // 8)
GROUPS = ("sources", "units", "replay")
SAVE = "--base-save build/test-fixtures/three-files.fram"
# Long test files, run a case at a time so that the cases share the processors.
SPLIT = ("test_gba_video.py", "test_dissolve_phase_tiles.py")
REPLAY = (
    "debug_menu_route_test.py",
    "area_map_exits_test.py",
    "shoulder_switch_test.py",
    "lavos_shell_stage_test.py",
    "stage_effect_motion_test.py",
    "race_finish_test.py",
    "title_timing_test.py",
)
ROUTES = (
    "emulator_test.py",
    "save_route_test.py",
    "field_menu_route_test.py",
    "cathedral_lifecycle_route_test.py",
    f"leene_route_test.py {SAVE}",
    f"gato_outcome_route_test.py {SAVE}",
    f"shop_route_test.py {SAVE}",
    f"field_animation_route_test.py {SAVE}",
    f"gba_person_contact_test.py {SAVE}",
    f"world_label_route_test.py {SAVE}",
    f"world_movement_animation_route_test.py {SAVE}",
    f"movement_route_test.py {SAVE}",
    "world_vehicle_route_test.py",
    "animation_story_route_test.py",
)


def cases(script):
    """One command for each test case of a unittest file."""
    source = (CHECKS / script).read_text(encoding="utf-8")
    owner = None
    for kind, name in re.findall(r"^ *(class|def) (\w+)", source, re.M):
        if kind == "class":
            owner = name
        elif name.startswith("test_"):
            yield f"{script} {owner}.{name}"


def source_checks():
    """Commands for every tools/checks/test_*.py, the long ones first."""
    commands = [case for script in SPLIT for case in cases(script)]
    for path in sorted(CHECKS.glob("test_*.py")):
        if path.name not in SPLIT:
            commands.append(path.name)
    return commands


def run(command):
    """Run one check, keep its output in build/logs/checks, and return the outcome."""
    script, *arguments = command.split()
    part = arguments[0] if script in SPLIT else ""
    log = LOGS / (Path(script).stem + part.replace(".", "-") + ".log")
    begin = time.monotonic()
    with log.open("w", encoding="utf-8") as stream:
        code = subprocess.run(
            [sys.executable, str(CHECKS / script), *arguments],
            cwd=ROOT,
            stdout=stream,
            stderr=subprocess.STDOUT,
            env={**os.environ, "PYTHONIOENCODING": "utf-8"},
        ).returncode
    return f"{script} {part}".rstrip(), code, time.monotonic() - begin, log


def report(outcomes):
    failed = 0
    for script, code, seconds, log in outcomes:
        failed += code != 0
        lines = log.read_text(encoding="utf-8", errors="replace").strip().splitlines()
        tail = lines[-1][:160] if lines else ""
        if code:
            print(f"FAILED {script} ({seconds:.0f} s): {tail}", flush=True)
        elif tail.lower().startswith(("skipped", "ok (skipped")):
            print(f"skip   {script}: {tail}", flush=True)
        else:
            print(f"ok     {script} ({seconds:.0f} s)", flush=True)
    return failed


def main():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("--only", choices=GROUPS, help="run one group of checks")
    parser.add_argument("--routes", action="store_true", help="also play the driven routes")
    arguments = parser.parse_args()
    groups = (arguments.only,) if arguments.only else GROUPS
    LOGS.mkdir(parents=True, exist_ok=True)
    failed = 0
    if "sources" in groups:
        with ThreadPoolExecutor(SOURCE_JOBS) as pool:
            failed += report(pool.map(run, source_checks()))
    if "units" in groups:
        failed += report([run("unit_cartridges.py")])
    if "replay" in groups:
        failed += report(map(run, REPLAY))
    if arguments.routes:
        failed += report(map(run, ROUTES))
    print("Everything passed" if not failed else f"{failed} checks failed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
