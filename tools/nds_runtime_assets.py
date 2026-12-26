"""Build source-bound DS asset records without narrowing their identities.

The original SNES inventory remains authoritative. Its category-local slots
map to the DS presentation categories; these tables never change combat data.
"""

from __future__ import annotations
import argparse
import json
import struct
from pathlib import Path
from extract_assets import ROOT, read_rom
from extract_nds_assets import sha256, write_json
from nds_ai import ADDED_IDS
import sanctum_quests
import text

ARENA_EQUIPMENT_FIRST = 0xF2
ARENA_EQUIPMENT_GUIDE = (189, 243, 244, 245, 246, 247, 248)


def unpack_lz10(data):
    if data[0] != 0x10:
        return data
    size = int.from_bytes(data[1:4], "little")
    out = bytearray()
    cursor = 4
    while len(out) < size:
        flags = data[cursor]
        cursor += 1
        for bit in range(7, -1, -1):
            if len(out) == size:
                break
            if flags & (1 << bit):
                a, b = data[cursor : cursor + 2]
                cursor += 2
                count = (a >> 4) + 3
                distance = ((a & 15) << 8 | b) + 1
                if distance > len(out) or len(out) + count > size:
                    raise ValueError("Bad LZ10 match")
                for _ in range(count):
                    out.append(out[-distance])
            else:
                out.append(data[cursor])
                cursor += 1
    if cursor != len(data):
        raise ValueError("LZ10 trailing bytes")
    return bytes(out)


def nitro_block(data, magic, block):
    if data[:4] != magic or struct.unpack_from("<I", data, 8)[0] != len(data):
        raise ValueError("Invalid Nitro header")
    cursor = struct.unpack_from("<H", data, 12)[0]
    for _ in range(struct.unpack_from("<H", data, 14)[0]):
        size = struct.unpack_from("<I", data, cursor + 4)[0]
        if size < 8 or cursor + size > len(data):
            raise ValueError("Invalid Nitro block")
        if data[cursor : cursor + 4] == block:
            return data[cursor : cursor + size]
        cursor += size
    raise ValueError("Missing Nitro block")


