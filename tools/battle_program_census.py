"""Census of the battle effect programs (the bank-D1 runner, CD/1654).

An effect (a config's $987C) names two programs at D1:6240[fx*4]; program
id i starts at D1:646C[i*2]: one divider byte, then ops. Ops 00-7E request a
BG3 tile block and spend the frame, 7F idles a frame, FF ends the slot;
80-FE dispatch through CD/16B5. The runner steps past the op, the handler
reads its operands at [$40] and moves $40, and the runner's post-INY steps
once more (D1698). LENGTHS below are op + operands as each handler leaves
$40; flow ops are handled by walk(). Every reachable program must parse to
an FF with these lengths.
"""

from __future__ import annotations

import json
from pathlib import Path
from roms import snes_rom

ROOT = Path(__file__).resolve().parents[1]
D1 = 0x110000
FX_PROGRAMS = 0x116240
PROGRAM_PTR = 0x11646C

LENGTHS = {
    0x80: 2,
    0x81: 2,
    0x82: 2,
    0x83: 2,
    0x85: 2,
    0x87: 2,
    0x88: 2,
    0x89: 5,
    0x8A: 5,
    0x8B: 2,
    0x8E: 8,
    0x8F: 4,
    0x90: 2,
    0x93: 4,
    0x94: 2,
    0x95: 2,
    0x96: 2,
    0x97: 4,
    0x98: 2,
    0x99: 2,
    0x9A: 2,
    0x9B: 2,
    0x9C: 3,
    0x9D: 2,
    0xA0: 2,
    0xA1: 2,
    0xA2: 5,
    0xA3: 8,
    0xA4: 8,
    0xA5: 2,
    0xA6: 2,
    0xA7: 5,
    0xA8: 10,
    0xAA: 2,
    0xAB: 2,
    0xAC: 3,
    0xAF: 2,
    0xB0: 2,
    0xB1: 3,
    0xB2: 2,
    0xB3: 2,
    0xB7: 2,
    0xB8: 2,
    0xB9: 2,
    0xBA: 2,
    0xBC: 6,
    0xBD: 2,
    0xBE: 2,
    0xC0: 9,
    0xC1: 2,
    0xC3: 1,
    0xC4: 2,
    0xC5: 2,
    0xC9: 1,
    0xCD: 2,
    0xCE: 2,
    0xD2: 2,
    0xD3: 2,
    0xD4: 2,
    0xD7: 2,
    0xD8: 3,
    0xD9: 3,
    0xDA: 3,
    0xDC: 2,
    0xDE: 2,
    0xDF: 4,
    0xE0: 2,
    0xE1: 1,
    0xE3: 2,
    0xE5: 2,
    0xE6: 2,
    0xE7: 2,
    0xE8: 2,
    0xE9: 2,
    0xEA: 3,
    0xEB: 2,
    0xEE: 2,
    0xEF: 1,
    0xF0: 2,
    0xF4: 2,
    # Not in the pinned reference; read from the CD/16B5 handlers with REA (Rizin):
    # C2 CD/1D56 `$40 += 4`, C6 CD/1BCE `$40 += 6`, C8 CD/1B9F, DD -> D1/F5CD, E2 CD/1907,
    # E4 CD/18CF, EC -> D1/EEA5, F2 CD/180A, F3 -> D1/EFD0 (one operand or none, the
    # post-INY's), F8 CD/17BE `INC $40`.
    0xC2: 6,
    0xC6: 8,
    0xC8: 2,
    0xDD: 2,
    0xE2: 2,
    0xE4: 2,
    0xEC: 2,
    0xF2: 2,
    0xF3: 2,
    0xF8: 3,
    # AD CD/21C0 and BB CD/1E7C (the spin draw) read [$40] only; ED -> D1/EEC4 `ADC [$40]`.
    0xAD: 2,
    0xAE: 2,
    0xBB: 2,
    0xED: 2,
}
# Flow: 84/86 loop ends (1 byte, back to the op after 83/85), 91 call w,
# 92 return, CA jump w, CB jump w if, A9/BF/D5/D6 branch back by d if,
# D0/D1 computed jump through the word table after the index byte.
FLOW = {
    0xF1: 2,
    0x84: 1,
    0x86: 1,
    0x91: 3,
    0x92: 1,
    0xCA: 3,
    0xCB: 3,
    0xA9: 3,
    0xBF: 2,
    0xD5: 3,
    0xD6: 3,
    0xD0: 2,
    0xD1: 2,
}


