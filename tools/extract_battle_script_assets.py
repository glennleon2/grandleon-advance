"""Extract the original battle animation scripts and their effect data.

The native interpreter (src/battle/battle_script.c) runs the cartridge's own
animation bytecode, so it needs the banks that bytecode and its effect
objects live in, unchanged:

* CD  enemy scripts (CD:5FF0 / CD:61F0), the selector and config records
      (CD:4000.., CD:4926/4F26, CD:45A6, CD:5526, CD:5C26) and their word
      tables (CD:64B0.., CD:686E..)
* CE  PC scripts (CD:5EC6 / 5EF0 / 63F0 point here), the CE:0000 super
      table and the effect objects' animation records (C1/48EC)
* CF  the OBJ effect sheets' tile words CF:A000 and quadrants CF:E000
* D0  the effect tile pool (CD/1488)
* D1  frame packets D1:0000/0060 (LZ, C1/486A), palettes D1:4100/4400/4D90

Each opcode's length and frame cost come from its C1:7A6B handler: the
`LDA #n / JMP C1/75BB` advance tail and the `INC $A00F` continue flag. The
handlers that do not end that way are named in battle_script_census.FIXED.
Banks are emitted as binary blobs and linked with .incbin; nothing is
copied to work RAM. Generated data is local-use only.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import struct

from extract_assets import ROOT, read_rom
import battle_script_census as census
from battle_program_census import background_sheet_usage, fixed_band_usage
from extract_battle_animation_assets import object_effect_sheet
from gfx import decode_tiles
from lz import lz_decompress
from restored_items import with_hit_effects
from roms import snes_rom

BANKS = {"cd": 0x0D0000, "ce": 0x0E0000, "cf": 0x0F0000, "d0": 0x100000, "d1": 0x110000}
# The banks the cartridge stores. Nothing reads D0: the script interpreter's
# rom() reaches CC, CD, CE and D1 only, and no C names it; its hash stays in
# the manifest.
CARTRIDGE_BANKS = ("cd", "ce", "cf", "d1")
# Handlers whose INC $A00F the byte walk cannot see (an operand byte reads
# as RTS/RTL or JMP): C1/56CC (1E), C1/56FB (1F), C1/61EB / C1/61F5 (7C/7D).
FREE_HANDLERS = {0x56CC, 0x56FB, 0x61EB, 0x61F5}


def op_free(rom: bytes, op: int) -> int:
    h = census.handler(rom, op)
    if h in FREE_HANDLERS:
        return 1
    base = 0x010000 | h
    for _ in range(4):  # follow tail JMPs
        jumped = False
        for i in range(0x100):
            b = rom[base + i]
            if b == 0xEE and rom[base + i + 1] == 0x0F and rom[base + i + 2] == 0xA0:
                return 1
            if b == 0x4C:
                if rom[base + i + 1] == 0xBB and rom[base + i + 2] == 0x75:
                    return 0
                base = 0x010000 | rom[base + i + 1] | rom[base + i + 2] << 8
                jumped = True
                break
            if b in (0x60, 0x6B):
                return 0
        if not jumped:
            break
    return 0


def op_table(rom: bytes) -> list[int]:
    """Per op: bits 0-3 length (0 = variable / end), bit 4 free, bits 5-6 class
    (1 track end, 2 action end)."""
    out = []
    for op in range(256):
        if op >= 0xE0:
            out.append(0)
            continue
        h = census.handler(rom, op)
        cls = 1 if h == 0x4CF0 else 2 if h == 0x4CF7 else 0
        n = 0 if cls or op == 0x80 else census.op_length(rom, op_at(rom, op))
        if n < 0:  # no script uses it (the census checks every used op)
            n = 0
        out.append((n & 15) | op_free(rom, op) << 4 | cls << 5)
    return out


def op_at(rom: bytes, op: int) -> int:
    # census.op_length reads the op byte at an address; any occurrence will do
    # for fixed-width ops, so synthesise one from the handler table itself.
    return rom.index(bytes([op]), 0x0E0000)


def gba_sheet(rom: bytes, sheet: int) -> bytes:
    """CD/1368's 32 tiles of one OBJ effect sheet, as GBA 4bpp (low nibble left)."""
    out = bytearray()
    for px in decode_tiles(object_effect_sheet(rom, sheet), 4):
        out += bytes(px[i] | px[i + 1] << 4 for i in range(0, 64, 2))
    return bytes(out)


