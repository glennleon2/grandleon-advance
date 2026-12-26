"""Census of every original battle animation script in the USA ROM.

Walks the scripts the SNES can dispatch, the way C1/4CA2 runs them:

* PC techs     CD:45A6[tech*7][0] -> CD:5EF0[sel*2] -> bank CE
* PC items     CD:5C26[item-BC][0] -> CD:63F0[sel*2] -> bank CE
* PC physicals CD:4000/4007/400E[char] -> CD:5EC6[sel*2] -> bank CE
* enemy attack CD:4926/4F26[id*6] -> CD:5FF0[sel*2] -> bank CD
* enemy tech   CD:5526[tech*7][0] -> CD:61F0[sel*2] -> bank CD

A header is two big-endian track masks (word 0 unless $A0B3 bit 40) and one
little-endian track pointer per set bit, MSB first (C1/4562). Ops dispatch
through C1:7A6B; each length is read from its handler's `LDA #n / JMP
C1/75BB` tail, with the handlers that do not end that way named below
(each checked by disassembly). `1E ss` descends into CE:0000[ss*2] (C1/56CC)
and `1F` returns (C1/56FB).
"""

from __future__ import annotations

import argparse
import json
from collections import Counter, defaultdict
from pathlib import Path
from roms import snes_rom

ROOT = Path(__file__).resolve().parents[1]
OP_TABLE = 0x017A6B
END_HANDLERS = {0x4CF0: "track-end", 0x4CF7: "end-action"}
# Handlers whose advance is not the canonical tail, keyed by C1 address.
FIXED = {
    0x5D12: 1,
    0x5840: 1,
    0x5879: 1,
    0x4D04: 2,
    0x4E22: 2,
    0x4EA2: 2,
    0x56CC: 2,
    0x56FB: 1,
    0x5ADB: 1,
    0x5D1D: 2,
    0x5DD3: 2,
    0x5FDE: 2,
    0x5806: 1,
    0x4F54: 1,
    0x566C: 1,
    0x567D: 2,
    0x5E87: 1,
    0x4FE3: 2,
    0x60E6: 3,
    0x6258: 2,
    0x6FFC: 1,
    0x6AF0: 2,
    0x69C3: 2,
    0x6751: 1,
    0x5409: 3,
    0x541B: 1,
    0x542D: 2,
    0x5611: 3,
    0x6299: 3,
    0x577D: 3,
    0x702B: 1,
    0x7579: 2,
    0x672E: 2,
    0x58DC: 1,
    0x61EB: 1,
    0x61F5: 1,
    0x74B4: 4,
    0x705A: 2,
    0x6F53: 5,
    0x5F13: 3,
    0x6743: 3,
    0x6F9A: 3,
    0x6F75: 4,
    0x691B: 3,
    0x521C: 3,
    0x720E: 1,
    0x740B: 3,
    0x6FEF: 2,
    0x4FBF: 3,
    0x4FD1: 1,
    0x674A: 2,
    0x69BA: 1,
    0x7349: 1,
    0x73AD: 1,
    0x7364: 1,
    0x6F31: 4,
    0x6CF3: 5,
}


def load_rom(path: Path) -> bytes:
    data = path.read_bytes()
    return data[512:] if len(data) % 0x8000 == 512 else data


def u16(rom: bytes, at: int) -> int:
    return rom[at] | rom[at + 1] << 8


def handler(rom: bytes, op: int) -> int:
    return u16(rom, OP_TABLE + op * 2)


def scanned_length(rom: bytes, op: int) -> int:
    base = 0x010000 | handler(rom, op)
    for i in range(0x60):
        b = rom[base + i]
        if b == 0xA9 and rom[base + i + 2 : base + i + 5] == b"\x4c\xbb\x75":
            return rom[base + i + 1]
        if b in (0x4C, 0x60, 0x6B):
            break
    return -1


def op_length(rom: bytes, at: int) -> int:
    op = rom[at]
    if op == 0x80:  # C1/621B: counted block, low nibble bytes
        return 1 + (rom[at + 1] & 0x0F)
    h = handler(rom, op)
    if h in (0x5D12, 0x5840, 0x5879):
        return 1
    n = scanned_length(rom, op)
    if n > 0:
        return n
    return FIXED.get(h, -1)