def load_rom() -> bytes:
    data = snes_rom().read_bytes()
    return data[512:] if len(data) % 0x8000 == 512 else data


def u16(rom: bytes, at: int) -> int:
    return rom[at] | rom[at + 1] << 8


def walk(rom: bytes, start: int, problems: list, ops: dict) -> None:
    todo, seen = [start], set()
    while todo:
        p = todo.pop()
        for _ in range(4096):
            if p in seen:
                break
            seen.add(p)
            op = rom[D1 + p]
            ops[op] = ops.get(op, 0) + 1
            if op == 0xFF or op == 0x92:
                break
            if op < 0x80:
                p += 1
                continue
            if op in LENGTHS:
                p += LENGTHS[op]
                continue
            if op not in FLOW:
                problems.append(f"unknown op {op:02X} at D1/{p:04X}")
                break
            if op == 0xCA:
                p = u16(rom, D1 + p + 1)
                continue
            if op == 0x91:
                todo.append(u16(rom, D1 + p + 1))
                p += 3
                continue
            if op == 0xCB:
                todo.append(u16(rom, D1 + p + 1))
                p += 3
                continue
            if op in (0xA9, 0xD5, 0xD6):
                p += 3
                continue
            if op in (0xBF, 0xF1):
                p += 2
                continue
            if op in (0xD0, 0xD1):
                # the table's extent is the flags' range; follow the first entries that point into the program
                for k in range(16 if op == 0xD0 else 16):
                    t = u16(rom, D1 + p + 2 + 2 * k)
                    if abs(t - p) < 0x400:
                        todo.append(t)
                    else:
                        break
                break
            p += FLOW[op]
        else:
            problems.append(f"runaway from D1/{start:04X}")


def _uses_fixed_bands(rom: bytes, start: int) -> bool:
    """Classify the slot's COLDATA use along its setup path."""
    at = start
    returns = []
    bands = False
    lengths = LENGTHS | FLOW
    for _ in range(2048):
        op = rom[D1 + (at & 0xFFFF)]
        if op < 0x80:
            at += 1
            continue
        if op == 0x92 and returns:
            at = returns.pop()
            continue
        if op in (0x92, 0xD0, 0xD1):
            break
        operand = rom[D1 + ((at + 1) & 0xFFFF)]
        second = rom[D1 + ((at + 2) & 0xFFFF)]
        if op == 0x91 and len(returns) < 4:
            returns.append(at + 3)
            at = operand | second << 8
            continue
        if op == 0xCA:
            at = operand | second << 8
            continue
        if op == 0x80 and operand in (0x00, 0x0E, 0x13):
            bands = True
        length = lengths.get(op, 0)
        if not length:
            break
        at += length
    return bands


