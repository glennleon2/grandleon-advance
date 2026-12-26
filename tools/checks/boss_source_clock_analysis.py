"""Separate original action loader stages and main-loop visits in clock captures.

This diagnoses source scheduling work; it does not set native frame delays or
change the strict opening comparison's alignment or tolerances.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import toolpath  # noqa: F401

LOAD_START = 0xC14833
SCRIPT_VISIT = 0xC14BBE
POSE_SELECT = 0xC14283
POSE_COPY = 0xC11C4A
POSE_RETURN = 0xC1430A
INTERRUPTS = {0xD1E77C, 0xD1FE97}
STAGES = {
    LOAD_START: "load",
    0xC14841: "sheets_done",
    0xC1485B: "effect_done",
    0xC14864: "palette_done",
    0xC1488D: "frames_done",
    0xC140B0: "load_done",
    SCRIPT_VISIT: "script_visit",
}
MASTER_CYCLES_PER_SCANLINE = 1364
SHORT_SCANLINE = 240


def boundary(event, start):
    return {
        "frame": event["frame"] - start,
        **{key: event[key] for key in ("scanline", "cycles", "effect", "sheets")},
    }


def preserved(report):
    """Reject captures whose instrumentation changed the source machine."""
    return (
        report.get("passed") is True
        and report.get("differing_frames") == []
        and report.get("final_machine_state_identical") is True
        and not report.get("source_rom_patched", True)
        and not report.get("source_core_file_patched", True)
        and report.get("system", {}).get("rom_patches") == []
        and bool(report.get("control_recording_sha256"))
        and report["control_recording_sha256"] == report.get("traced_recording_sha256")
        and bool(report.get("control_machine_sha256"))
        and report["control_machine_sha256"] == report.get("traced_machine_sha256")
    )


def analyze(report):
    if not preserved(report):
        raise ValueError("Source clock capture did not preserve the control machine")
    actions = []
    copies = []
    current = None
    selected = None
    copying = None
    for event in report["events"]:
        pc = event["pc"]
        if pc == LOAD_START:
            current = {"start": event["frame"], "boundaries": {}, "visits": []}
            actions.append(current)
        if current is not None:
            name = STAGES.get(pc)
            if name is not None and name not in current["boundaries"]:
                current["boundaries"][name] = boundary(event, current["start"])
            if pc == SCRIPT_VISIT:
                current["visits"].append(event["frame"] - current["start"])
        if pc == POSE_SELECT:
            selected = event["x"]
        elif pc == POSE_COPY:
            copying = (event, selected, 0)
        elif pc in INTERRUPTS and copying is not None:
            copying = (*copying[:2], copying[2] + 1)
        elif pc == POSE_RETURN and copying is not None:
            start, unit, interrupts = copying
            # Scanline 240 is four master cycles shorter on alternating NTSC
            # fields. Only quote an exact duration when no field/short-line
            # boundary or interrupt separates the two instruction boundaries.
            same_field = start["frame"] == event["frame"]
            short_line = start["scanline"] <= SHORT_SCANLINE <= event["scanline"]
            duration = None
            if same_field and not short_line and interrupts == 0:
                duration = (
                    (event["scanline"] - start["scanline"]) * MASTER_CYCLES_PER_SCANLINE
                    + event["cycles"]
                    - start["cycles"]
                )
                if duration < 0:
                    raise ValueError("Nonmonotonic source pose-copy boundaries")
            copies.append(
                dict(
                    frame=start["frame"],
                    unit=unit,
                    assembly=start["accumulator"] & 255,
                    start=boundary(start, start["frame"]),
                    end=boundary(event, start["frame"]),
                    interrupts=interrupts,
                    elapsed_master_cycles=duration,
                )
            )
            copying = None
    for action in actions:
        boundaries = action["boundaries"]
        action["loader_complete"] = len(boundaries) == len(STAGES)
        visits = action.pop("visits")
        action["script_visits"] = len(visits)
        # A gap is an observation about interpreter visits, not a command to
        # freeze movement, effects, ATB or the native renderer for that gap.
        action["script_visit_gaps"] = [
            dict(after=before, before=after, refreshes=after - before - 1)
            for before, after in zip(visits, visits[1:])
            if after - before > 1
        ]
    return dict(
        control_preserved=True,
        frames=report["frames"],
        identity={
            key: report.get(key) for key in ("reference", "source_state_sha256", "core_sha256")
        },
        source_rom_sha256=report["system"].get("rom_sha256"),
        actions=actions,
        pose_copies=copies,
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("captures", nargs="+", type=Path)
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    result = {}
    for path in args.captures:
        if path.stem in result:
            parser.error(f"Duplicate capture name: {path.stem}")
        raw = path.read_bytes()
        result[path.stem] = analyze(json.loads(raw))
        result[path.stem]["capture_sha256"] = hashlib.sha256(raw).hexdigest()
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(result, indent=2) + "\n")
    for name, report in result.items():
        print(
            f"{name}: {len(report['actions'])} loaders, "
            f"{len(report['pose_copies'])} pose copies; source machine preserved"
        )


if __name__ == "__main__":
    main()