def frame_packet(rom: bytes, table: int, index: int):
    """C1/486A + C1/4943: an effect's frame table, D1:table[index] LZ -> up to 32
    frames of [x, y, tile, attribute] cells on CC:F820's 16 px grid."""
    try:
        stream = (
            bytes(lz_decompress(rom, 0x110000 + u16(rom, 0x110000 + table + index * 2)))
            + b"\x00\x00"
        )
    except Exception:
        return None
    grid = rom[0x0CF820:0x0CF828]
    frames, p = [], 0
    for _ in range(32):
        header = stream[p] if p < len(stream) else 0
        if not header:
            break
        rows = header & 15
        masks = stream[p + 1 : p + 1 + rows]
        p += 1 + rows
        cells = []
        for r in range(rows):
            for c in range(8):
                if masks[r] & (0x80 >> c):
                    cells.append((grid[c], grid[r], stream[p], stream[p + 1]))
                    p += 2
        p += 2
        frames.append(cells)
    return frames


def u16(rom: bytes, at: int) -> int:
    return rom[at] | rom[at + 1] << 8


def half_plane_span(rom: bytes, angle: int, line: int) -> int:
    """CE/EA7E's clipped window span from the ray table CE:F28E."""
    ray = BANKS["ce"] + 0xF28E + angle * 2
    across, down = rom[ray] - 0x80, rom[ray + 1] - 0x70
    if down:
        numerator = across * (line - 0x70)
        quotient = abs(numerator) // abs(down)
        if (numerator < 0) != (down < 0):
            quotient = -quotient
        intercept = 0x80 + quotient
    else:
        sign = 1 if across > 0 else -1
        intercept = 0x80 + sign * (0xFFFF if line >= 0x70 else -0xFFFF)
    intercept = min(255, max(0, intercept))
    return intercept << 8 if angle < 0x80 else 0xFF00 | intercept


def half_plane_table(rom: bytes) -> list[str]:
    """Two consecutive halfword spans per word, ready for the strided PPU buffer."""
    lines = ["const uint32_t ct_battle_half_planes[256][112] __attribute__((aligned(4))) = {"]
    for angle in range(256):
        words = [
            half_plane_span(rom, angle, row) | half_plane_span(rom, angle, row + 1) << 16
            for row in range(0, 224, 2)
        ]
        lines.append("{" + ",".join(f"0x{word:08X}" for word in words) + "},")
    return lines + ["};"]


