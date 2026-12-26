"""Measure original tech timings on SNES9x, for comparison with the native scripts.

Restores the canyon state before the Blue Imp ambush (Crono alone), walks
west into it, gives Crono every
single tech and full MP on their sheets before the fight builds its tech
records (a MEASUREMENT poke of $2830/$2837 and the sheets, not a story
fixture), casts each requested tech with ordinary pad input and records,
per action, the frames of the original events:

  open   $A013 0 -> 1            (the action loop, C1/40A6)
  first  the first track cursor ($5DBD + 4t, 24-bit) move after the load (C1/4CEF)
  show   $A3D1 0 -> 1            (op 50's first visit, C1/5AE0)
  end    $9876 incremented       (op 01, C1/4D00)
  close  $A013 1 -> 0            (C1/41BA)

Writes build/re/snes-tech-timing.json.
"""

from __future__ import annotations

import argparse
import ctypes as C
import json

import toolpath  # noqa: F401
from roms import snes_rom
from snes_oracle import ROOT, SnesOracle

STATE = ROOT / "build/oracle/canyon-entry-31394.state"  # before the Blue Imp ambush
# Free-running frame counters (NMI-driven and main-loop-driven), recorded to tell lag frames apart.
COUNTERS = (0x007C, 0x0400, 0x96F1, 0x9931, 0xA4EF, 0xCE14)


def poke(o, address, data):
    C.memmove(o.lib.retro_get_memory_data(2) + address, bytes(data), len(data))


def measure(member: int, entry: int, wait: int, want: int | None = None) -> dict:
    o = SnesOracle(snes_rom())
    try:
        o.load(STATE)
        for cid in (0, 1):
            poke(o, 0x2830 + cid, [8])
            poke(o, 0x2837 + cid, [0xFF])
            poke(o, 0x2600 + cid * 80 + 7, [99, 0, 99, 0])
        o.run(300, ("LEFT",))
        o.run(wait)
        seq = []
        if member:
            seq += [(("RIGHT",), 1), ((), 8)]
        seq += [(("DOWN",), 1), ((), 12), (("A",), 1), ((), 16)]
        seq += [(("DOWN",), 1), ((), 12)] * (entry // 2) + [(("RIGHT",), 1), ((), 12)] * (
            entry % 2
        )  # two columns
        seq += [(("A",), 1), ((), 8), (("A",), 1)]
        ev, cursors0, idle, trace = {}, None, 0, []
        prev = o.wram()
        for _ in range(6000):
            if "open" not in ev and not prev[0xA013]:
                idle += 1
                if idle >= 30:
                    idle = 0
                    for k, n in seq:
                        o.run(n, k)
                    prev = o.wram()
                    continue
            o.run(1)
            r = o.wram()
            f = o.frame
            if (
                not prev[0xA013]
                and r[0xA013]
                and "open" not in ev
                and r[0xAE91] == member
                and (want is None or (r[0x9877], r[0xAE93]) == (want, want))
            ):  # else a mis-entered menu: retry next turn
                ev.update(open=f, selector=r[0x9877], tech=r[0xAE93], actor=r[0xAE91])
            if "open" in ev:
                cur = bytes(r[0x5DBD:0x5DFD])
                trace.append(
                    (
                        f,
                        [
                            cur[4 * i] | cur[4 * i + 1] << 8 | cur[4 * i + 2] << 16
                            for i in range(16)
                        ],  # 24-bit, 4 per track
                        [(r[0x1D0C + i], r[0x1D23 + i]) for i in range(11)],  # the feet
                        [r[a] for a in COUNTERS],
                        [r[0xCA35 + 16 * k] | r[0xCA36 + 16 * k] << 8 for k in range(2)],
                    )
                )  # the programs' $CA35
                if cursors0 is None:
                    cursors0 = cur
                elif "first" not in ev and cur != cursors0:
                    if "load" not in ev:
                        ev["load"] = f
                        cursors0 = cur
                    else:
                        ev["first"] = f
                if not prev[0xA3D1] and r[0xA3D1] and "show" not in ev:
                    ev["show"] = f
                if r[0x9876] != prev[0x9876] and "end" not in ev:
                    ev["end"] = f
                if prev[0xA013] and not r[0xA013]:
                    ev["close"] = f
                    break
            prev = r
        base = ev.get("open", 0)
        out = {
            k: (v - base if k in ("load", "first", "show", "end", "close") else v)
            for k, v in ev.items()
        }
        out["trace"] = [(f - base, *rest) for f, *rest in trace]
        return out
    finally:
        o.close()


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument(
        "--techs", default="0:0:1,0:1:2,0:2:3,0:3:4", help="member:menu-entry[:tech id] triples"
    )
    ap.add_argument("--wait", type=int, default=400)
    args = ap.parse_args()
    rows = []
    for pair in args.techs.split(","):
        member, entry, *want = (int(x, 0) for x in pair.split(":"))
        row = dict(
            member=member,
            entry=entry,
            **measure(member, entry, args.wait, want[0] if want else None),
        )
        print(json.dumps({k: v for k, v in row.items() if k != "trace"}))
        rows.append(row)
    out = ROOT / "build/re/snes-tech-timing.json"
    out.write_text(
        json.dumps(
            dict(state=str(STATE), measurement_poke="techs and MP on the sheets", rows=rows),
            indent=1,
        )
    )


if __name__ == "__main__":
    main()
