"""Decode DS collection flag layouts and the source's enemy-form alias routing.

All analysis is offline. The narrow ARM route reader follows original CMP,
SUBS, conditional branches and PC-relative branch-table dispatch; it does not
run the DS program and rejects any instruction outside the observed subset.
Relative state offsets and serialized-payload offsets remain distinct from
physical backup-chip/save-file offsets.
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path
import struct

from extract_nds_assets import ROOT, sha256, write_json
from nds_program import ARM9_DECODED_SHA256

COLLECTION_STATE_OFFSET = 0x2486
COLLECTION_PAYLOAD_OFFSET = 0x20AC
COLLECTION_SIZE = 0x7D
ITEM_STATE_OFFSET = 0x24A4
ITEM_PAYLOAD_OFFSET = 0x20CA
ITEM_FLAG_BYTES = 44
ENEMY_STATE_OFFSET = 0x24D3
ENEMY_PAYLOAD_OFFSET = 0x20F9
ENEMY_FLAG_BYTES = 48
ENDING_STATE_OFFSET = 0x24D0
ENDING_PAYLOAD_OFFSET = 0x20F6
ENDING_FLAG_BYTES = 2
CATEGORY_BASES = (0, 111, 161, 200, 259, 302)
CATEGORY_LENGTHS = (111, 50, 39, 59, 43, 45)
CATEGORY_NAMES = ("weapons", "armor", "helms", "accessories", "consumables", "key_items")


def packed_item_to_linear(packed_id: int) -> int:
    if not 0 <= packed_id <= 0xFFFF:
        raise ValueError("Packed item identity is not a halfword")
    category, local_id = packed_id >> 12, packed_id & 0xFFF
    if category >= len(CATEGORY_BASES) or local_id >= CATEGORY_LENGTHS[category]:
        raise ValueError("Packed item identity outside source category")
    return CATEGORY_BASES[category] + local_id


def linear_item_to_packed(index: int) -> int:
    if not 0 <= index < sum(CATEGORY_LENGTHS):
        raise ValueError("Linear item identity outside source catalog")
    for category in range(len(CATEGORY_BASES) - 1, -1, -1):
        if index >= CATEGORY_BASES[category]:
            return category << 12 | index - CATEGORY_BASES[category]
    raise AssertionError("Unreachable item category")


def flag_location(index: int, base: int, byte_count: int) -> dict:
    if not 0 <= index < byte_count * 8:
        raise ValueError("Flag index outside extracted storage capacity")
    return dict(byte_offset=base + (index >> 3), mask=1 << (index & 7))


def item_flag_location(packed_id: int, serialized: bool = False) -> dict:
    return flag_location(
        packed_item_to_linear(packed_id),
        ITEM_PAYLOAD_OFFSET if serialized else ITEM_STATE_OFFSET,
        ITEM_FLAG_BYTES,
    )


def enemy_flag_location(enemy_id: int, serialized: bool = False) -> dict:
    return flag_location(
        enemy_id, ENEMY_PAYLOAD_OFFSET if serialized else ENEMY_STATE_OFFSET, ENEMY_FLAG_BYTES
    )


def read_flag(data: bytes, location: dict) -> bool:
    offset, mask = location["byte_offset"], location["mask"]
    if offset >= len(data):
        raise ValueError("Flag buffer does not cover requested field")
    return bool(data[offset] & mask)


def _ror(value: int, shift: int) -> int:
    shift &= 31
    value &= 0xFFFFFFFF
    return value if not shift else (value >> shift | value << (32 - shift)) & 0xFFFFFFFF


def _immediate(word: int) -> int:
    return _ror(word & 255, ((word >> 8) & 15) * 2)


def _condition(code: int, flags: tuple[bool, bool, bool, bool]) -> bool:
    n, z, c, v = flags
    cases = (
        z,
        not z,
        c,
        not c,
        n,
        not n,
        v,
        not v,
        c and not z,
        not c or z,
        n == v,
        n != v,
        not z and n == v,
        z or n != v,
        True,
        False,
    )
    return cases[code]


def _subtract(a: int, b: int):
    a, b = a & 0xFFFFFFFF, b & 0xFFFFFFFF
    result = (a - b) & 0xFFFFFFFF
    flags = (
        bool(result & 0x80000000),
        result == 0,
        a >= b,
        bool((a ^ b) & (a ^ result) & 0x80000000),
    )
    return result, flags


def _word(arm9: bytes, address: int) -> int:
    offset = address - 0x02000000
    if not 0 <= offset <= len(arm9) - 4 or offset & 3:
        raise ValueError("ARM routing address outside source")
    return struct.unpack_from("<I", arm9, offset)[0]


def _alias_handler(arm9: bytes, enemy_id: int) -> tuple[int, list[int]]:
    """Follow the wrapper's finite routing, including both branch tables."""
    registers = [0] * 16
    registers[1] = enemy_id
    flags = (False, False, False, False)
    pc = 0x0202E048
    visited = []
    for _ in range(80):
        if 0x0202E27C <= pc <= 0x0202E4D0:
            return pc, visited
        visited.append(pc)
        word = _word(arm9, pc)
        current = pc
        pc += 4
        if not _condition(word >> 28, flags):
            continue
        if word & 0x0E000000 == 0x0A000000:
            if word & 0x01000000:
                raise ValueError("Unexpected call in enemy alias routing")
            displacement = word & 0xFFFFFF
            if displacement & 0x800000:
                displacement -= 0x1000000
            pc = current + 8 + displacement * 4
            continue
        if word & 0x0C000000:
            raise ValueError("Unexpected memory instruction in alias routing")
        opcode = (word >> 21) & 15
        rn, rd = (word >> 16) & 15, (word >> 12) & 15
        left = current + 8 if rn == 15 else registers[rn]
        if word & 0x02000000:
            right = _immediate(word)
        else:
            if word & 0x70:
                raise ValueError("Unexpected shifter form in alias routing")
            right = (registers[word & 15] << ((word >> 7) & 31)) & 0xFFFFFFFF
        if opcode == 10:  # CMP
            _, flags = _subtract(left, right)
        elif opcode == 2:  # SUB/SUBS
            registers[rd], next_flags = _subtract(left, right)
            if word & 0x00100000:
                flags = next_flags
        elif opcode == 4 and rd == 15 and rn == 15:  # ADD{cond} pc,pc,Rn,LSL#2
            pc = (left + right) & 0xFFFFFFFF
        else:
            raise ValueError(f"Unexpected alias routing opcode at {current:#x}: {word:08x}")
    raise ValueError("Enemy alias routing did not terminate")


