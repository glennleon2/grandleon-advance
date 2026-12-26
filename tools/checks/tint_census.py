"""Which battle effects carry a fixed colour, and how the port shows each one.

Walks every effect program the ROM names (D1:6240, the lengths and flow of
tools/battle_program_census.py) and follows CGWSEL, CGADSUB, TS and COLDATA in
program order, applying the same rule as color_tint_plan() in src/field/color_tint.c.
A program can change registers along a path this linear walk visits out of
order, so read it as a list of what to test, not as a frame-exact record. The
result names each PC tech and item that uses the effect.

    python tools/checks/tint_census.py
"""

from __future__ import annotations

import json
from pathlib import Path

import toolpath  # noqa: F401
from battle_program_census import FLOW, LENGTHS, PROGRAM_PTR, FX_PROGRAMS, D1, load_rom, u16

ROOT = Path(__file__).resolve().parents[2]
CD = 0x0D0000
TECH_CONFIG = CD + 0x45A6


def walk(rom: bytes, start: int) -> list[tuple[int, bytes]]:
    todo, seen, ops = [start], set(), []
    while todo:
        p = todo.pop()
        for _ in range(4096):
            if p in seen:
                break
            seen.add(p)
            op = rom[D1 + p]
            if op < 0x80:
                p += 1
                continue
            if op == 0xFF:
                break
            if op == 0x91 or op == 0xCA:
                if op == 0x91:
                    todo.append(p + 3)
                p = u16(rom, D1 + p + 1)
                continue
            if op == 0x92:
                break
            n = LENGTHS.get(op) or FLOW.get(op)
            if not n or op in (0xD0, 0xD1):
                break
            ops.append((op, rom[D1 + p + 1 : D1 + p + n]))
            p += n
    return ops


def classify(ops: list[tuple[int, bytes]]) -> dict:
    ts, cgwsel, cgadsub, coldata = 0, 0, 0, 0
    fix = [0, 0, 0]
    paths: dict[str, list[int]] = {}
    for op, a in ops:
        if op == 0x93:
            ts, cgwsel, cgadsub = a[0], a[1], a[2]
        elif op == 0x9A:
            cgwsel = a[0]
        elif op == 0x9B:
            cgadsub = a[0]
        elif op == 0xA0:
            ts = a[0]
        elif op == 0x9C:
            coldata = a[0] if not a[1] else (coldata & 0xE0) | (((coldata & 31) + a[1]) & 31)
            for bit, k in ((0x20, 0), (0x40, 1), (0x80, 2)):
                if coldata & bit:
                    fix[k] = coldata & 31
        else:
            continue
        fixed = not cgwsel & 2 or not ts & 0x13
        prevent = cgwsel >> 4 & 3
        if fixed and cgadsub & 0x33 and prevent != 3 and any(fix):
            path = "window" if prevent else "palette"
            paths.setdefault(path, list(fix))
    return paths


def main() -> None:
    rom = load_rom()
    effects = {}
    for fx in range(256):
        for k in range(2):
            pid = rom[FX_PROGRAMS + fx * 4 + k]
            if pid == 0xFF or pid >= 0xC0:
                continue
            start = u16(rom, PROGRAM_PTR + pid * 2) + 1
            paths = classify(walk(rom, start))
            if paths:
                effects.setdefault(fx, {}).update(paths)
    users: dict[int, list[int]] = {}
    for tech in range(0x80):
        cfg = rom[TECH_CONFIG + tech * 7 : TECH_CONFIG + tech * 7 + 7]
        users.setdefault(cfg[6], []).append(tech)
    out = {f"{fx:02X}": dict(paths=p, techs=users.get(fx, [])) for fx, p in sorted(effects.items())}
    path = ROOT / "build/re/tint-census.json"
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(out, indent=1))
    hue = {k: v for k, v in out.items() if any(len(set(c)) > 1 for c in v["paths"].values())}
    print(len(out), "effects use a fixed colour;", len(hue), "have a hue")
    for k, v in list(out.items())[:40]:
        print(k, v)


if __name__ == "__main__":
    main()
