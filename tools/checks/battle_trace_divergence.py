"""Analyze the first state divergence in saved SNES/GBA battle recordings.

Run battle_trace.py first. These are aligned, frame-based observations, not
proof of cause: SNES action flags and port action flags have different staging.
Use --all for the forced-enemy sweep; those artificial formations are leads,
not evidence that the same issue occurs in each enemy's original encounter.
"""

import argparse
import collections
import hashlib
import json
import pickle
from pathlib import Path
import toolpath  # noqa: F401
from battle_trace import ROOT, battle_start, fight_end, UNITS

FIELDS = ("atb", "ptr", "rng", "mode", "active", "cadence", "angle", "latch", "feet")


def differences(s, p, present):
    enemies = [i - 3 for i in present if i >= 3]

    def selected(row, field):
        value = row[field]
        if field in ("atb", "feet", "latch"):
            return [value[i] for i in present]
        if field in ("mode", "active", "cadence", "angle"):
            return [value[i] for i in enemies]
        return value

    out = {}
    for field in FIELDS:
        for frame, (left, right) in enumerate(zip(s, p)):
            a, b = selected(left, field), selected(right, field)
            if field == "feet":
                unequal = any(max(abs(x[0] - y[0]), abs(x[1] - y[1])) > 1 for x, y in zip(a, b))
            else:
                unequal = a != b
            if unequal:
                out[field] = {"frame": frame, "snes": a, "port": b}
                break
    return out


def cadence_transitions(s, p, present):
    """Find a one-sided handler-clock tick from the same prior values.

    This only observes an idle cadence transition. It does not infer whether
    a missed frame, different initialization, or another cause produced it.
    """
    enemies = [i - 3 for i in present if i >= 3]
    if not enemies:
        return []
    found = []
    for i in range(1, min(len(s), len(p))):
        if s[i - 1]["action"] or p[i - 1]["action"] or s[i]["action"] or p[i]["action"]:
            continue
        before = [s[i - 1]["cadence"][j] for j in enemies]
        if before != [p[i - 1]["cadence"][j] for j in enemies]:
            continue
        # Exclude wrap/reloads: they depend on the individual mover record.
        if not all(before):
            continue
        decrement = [v - 1 for v in before]
        left = [s[i]["cadence"][j] for j in enemies]
        right = [p[i]["cadence"][j] for j in enemies]
        if (left, right) == (decrement, before):
            kind = "snes_only"
        elif (left, right) == (before, decrement):
            kind = "port_only"
        else:
            continue
        found.append({"frame": i, "kind": kind, "before": before, "snes": left, "port": right})
    return found


def report_pair(srows, prows, limit=1000, context=3):
    s0, p0 = battle_start(srows, True), battle_start(prows, False)
    n = min(fight_end(srows, s0, limit) - s0, fight_end(prows, p0, limit) - p0, limit)
    s, p = srows[s0 : s0 + n], prows[p0 : p0 + n]
    if not n:
        raise ValueError("Empty comparison window")
    present = [i for i in range(UNITS) if s[0]["feet"][i][0]]
    first = differences(s, p, present)
    transitions = cadence_transitions(s, p, present)
    first_frame = min((x["frame"] for x in first.values()), default=None)
    frames = []
    if first_frame is not None:
        enemies = [i - 3 for i in present if i >= 3]
        for i in range(max(0, first_frame - context), min(n, first_frame + context + 1)):
            frames.append(
                {
                    "frame": i,
                    "snes_action": s[i]["action"],
                    "port_action": p[i]["action"],
                    "snes_actor": s[i]["actor"],
                    "port_actor": p[i]["actor"],
                    "snes_turn": s[i]["ptr"],
                    "port_turn": p[i]["ptr"],
                    "snes_modes": [s[i]["mode"][j] for j in enemies],
                    "port_modes": [p[i]["mode"][j] for j in enemies],
                    "snes_cadence": [s[i]["cadence"][j] for j in enemies],
                    "port_cadence": [p[i]["cadence"][j] for j in enemies],
                    "snes_active": [s[i]["active"][j] for j in enemies],
                    "port_active": [p[i]["active"][j] for j in enemies],
                }
            )
    return {
        "frames": n,
        "present": present,
        "snes_start": s0,
        "port_start": p0,
        "first_by_field": first,
        "earliest_frame": first_frame,
        "context": frames,
        "one_sided_cadence_ticks": transitions,
    }


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--scenario", default="blue-imps-idle")
    ap.add_argument("--all", action="store_true", help="inspect every available saved pair")
    ap.add_argument("--frames", type=int, default=1000)
    ap.add_argument("--out", type=Path, default=ROOT / "build/re/battle-first-divergences.json")
    args = ap.parse_args()
    folder = ROOT / "build/re"
    paths = (
        sorted(folder.glob("battle-trace-*.snes.pkl"))
        if args.all
        else [folder / f"battle-trace-{args.scenario}.snes.pkl"]
    )
    results = {}
    errors = {}
    hist = collections.Counter()
    for left in paths:
        right = left.with_name(left.name.replace(".snes.pkl", ".port.pkl"))
        if not right.exists():
            continue
        name = left.name[len("battle-trace-") : -len(".snes.pkl")]
        try:
            lbytes = left.read_bytes()
            rbytes = right.read_bytes()
            srows, _ = pickle.loads(lbytes)
            prows, _ = pickle.loads(rbytes)
            row = report_pair(srows, prows, args.frames)
            row["snes_trace_sha256"] = hashlib.sha256(lbytes).hexdigest()
            row["port_trace_sha256"] = hashlib.sha256(rbytes).hexdigest()
            results[name] = row
            for field, d in row["first_by_field"].items():
                hist[(field, d["frame"])] += 1
        except (ValueError, IndexError, KeyError, pickle.UnpicklingError) as exc:
            errors[name] = str(exc)
    out = {
        "scope": "Saved traces; forced-enemy runs are diagnostic leads. Frame coincidence is not causation.",
        "scenarios": results,
        "errors": errors,
        "frequent_first_frames": [
            {"field": f, "frame": n, "scenarios": c} for (f, n), c in hist.most_common(30)
        ],
    }
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(out, indent=2) + "\n")
    print(
        json.dumps(
            {
                "output": str(args.out),
                "scenarios": len(results),
                "errors": errors,
                "frequent_first_frames": out["frequent_first_frames"][:10],
            }
        )
    )
    if not results:
        raise SystemExit("No matching trace pairs")


if __name__ == "__main__":
    main()
