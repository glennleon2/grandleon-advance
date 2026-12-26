"""Development probe: the Gato fight with every Crono/Marle tech learned.

Loads the game in the in-process mGBA core,
selects the Gato checkpoint, gives both members all eight techs and full MP
on their sheets before the fight copies them (a DEVELOPMENT poke, not a
verification fixture), then casts the requested techs with ordinary input and
saves frames every few frames of each action to build/previews/techprobe/.
"""

from __future__ import annotations

import argparse
import ctypes as C
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import toolpath  # noqa: F401
from cartridge import GAME, GAME_SYMBOLS
from gba_oracle import GbaOracle  # noqa: E402
from emulator_test import symbol  # noqa: E402
from checkpoints import load_catalog  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
A, B, SELECT, START, RIGHT, LEFT, UP, DOWN, R, L = (1 << i for i in range(10))


def poke(o, address, data):
    mapping, offset = o._resolve(address)
    C.memmove(mapping.pointer + offset, bytes(data), len(data))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--techs", default="0:0,1:0", help="member:list-index pairs to cast")
    ap.add_argument("--every", type=int, default=6)
    ap.add_argument("--checkpoint", default="gato")
    args = ap.parse_args()
    out = ROOT / "build/previews/techprobe"
    out.mkdir(parents=True, exist_ok=True)
    sym = GAME_SYMBOLS
    bdbg, sdbg = symbol(sym, "g_battle_debug"), symbol(sym, "g_battle_script_debug")
    ui_at = symbol(sym, "g_developer_debug")
    tint_at, layer_at, colour_at = (
        symbol(sym, n) for n in ("fx_tint_on", "fx_tint_layer", "fx_tint")
    )
    last_tint = last_regs = None
    catalog = load_catalog()
    index = [c["id"] for c in catalog].index(args.checkpoint)
    with GbaOracle(GAME) as o:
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
            if not poked and vm >> 24 in (2, 3) and f > 20:
                for cid in (0, 1):
                    poke(o, vm + 0x2830 + cid, [8])
                    sheet = vm + 0x2600 + cid * 80
                    poke(o, sheet + 7, [99, 0, 99, 0])
                poked = True
            if battle[0] == 0x4C544142 and battle[1] == 2:
                break
            o.tick(0)
        print("battle running at", f)
        shots = 0
        for pair in args.techs.split(","):
            member, entry = (int(x) for x in pair.split(":"))
            for _ in range(3000):
                battle = struct.unpack("<32I", o.read(bdbg, 128))
                if not battle[8] and (battle[16 + member] >> 24) == 1 and battle[5] == member:
                    break
                if not battle[8] and (battle[16 + member] >> 24) == 1 and battle[5] != member:
                    o.tick(R)
                o.tick(0)
            o.tick(A)
            o.tick(RIGHT)
            o.tick(A)
            for _ in range(entry):
                o.tick(RIGHT)
            o.tick(A)
            o.tick(A)
            start = None
            for t in range(900):
                battle = struct.unpack("<32I", o.read(bdbg, 128))
                sc = struct.unpack("<2I", o.read(sdbg, 8))
                if battle[8] and start is None:
                    start = t
                    print(
                        f"member {member} entry {entry}: script on={sc[0] & 255} kind={(sc[0] >> 8) & 255} sel={(sc[0] >> 16) & 255:02X}"
                    )
                if start is not None and battle[8]:
                    regs = struct.unpack("<2I", o.read(sdbg + 8, 8))
                    if regs != last_regs:
                        last_regs = regs
                        if regs[1] & 0xFFFFFF:
                            print(
                                f"  frame {t - start}: CGWSEL {regs[0] & 255:02X} CGADSUB {regs[0] >> 8 & 255:02X} TS {regs[0] >> 16 & 255:02X} "
                                f"tintbytes {list(o.read(tint_at, 1))}{list(o.read(layer_at, 1))}{list(o.read(colour_at, 5))} windows {regs[0] >> 24} layers {o.read(symbol(sym, 'layer_count'), 1)[0]} choreo {struct.unpack('<8I', o.read(symbol(sym, 'g_battle_trace'), 32))[2] >> 24} COLDATA {regs[1] & 255},{regs[1] >> 8 & 255},{regs[1] >> 16 & 255} WOBJSEL {regs[1] >> 24:02X}"
                            )
                    tint = (
                        o.read(tint_at, 1)[0],
                        o.read(layer_at, 1)[0],
                        *o.read(colour_at, 5),
                    )  # r g b subtract half
                    if (tint[0] or tint[1]) and tint != last_tint:
                        last_tint = tint
                        print(
                            f"  frame {t - start}: {'palette' if tint[0] else 'layer'} tint {tint[2:]}"
                        )
                        o.screenshot(out / f"m{member}e{entry}_tint{t - start:04d}.png")
                if start is not None and t % args.every == 0 and battle[8]:
                    o.screenshot(out / f"m{member}e{entry}_{t - start:04d}.png")
                    shots += 1
                if start is not None and not battle[8]:
                    print(
                        f"  ended after {t - start} frames, script frames {sc[1] & 0xFFFF}, fault {sc[0] >> 24:02X}, unsupported {battle[14]:02X}, damage {battle[9]}"
                    )
                    break
                o.tick(0)
        print("saved", shots, "frames to", out)


if __name__ == "__main__":
    main()