def enemy_discovery_writes(arm9: bytes, enemy_id: int) -> dict:
    if not 0 <= enemy_id < ENEMY_FLAG_BYTES * 8:
        raise ValueError("Enemy identity outside extracted collection capacity")
    handler, route = _alias_handler(arm9, enemy_id)
    if handler == 0x0202E4D0:
        location = enemy_flag_location(enemy_id)
        return dict(
            handler_address=handler,
            route_addresses=route,
            writes=[location],
            discovered_enemy_ids=[enemy_id],
        )
    # Group writers are straight-line ADD r0,#0x2000; byte loads, ORs and
    # stores. Read their literal masks rather than reconstructing the partial
    # Ghidra switch. Existing bits are all zero solely to expose the OR masks.
    registers = [0] * 16
    memory: dict[int, int] = {}
    pc = handler
    for _ in range(24):
        word = _word(arm9, pc)
        if word == 0xE12FFF1E:  # BX lr
            break
        if word >> 28 != 14:
            raise ValueError("Conditional instruction in constant alias writer")
        if word & 0x0C000000 == 0x04000000:
            if word & 0x02000000 or not word & 0x01000000 or word & 0x00200000:
                raise ValueError("Unexpected alias memory addressing")
            if not word & 0x00400000:
                raise ValueError("Alias writer does not access a byte")
            rn, rd = (word >> 16) & 15, (word >> 12) & 15
            displacement = word & 0xFFF
            address = registers[rn] + (displacement if word & 0x00800000 else -displacement)
            if word & 0x00100000:
                registers[rd] = memory.get(address, 0)
            else:
                memory[address] = registers[rd] & 255
        elif word & 0x02000000 and not word & 0x0C000000:
            opcode = (word >> 21) & 15
            rn, rd = (word >> 16) & 15, (word >> 12) & 15
            if opcode == 4:
                registers[rd] = registers[rn] + _immediate(word)
            elif opcode == 12:
                registers[rd] = registers[rn] | _immediate(word)
            else:
                raise ValueError("Unexpected data operation in alias writer")
        else:
            raise ValueError(f"Unexpected alias writer instruction {pc:#x}: {word:08x}")
        pc += 4
    else:
        raise ValueError("Enemy alias writer did not return")
    if not memory or any(
        not ENEMY_STATE_OFFSET <= p < ENEMY_STATE_OFFSET + ENEMY_FLAG_BYTES for p in memory
    ):
        raise ValueError("Enemy alias write escapes the extracted bitset")
    writes = [dict(byte_offset=p, mask=mask) for p, mask in sorted(memory.items())]
    ids = [
        (p - ENEMY_STATE_OFFSET) * 8 + bit
        for p, mask in sorted(memory.items())
        for bit in range(8)
        if mask & (1 << bit)
    ]
    return dict(
        handler_address=handler, route_addresses=route, writes=writes, discovered_enemy_ids=ids
    )


