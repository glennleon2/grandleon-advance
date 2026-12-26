"""Inventory original scene dependencies without running the game.

Default: the cartridge catalogue. --scene accepts decimal or 0x-prefixed source
IDs. --closure follows every literal exit and committed script transition,
including later-story branches; it is a static dependency closure, not a route.
Use --instructions for exact decompressed instruction offsets and operands.
All output is generated locally and may contain original game content.
"""

from __future__ import annotations

import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re

import toolpath  # noqa: F401
from roms import snes_rom
import extract_opening_assets as opening
import opening_content as content

ROOT = opening.ROOT
HEADER_TABLE = 0x360000
SCRIPT_POINTER_TABLE = 0x3CF9F0
EXIT_POINTER_TABLE = 0x250000
TREASURE_POINTER_TABLE = 0x35F000
COMMIT_TRANSITIONS = (0xDF, 0xE0, 0xE1)
PC_LOADS = {0x57: 0, 0x5C: 1, 0x62: 2, 0x6A: 3, 0x68: 4, 0x6C: 5, 0x6D: 6}


def source_location(offset, size=None):
    result = dict(file_offset=offset, snes_address=f"{0xC00000 + offset:06X}")
    if size is not None:
        result["size"] = size
    return result


def instructions(body):
    """Walk complete instruction boundaries, excluding operands/inline blobs."""
    at = 0
    while at < len(body):
        try:
            size = opening.script.op_len(body, at)
        except IndexError as error:
            raise ValueError(f"Truncated instruction at body offset{at:04X}") from error
        if size < 1 or at + size > len(body):
            raise ValueError(f"Instruction overruns body at offset{at:04X}")
        yield at, body[at], body[at : at + size]
        at += size


def dispatch_inventory(path=ROOT / "src/event/event_opcodes.inc"):
    source = path.read_text(encoding="utf-8")
    return {int(value, 16) for value in re.findall(r"case 0x([0-9A-Fa-f]{2}):", source)}


def literal_transition(data):
    word = int.from_bytes(data[1:3], "little")
    destination, flags = word & 511, data[2]
    if destination >= 496:
        x, y = data[3] * 8 - (8 if flags & 8 else 0), data[4] * 8 - (8 if flags & 16 else 0)
    else:
        x, y = (
            data[3] * 16 + 8 - (8 if flags & 8 else 0),
            data[4] * 16 + 16 - (8 if flags & 16 else 0),
        )
    return dict(
        destination=destination, x=x, y=y, facing=(flags >> 1) & 3, raw_destination_word=word
    )