def fixed_band_usage(rom: bytes) -> bytes:
    """Packed D1:6240 effect flags for the fixed-colour palette raster."""
    flags = bytearray(32)
    for effect in range(0xFF):
        for slot in range(2):
            ident = rom[FX_PROGRAMS + effect * 4 + slot]
            if ident == 0xFF:
                continue
            start = u16(rom, PROGRAM_PTR + ident * 2) + 1
            if _uses_fixed_bands(rom, start):
                flags[effect // 8] |= 1 << (effect & 7)
                break
    return bytes(flags)


def background_sheet_usage(rom: bytes) -> tuple[bytes, dict]:
    """Conservatively mark effects whose reachable programs can display BG3."""
    effects = {}
    flags = bytearray(32)
    for effect in range(256):
        pending = []
        for slot in range(2):
            ident = rom[FX_PROGRAMS + effect * 4 + slot]
            if ident != 0xFF:
                pending.append(((u16(rom, PROGRAM_PTR + ident * 2) + 1) & 0xFFFF, 0, 0))
        seen, writes = set(), {}
        reason = None
        while pending and reason is None:
            state = pending.pop()
            if state in seen:
                continue
            seen.add(state)
            if len(seen) > 65536:
                reason = "control-flow state limit"
                continue
            address, loop_start, return_address = state
            op = rom[D1 + address]
            operand = rom[D1 + ((address + 1) & 0xFFFF)]
            second = rom[D1 + ((address + 2) & 0xFFFF)]
            length = LENGTHS.get(op, FLOW.get(op, 1 if op < 0x80 or op == 0xFF else 0))
            if not length:
                reason = f"unknown operation {op:02X} at {address:04X}"
                continue
            if op == 0x9D:
                writes[f"{address:04X}"] = operand
                if operand & 4:
                    reason = f"BG3 enabled at {address:04X}"
                    continue
            if op == 0x93 and operand & 4 and second & 2:
                reason = f"BG3 on the sub screen at {address:04X}"
                continue
            # Computed targets depend on the live state. Keep the full uploader.
            if op in (0xD0, 0xD1):
                reason = f"computed branch at {address:04X}"
                continue
            if op == 0xFF:
                continue
            if op == 0x92:
                pending.append((return_address, loop_start, return_address))
                continue
            if op in (0x91, 0xCA, 0xCB):
                target_return = (address + 3) & 0xFFFF if op == 0x91 else return_address
                pending.append((operand | second << 8, loop_start, target_return))
                if op != 0xCB:
                    continue
            elif op in (0xA9, 0xD5, 0xD6):
                pending.append(((address + 2 - second) & 0xFFFF, loop_start, return_address))
            elif op in (0xBF, 0xF1):
                pending.append(((address + 2 - operand) & 0xFFFF, loop_start, return_address))
            elif op in (0x83, 0x85):
                loop_start = (address + 2) & 0xFFFF
            elif op in (0x84, 0x86):
                pending.append((loop_start, loop_start, return_address))
            # Both outcomes of data-dependent branches retain the live loop and
            # single return registers, including changes made by subroutines.
            pending.append(((address + length) & 0xFFFF, loop_start, return_address))
        if reason is not None:
            flags[effect // 8] |= 1 << (effect & 7)
        effects[f"{effect:02X}"] = dict(
            needs_sheet=reason is not None,
            reason=reason,
            layer_writes=writes,
            instructions=len(seen),
        )
    return bytes(flags), effects


def census() -> dict:
    rom = load_rom()
    ids = set()
    for fx in range(256):
        for k in range(2):
            i = rom[FX_PROGRAMS + fx * 4 + k]
            if i != 0xFF:
                ids.add(i)
    result, ops, bad = {}, {}, 0
    for i in sorted(ids):
        ptr = u16(rom, PROGRAM_PTR + i * 2)
        problems: list = []
        walk(rom, ptr + 1, problems, ops)
        result[f"{i:02X}"] = {"ptr": f"{ptr:04X}", "problems": problems}
        bad += bool(problems)
    return {"programs": result, "bad": bad, "ops": {f"{k:02X}": v for k, v in sorted(ops.items())}}


if __name__ == "__main__":
    r = census()
    (ROOT / "build/battle-program-census.json").write_text(json.dumps(r, indent=1))
    print(len(r["programs"]), "programs", r["bad"], "with problems")
    for k, v in r["programs"].items():
        if v["problems"]:
            print(k, v["ptr"], v["problems"][:3])
    print(" ".join(f"{k}:{v}" for k, v in r["ops"].items() if int(k, 16) >= 0x80))