def extract_discovery(
    out: Path = ROOT / "build/generated/nds", evidence_dir: Path = ROOT / "build/re/nds"
) -> dict:
    arm9 = (evidence_dir / "arm9-decoded.bin").read_bytes()
    if sha256(arm9) != ARM9_DECODED_SHA256:
        raise ValueError("Unexpected ARM9 source identity")
    bases = struct.unpack_from("<6H", arm9, 0x5FB2C)
    lengths = struct.unpack_from("<6H", arm9, 0x5FB38)
    if bases != CATEGORY_BASES or lengths != CATEGORY_LENGTHS:
        raise ValueError("Unexpected item category layout")
    enemies = json.loads((out / "messages/monster.json").read_text(encoding="utf-8"))["rows"]
    items = json.loads((out / "messages/item.json").read_text(encoding="utf-8"))["rows"]
    enemy_rows = []
    for name in enemies:
        i = name["index"]
        row = dict(
            enemy_id=i,
            name=name["text"],
            state=enemy_flag_location(i),
            serialized_payload=enemy_flag_location(i, True),
            setter=enemy_discovery_writes(arm9, i),
        )
        enemy_rows.append(row)
    item_rows = []
    for name in items:
        index = name["index"]
        packed = linear_item_to_packed(index)
        item_rows.append(
            dict(
                linear_id=index,
                packed_id=packed,
                name=name["text"],
                category=CATEGORY_NAMES[packed >> 12],
                state=item_flag_location(packed),
                serialized_payload=item_flag_location(packed, True),
            )
        )
    payload = dict(
        schema_version=1,
        source=dict(
            artifact="arm9-decoded.bin",
            sha256=sha256(arm9),
            windows=[
                dict(
                    name=name,
                    file_offset=start,
                    byte_length=end - start,
                    sha256=sha256(arm9[start:end]),
                )
                for name, start, end in (
                    ("enemy_alias_wrapper_and_bit_helpers", 0x2E048, 0x2E530),
                    ("item_bit_helpers", 0x2DEC8, 0x2DF6C),
                    ("item_identity_conversion", 0x40204, 0x40238),
                    ("collection_copy", 0x2CF40, 0x2CFFC),
                    ("state_to_payload", 0x2CCA0, 0x2CF28),
                    ("payload_to_state", 0x2D7A0, 0x2DA14),
                )
            ],
        ),
        layout=dict(
            collection_state_offset=COLLECTION_STATE_OFFSET,
            collection_payload_offset=COLLECTION_PAYLOAD_OFFSET,
            collection_bytes=COLLECTION_SIZE,
            items=dict(
                state_offset=ITEM_STATE_OFFSET,
                serialized_payload_offset=ITEM_PAYLOAD_OFFSET,
                bytes=ITEM_FLAG_BYTES,
                getter_address=0x0202DF1C,
                setter_address=0x0202DEC8,
            ),
            bestiary=dict(
                state_offset=ENEMY_STATE_OFFSET,
                serialized_payload_offset=ENEMY_PAYLOAD_OFFSET,
                bytes=ENEMY_FLAG_BYTES,
                getter_address=0x0202E4F8,
                setter_wrapper_address=0x0202E048,
                default_writer_address=0x0202E4D0,
            ),
            endings=dict(
                state_offset=ENDING_STATE_OFFSET,
                serialized_payload_offset=ENDING_PAYLOAD_OFFSET,
                bytes=ENDING_FLAG_BYTES,
                catalog_entries=13,
                getter_address=0x0202DFC0,
                setter_address=0x0202DF6C,
                note="Separate from movie-viewing flags at state+0x2486; adjacent state+0x24D2 has other flags.",
            ),
            bit_order="least-significant-bit first; byte=index>>3, mask=1<<(index&7)",
            getter_result="boolean, distinct from the byte mask",
        ),
        categories=[
            dict(category=i, name=name, base=bases[i], length=lengths[i])
            for i, name in enumerate(CATEGORY_NAMES)
        ],
        item_mapping=dict(
            function_address=0x02040204,
            bases_source_offset=0x5FB2C,
            lengths_source_offset=0x5FB38,
            formula="base[packed_id>>12]+(packed_id&0xFFF)",
            sentinel_note="Category local ID0 is an empty sentinel for inventory insertion, even though it has a storage index.",
        ),
        persistence=dict(
            pack_address=0x0202CCA0,
            unpack_address=0x0202D7A0,
            copy_address=0x0202CF40,
            copy="125 bytes copied fieldwise between state+0x2486 and slot-payload+0x20AC; includes all item and bestiary bytes.",
            fresh_reset_address=0x020298D0,
            fresh_reset="Clears125-byte collection block before selecting starting character/equipment.",
            story_reset_address=0x02029C28,
            story_reset_start_mode=2,
            story_reset_dispatch_address=0x0202FC30,
            story_reset="Preserves collection block while resetting story fields; selected by start dispatcher mode2. NewGame+ UI caller not yet attributed.",
            on_disk_offset_status="unknown: serialized payload base has not been bound to backup chip/file slot framing",
        ),
        triggers=dict(
            items=[
                dict(
                    address=0x0202C1F0,
                    enclosing_function=0x0202C0DC,
                    observation="New inventory stack insertion converts packed identity then marks discovery.",
                ),
                dict(
                    address=0x0202C39C,
                    enclosing_function=0x0202C278,
                    observation="New inventory stack insertion in additive quantity path marks discovery.",
                ),
                dict(
                    address=0x0202A77C,
                    enclosing_function=0x0202A70C,
                    observation="First character-availability path marks all four equipped item identities (four setter calls).",
                ),
                dict(
                    address=0x0202B72C,
                    enclosing_function=0x0202B5E8,
                    observation="Equipment-stat path marks four equipped identities when live character availability and mode checks pass.",
                ),
            ],
            bestiary=[
                dict(
                    address=0x02155674,
                    enclosing_function=0x021555B0,
                    observation="Battle roster scan: up to8 entries, nonzero state[0x1548+i] and clear bit7 at[0x15FC+i], IDs from[0x1566+2*i], deduplicates up to3 identities.",
                    trigger_stage="battle roster preparation; enclosing0x02154508 copies positions and battle actors before this call, but outer entry-stage attribution remains unverified",
                    caller_chain=[
                        0x021544E0,
                        0x02154508,
                        0x021553AC,
                        0x021553E0,
                        0x0215558C,
                        0x021555B0,
                    ],
                ),
                dict(
                    address=0x0213B12C,
                    enclosing_function=0x0213AEF4,
                    observation="AI opcode07 changes/reloads an enemy identity and marks it; action length4.",
                    trigger_stage="during AI action handling",
                ),
            ],
        ),
        proof_references=[
            "discovery-rea-evidence.json",
            "discovery-core.asm",
            "discovery-overlay18.asm",
            "discovery-core.txt",
            "discovery-items.txt",
        ],
        enemies=enemy_rows,
        items=item_rows,
        limitations=[
            "Static code and data observations; no DS save or game runtime was executed.",
            "Serialized-payload offsets are not asserted to be absolute save-file/chip offsets.",
            "NewGame+ menu caller and possible cross-save/global collection aggregation remain unverified.",
            "The source's raw bit getters have weak/no bounds checks; Python helpers deliberately reject IDs outside extracted capacities.",
            "Alias routing is decoded from original branch instructions, including jump tables; it is not taken from incomplete Ghidra pseudocode.",
        ],
    )
    write_json(out / "discovery-flags.json", payload)
    return payload


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=ROOT / "build/generated/nds")
    parser.add_argument("--evidence-dir", type=Path, default=ROOT / "build/re/nds")
    args = parser.parse_args()
    result = extract_discovery(args.out, args.evidence_dir)
    print(
        json.dumps(
            dict(
                enemy_flag_rows=len(result["enemies"]),
                item_flag_rows=len(result["items"]),
                collection_state_offset=hex(COLLECTION_STATE_OFFSET),
                collection_payload_offset=hex(COLLECTION_PAYLOAD_OFFSET),
            )
        )
    )


if __name__ == "__main__":
    main()
