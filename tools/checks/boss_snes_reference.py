"""Record original boss encounters from the pinned controller movie library.

Combat memory and the ROM remain read-only. Each encounter retains every video
frame, its entry snapshot, action edges and HP changes. These are source
recordings, not a claim that every AI branch or victory has been exercised.
"""

from __future__ import annotations

import argparse
import ctypes as C
import gzip
import hashlib
import json
from pathlib import Path
import re

import toolpath  # noqa: F401
import host
from boss_solver import BOSSES
from snes_movie import Movie, find_sram, start_oracle, step
from snes_oracle import ROOT

MOVIES = ROOT / "build/oracle/movies"
BOSS_IDS = {enemy for name, ids in BOSSES.items() if "Magus" not in name for enemy in ids}
EXCLUDED_IDS = {0xF9, 0xFA}


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def sample(memory):
    """Read source battle blocks without copying the full 128 KiB WRAM."""

    def read(address, size):
        return C.string_at(memory + address, size)

    position = read(0x1D0C, 34)
    action = read(0xAE91, 5)
    return dict(
        scene=int.from_bytes(read(0x100, 2), "little") & 0x3FF,
        battle=read(0x117, 1)[0] & 1,
        enemies=list(read(0xAF02, 8)),
        action=read(0xA013, 1)[0],
        actor=action[0],
        action_class=action[1],
        action_id=action[2],
        variant=action[3],
        show=read(0xA3D1, 1)[0],
        rng=read(0x26, 1)[0],
        feet=[[position[i], position[23 + i]] for i in range(11)],
        hp=[int.from_bytes(read(0x5E30 + seat * 0x80, 2), "little") for seat in range(11)],
        atb=list(read(0xAFAB, 11)),
        order=list(read(0xB163, 11)),
        turn_pointer=read(0xB185, 1)[0],
        movement=list(read(0x974A, 8)),
        cadence=list(read(0x9897, 8)),
        active=list(read(0x98A7, 8)),
        angle=list(read(0x9786, 8)),
        targets=list(read(0xAECC, 11)),
        ai_scratch=read(0xB1D0, 16).hex(),
        ai_cursors=[int.from_bytes(read(0xB1D4 + slot * 2, 2), "little") for slot in range(8)],
    )


def frame_limit(movie, tail):
    declared = [
        int(match[1]) for line in movie.header if (match := re.fullmatch(r"frames (\d+)", line))
    ]
    return max([movie.length, *declared]) + tail


def record(path, out, tail):
    movie = Movie(path)
    save = find_sram(movie)
    identity = dict(
        schema=3,
        movie_sha256=digest(path),
        sram_sha256=digest(save),
        tracked_enemy_ids=sorted(BOSS_IDS),
        excluded_enemy_ids=sorted(EXCLUDED_IDS),
        core_sha256=digest(host.emulator_core("snes9x")),
        frames=frame_limit(movie, tail),
    )
    destination = out / path.stem
    destination.mkdir(parents=True, exist_ok=True)
    report_path = destination / "report.json"
    if report_path.exists():
        previous = json.loads(report_path.read_text())
        if previous.get("inputs") == identity and previous.get("complete"):
            return previous
    oracle = start_oracle(movie)
    report = dict(
        movie=path.name, inputs=identity, source=oracle.system, complete=False, encounters=[]
    )
    current = None
    trace = None
    previous = None
    try:
        memory = oracle.lib.retro_get_memory_data(2)
        for frame in range(identity["frames"]):
            step(oracle, movie.buttons(frame))
            row = sample(memory)
            ids = set(row["enemies"])
            is_boss = bool(row["battle"] and ids & BOSS_IDS and not ids & EXCLUDED_IDS)
            if current and (not is_boss or row["scene"] != current["scene"]):
                current["end_frame"] = oracle.frame
                current["end_reason"] = (
                    "battle-exit" if not row["battle"] else "formation-or-scene-change"
                )
                current["last_hp"] = previous["hp"]
                trace.close()
                trace = None
                current = None
            if is_boss and current is None:
                number = len(report["encounters"])
                prefix = destination / f"encounter-{number:02d}"
                oracle.save(prefix)
                current = dict(
                    scene=row["scene"],
                    start_frame=oracle.frame,
                    enemies=row["enemies"],
                    entry_hp=row["hp"],
                    actions=[],
                    formations=[],
                    hp_changes=0,
                    trace=prefix.name + ".jsonl.gz",
                )
                report["encounters"].append(current)
                trace = gzip.open(prefix.with_suffix(".jsonl.gz"), "wt", encoding="utf-8")
                previous = None
            if current:
                row["frame"] = oracle.frame
                row["input"] = movie.buttons(frame)
                if (
                    not current["formations"]
                    or current["formations"][-1]["enemies"] != row["enemies"]
                ):
                    current["formations"].append(dict(frame=oracle.frame, enemies=row["enemies"]))
                trace.write(json.dumps(row, separators=(",", ":")) + "\n")
                if row["action"] and (previous is None or not previous["action"]):
                    current["actions"].append(
                        {
                            key: row[key]
                            for key in (
                                "frame",
                                "actor",
                                "action_class",
                                "action_id",
                                "variant",
                                "targets",
                                "rng",
                            )
                        }
                    )
                if previous and row["hp"] != previous["hp"]:
                    current["hp_changes"] += 1
                previous = row
        if current:
            current["end_frame"] = oracle.frame
            current["end_reason"] = "recording-limit"
            current["last_hp"] = previous["hp"]
        report["final_state"] = oracle.status()
        oracle.screenshot(destination / "final.png")
        report["complete"] = True
        report_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
        return report
    finally:
        if trace:
            trace.close()
        oracle.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--movies", help="Comma-separated movie names, without .ctm")
    parser.add_argument("--tail", type=int, default=600)
    parser.add_argument("--out", type=Path, default=ROOT / "build/boss-snes-reference")
    args = parser.parse_args()
    if args.tail < 0:
        parser.error("--tail must be nonnegative")
    if args.movies:
        paths = [MOVIES / (name + ".ctm") for name in args.movies.split(",")]
    else:
        paths = sorted(
            path
            for path in MOVIES.glob("*.ctm")
            if (
                path.stem.startswith(("battle-", "late-"))
                or path.stem
                in ("events-ocean-palace-lavos", "events-death-peak", "events-fionas-forest")
            )
            and "magus" not in path.stem
        )
    args.out.mkdir(parents=True, exist_ok=True)
    for path in paths:
        report = record(path, args.out, args.tail)
        print(
            json.dumps(
                dict(
                    movie=path.name,
                    frames=report["inputs"]["frames"],
                    encounters=len(report["encounters"]),
                    actions=sum(len(row["actions"]) for row in report["encounters"]),
                )
            ),
            flush=True,
        )


if __name__ == "__main__":
    main()
