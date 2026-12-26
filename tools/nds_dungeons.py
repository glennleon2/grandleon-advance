"""Catalog DS-expanded field assets without applying SNES opcode lengths."""

from __future__ import annotations

import re
import struct

from extract_nds_assets import write_json


def script_header(data: bytes) -> dict:
    if not data:
        raise ValueError("Empty Atel script")
    count = data[0]
    size = count * 32
    if len(data) < 1 + size:
        raise ValueError("Truncated Atel function table")
    offsets = list(struct.unpack_from(f"<{count * 16}H", data, 1))
    starts = sorted(set(value + 1 for value in offsets))
    if any(value < 1 + size or value > len(data) for value in starts):
        raise ValueError("Atel function offset outside script body")
    return dict(
        actor_count=count,
        functions_per_actor=16,
        pointer_base_file_offset=1,
        actor_function_file_offsets=[
            [v + 1 for v in offsets[a * 16 : (a + 1) * 16]] for a in range(count)
        ],
        distinct_function_starts=starts,
        limitation="Function starts only. DS instruction lengths differ from the SNES VM; no opcode/branch/exits inference is applied.",
    )


def dungeon_assets(rom, messages, out):
    maps, scripts, ai = [], [], []
    for row in rom.files:
        name = row["path"]
        match = re.fullmatch(r"PS_BIN/MapTable/MapTable_(\d+)\.dat", name)
        if match and int(match[1]) >= 512:
            maps.append(
                dict(
                    asset_id=int(match[1]), source=row, first_32_bytes_hex=rom.read(name)[:32].hex()
                )
            )
        match = re.fullmatch(r"PS_BIN/Atel/Atel_(\d+)\.dat", name)
        if match and int(match[1]) >= 512:
            scripts.append(
                dict(script_id=int(match[1]), source=row, header=script_header(rom.read(name)))
            )
        match = re.fullmatch(r"PS_BIN/MonActTable/MonAct_(\d+)\.bin", name)
        if match and (260 <= int(match[1]) <= 296 or int(match[1]) in (252, 253, 254)):
            ai.append(
                dict(
                    enemy_id=int(match[1]),
                    source=row,
                    raw_hex=rom.read(name).hex(),
                    limitation="File-to-enemy correspondence follows the numeric asset key; DS AI opcode decoding is pending.",
                )
            )
    milestones = [
        r
        for r in messages["debug_evt"]["rows"]
        if 900 <= r["index"] <= 967 or 996 <= r["index"] <= 998
    ]
    fields = dict(
        locations=[r for r in messages["map"]["rows"] if r["index"] >= 105],
        quest_milestones=milestones,
        maps=maps,
        scripts=scripts,
        ds_enemy_ai=ai,
        dialogue_tables=[
            dict(name=name, source=messages[name]["source"], count=messages[name]["count"])
            for name in ("exms0", "exms1", "exms2", "exms3")
        ],
        limitations=[
            "Asset IDs are not scene IDs. Extra resources also cover bonus events and arena content.",
            "Complete raw maps, scripts, graphics and AI are preserved in nitrofs/.",
            "Quest labels and dialogue do not establish unlock conditions or traversal order.",
            "This is the raw asset catalog. Scene bindings, expanded map planes and exits are decoded separately in scene-decoding.json; events and AI have separate catalogs.",
        ],
    )
    write_json(out / "dungeons.json", fields)
    return fields
