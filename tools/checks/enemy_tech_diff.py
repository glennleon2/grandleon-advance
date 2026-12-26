"""Compare enemy techs recorded on the SNES with the battle lab's traces.

Inputs: tools/checks/snes_enemy_tech_lab.py's recording (each tech cast by a Blue
Imp in the canyon ambush) and a `tools/checks/battle_lab_test.py --trace` directory
of enemy-tech cases cast by the Blue Imp (enemy 0x0C). The arenas and the
casting seat differ, so this compares what does not depend on them:

  paths    each track's script address sequence (tools/checks/tech_diff.py's
           track_paths), matched between the machines by first address,
           since the casting seat can shift track numbers
  sounds   the battle sound requests in order (tools/checks/tech_sweep_diff.py)

For paths that occur exactly once in both traces, compare cursor timing
relative to the first observed transition on each machine. Those timings are diagnostic:
the SNES trace samples refreshes and the lab samples game updates. The
fixtures also differ in party size, targets and the action opening event.
Incomplete casts are excluded from parity counts. Repeat candidates share
distinct paths and distinct sound cues, but need a matched target setup
before their differences can be attributed to targeting.

    python tools/checks/enemy_tech_diff.py SNES.json LAB_DIR [--json build/re/enemy-tech-diff.json]
"""

from __future__ import annotations

import argparse
import gzip
import json
from collections import Counter
from pathlib import Path

import toolpath  # noqa: F401
import tech_diff
from tech_sweep_diff import sound_ids

ROOT = Path(__file__).resolve().parents[2]
BLUE_IMP = 0x0C


def lab_action(path: Path) -> tuple[dict, list, dict | None]:
    with gzip.open(path, "rt") as handle:
        trace = json.load(handle)
    case = trace["case"]
    frames = trace["frames"][: len(trace["frames"]) - case.get("settle_frames", 0)]
    pacing = None
    if frames and all("refresh" in frame for frame in frames):
        span = frames[-1]["refresh"] - frames[0]["refresh"]
        pacing = dict(refresh_span=span, update_span=frames[-1]["t"] - frames[0]["t"])
    return case, [(f["t"], f["tracks"], [], f.get("sounds", [])) for f in frames], pacing


def sequences(rows) -> dict:
    """{address sequence: [entry-frame sequences]} for every track that runs."""
    out = {}
    for path in tech_diff.track_paths(rows).values():
        addresses = tuple(value for _, value in path)
        out.setdefault(addresses, []).append(tuple(frame for frame, _ in path))
    return out


def compare(snes_rows, port_rows) -> dict:
    snes_paths, port_paths = sequences(snes_rows), sequences(port_rows)
    snes, port = {}, {}
    for paths, groups in ((snes_paths, snes), (port_paths, port)):
        for path, occurrences in paths.items():
            groups.setdefault(path[0], []).extend([path] * len(occurrences))
    paths = {}
    for start in sorted(set(snes) | set(port)):
        a, b = sorted(snes.get(start, [])), sorted(port.get(start, []))
        if a != b:
            # Cancel identical instances before locating the first differing step.
            only_snes = sorted((Counter(a) - Counter(b)).elements())
            only_port = sorted((Counter(b) - Counter(a)).elements())
            left = only_snes[0] if only_snes else ()
            right = only_port[0] if only_port else ()
            first = next(
                (i for i, (x, y) in enumerate(zip(left, right)) if x != y),
                min(len(left), len(right)),
            )
            paths[f"{start:04X}"] = dict(
                snes=len(a),
                port=len(b),
                first_step=first,
                snes_path=[f"{v:04X}" for v in left[:24]],
                port_path=[f"{v:04X}" for v in right[:24]],
            )
    timing = []
    timings_checked = 0
    for path in sorted(snes_paths.keys() & port_paths.keys()):
        a, b = snes_paths[path], port_paths[path]
        # The first sample can catch an instruction that is already running.
        # Anchor on the first observed cursor change and compare later changes.
        if len(path) < 3 or len(a) != 1 or len(b) != 1:
            continue
        timings_checked += 1
        snes_frames, port_frames = a[0], b[0]
        offsets = [
            y - port_frames[1] - (x - snes_frames[1])
            for x, y in zip(snes_frames[2:], port_frames[2:])
        ]
        first = next((i for i, offset in enumerate(offsets, start=2) if offset), None)
        if first is not None:
            timing.append(
                dict(
                    start=f"{path[0]:04X}",
                    first_step=first,
                    address=f"{path[first]:04X}",
                    first_delta=offsets[first - 2],
                    max_abs_delta=max(map(abs, offsets)),
                )
            )
    snes_sounds, port_sounds = sound_ids(snes_rows), sound_ids(port_rows)
    cues_can_repeat = snes_sounds == port_sounds or (
        set(snes_sounds) == set(port_sounds) and Counter(snes_sounds) != Counter(port_sounds)
    )
    kind = "other"
    if not paths and snes_sounds == port_sounds:
        kind = "same"
    elif paths and snes_paths.keys() == port_paths.keys() and cues_can_repeat:
        kind = "repeat_candidate"
    return dict(
        kind=kind,
        paths=paths,
        sounds=dict(snes=snes_sounds, port=port_sounds),
        timing=timing,
        timing_tracks_checked=timings_checked,
    )


def main():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("snes", type=Path)
    parser.add_argument("lab", type=Path)
    parser.add_argument("--json", type=Path, default=ROOT / "build/re/enemy-tech-diff.json")
    args = parser.parse_args()
    recording = json.loads(args.snes.read_text())
    results = []
    for action in recording["actions"]:
        trace = args.lab / "traces" / f"m1-a{action['tech']:02x}-e{BLUE_IMP:02x}.json.gz"
        row = dict(
            tech=action["tech"],
            snes_close=action.get("close"),
            stalled=action.get("stalled", False),
        )
        if not trace.exists():
            row["kind"] = "port_missing"
        else:
            case, port_rows, pacing = lab_action(trace)
            row["port_close"] = case["frames"]
            if pacing is not None:
                row["port_pacing"] = pacing
            if row["stalled"] or row["snes_close"] is None:
                row["kind"] = "snes_incomplete"
            elif (
                not port_rows
                or not case["completed"]
                or case["unsupported"]
                or case["script_fault"]
            ):
                row["kind"] = "port_incomplete"
            else:
                row.update(compare(action["trace"], port_rows))
        if row["kind"] == "other":
            sounds_same = row["sounds"]["snes"] == row["sounds"]["port"]
            sounds = (
                "same"
                if sounds_same
                else f"snes {[f'{c:02X}:{i:02X}' for c, i in row['sounds']['snes']]} "
                f"port {[f'{c:02X}:{i:02X}' for c, i in row['sounds']['port']]}"
            )
            print(
                f"tech {row['tech']:3d} close {row['snes_close']}/{row['port_close']} | "
                f"paths {list(row['paths']) or 'same'} | sounds {sounds}"
            )
        results.append(row)
    results.extend(dict(tech=tech, kind="snes_missing") for tech in recording.get("missing", []))
    args.json.parent.mkdir(parents=True, exist_ok=True)
    args.json.write_text(json.dumps(sorted(results, key=lambda row: row["tech"]), indent=1) + "\n")
    outcomes = Counter(row["kind"] for row in results)
    timing = sum(bool(row.get("timing")) for row in results)
    print(
        f"{len(results)} techs: {dict(sorted(outcomes.items()))}. "
        f"{timing} have timing differences on uniquely matched paths."
    )


if __name__ == "__main__":
    main()
