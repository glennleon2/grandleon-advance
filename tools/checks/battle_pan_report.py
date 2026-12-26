"""Measure the camera's whole trip: field view, battle framing, field view.

Loads each battle checkpoint on the game, mashes A until the fight ends
or the frame limit, and records the camera every frame. It scores what the eye
sees as a bad pan: the largest step, the largest change of step, direction
reversals, frames the formation spends cut off though it fits, and whether the
camera lands back on the field's own view.

    python tools/build.py
    python tools/checks/battle_pan_report.py --check
    python tools/checks/battle_pan_report.py --yakra-room
"""

from __future__ import annotations

import argparse
import json
import struct

import toolpath  # noqa: F401
from cartridge import GAME, GAME_SYMBOLS
from battle_trace import ROOT, _s16
from checkpoints import load_catalog
from emulator_test import emulator_lock, symbol
from gba_oracle import GbaOracle

A, SELECT, START, DOWN, UP = 1, 4, 8, 128, 64
DEFAULT = ["blue-imps", "gato"]
LIMITS = dict(entry_step=6, step=6, jerk=2, entry_reversals=0, return_step=6)


def open_checkpoint(o, ui, checkpoint):
    catalog = load_catalog()
    index = [c["id"] for c in catalog].index(checkpoint)
    for _ in range(200):
        try:
            o.state()
            break
        except RuntimeError:
            o.run(1)
    o.tick(START | SELECT)
    for _ in range(90):
        if struct.unpack("<8I", o.read(ui, 32))[1] == 1:
            break
        o.tick(0)
    for _ in range(len(catalog) + 2):
        cur = struct.unpack("<8I", o.read(ui, 32))[2]
        if cur == index:
            o.tick(A)
            return
        o.tick(DOWN if (index - cur) % len(catalog) < len(catalog) / 2 else UP)
    raise AssertionError(f"Developer menu never selected {checkpoint}")


def record(checkpoint: str, frames: int, keep_fighting: bool) -> dict:
    sym = GAME_SYMBOLS
    dbg, ui = (symbol(sym, n) for n in ("g_battle_debug", "g_developer_debug"))
    with GbaOracle(GAME) as o:
        open_checkpoint(o, ui, checkpoint)
        rows, began, ended = [], None, None
        for f in range(frames):
            s = o.opening(o.state())
            b = struct.unpack("<2I", o.read(dbg, 8))
            on = b[0] == 0x4C544142 and b[1] != 0
            if on and began is None:
                began = len(rows)
            if began is not None and ended is None and not on:
                ended = len(rows)
            rows.append((_s16(s[10] & 0xFFFF), _s16(s[11] & 0xFFFF)))
            if ended is not None and len(rows) > ended + 240:
                break
            mash = A if keep_fighting and on and f % 12 == 0 else 0
            o.tick(mash)
        return dict(rows=rows, began=began, ended=ended)


def check_yakra_room(frames: int) -> int:
    with emulator_lock(wait_seconds=120), GbaOracle() as o:
        sym = GAME_SYMBOLS
        dbg, ui, view, anim, feet = (
            symbol(sym, n)
            for n in (
                "g_battle_debug",
                "g_developer_debug",
                "g_battle_view",
                "g_battle_anim_debug",
                "g_battle_feet",
            )
        )
        open_checkpoint(o, ui, "boss-yakra")
        began = left = None
        camera, left_attack = [], []
        for f in range(frames):
            b = struct.unpack("<9I", o.read(dbg, 36))
            phase, action = b[1], b[8]
            if phase in (1, 2, 3) and o.state()[25] == 198:
                if began is None:
                    began = f
                    party_feet = struct.unpack("<3I", o.read(feet, 12))
                    left = min(range(3), key=lambda seat: _s16(party_feet[seat] & 65535))
                x = struct.unpack("<h", o.read(view, 2))[0]
                camera.append(x)
                if action:
                    actor, victim = struct.unpack("<2I", o.read(anim + 16, 8))
                    if actor >= 3 and victim == left:
                        left_attack.append(x)
            if began is not None and phase in (0, 4, 5):
                break
            o.tick(A if began is not None and f - began > 200 and f % 22 == 0 else 0)
        assert left_attack, "The replay never observed Yakra attacking the leftmost party member"
        report = dict(
            rom_sha256=o.system["rom_sha256"],
            frames=len(camera),
            camera_x=[min(camera), max(camera)],
            left_seat=left,
            left_attack_frames=len(left_attack),
            left_attack_x=[min(left_attack), max(left_attack)],
        )
        path = ROOT / "build/encounter-fix-yakra-room.json"
        path.write_text(json.dumps(report, indent=2) + "\n")
        print(json.dumps(report))
        # The source altar is 16 tiles wide, so a 240-pixel view has 16 pixels of room to pan.
        assert 0 <= min(camera) <= max(camera) <= 16, (
            "Yakra battle camera showed tiles outside the altar"
        )
        return 0


