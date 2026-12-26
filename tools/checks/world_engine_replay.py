"""Differential replay of the overworld object engine on the cartridge.

Each world-map checkpoint is played with a fixed pseudo-random input stream,
and every frame the cartridge presents is hashed. Two cartridges that show
the same frames for the same inputs behave the same on those paths, whatever
their memory layout, so a change to the engine's storage is checked by
comparing its report with one from a cartridge built before the change:

    python tools/checks/world_engine_replay.py --rom before.gba --out before.json
    python tools/checks/world_engine_replay.py --rom after.gba --out after.json
    python tools/checks/world_engine_replay.py --compare before.json after.json

The input for a game update is a function of the game's own update counter,
written through the debug mailbox, and a frame is recorded once per display
commit. A cartridge that runs slower or faster therefore sees the same
inputs on the same updates and reports the same frames.
See docs/snes-memory-translation.md.
"""

from __future__ import annotations

import argparse
import json
import random
import struct
import sys
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import toolpath  # noqa: F401
from cartridge import GAME
from checkpoints import load_catalog  # noqa: E402
from emulator_test import symbol  # noqa: E402
from gba_oracle import GbaOracle  # noqa: E402
from stage_pacing import enter_checkpoint  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
A, B, SELECT, START, RIGHT, LEFT, UP, DOWN, R, L = (1 << i for i in range(10))
SCENARIOS = (
    "opening",
    "1000ad-world",
    "600ad-world",
    "future-world",
    "prehistoric-world",
    "ice-age-world",
    "zeal-world",
    "last-village-world",
    "epoch-world",
    "dactyl-world",
)
# Directions dominate so the party crosses the map; A boards, lands and
# confirms; B, L and R reach the gauge, the map and the menu paths.
CHOICES = (
    (0, 3),
    (UP, 4),
    (DOWN, 4),
    (LEFT, 4),
    (RIGHT, 4),
    (A, 4),
    (B, 1),
    (L, 1),
    (R, 1),
    (UP | A, 1),
    (LEFT | B, 1),
)
UPDATE_WORD = 11
OVERRIDE_HELD = 1


def input_stream(seed, updates):
    """One key mask per game update: random holds of 4 to 40 updates."""
    generator = random.Random(seed)
    masks = [mask for mask, weight in CHOICES for _ in range(weight)]
    stream = []
    while len(stream) < updates:
        stream.extend([generator.choice(masks)] * generator.randint(4, 40))
    return stream[:updates]


def replay(rom, ident, updates, seed):
    sym = rom.with_suffix(".sym")
    ui_at = symbol(sym, "g_developer_debug")
    present_at = symbol(sym, "g_present_debug")
    stream = input_stream(seed, updates)
    frames = []
    with GbaOracle(rom) as oracle:
        enter_checkpoint(oracle, ui_at, ident)
        start = oracle.state()[UPDATE_WORD]
        serial = struct.unpack("<I", oracle.read(present_at, 4))[0]
        committed = False
        for _ in range(updates * 4):
            done = (oracle.state()[UPDATE_WORD] - start) & 0xFFFFFFFF
            if done >= updates:
                break
            oracle.override_input(stream[done], OVERRIDE_HELD)
            oracle.run(1)
            if committed:
                frames.append(zlib.crc32(oracle.video[3]))
            now = struct.unpack("<I", oracle.read(present_at, 4))[0]
            committed = now != serial
            serial = now
        state = oracle.state()
        oracle.override_input(0, 0)
    return {
        "checkpoint": ident,
        "updates": updates,
        "frames": frames,
        "scene": state[25],
        "x": state[6],
        "y": state[7],
        "fault": state[26],
    }


def compare(first, second):
    failures = 0
    for before, after in zip(first["scenarios"], second["scenarios"]):
        name = before["checkpoint"]
        if before["frames"] == after["frames"] and all(
            before[k] == after[k] for k in ("scene", "x", "y", "fault")
        ):
            print(
                f"{name}: {len(before['frames'])} frames identical, ends in scene {before['scene']}"
            )
            continue
        failures += 1
        differ = next(
            (i for i, (a, b) in enumerate(zip(before["frames"], after["frames"])) if a != b),
            min(len(before["frames"]), len(after["frames"])),
        )
        print(
            f"{name}: DIFFERS at presented frame {differ} "
            f"({len(before['frames'])} against {len(after['frames'])} frames; "
            f"end {before['scene']},{before['x']},{before['y']} against {after['scene']},{after['x']},{after['y']})"
        )
    if len(first["scenarios"]) != len(second["scenarios"]):
        failures += 1
        print("the reports hold different scenario lists")
    return failures


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=GAME)
    parser.add_argument("--updates", type=int, default=2400, help="game updates per scenario")
    parser.add_argument("--seed", type=int, default=1995)
    parser.add_argument("--only", help="comma-separated checkpoint ids")
    parser.add_argument("--out", type=Path)
    parser.add_argument("--compare", nargs=2, type=Path, metavar=("BEFORE", "AFTER"))
    args = parser.parse_args()
    if args.compare:
        first, second = (json.loads(path.read_text()) for path in args.compare)
        return 1 if compare(first, second) else 0
    known = {row["id"] for row in load_catalog()}
    names = args.only.split(",") if args.only else [name for name in SCENARIOS if name in known]
    report = {"rom": str(args.rom), "seed": args.seed, "scenarios": []}
    for index, name in enumerate(names):
        row = replay(args.rom, name, args.updates, args.seed + index)
        report["scenarios"].append(row)
        print(
            f"{name}: {len(row['frames'])} frames, ends in scene {row['scene']} at ({row['x']},{row['y']})",
            flush=True,
        )
    if args.out:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(json.dumps(report) + "\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
