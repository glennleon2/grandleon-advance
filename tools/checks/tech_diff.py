"""Compare tech executions recorded on the SNES and on the port, instruction by instruction.

Inputs are build/re/snes-tech-timing.json (tools/checks/snes_tech_timing.py) and
build/re/port-tech-timing.json (tools/checks/port_tech_timing.py), rows in the same
order. Both record, every frame of the action, the 16 script track cursors
($5DBD on the SNES, CtScriptTrack.ip on the port, both bank<<16|address) and
each unit's feet. For every tech this reports:

  path     per track, the first script address where the two cursor paths
           (consecutive repeats removed) part, with the frames reached
  lag      the largest difference in the frame each shared address was reached
  motion   per unit, the first point where the feet paths part (>1 px)

The first path difference is where to read the port's interpreter: the
instruction before it ran differently. A lag without a path difference is a
timing difference only.

    python tools/checks/tech_diff.py [--json build/re/tech-diff.json]
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path
import toolpath  # noqa: F401
from roms import snes_rom

ROOT = Path(__file__).resolve().parents[2]


def runs(values):
    out = []
    for frame, value in values:
        if not out or out[-1][1] != value:
            out.append((frame, value))
    return out


def _terminators():
    """Script addresses holding a track or action end (class 1/2 ops)."""
    manifest = ROOT / "build/generated/battle_script_manifest.json"
    rom = snes_rom().read_bytes()
    ops = json.loads(manifest.read_text())["ops"]
    ends = {int(op, 16) for op, v in ops.items() if v["class"]}
    return rom, ends


ROM_ENDS = None


def ends_track(address, bank):
    """The SNES parks a finished track's cursor on its end op; the port reads 0."""
    global ROM_ENDS
    if ROM_ENDS is None:
        ROM_ENDS = _terminators()
    rom, ends = ROM_ENDS
    return rom[(bank & 0x3F) << 16 | address] in ends


def track_paths(trace):
    """{track: [(frame, address)]} for tracks that ever run."""
    paths = {}
    for row in trace:
        frame, cursors = row[0], row[1]
        for track, cursor in enumerate(cursors):
            paths.setdefault(track, []).append((frame, cursor & 0xFFFF))
    # A track that never moves is idle (the SNES leaves stale cursors there),
    # and a final cursor resting on an end op is the track having ended.
    banks = {}
    for row in trace:
        for track, cursor in enumerate(row[1]):
            if cursor >> 16:
                banks[track] = cursor >> 16
    result = {}
    for t, p in paths.items():
        path = [r for r in runs(p) if r[1]]
        if path and t in banks and ends_track(path[-1][1], banks[t]):
            path = path[:-1]
        if len(path) > 1:
            result[t] = path
    return result


def unit_paths(trace):
    paths = {}
    for row in trace:
        frame, feet = row[0], row[2]
        for unit, xy in enumerate(feet):
            if any(xy):
                paths.setdefault(unit, []).append((frame, tuple(xy)))
    return {u: runs(p) for u, p in paths.items()}


def first_split(snes, port, close):
    for index, ((sf, sv), (pf, pv)) in enumerate(zip(snes, port)):
        if not close(sv, pv):
            return dict(step=index, snes=dict(frame=sf, value=sv), port=dict(frame=pf, value=pv))
    if len(snes) != len(port):
        index = min(len(snes), len(port))
        longer, name = (snes, "snes") if len(snes) > len(port) else (port, "port")
        return dict(step=index, only=name, value=longer[index][1], frame=longer[index][0])
    return None


def align(snes, port):
    """Start the SNES path at the port's first observed address.

    The two recorders open at different points of the action (the port's
    flag rises later), so the port's first sample can be several
    instructions in. Returns the SNES suffix and the frame offset, or None.
    """
    if not port:
        return snes, 0
    for index, (frame, value) in enumerate(snes):
        if value == port[0][1]:
            return snes[index:], frame - port[0][0]
    return None


def compare(snes_row, port_row):
    result = dict(
        member=snes_row.get("member"),
        entry=snes_row.get("entry"),
        close=dict(snes=snes_row.get("close"), port=port_row.get("close")),
        path={},
        motion={},
    )
    s_tracks, p_tracks = track_paths(snes_row["trace"]), track_paths(port_row["trace"])
    lag, offsets = 0, []
    for track in sorted(set(s_tracks) | set(p_tracks)):
        s, p = s_tracks.get(track, []), p_tracks.get(track, [])
        aligned = align(s, p)
        if aligned is None:
            result["path"][track] = dict(
                step=0,
                snes=dict(frame=s[0][0], value=s[0][1]) if s else None,
                port=dict(frame=p[0][0], value=p[0][1]),
                unaligned=True,
            )
            continue
        s, offset = aligned
        if p:
            offsets.append(offset)
        split = first_split(s, p, lambda a, b: a == b)
        if split:
            result["path"][track] = split
        for (sf, sv), (pf, pv) in zip(s, p):
            if sv != pv:
                break
            lag = max(lag, abs(sf - offset - pf))
    result["lag"] = lag
    offset = min(offsets) if offsets else 0
    result["offset"] = offset
    if result["close"]["snes"] is not None:
        result["close"]["snes_aligned"] = result["close"]["snes"] - offset
    s_units, p_units = unit_paths(snes_row["trace"]), unit_paths(port_row["trace"])
    for unit in sorted(set(s_units) & set(p_units)):
        s = [(f, v) for f, v in s_units[unit] if f >= offset] or s_units[unit][-1:]
        split = first_split(
            runs(s), p_units[unit], lambda a, b: abs(a[0] - b[0]) <= 1 and abs(a[1] - b[1]) <= 1
        )
        if split:
            result["motion"][unit] = split
    return result


def main():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("--snes", type=Path, default=ROOT / "build/re/snes-tech-timing.json")
    parser.add_argument("--port", type=Path, default=ROOT / "build/re/port-tech-timing.json")
    parser.add_argument("--json", type=Path, default=ROOT / "build/re/tech-diff.json")
    args = parser.parse_args()
    snes_rows = json.loads(args.snes.read_text())["rows"]
    port_rows = json.loads(args.port.read_text())["rows"]
    results = [compare(s, p) for s, p in zip(snes_rows, port_rows)]
    for r in results:
        paths = ", ".join(f"track {t} step {d['step']}" for t, d in r["path"].items())
        motion = ", ".join(f"unit {u} step {d['step']}" for u, d in r["motion"].items())
        print(
            f"member {r['member']} entry {r['entry']}: close {r['close']['snes']}/{r['close']['port']} "
            f"lag {r['lag']} | path: {paths or 'same'} | motion: {motion or 'same'}"
        )
    args.json.write_text(json.dumps(results, indent=1, default=str))


if __name__ == "__main__":
    main()
