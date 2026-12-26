"""Compare native battle timing while checking action and renderer state."""

from __future__ import annotations

import argparse
import json
from pathlib import Path
import toolpath  # noqa: F401

STATE_KEYS = ("action", "script", "feet", "tracks", "palette")


def compare(before, after, *, net_improvement=False):
    identity = ("checkpoint", "command", "prepared")
    if any(before["summary"][key] != after["summary"][key] for key in identity):
        raise ValueError("Action setup differs")
    old_rows, new_rows = before["rows"], after["rows"]
    if len(old_rows) != len(new_rows):
        raise ValueError("Action duration differs")
    new_late, worse_gaps, state_changes = [], [], []
    old_net = new_net = 0
    old_late = new_late_count = old_lost = new_lost = 0
    for frame, (old, new) in enumerate(zip(old_rows, new_rows)):
        keys = (
            (*STATE_KEYS, "render_signature")
            if "render_signature" in old and "render_signature" in new
            else STATE_KEYS
        )
        if "pixels" in old and "pixels" in new:
            keys = (*keys, "pixels")
        if any(old[key] != new[key] for key in keys):
            state_changes.append(frame)
        if not old["costs"] or not new["costs"]:
            raise ValueError(f"Missing commit timing at action update {frame}")
        old_gap = max(cost["gap"] for cost in old["costs"])
        new_gap = max(cost["gap"] for cost in new["costs"])
        if old_gap == 1 and new_gap > 1:
            new_late.append(frame)
        if new_gap > old_gap:
            worse_gaps.append(frame)
        old_late += old_gap > 1
        new_late_count += new_gap > 1
        old_lost += sum(max(0, cost["gap"] - 1) for cost in old["costs"])
        new_lost += sum(max(0, cost["gap"] - 1) for cost in new["costs"])
        old_net += sum(cost["net"] for cost in old["costs"])
        new_net += sum(cost["net"] for cost in new["costs"])
    result = dict(
        updates=len(old_rows),
        new_late_updates=new_late,
        worse_gap_updates=worse_gaps,
        state_changes=state_changes,
        net_cycles_saved=old_net - new_net,
        slow_updates_saved=old_late - new_late_count,
        lost_refreshes_saved=old_lost - new_lost,
    )
    if net_improvement:
        result["passed"] = (
            not state_changes
            and old_late >= new_late_count
            and old_lost >= new_lost
            and (old_late > new_late_count or old_lost > new_lost)
        )
    else:
        result["passed"] = not (new_late or worse_gaps or state_changes)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--before", type=Path, required=True)
    parser.add_argument("--after", type=Path, required=True)
    parser.add_argument("--out", type=Path)
    parser.add_argument(
        "--net-improvement",
        action="store_true",
        help="Allow relocated misses when total slow updates and lost refreshes improve",
    )
    args = parser.parse_args()
    result = compare(
        json.loads(args.before.read_text()),
        json.loads(args.after.read_text()),
        net_improvement=args.net_improvement,
    )
    output = json.dumps(result, indent=2) + "\n"
    if args.out:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(output)
    print(output, end="")
    return 0 if result["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