def field_record(rom, sid, dispatch, include_instructions=False):
    at = HEADER_TABLE + sid * 14
    header = rom[at : at + 14]
    script_index = int.from_bytes(header[8:10], "little")
    pointer_at = SCRIPT_POINTER_TABLE + script_index * 3
    compressed = int.from_bytes(rom[pointer_at : pointer_at + 3], "little") & 0x3FFFFF
    objects, body = opening.script.load_script(rom, script_index)
    if not objects:
        raise ValueError(f"Scene{sid} has no original event program")
    rows = list(instructions(body))
    opcodes = Counter(op for _, op, _ in rows)
    sprites, enemies, services, graph, text_tables = set(), set(), [], [], set()
    for offset, op, data in rows:
        if op in PC_LOADS:
            sprites.add(PC_LOADS[op])
        if op in (0x80, 0x81, 0x82, 0x83):
            sprites.add(data[1] + (7 if op == 0x82 else 256 if op == 0x83 else 0))
        if op == 0x83:
            enemies.add(data[1])
        if op == 0xB8:
            text_tables.add(int.from_bytes(data[1:4], "little") - 0xC00000)
        if op in (0xC8, 0xFF):
            services.append(
                dict(
                    body_offset=offset,
                    opcode=f"{op:02X}",
                    selector=data[1],
                    operands_hex=data[1:].hex(" "),
                )
            )
        if op in COMMIT_TRANSITIONS or op in (0xDC, 0xDD, 0xDE):
            graph.append(
                dict(
                    kind="script-transition"
                    if op in COMMIT_TRANSITIONS
                    else "safe-return"
                    if op == 0xDC
                    else "staged-transition",
                    body_offset=offset,
                    opcode=f"{op:02X}",
                    **literal_transition(data),
                )
            )
        if op == 0xE2:
            graph.append(
                dict(
                    kind="variable-transition",
                    body_offset=offset,
                    opcode="E2",
                    destination=None,
                    operand_locals=list(data[1:]),
                )
            )
    exit_pointer_at = EXIT_POINTER_TABLE + sid * 2
    exit_at = EXIT_POINTER_TABLE + int.from_bytes(
        rom[exit_pointer_at : exit_pointer_at + 2], "little"
    )
    exits = opening.maps.scene_exits(rom, sid)
    for index, item in enumerate(exits):
        graph.append(
            dict(
                kind="exit",
                destination=item["dest"] + (496 if item["kind"] == "world" else 0),
                source=source_location(exit_at + index * 7, 7),
                source_kind=item["kind"],
                pos=item["pos"],
                size=item["size"],
                dpos=item["dpos"],
                facing=item["facing"],
            )
        )
    map_index = int.from_bytes(header[4:6], "little")
    map_pointer_at = opening.maps.MAP_PTRS + map_index * 3
    map_at = int.from_bytes(rom[map_pointer_at : map_pointer_at + 3], "little") & 0x3FFFFF
    treasure_pointer_at = TREASURE_POINTER_TABLE + sid * 2
    treasure_at = 0x350000 + int.from_bytes(
        rom[treasure_pointer_at : treasure_pointer_at + 2], "little"
    )
    result = dict(
        id=sid,
        name=content.NAMES.get(sid, f"Scene {sid}"),
        kind="event-only" if sid in content.EVENT_ONLY_SCENES or header[1] == 255 else "field",
        header=source_location(at, 14),
        header_hex=header.hex(" "),
        script=dict(
            index=script_index,
            pointer=source_location(pointer_at, 3),
            compressed=source_location(compressed),
            actor_count=len(objects),
            body_size=len(body),
            body_sha256=hashlib.sha256(body).hexdigest(),
            offset_space="decompressed event body; no direct ROM offset",
            functions=objects,
        ),
        map=dict(
            index=map_index,
            pointer=source_location(map_pointer_at, 3),
            compressed=source_location(map_at),
            tileset=header[1],
            bg3_tileset=header[2],
            palette=header[3],
            crop_tile_bytes=list(header[10:14]),
        ),
        exit_pointer=source_location(exit_pointer_at, 2),
        treasure_pointer=source_location(treasure_pointer_at, 2),
        treasure_records=source_location(treasure_at),
        treasures=opening.scene_treasures(rom, sid),
        sprite_ids=sorted(sprites),
        enemy_ids=sorted(enemies),
        opcode_counts={f"{op:02X}": n for op, n in sorted(opcodes.items())},
        missing_dispatch_cases=[f"{op:02X}" for op in sorted(set(opcodes) - dispatch)],
        text_tables=[source_location(value) for value in sorted(text_tables)],
        service_calls=services,
        graph=graph,
    )
    if include_instructions:
        result["instructions"] = [
            dict(body_offset=offset, opcode=f"{op:02X}", size=len(data), hex=data.hex(" "))
            for offset, op, data in rows
        ]
    return result


def world_record(rom, sid):
    era = sid - 496
    descriptor_pointer = 0x6FD00 + era * 2
    descriptor_at = 0x60000 + int.from_bytes(
        rom[descriptor_pointer : descriptor_pointer + 2], "little"
    )
    descriptor = rom[descriptor_at : descriptor_at + 23]
    packet_pointer = 0x6FFC0 + descriptor[21] * 3
    packet_at = int.from_bytes(rom[packet_pointer : packet_pointer + 3], "little") & 0x3FFFFF
    records = opening.packet(rom, 0x6FFC0, descriptor[21])
    graph = []
    for index in range(records[0]):
        data = records[1 + index * 7 : 8 + index * 7]
        cell, word = int.from_bytes(data[:2], "little"), int.from_bytes(data[3:5], "little")
        if not cell & 128:
            continue
        graph.append(
            dict(
                kind="world-entrance",
                destination=word & 511,
                decompressed_record_offset=1 + index * 7,
                pos=[(cell & 127) * 16, ((cell >> 8) & 63) * 16],
                x=data[5] * 16 + 8 - (8 if word & 0x800 else 0),
                y=data[6] * 16 + 15 - (8 if word & 0x1000 else 0),
                facing=(word >> 9) & 3,
            )
        )
    return dict(
        id=sid,
        name=content.NAMES.get(sid, f"World {era}"),
        kind="world",
        era=era,
        descriptor_pointer=source_location(descriptor_pointer, 2),
        descriptor=source_location(descriptor_at, 23),
        descriptor_hex=descriptor.hex(" "),
        entrances_pointer=source_location(packet_pointer, 3),
        entrances_packet=source_location(packet_at),
        graph=graph,
    )