def sprite_preview(ncgr, ncer, nclr, cell=0):
    graphic = nitro_block(ncgr, b"RGCN", b"RAHC")
    cells = nitro_block(ncer, b"RECN", b"KBEC")
    colors = nitro_block(nclr, b"RLCN", b"TTLP")
    if struct.unpack_from("<I", graphic, 12)[0] != 3:
        raise ValueError("Only native4bpp art supported")
    size, offset = struct.unpack_from("<II", graphic, 24)
    tiles = graphic[8 + offset : 8 + offset + size]
    if len(tiles) != size:
        raise ValueError("Truncated tile payload")
    count, bank_type, table, mapping = struct.unpack_from("<HHII", cells, 8)
    stride = 16 if bank_type & 1 else 8
    start = 8 + table + stride * cell
    objects = struct.unpack_from("<H", cells, start)[0]
    oam_base = 8 + table + stride * count + struct.unpack_from("<I", cells, start + 4)[0]
    shape_sizes = (
        ((8, 8), (16, 16), (32, 32), (64, 64)),
        ((16, 8), (32, 8), (32, 16), (64, 32)),
        ((8, 16), (8, 32), (16, 32), (32, 64)),
    )
    oams = []
    for i in range(objects):
        a, b, c = struct.unpack_from("<HHH", cells, oam_base + i * 6)
        if a & 0x100:
            raise ValueError("Affine source frame requires native matrix")
        if a & 0x200:
            continue
        shape = a >> 14
        size = b >> 14
        if shape >= 3:
            raise ValueError("Reserved OAM shape")
        w, h = shape_sizes[shape][size]
        x = b & 511
        y = a & 255
        x = x - 512 if x >= 256 else x
        y = y - 256 if y >= 128 else y
        oams.append((x, y, w, h, b & 0x1000, b & 0x2000, (c & 1023) * (32 << mapping)))
    left = min(x for x, y, w, h, fx, fy, t in oams)
    top = min(y for x, y, w, h, fx, fy, t in oams)
    width = max(x + w for x, y, w, h, fx, fy, t in oams) - left
    height = max(y + h for x, y, w, h, fx, fy, t in oams) - top
    pixels = bytearray(width * height)
    for x, y, w, h, fx, fy, tile in reversed(oams):
        for py in range(h):
            for px in range(w):
                sx = w - 1 - px if fx else px
                sy = h - 1 - py if fy else py
                at = tile + ((sy // 8) * (w // 8) + sx // 8) * 32 + (sy % 8) * 4 + (sx % 8) // 2
                if at >= len(tiles):
                    raise ValueError("Cell references missing source tile")
                ink = tiles[at] >> ((sx & 1) * 4) & 15
                if ink:
                    pixels[(y - top + py) * width + x - left + px] = ink
    palette_size, palette_offset = struct.unpack_from("<II", colors, 16)
    palette = colors[8 + palette_offset : 8 + palette_offset + palette_size]
    if len(palette) < 32:
        raise ValueError("Missing sprite palette")
    return dict(
        x=left,
        y=top,
        width=width,
        height=height,
        pixels=bytes(pixels),
        palette=palette[:32],
        tiles=tiles,
    )


def item_discovery_map(rom):
    names = text.item_names(rom)
    starts = (0, 90, 123, 148, 188)
    bases = (0, 111, 161, 200, 259)
    result = [0xFFFF] * 256
    for item in range(1, 232):
        if not names[item].strip():
            continue
        if item >= 208:
            result[item] = 302 + item - 207
        else:
            category = sum(item >= boundary for boundary in starts[1:])
            result[item] = bases[category] + item - starts[category]
    result[ARENA_EQUIPMENT_FIRST : ARENA_EQUIPMENT_FIRST + len(ARENA_EQUIPMENT_GUIDE)] = (
        ARENA_EQUIPMENT_GUIDE
    )
    return result


def registered_items(rom):
    """The guide entry each native item lights up: the original items and the DS gear."""
    result = item_discovery_map(rom)
    first = {0: 0, 1: 111, 2: 161, 3: 200, 4: 259, 5: 302}  # each class's first guide index
    for packed, item in sanctum_quests.quests()["items"].items():
        packed = int(packed, 16)
        result[int(item["id"], 16)] = first[packed >> 12] + (packed & 0xFFF)
    return result


def generate(path):
    root = ROOT / "build/generated/nds"
    rom = read_rom()
    inventory = {r["path"]: r for r in json.loads((root / "filesystem.json").read_text())}
    enemies = json.loads((root / "enemies.json").read_text())["entries"]
    mapping = registered_items(rom)
    lines = [
        "/* Generated source assets; 16-bit DS IDs do not replace SNES combat IDs. */",
        '#include "nds_runtime_assets.h"',
        "const uint16_t ct_nds_item_discovery_map[256] = {" + ",".join(map(str, mapping)) + "};",
    ]
    manifests = []
    arm9 = (ROOT / "build/re/nds/arm9-decoded.bin").read_bytes()
    for enemy_id in ADDED_IDS:
        entry = enemies[enemy_id]
        relative = f"PS_BIN/MonActTable/MonAct_{enemy_id:03d}.bin"
        graphic_id = enemy_id + 263
        palette_id = struct.unpack_from("<H", arm9, 0x58D48 + enemy_id * 12 + 2)[0] & 0x7FFF
        names = [f"Chara/Chara_{graphic_id:04d}.{ext}" for ext in ("NCGR", "NCER", "NANR")] + [
            f"Chara/ObjPlt_{palette_id:04d}.NCLR"
        ]
        for name in (relative, *names):
            if sha256((root / "nitrofs" / name).read_bytes()) != inventory[name]["sha256"]:
                raise ValueError("Added enemy source identity mismatch")
        manifests.append(
            dict(
                enemy_id=enemy_id,
                name=entry["name"],
                stats_source=entry["source"],
                ai_source=inventory[relative],
                graphic_id=graphic_id,
                palette_id=palette_id,
                sprite_sources=[inventory[name] for name in names],
            )
        )
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text("\n".join(lines), encoding="ascii")
    write_json(
        root / "runtime-assets.json",
        dict(
            schema_version=1,
            item_discovery_map=mapping,
            enemies=manifests,
            limitations=[
                "This catalog preserves DS records; it does not replace the original eight-bit battle or inventory identities.",
                "The native sprite binding is enemyID+263. Palette selects the second halfword of the source12-byte record.",
                "Complete DS battle choreography is separate from resource inclusion.",
            ],
        ),
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--generate-c", type=Path, default=ROOT / "build/generated/nds_runtime_assets.c"
    )
    generate(parser.parse_args().generate_c)
