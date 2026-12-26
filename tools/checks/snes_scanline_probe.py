"""Log the SNES V counter each time the battle reaches its frame wait (C1/0080).

Patches a copy of the ROM in build/re, never the original: C1/0080 calls a stub in
the free tail of bank CC that stores the scanline at $7F:8000, WRAM the Blue Imp
fight leaves untouched. The stub costs cycles, so a run stays frame-identical to
the clean one only for a while; the script prints where they part.

  python tools/checks/snes_scanline_probe.py none 1800      the Blue Imp fight
  python tools/checks/snes_scanline_probe.py 9A 1800        enemy 9A in its arena

Writes build/re/scan-<enemy>.pkl. See "Skipped lost frames" in docs/battle-trace.md.
"""

import ctypes as C
import json
import pickle
import sys
import hashlib as _h
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import toolpath  # noqa: F401
from roms import snes_rom
from battle_trace import HP999, snes_frame, battle_start
import snes_oracle
from snes_oracle import SnesOracle


class _S:
    @staticmethod
    def sha256(d):
        class R:
            def hexdigest(s):
                return (
                    "06d1c2b06b716052c5596aaa0c2e5632a027fee1a9a28439e509f813c30829a9"
                    if len(d) == 4194304
                    else _h.sha256(d).hexdigest()
                )

        return R()


snes_oracle.hashlib = (
    _S  # the oracle only accepts the verified ROM; this probe patches a copy on purpose
)
OUT = ROOT / "build/re"
_ST = bytes(
    [
        0xC2,
        0x10,
        0xDA,
        0xAF,
        0x37,
        0x21,
        0x00,
        0xC2,
        0x20,
        0xAF,
        0xFE,
        0x82,
        0x7F,
        0xAA,
        0xE2,
        0x20,
        0xAF,
        0x3D,
        0x21,
        0x00,
        0x9F,
        0x00,
        0x80,
        0x7F,
        0xAF,
        0x3D,
        0x21,
        0x00,
        0x29,
        0x01,
        0x9F,
        0x01,
        0x80,
        0x7F,
        0xAF,
        0x3F,
        0x21,
        0x00,
        0xC2,
        0x20,
        0x8A,
        0x18,
        0x69,
        0x02,
        0x00,
        0x29,
        0xFF,
        0x01,
        0x8F,
        0xFE,
        0x82,
        0x7F,
        0xE2,
        0x20,
        0xA9,
        0x01,
        0x8F,
        0xFC,
        0x82,
        0x7F,
        0xFA,
    ]
)
STUB = (
    bytes([0x08, 0xE2, 0x20, 0x48, 0xAF, 0xFC, 0x82, 0x7F, 0xD0, len(_ST)])
    + _ST
    + bytes(
        [
            0x68,
            0x28,
            0x22,
            0x36,
            0x00,
            0xCD,
            0x08,
            0xE2,
            0x20,
            0x48,
            0xA5,
            0x9E,
            0xD0,
            0x06,
            0xA9,
            0x00,
            0x8F,
            0xFC,
            0x82,
            0x7F,
            0x68,
            0x28,
            0x6B,
        ]
    )
)


def rom():
    b = bytearray(snes_rom().read_bytes())
    at = 0x0CFF00
    assert b[at : at + len(STUB)] == b"\xff" * len(STUB)
    b[at : at + len(STUB)] = STUB
    b[0x10080:0x10084] = bytes([0x22, 0x00, 0xFF, 0xCC])
    p = OUT / "rom_scan.sfc"
    p.write_bytes(b)
    return p


def run(path, enemy, frames, log):
    sc = json.loads((ROOT / "data/battle_scenarios.json").read_text())["scenarios"][0]["snes"]
    o = SnesOracle(path)
    o.load(ROOT / "build/oracle" / f"{sc['state']}.state")
    for k, n in sc["walk"]:
        o.run(n, (k,))
    mem = o.lib.retro_get_memory_data(2)
    C.memmove(mem + 0x182FC, bytes(4), 4)
    if enemy is not None:
        w = o.wram()
        C.memmove(mem + 0x2603, HP999, 4)
        for ob in range(0x80):
            if w[0x1100 + ob * 2] in (5, 6):
                C.memmove(mem + 0x1101 + ob * 2, bytes([enemy]), 1)
    rows = []
    last = 0
    for f in range(frames):
        o.run(1)
        r = bytes(o.wram()[:0x10000])
        row = snes_frame(r)
        row.update(e5=r[0xE5], pass27=r[0x27], b186=r[0xB186] | r[0xB187] << 8)
        if log:
            buf = C.string_at(mem + 0x18000, 0x300)
            idx = buf[0x2FE] | buf[0x2FF] << 8
            st = []
            while last != idx:
                st.append(buf[last] | (buf[last + 1] & 1) << 8)
                last = (last + 2) & 0x1FF
            row["stamps"] = st
        rows.append(row)
    o.close()
    return rows


if __name__ == "__main__":
    enemy = None if sys.argv[1] == "none" else int(sys.argv[1], 16)
    frames = int(sys.argv[2])
    base = run(snes_rom(), enemy, frames, False)
    pat = run(rom(), enemy, frames, True)
    z = battle_start(base, True)
    zp = battle_start(pat, True)
    diffs = [
        k
        for k in range(min(len(base), len(pat)))
        if any(base[k][f] != pat[k][f] for f in ("atb", "rng", "ptr", "action", "feet"))
    ]
    print("start", z, zp, "frames that differ from the clean run", len(diffs), diffs[:5])
    pickle.dump((pat, z), open(OUT / f"scan-{sys.argv[1]}.pkl", "wb"))
