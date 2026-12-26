"""Compare battle lab traces taken with exhausted and native background allocation.

Inputs are two directories written by `tools/checks/battle_lab_test.py --trace`. The
script state (track cursors, unit feet, effect programs and the SNES colour
registers the program asks for) must not depend on how many background tiles
are free, so any difference there is a fault. Display differences are then
listed per action:

  tint      frames where the native run shows the tint layer and the other does not
  blend     frames whose GBA BLDCNT/BLDALPHA/BLDY differ
  bgcnt     frames whose BG priorities or enabled layers differ
  oam       frames whose visible OBJ priorities differ
  screen    frames whose pictures differ

    python tools/checks/battle_lab_compare.py FULL NATIVE [--json build/re/battle-lab-compare.json]
"""

from __future__ import annotations

import argparse
import gzip
import json
from pathlib import Path
import toolpath  # noqa: F401

ROOT = Path(__file__).resolve().parents[2]
# Offsets in the traced register string (hex characters): DISPCNT, BG0-3CNT, windows, blend.
DISPCNT, BGCNT, BLEND = slice(0, 4), slice(4, 20), slice(44, 56)
STATE = ("tracks", "feet", "programs", "program")


def load(path):
    with gzip.open(path, "rt") as handle:
        return json.load(handle)


def bg_priorities(io):
    """Enabled BG layers with their priorities, from DISPCNT and BGxCNT."""
    dispcnt = int.from_bytes(bytes.fromhex(io[DISPCNT]), "little")
    controls = bytes.fromhex(io[BGCNT])
    return tuple(
        (layer, controls[2 * layer] & 3) for layer in range(4) if dispcnt & (0x100 << layer)
    )


def obj_priorities(entries):
    return sorted((tile, priority) for tile, priority, *_ in entries)


def battle_sounds(events):
    """Animation effect commands; scene music and menu cursor cues are separate."""
    return [event for event in events if event[0] in (0x18, 0x19) and event[:2] != [0x19, 0]]


def compare(full, native):
    frames_a, frames_b = full["frames"], native["frames"]
    row = dict(
        frames=[len(frames_a), len(frames_b)],
        state=None,
        tint=0,
        blend=0,
        bgcnt=0,
        oam=0,
        objects=0,
        palette=0,
        field_tiles=0,
        screen=0,
        first={},
    )
    for a, b in zip(frames_a, frames_b):
        for key in STATE:
            if a[key] != b[key] and row["state"] is None:
                row["state"] = dict(t=a["t"], field=key, full=a[key], native=b[key])
        checks = dict(
            tint=b["render"][3] and not a["render"][3],
            blend=a["io"][BLEND] != b["io"][BLEND],
            bgcnt=bg_priorities(a["io"]) != bg_priorities(b["io"]),
            oam=obj_priorities(a["oam"]) != obj_priorities(b["oam"]),
            objects=a["oam"] != b["oam"],
            palette=a.get("palette") != b.get("palette"),
            field_tiles=a.get("field_tiles") != b.get("field_tiles"),
            screen=a["screen"] != b["screen"],
        )
        for key, differs in checks.items():
            if differs:
                row[key] += 1
                row["first"].setdefault(key, a["t"])
    return row


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("full", type=Path)
    parser.add_argument("native", type=Path)
    parser.add_argument("--json", type=Path, default=ROOT / "build/re/battle-lab-compare.json")
    parser.add_argument(
        "--require-identical",
        action="store_true",
        help="Fail on missing traces, failed casts, state, sound, or pixel differences",
    )
    parser.add_argument(
        "--require-render-state",
        action="store_true",
        help="Require source state, cues, tint, palettes and priorities; report picture differences",
    )
    parser.add_argument(
        "--expect-actions", type=int, help="Required number of distinct action traces"
    )
    args = parser.parse_args()
    rows = {}
    full_paths = {path.name: path for path in (args.full / "traces").glob("*.json.gz")}
    native_paths = {path.name: path for path in (args.native / "traces").glob("*.json.gz")}
    missing = full_paths.keys() ^ native_paths.keys()
    failed = bool(missing or not full_paths)
    if missing:
        print("Missing paired traces:", ", ".join(sorted(missing)))
    if args.expect_actions is not None and len(full_paths) != args.expect_actions:
        failed = True
        print(f"Expected {args.expect_actions} action traces, found {len(full_paths)}")
    for path in sorted(full_paths.values()):
        other = args.native / "traces" / path.name
        if not other.exists():
            continue
        full, native = load(path), load(other)
        row = compare(full, native)
        row["completed"] = all(
            run["case"]["completed"] and not run["case"]["script_fault"] for run in (full, native)
        )
        row["sound"] = sum(
            battle_sounds(a.get("sounds", [])) != battle_sounds(b.get("sounds", []))
            for a, b in zip(full["frames"], native["frames"])
        )
        row["colour_frames"] = native["case"]["colour_frames"]
        rows[path.name[:-8]] = row
        failed |= (
            not row["completed"]
            or bool(row["state"])
            or row["frames"][0] != row["frames"][1]
            or any(
                row[key]
                for key in (
                    "tint",
                    "blend",
                    "bgcnt",
                    "oam",
                    "objects",
                    "palette",
                    "field_tiles",
                    "sound",
                )
            )
            or (args.require_identical and bool(row["screen"]))
        )
        flags = [
            key
            for key in (
                "tint",
                "blend",
                "bgcnt",
                "oam",
                "objects",
                "palette",
                "field_tiles",
                "screen",
                "sound",
            )
            if row[key]
        ]
        if row["state"] or flags or row["frames"][0] != row["frames"][1]:
            print(
                path.name[:-8],
                row["frames"],
                "STATE " + row["state"]["field"] if row["state"] else "",
                {key: (row[key], row["first"].get(key)) for key in flags},
            )
    args.json.parent.mkdir(parents=True, exist_ok=True)
    args.json.write_text(json.dumps(rows, indent=1) + "\n")
    render_keys = ("tint", "blend", "bgcnt", "objects", "palette", "field_tiles")
    print(
        f"{len(rows)} actions; state differences {sum(bool(r['state']) for r in rows.values())}; "
        f"render-state differences {sum(any(r[k] for k in render_keys) for r in rows.values())}; "
        f"picture differences {sum(bool(r['screen']) for r in rows.values())}"
    )
    return int((args.require_identical or args.require_render_state) and failed)


if __name__ == "__main__":
    raise SystemExit(main())
