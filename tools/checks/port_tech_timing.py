"""Measure the port's tech timings, for comparison with tools/checks/snes_tech_timing.py.

Loads the game, selects a developer checkpoint
(the Blue Imp ambush by default, walking west into it as the SNES measurement
does), gives the party every tech and full MP on their sheets before the
fight copies them and takes the SNES save's battle settings (MEASUREMENT
pokes, not fixtures), casts each requested
tech and records, relative to the action's opening frame:

  first  the script's first tick (0 when the action opens on its first op)
  show   ShowDamage's first visit (script.show 0 -> 1, the SNES $A3D1 rise)
  close  the action's end (the port closes on op 01's frame)

Actions with native choreography (Cyclone) report only close.
Writes build/re/port-tech-timing.json.
"""

from __future__ import annotations

import argparse
import ctypes as C
import json
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import toolpath  # noqa: F401
from cartridge import GAME, GAME_SYMBOLS
from gba_oracle import GbaOracle
from emulator_test import symbol  # noqa: E402
from checkpoints import load_catalog  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
A, B, SELECT, START, RIGHT, LEFT, UP, DOWN, R, L = (1 << i for i in range(10))


def poke(o, address, data):
    mapping, offset = o._resolve(address)
    C.memmove(mapping.pointer + offset, bytes(data), len(data))


def boot(checkpoint: str, walk: int):
    sym = GAME_SYMBOLS
    bdbg, sdbg = symbol(sym, "g_battle_debug"), symbol(sym, "g_battle_script_debug")
    global IPS
    IPS = symbol(sym, "g_battle_script_ip")
    ui_at = symbol(sym, "g_developer_debug")
    catalog = load_catalog()
    index = [c["id"] for c in catalog].index(checkpoint)
    o = GbaOracle(GAME).__enter__()
    for _ in range(200):
        try:
            o.state()
            break
        except RuntimeError:
            o.run(1)
    o.tick(START | SELECT)
    for _ in range(60):
        if struct.unpack("<8I", o.read(ui_at, 32))[1] == 1:
            break
        o.tick(0)
    for _ in range(len(catalog) + 2):
        cur = struct.unpack("<8I", o.read(ui_at, 32))[2]
        if cur == index:
            break
        o.tick(DOWN if cur < index else UP)
    o.tick(A)
    poked = False
    for f in range(6000):
        st = o.state()
        battle = struct.unpack("<32I", o.read(bdbg, 128))
        vm = o.opening(st)[31]
        if vm >> 24 in (2, 3):  # every frame: the checkpoint writes its own sheets after it boots
            for cid in (0, 1):
                poke(o, vm + 0x2830 + cid, [8])
                poke(o, vm + 0x2600 + cid * 80 + 7, [99, 0, 99, 0])
            # The SNES save's settings: Active mode, battle speed 4 ($2990 C4), $2989 00.
            poke(o, vm + 0x2989, [0x00])
            poke(o, vm + 0x2990, [0xC4])
            poked = True
        if battle[0] == 0x4C544142 and battle[1] == 2:
            break
        o.tick(LEFT if poked and f < walk else 0)
    return o, bdbg, sdbg


def measure(
    o, bdbg, sdbg, member: int, entry: int, target: int = 3, open_at: int | None = None
) -> dict:
    """open_at: confirm so the action opens that many frames after the first
    enemy step, as the SNES row being compared did (its open minus the step)."""
    feet = symbol(GAME_SYMBOLS, "g_battle_feet")
    clock = {"t": 0, "step": None, "feet": None}

    def tick(keys):
        o.tick(keys)
        clock["t"] += 1
        f = o.read(feet, 44)[12:]
        if clock["feet"] is not None and clock["step"] is None and f != clock["feet"]:
            clock["step"] = clock["t"] - 1
        clock["feet"] = f

    for _ in range(3000):
        battle = struct.unpack("<32I", o.read(bdbg, 128))
        if not battle[8] and (battle[16 + member] >> 24) == 1 and battle[5] == member:
            break
        if not battle[8] and (battle[16 + member] >> 24) == 1 and battle[5] != member:
            tick(R)
        tick(0)
    tick(A)
    tick(RIGHT)
    tick(A)
    for _ in range(entry):
        tick(RIGHT)
    tick(A)
    for key in (UP, LEFT, DOWN, RIGHT) * 3:  # the SNES measurement's target, the first enemy
        if struct.unpack("<32I", o.read(bdbg, 128))[7] == target:
            break
        tick(key)
        tick(0)
    while open_at is not None and (
        clock["step"] is None or clock["t"] - clock["step"] < open_at - 1
    ):
        tick(0)
    ev, t, trace = {"target": struct.unpack("<32I", o.read(bdbg, 128))[7]}, 0, []
    if clock["step"] is not None:
        ev["opened_after_step"] = clock["t"] + 1 - clock["step"]
    o.tick(A)
    for t in range(1, 1200):
        battle = struct.unpack("<32I", o.read(bdbg, 128))
        sc = struct.unpack("<2I", o.read(sdbg, 8))
        if "open" not in ev:
            if battle[8]:
                ev["open"] = t
                ev["scripted"] = sc[0] & 255
                ev["selector"] = (sc[0] >> 16) & 255
        else:
            rel = t - ev["open"]
            w = struct.unpack("<29I", o.read(IPS, 116))
            trace.append(
                (
                    rel,
                    [x & 0xFFFF for x in w[:16]],
                    [(x & 255, x >> 8 & 255) for x in w[16:27]],
                    list(w[27:]),
                )
            )
            if sc[0] & 255 and "first" not in ev:
                ev["first"] = rel - (sc[1] & 0xFFFF)
            if (sc[1] >> 16) and "show" not in ev:
                ev["show"] = rel
            if not battle[8]:
                ev["close"] = rel
                break
        o.tick(0)
    ev.pop("open", None)
    ev["trace"] = trace
    return ev


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--checkpoint", default="blue-imps")
    ap.add_argument("--walk", type=int, default=300)
    ap.add_argument("--techs", default="0:0,0:1,0:2")
    ap.add_argument(
        "--open-at", type=int, help="frames after the first enemy step to open each action"
    )
    args = ap.parse_args()
    rows = []
    for pair in args.techs.split(","):  # a fresh fight per tech, as on the SNES
        member, entry = (int(x) for x in pair.split(":"))
        o, bdbg, sdbg = boot(args.checkpoint, args.walk)
        try:
            row = dict(
                member=member,
                entry=entry,
                **measure(o, bdbg, sdbg, member, entry, open_at=args.open_at),
            )
        finally:
            o.__exit__(None, None, None)
        print(json.dumps({k: v for k, v in row.items() if k != "trace"}))
        rows.append(row)
    out = ROOT / "build/re/port-tech-timing.json"
    out.write_text(json.dumps(dict(checkpoint=args.checkpoint, rows=rows), indent=1))


if __name__ == "__main__":
    main()