def effect_assets(rom: bytes, out: Path) -> dict:
    """All 256 OBJ effect sheets and every frame table an effect config names
    (D1:0060 for techs/items/enemies, D1:0000 for weapons), as C data."""
    sheets = b"".join(gba_sheet(rom, k) for k in range(256))
    tables = [(0x0060, rom[0x0D45A6 + t * 7 + 3]) for t in range(1, 0x75)]
    tables += [(0x0060, rom[0x0D5526 + t * 7 + 3]) for t in range(256)]
    tables += [(0x0060, rom[0x0D5C26 + t * 7 + 3]) for t in range(0x36)]
    tables += [(0x0060, rom[b + e * 6 + 3]) for e in range(256) for b in (0x0D4926, 0x0D4F26)]
    tables += [
        (0x0000, rom[b + w * 15 + 2]) for w in range(0x5A) for b in (0x0D4015, 0x0D401A, 0x0D401F)
    ]
    packets, cells, index = [], [], {}
    # Sorted by (table, entry), each once: battle_script.c bisects the packets.
    for table, ident in sorted(set(tables)):
        frames = frame_packet(rom, table, ident)
        if frames is None:
            continue
        first = len(cells)
        counts, starts = [], []
        for f in frames:
            starts.append(len(cells) - first)
            counts.append(len(f))
            cells += f
        index[(table, ident)] = len(packets)
        packets.append((table, ident, first, counts, starts))
    sheet_tiles = [sheets[at : at + 32] for at in range(0, len(sheets), 32)]
    unique_tiles = tuple(dict.fromkeys(sheet_tiles))
    pool = {tile: index for index, tile in enumerate(unique_tiles)}
    indices = [pool[tile] for tile in sheet_tiles]
    if b"".join(unique_tiles[index] for index in indices) != sheets:
        raise ValueError("Battle effect tile dictionary changes the source sheets")
    lines = [
        "/* Generated by tools/extract_battle_script_assets.py from the local ROM. */",
        '#include "battle_fx.h"',
        "const uint16_t ct_battle_fx_sheet_tiles[256][32] = {",
    ]
    for at in range(0, len(indices), 32):
        lines.append("{" + ",".join(map(str, indices[at : at + 32])) + "},")
    lines.append("};")
    lines.append("const uint32_t ct_battle_fx_tile_pool[][8] __attribute__((aligned(4))) = {")
    for tile in unique_tiles:
        lines.append("{" + ",".join(f"0x{word:08X}" for word in struct.unpack("<8I", tile)) + "},")
    lines.append("};")
    lines.append(f"const uint8_t ct_battle_fx_cells[{len(cells)}][4] = {{")
    lines.append(",".join("{%d,%d,%d,%d}" % c for c in cells))
    lines.append("};")
    lines.append(f"const CtBattleFxPacket ct_battle_fx_packets[{len(packets)}] = {{")
    for table, ident, first, counts, starts in packets:
        c = counts + [0] * (32 - len(counts))
        st = starts + [0] * (32 - len(starts))
        lines.append(
            "{%d,%d,%d,%d,0,{%s},{%s}},"
            % (table, ident, first, len(counts), ",".join(map(str, c)), ",".join(map(str, st)))
        )
    lines.append("};")
    lines.append(f"const unsigned ct_battle_fx_packet_count = {len(packets)};")
    lines += half_plane_table(rom)
    lines += [
        "const uint32_t ct_battle_window_reciprocal[256] = {",
        ",".join(str(65536 // denominator if denominator else 0) for denominator in range(256)),
        "};",
    ]
    (out / "battle_fx_assets.c").write_text("\n".join(lines) + "\n")
    return {"sheets": 256, "tiles": len(pool), "packets": len(packets), "cells": len(cells)}


def extract(rom: bytes, out: Path) -> dict:
    out.mkdir(parents=True, exist_ok=True)
    manifest = {"banks": {}, "ops": {}}
    for name, base in BANKS.items():
        blob = rom[base : base + 0x10000]
        if name == "cd":
            blob = with_hit_effects(blob)
        (out / f"battle_bank_{name}.bin").write_bytes(blob)
        manifest["banks"][name] = hashlib.sha256(blob).hexdigest()
    sheet_flags, sheet_usage = background_sheet_usage(rom)
    manifest["background_sheets"] = sheet_usage
    ops = op_table(rom)
    for op, v in enumerate(ops):
        if op < 0xE0:
            manifest["ops"][f"{op:02X}"] = {"len": v & 15, "free": v >> 4 & 1, "class": v >> 5}
    asm = ['    .section .rodata.battle_script,"a"', "    .balign 4"]
    for name in CARTRIDGE_BANKS:
        path = (out / f"battle_bank_{name}.bin").resolve().as_posix()
        asm += [
            f"    .global ct_battle_bank_{name}",
            f"ct_battle_bank_{name}:",
            f'    .incbin "{path}"',
        ]
    asm += [
        "    .global ct_battle_fx_bg3_sheets",
        "ct_battle_fx_bg3_sheets:",
        "    .byte " + ",".join(str(value) for value in sheet_flags),
    ]
    asm += [
        "    .global ct_battle_script_ops",
        "ct_battle_script_ops:",
        "    .byte " + ",".join(str(v) for v in ops),
    ]
    asm += [
        "    .global ct_battle_fx_fixed_bands",
        "ct_battle_fx_fixed_bands:",
        "    .byte " + ",".join(str(value) for value in fixed_band_usage(rom)),
        "",
    ]
    (out / "battle_script_assets.s").write_text("\n".join(asm))
    result = census.census(rom)
    manifest["scripts"] = len(result["scripts"])
    manifest["distinct_ops"] = len(result["ops"])
    manifest["effects"] = effect_assets(rom, out)
    (out / "battle_script_manifest.json").write_text(json.dumps(manifest, indent=1))
    return manifest


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--rom", type=Path, default=snes_rom())
    ap.add_argument("--out", type=Path, default=ROOT / "build/generated")
    args = ap.parse_args()
    m = extract(read_rom(args.rom), args.out)
    print(
        f"Extracted battle animation banks CD-D1; {m['scripts']} scripts, {m['distinct_ops']} opcodes"
    )


if __name__ == "__main__":
    main()