def inventory(rom, scenes=None, include_instructions=False, closure=False):
    requested = sorted(
        set(
            scenes
            if scenes is not None
            else (*content.EVENT_SCENES, *(496 + era for era in content.WORLD_ERAS))
        )
    )
    if not requested or any(not 0 <= sid < 504 for sid in requested):
        raise ValueError("Scene selectors must be in0..503")
    dispatch, records, pending = dispatch_inventory(), {}, list(requested)
    while pending:
        sid = pending.pop(0)
        if sid in records:
            continue
        row = (
            world_record(rom, sid)
            if sid >= 496
            else field_record(rom, sid, dispatch, include_instructions)
        )
        records[sid] = row
        if closure:
            pending.extend(
                edge["destination"]
                for edge in row["graph"]
                if edge["kind"] in ("exit", "world-entrance", "script-transition")
                and edge["destination"] is not None
                and edge["destination"] < 504
                and edge["destination"] not in records
            )
    extracted = set(content.SCENE_ORDER) | set(content.EVENT_ONLY_SCENES)
    for row in records.values():
        row["catalogued"] = row["id"] in extracted
        row["missing_catalog_destinations"] = sorted(
            {
                edge["destination"]
                for edge in row["graph"]
                if edge["kind"] in ("exit", "world-entrance", "script-transition")
                and edge["destination"] is not None
                and edge["destination"] not in extracted
            }
        )
    return dict(
        rom_sha256=hashlib.sha256(rom).hexdigest(),
        source="verified headerless USA ROM",
        reference_commit="9dcdf6261fa1b85ad282bfa82222350008633032",
        requested_scenes=requested,
        static_closure=closure,
        limitations=[
            "Literal dependencies include inactive later-story branches; graph reachability is not playable reachability.",
            "A native opcode case proves dispatch presence, not complete semantics or service implementation.",
            "Compressed script addresses identify source packets; body offsets address decompressed bytes.",
            "Variable E2 transitions and dynamically selected sprite/scene values remain unresolved.",
            "No game execution, emulator patching or live memory access is performed.",
        ],
        scenes=[records[sid] for sid in sorted(records)],
    )


def markdown(data):
    lines = [
        "# Original-ROM scene dependency inventory",
        "",
        f"ROM SHA256 `{data['rom_sha256']}`.",
        "",
        "| Scene | Kind | Actors | Event bytes | Enemies | Missing opcode cases | Missing catalogue destinations |",
        "| --- | --- | ---: | ---: | --- | --- | --- |",
    ]
    for row in data["scenes"]:
        script = row.get("script", {})
        cells = [
            str(row["id"]) + " " + row["name"],
            row["kind"],
            str(script.get("actor_count", "")),
            str(script.get("body_size", "")),
            ", ".join(map(str, row.get("enemy_ids", []))),
            ", ".join(row.get("missing_dispatch_cases", [])),
            ", ".join(map(str, row["missing_catalog_destinations"])),
        ]
        lines.append("| " + " | ".join(cells) + " |")
    lines += ["", *[f"- {item}" for item in data["limitations"]], ""]
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=snes_rom())
    parser.add_argument("--scene", type=lambda text: int(text, 0), action="append")
    parser.add_argument("--closure", action="store_true")
    parser.add_argument("--instructions", action="store_true")
    parser.add_argument("--out", type=Path, default=ROOT / "build/re/scene-inventory.json")
    parser.add_argument("--markdown", type=Path)
    args = parser.parse_args()
    data = inventory(opening.read_rom(args.rom), args.scene, args.instructions, args.closure)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")
    if args.markdown:
        args.markdown.parent.mkdir(parents=True, exist_ok=True)
        args.markdown.write_text(markdown(data), encoding="utf-8")
    print(
        f"Inventoried {len(data['scenes'])} original scenes; static dependencies saved to {args.out}"
    )


if __name__ == "__main__":
    main()
