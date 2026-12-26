"""Compare battle feet over time between the SNES and the port.

Walks into the Blue Imp ambush on both sides (the SNES canyon state that
tools/checks/snes_tech_timing.py uses, and the port's `blue-imps` developer
checkpoint), then idles with no input and records each unit's arena foot
every frame: $1D0C+i / $1D23+i on the SNES, g_battle_feet on the port.
Prints both timelines from each side's first frame with an enemy foot.
Writes build/re/battle-feet.json.
"""

from __future__ import annotations

import argparse
import json
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import toolpath  # noqa: F401
from cartridge import GAME_SYMBOLS
from roms import snes_rom
from snes_oracle import ROOT, SnesOracle  # noqa: E402
import port_tech_timing as port  # noqa: E402
from emulator_test import symbol  # noqa: E402

STATE = ROOT / "build/oracle/canyon-entry-31394.state"


def snes(frames: int, walk: int) -> list:
    o = SnesOracle(snes_rom())
    try:
        o.load(STATE)
        rows = []
        for f in range(walk + frames):
            o.run(1, ("LEFT",) if f < walk else ())
            r = o.wram()
            rows.append([(r[0x1D0C + i], r[0x1D23 + i]) for i in range(11)])
        return rows
    finally:
        o.close()


def gba(frames: int, walk: int) -> list:
    o, bdbg, _ = port.boot("blue-imps", walk)
    feet = symbol(GAME_SYMBOLS, "g_battle_feet")
    try:
        rows = []
        for _ in range(frames):
            w = struct.unpack("<11I", o.read(feet, 44))
            rows.append([(x & 0xFFFF, x >> 16) for x in w])
            o.tick(0)
        return rows
    finally:
        o.__exit__(None, None, None)


def start(rows: list) -> int:
    """The first frame an enemy steps: both sides' wander begins on it."""
    first = next(i for i, r in enumerate(rows) if r[3][0])
    return next(i for i in range(first + 1, len(rows)) if rows[i][3:] != rows[first][3:]) - 1


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--frames", type=int, default=900)
    ap.add_argument("--walk", type=int, default=300)
    ap.add_argument("--every", type=int, default=10)
    args = ap.parse_args()
    s, p = snes(args.frames, args.walk), gba(args.frames, args.walk)
    s0, p0 = start(s), start(p)
    print("first enemy step: snes frame", s0, "port frame", p0)
    for k in range(0, min(len(s) - s0, len(p) - p0), args.every):
        a, b = s[s0 + k], p[p0 + k]
        print(
            f"{k:4d} snes",
            " ".join("%3d,%3d" % a[i] for i in (0, 3, 4, 5)),
            " | port",
            " ".join("%3d,%3d" % b[i] for i in (0, 3, 4, 5)),
        )
    (ROOT / "build/re/battle-feet.json").write_text(json.dumps(dict(snes=s[s0:], port=p[p0:])))


if __name__ == "__main__":
    main()