def script_ptr(rom: bytes, kind: str, sel: int) -> int:
    table, bank = {
        "tech": (0x0D5EF0, 0x0E0000),
        "item": (0x0D63F0, 0x0E0000),
        "phys": (0x0D5EC6, 0x0E0000),
        "eatk": (0x0D5FF0, 0x0D0000),
        "etech": (0x0D61F0, 0x0D0000),
    }[kind]
    return bank | u16(rom, table + sel * 2)


def tracks(rom: bytes, hdr: int, word: int = 0) -> list[tuple[int, int]]:
    bank = hdr & 0xFF0000
    mask = rom[hdr + word * 2] << 8 | rom[hdr + word * 2 + 1]
    out, p = [], hdr + 4
    for track in range(16):
        if mask & (0x8000 >> track):
            out.append((track, bank | u16(rom, p)))
            p += 2
    return out


def walk(
    rom: bytes, at: int, ops: Counter, problems: list, depth: int = 0, seen: set | None = None
) -> None:
    seen = set() if seen is None else seen
    for _ in range(1024):
        if at in seen:
            return  # a loop back (02/03 style jumps are not ops; guard only)
        seen.add(at)
        op = rom[at]
        ops[op] += 1
        h = handler(rom, op) if op < 0xE0 else -1
        if op >= 0xE0:
            problems.append(f"op {op:02X} beyond table @ {at:06X}")
            return
        if h in END_HANDLERS or op == 0x1F:
            return
        n = op_length(rom, at)
        if n <= 0:
            problems.append(f"unsized op {op:02X} (C1/{h:04X}) @ {at:06X}")
            return
        if op == 0x1E and depth < 4:
            sub = 0x0E0000 | u16(rom, 0x0E0000 + rom[at + 1] * 2)
            walk(rom, sub, ops, problems, depth + 1, seen)
        at += n
    problems.append(f"runaway @ {at:06X}")


def census(rom: bytes) -> dict:
    jobs = []
    for tech in range(1, 0x75):
        jobs.append(("tech", tech, rom[0x0D45A6 + tech * 7]))
    for item in range(0xBC, 0xF2):
        jobs.append(("item", item, rom[0x0D5C26 + (item - 0xBC) * 7]))
    for char in range(7):
        for table in (0x0D4000, 0x0D4007, 0x0D400E):
            jobs.append(("phys", char, rom[table + char]))
    for enemy in range(256):
        for table in (0x0D4926, 0x0D4F26):
            jobs.append(("eatk", enemy, rom[table + enemy * 6]))
    for tech in range(256):
        jobs.append(("etech", tech, rom[0x0D5526 + tech * 7]))
    scripts: dict[tuple[str, int], dict] = {}
    totals, users = Counter(), defaultdict(set)
    for kind, ident, sel in jobs:
        key = (kind, sel)
        if key in scripts:
            scripts[key]["users"].append(ident)
            continue
        hdr = script_ptr(rom, kind, sel)
        ops, problems = Counter(), []
        trk = tracks(rom, hdr)
        for _, start in trk:
            walk(rom, start, ops, problems)
        scripts[key] = {
            "kind": kind,
            "sel": sel,
            "header": f"{hdr:06X}",
            "tracks": [t for t, _ in trk],
            "ops": dict(ops),
            "problems": problems,
            "users": [ident],
        }
        for op, n in ops.items():
            totals[op] += n
            users[op].add(f"{kind}:{sel:02X}")
    return {
        "scripts": list(scripts.values()),
        "ops": {
            f"{op:02X}": {
                "count": n,
                "handler": f"C1/{handler(rom, op):04X}",
                "scripts": len(users[op]),
            }
            for op, n in sorted(totals.items())
        },
    }


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--rom", type=Path, default=snes_rom())
    ap.add_argument("--out", type=Path, default=ROOT / "build" / "battle-script-census.json")
    args = ap.parse_args()
    result = census(load_rom(args.rom))
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(result, indent=1))
    bad = [s for s in result["scripts"] if s["problems"]]
    print(
        f"{len(result['scripts'])} scripts, {len(result['ops'])} distinct ops, {len(bad)} with problems"
    )
    for op, info in result["ops"].items():
        print(op, info["handler"], info["count"], info["scripts"])
    for s in bad[:40]:
        print(s["kind"], f"{s['sel']:02X}", s["header"], s["problems"][:2])


if __name__ == "__main__":
    main()
