"""Time the Start menu on the game, in frames and CPU cycles.

Each action prints how many frames passed before the picture changed, the longest
gap between presented frames, and the largest frame cost. One frame is 280,896
cycles, and a gap of 1 means no frame was dropped. Saves the root and settings screens to build/previews/.

    python tools/build.py
    python tools/checks/field_menu_timing.py --check
"""

from __future__ import annotations

import argparse
import hashlib
import struct
import sys

import toolpath  # noqa: F401
from cartridge import GAME, GAME_SYMBOLS
from battle_trace import ROOT
from checkpoints import load_catalog
from emulator_test import emulator_lock, symbol
from gba_oracle import GbaOracle

A, B, SELECT, START, RIGHT, LEFT, UP, DOWN = (1 << i for i in range(8))
# Longest frame gap per action. Cursor moves must not rebuild: the default 2 catches that.
LIMITS = {"open": 10, "enter settings": 10, "back": 10, "close": 8}


def picture(o) -> str:
    return hashlib.md5(o.video[3]).hexdigest()


def action(o, sym, name: str, keys: int, settle: int = 24) -> dict:
    present, costs = symbol(sym, "g_present_debug"), symbol(sym, "g_frame_costs")
    before = picture(o)
    served = struct.unpack("<I", o.read(present, 4))[0]
    history = symbol(sym, "g_present_history")
    o.tick(keys)
    changed, worst, gaps = None, 0, 0
    for f in range(settle):
        if changed is None and picture(o) != before:
            changed = f + 1
        row = struct.unpack("<160I", o.read(costs, 640))
        worst = max(
            worst, max(row[i * 5] & 0x7FFFFFFF for i in range(32)) if f == settle - 1 else 0
        )
        o.tick(0)
    done = struct.unpack("<I", o.read(present, 4))[0] - served
    rows = struct.unpack("<32I", o.read(history, 128))
    gaps = max(rows[(served + 1 + k) & 31] for k in range(min(done, 32)))
    cost = struct.unpack("<160I", o.read(costs, 640))
    k = max(range(32), key=lambda i: cost[i * 5])
    split = dict(
        net=cost[k * 5], logic=cost[k * 5 + 1], render=cost[k * 5 + 2], irq=cost[k * 5 + 3]
    )
    result = dict(
        action=name,
        frames_to_change=changed,
        presents=done,
        of=settle + 1,
        longest_frame_gap=gaps,
        worst=split,
    )
    print(result)
    return result


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--checkpoint", default="cathedral-save")
    ap.add_argument("--check", action="store_true")
    a = ap.parse_args()
    sym = GAME_SYMBOLS
    ui = symbol(sym, "g_developer_debug")
    catalog = load_catalog()
    index = [c["id"] for c in catalog].index(a.checkpoint)
    results = []
    with emulator_lock(wait_seconds=400), GbaOracle(GAME) as o:
        for _ in range(200):
            try:
                o.state()
                break
            except RuntimeError:
                o.run(1)
        o.tick(START | SELECT)
        for _ in range(60):
            if struct.unpack("<8I", o.read(ui, 32))[1] == 1:
                break
            o.tick(0)
        for _ in range(len(catalog) + 2):
            cur = struct.unpack("<8I", o.read(ui, 32))[2]
            if cur == index:
                break
            o.tick(DOWN if cur < index else UP)
        o.tick(A)
        o.tick(0, 300)
        results.append(action(o, sym, "open", START))
        o.screenshot(ROOT / "build/previews/menu-root.png")
        results.append(action(o, sym, "cursor", DOWN, 12))
        results.append(action(o, sym, "enter settings", A))
        o.screenshot(ROOT / "build/previews/menu-settings.png")
        results.append(action(o, sym, "settings cursor", DOWN, 12))
        o.screenshot(ROOT / "build/previews/menu-settings-2.png")
        results.append(action(o, sym, "back", B))
        results.append(action(o, sym, "close", START))
    bad = [r for r in results if r["longest_frame_gap"] > LIMITS.get(r["action"], 2)]
    return 1 if a.check and bad else 0


if __name__ == "__main__":
    sys.exit(main())
