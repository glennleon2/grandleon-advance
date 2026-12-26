"""Load every boss-* checkpoint through the real debug menu and check its fight.

Each row must reach a battle whose combatants include the solved enemy, from the
compiled catalog, with no other help. Needs a probe cartridge in build/probe/ built
after tools/checks/boss_checkpoints.py (see tools/checks/boss_solver.py).

    python tools/checks/boss_checkpoint_check.py
"""

from __future__ import annotations

import json
import struct
import sys

import toolpath  # noqa: F401
from cartridge import VARIANT
from battle_trace import ROOT
from boss_checkpoints import ROSTER, slug
from boss_solver import BOSSES
from checkpoints import load_catalog
from emulator_test import emulator_lock, symbol
from gba_oracle import GbaOracle

A, SELECT, START, DOWN, UP = 1, 4, 8, 128, 64


def main() -> int:
    sym = VARIANT.with_suffix(".sym")
    ui, fighters = symbol(sym, "g_developer_debug"), symbol(sym, "g_battle_ids")
    catalog = load_catalog()
    ids = [c["id"] for c in catalog]
    results, bad = {}, []
    with emulator_lock(wait_seconds=500):
        for name in ROSTER:
            row = slug(name)
            if row not in ids:
                continue
            index = ids.index(row)
            # A fresh boot: a row that fails leaves its diagnostic menu open.
            with GbaOracle(VARIANT) as o:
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
                    o.tick(DOWN if (index - cur) % len(catalog) < len(catalog) / 2 else UP)
                o.tick(A)
                o.tick(0, 8)  # the menu closes a few frames after the press
                seen, frames = None, 0
                for frames in range(0, 9000, 30):
                    st = o.state()
                    vm = o.opening(st)[31]
                    if vm >> 24 in (2, 3) and o.read(vm + 0x117, 1)[0] & 1:
                        o.tick(0, 3)
                        seen = sorted({v - 1 for v in o.read(fighters, 8) if v})
                        break
                    if struct.unpack("<8I", o.read(ui, 32))[1] == 1:
                        break  # the diagnostic menu: preparation failed or timed out
                    o.run(30)
                ok = bool(seen and set(seen) & set(BOSSES[name]))
                results[name] = dict(ok=ok, frames=frames, fighters=seen, scene=o.state()[25])
            if not ok:
                bad.append(name)
            print(name, results[name], flush=True)
    (ROOT / "build/re").mkdir(parents=True, exist_ok=True)
    (ROOT / "build/re/boss-checkpoints.json").write_text(json.dumps(results, indent=1))
    print(f"{len(results) - len(bad)} of {len(results)} fight the right enemy; failed: {bad}")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