def score(r: dict) -> dict:
    rows, began, ended = r["rows"], r["began"], r["ended"]
    if began is None:
        return dict(began=None)
    span = rows[max(began - 2, 0) :]
    steps = [(b[0] - a[0], b[1] - a[1]) for a, b in zip(span, span[1:])]
    # A scene load's cut is outside the pan; a step over 32 pixels is one.
    steps = [s for s in steps if abs(s[0]) < 32 and abs(s[1]) < 32]
    biggest = max((max(abs(x), abs(y)) for x, y in steps), default=0)
    jerk = max(
        (max(abs(a[0] - b[0]), abs(a[1] - b[1])) for a, b in zip(steps, steps[1:])), default=0
    )
    reversals = 0
    for axis in (0, 1):
        last = 0
        for s in steps:
            if s[axis]:
                if last and (s[axis] > 0) != (last > 0):
                    reversals += 1
                last = s[axis]
    entry = rows[began : began + 240]
    entry_moved = sum(1 for a, b in zip(entry, entry[1:]) if a != b)
    # From 300 frames before the fight, so a scripted seek's pan counts as entry:
    # it must head to the framing once, never past it and back.
    lead = rows[max(began - 300, 0) : began + 240]
    lead_steps = [(b[0] - a[0], b[1] - a[1]) for a, b in zip(lead, lead[1:])]
    lead_steps = [s for s in lead_steps if abs(s[0]) < 32 and abs(s[1]) < 32]
    entry_step = max(
        (max(abs(b[0] - a[0]), abs(b[1] - a[1])) for a, b in zip(entry, entry[1:])), default=0
    )
    seek = rows[began - 1][1] - rows[max(began - 60, 0)][1] if began else 0
    entry_reversals = int(bool(seek) and (entry[-1][1] - rows[began][1]) * seek < 0)
    out = dict(
        began=began,
        ended=ended,
        step=biggest,
        jerk=jerk,
        reversals=reversals,
        entry_frames=entry_moved,
        entry_step=entry_step,
        entry_reversals=entry_reversals,
        field=rows[began],
        framed=entry[-1] if entry else None,
        travel=[entry[-1][0] - rows[began][0], entry[-1][1] - rows[began][1]] if entry else None,
    )
    if ended is not None:
        tail = rows[ended:]
        out["return_frames"] = sum(1 for a, b in zip(tail, tail[1:]) if a != b)
        out["landed"] = tail[-1]
        out["return_step"] = max(
            (max(abs(b[0] - a[0]), abs(b[1] - a[1])) for a, b in zip(tail, tail[1:])), default=0
        )
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--checkpoints", default=",".join(DEFAULT))
    ap.add_argument("--frames", type=int)
    ap.add_argument(
        "--yakra-room",
        action="store_true",
        help="verify the altar framing on the playable cartridge",
    )
    ap.add_argument(
        "--no-fight", action="store_true", help="stop mashing A: measure entry and reframes only"
    )
    ap.add_argument("--check", action="store_true", help="fail when a score passes its limit")
    a = ap.parse_args()
    if a.yakra_room:
        return check_yakra_room(a.frames or 13000)
    bad, results = 0, {}
    with emulator_lock(wait_seconds=120):
        for c in a.checkpoints.split(","):
            s = score(record(c, a.frames or 4000, not a.no_fight))
            results[c] = s
            print(c, json.dumps(s))
            for k, limit in LIMITS.items():
                if s.get(k, 0) > limit:
                    print(f"  OVER {k}: {s[k]} > {limit}")
                    bad += 1
    (ROOT / "build/re").mkdir(parents=True, exist_ok=True)
    (ROOT / "build/re/battle-pan-report.json").write_text(json.dumps(results, indent=1))
    return 1 if a.check and bad else 0


if __name__ == "__main__":
    raise SystemExit(main())
