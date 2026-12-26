"""Static DS Atel instruction and dialogue decoding from native handler evidence.

This does not execute scripts. Opcode sizes were reviewed against the mixed
ARM/Thumb handlers in overlay 4, not copied from the SNES parser. Unknown
variable/special forms halt a segment, preserving its complete opaque tail.
"""

from __future__ import annotations

import argparse
from collections import Counter
import json
from pathlib import Path
import struct

from extract_nds_assets import ROOT, sha256, write_json
from nds_dungeons import script_header

BASE = 0x021216E0
DISPATCH_OFFSET = 0x1D750
OVERLAY_SHA256 = "017e0056c8c3165b21283f0d262526d6fe9b9297b696822473d20be7da6e5304"

# Fixed byte extents (opcode included). Some handlers suspend and revisit the
# same PC; these are extents, not a promise that execution advances every frame.
_GROUPS = {
    1: "00 01 08 09 0F 17 1B 1D 2A 2B 32 57 5C 62 68 6A 6C 6D 7E 90 91 AE AF B0 B1 B2 B3 B4 B9 BA BC BD DA ED EE F2 F3 F8 F9 FA FB",
    2: "0A 0B 0C 0D 0E 10 11 19 1E 1F 20 25 26 29 2D 30 31 33 34 35 36 37 38 39 3B 3C 3F 40 41 42 43 44 47 55 5A 71 72 73 75 76 77 7C 7D 7F 80 81 82 84 87 89 8A 8E 8F 93 94 95 9E 9F A4 A5 A6 A7 A8 A9 AA AB AC AD B5 B6 B8 BF C7 C8 D0 D1 D3 D4 D6 E3 E8 EA F0 F4 FC FD",
    3: "02 03 04 05 06 07 18 1A 1C 23 24 27 28 2C 2F 3A 3D 3E 45 46 4F 51 52 5B 5D 5E 5F 61 63 64 65 66 67 69 6B 6F 70 74 78 8B 8C 92 96 97 98 99 9B 9C 9D A0 A1 A3 B7 BB C1 C2 CA CB CD CE CF D2 D8 E7 EB",
    4: "21 22 48 49 4A 4C 4D 50 53 54 56 58 59 60 7A 7B 83 85 86 9A C0 C3 C4 C9 CC D5 D7 EC",
    5: "12 14 15 16 4B 6E 8D E2 E6",
    6: "13 DC DD DE DF E0 E1",
    7: "79 A2 D9",
    8: "BE E4 E5",
    18: "FE",
}
FIXED_LENGTHS = {int(op, 16): size for size, ops in _GROUPS.items() for op in ops.split()}
if sum(len(ops.split()) for ops in _GROUPS.values()) != len(FIXED_LENGTHS):
    raise RuntimeError("Duplicate opcode extent")

NAMES = {
    0x00: "return",
    0x01: "empty_handler",
    0x10: "jump_forward",
    0x11: "jump_backward",
    0x12: "compare_local_byte_immediate",
    0x13: "compare_local_word_immediate",
    0x14: "compare_local_bytes",
    0x15: "compare_local_words",
    0x16: "compare_vm_byte_immediate",
    0x48: "read_address_byte_to_local",
    0x49: "read_address_word_to_local",
    0x4A: "write_address_byte_immediate",
    0x4B: "write_address_word_immediate",
    0x4C: "write_address_byte_from_local",
    0x4D: "write_address_word_from_local",
    0x4E: "write_address_inline_data",
    0x4F: "write_local_byte_immediate",
    0x50: "write_local_word_immediate",
    0x83: "load_enemy_word_id",
    0x88: "actor_palette_effect",
    0xB8: "select_message_bank",
    0xBB: "message",
    0xC0: "choice_message",
    0xC1: "message_top",
    0xC2: "message_bottom",
    0xC3: "choice_message_top",
    0xC4: "choice_message_bottom",
    0xC7: "add_item_from_local",
    0xC9: "test_item_quantity",
    0xCA: "add_item",
    0xCB: "remove_item",
    0xCC: "test_money",
    0xCD: "add_money",
    0xCE: "remove_money",
    0xD8: "start_battle",
    0xDC: "prepare_transition",
    0xDD: "prepare_transition_variant",
    0xDE: "prepare_transition_variant",
    0xDF: "change_scene",
    0xE0: "change_scene_fade",
    0xE1: "change_scene",
    0xE2: "change_scene_from_locals",
    0xFF: "special",
}


def instruction_length(data: bytes, offset: int) -> int | None:
    if not 0 <= offset < len(data):
        raise ValueError("Instruction offset outside script")
    op = data[offset]
    if op == 0x4E:
        if offset + 5 > len(data):
            raise ValueError("Truncated datawrite header")
        packed = int.from_bytes(data[offset + 3 : offset + 5], "little")
        if packed < 2:
            raise ValueError("Invalid datawrite count")
        size = packed + 3  # Native handler: (packed-2) payload bytes +5 header.
    elif op == 0x2E:
        if offset + 2 > len(data):
            raise ValueError("Truncated palette command")
        mode = data[offset + 1] >> 4
        size = 6 if mode in (4, 5) else 4 if mode == 8 else 2
    elif op == 0xF1:
        if offset + 2 > len(data):
            raise ValueError("Truncated flash command")
        size = 2 if data[offset + 1] == 0 else 3
    elif op == 0x88:
        if offset + 2 > len(data):
            raise ValueError("Truncated actor palette selector")
        mode = data[offset + 1] >> 4
        # Both successful and unavailable-actor paths agree on these extents.
        size = {0: 2, 2: 4, 3: 4, 4: 5, 5: 5, 8: 3}.get(mode)
    elif op == 0xFF:
        if offset + 2 > len(data):
            raise ValueError("Truncated special-service selector")
        selector = data[offset + 1]
        # Native leaves: FA44 consumes three further bytes; FB18/FBA4
        # explicitly advance past opcode and selector. Below90 the handler
        # reads only the selector and yields through02122B7C (return3).
        # Its NEXT=oldPC+1 is a handoff cursor, not sequential fallthrough.
        size = (
            5
            if selector == 0x90
            else 2
            if selector < 0x90 or selector == 0x91 or 0x98 <= selector <= 0x9C
            else None
        )
    else:
        size = FIXED_LENGTHS.get(op)
    if size is not None and offset + size > len(data):
        raise ValueError("Instruction extends past script")
    return size


def message_banks(arm9: bytes, messages_dir: Path, bank_count: int = 30) -> list[dict]:
    rows = []
    for bank in range(bank_count):
        index = bank + 27
        off = 0x563F4 + index * 8
        pointer, opaque = struct.unpack_from("<II", arm9, off)
        path_off = pointer - 0x02000000
        end = arm9.index(0, path_off)
        source_path = arm9[path_off:end].decode("ascii")
        if not source_path.startswith("/msg/big/") or not source_path.endswith(".msg"):
            raise ValueError("Unexpected message bank path")
        name = Path(source_path).stem
        table = json.loads((messages_dir / (name + ".json")).read_text(encoding="utf-8"))
        rows.append(
            dict(
                bank=bank,
                catalog_index=index,
                table=name,
                path=source_path,
                source=table["source"],
                catalog_offset=off,
                path_pointer=pointer,
                opaque_word=opaque,
            )
        )
    return rows


def operands(op: int, raw: bytes) -> dict:
    args = raw[1:]
    if op in (0x12, 0x13, 0x14, 0x15):
        result = dict(
            local_slot=args[0],
            local_byte_offset=args[0] * 2,
            comparison_flags_raw=args[-2],
            skip_bytes=args[-1],
        )
        if op in (0x12, 0x13):
            result["value"] = int.from_bytes(args[1:-2], "little")
        else:
            result["other_local_slot"] = args[1]
            result["other_local_byte_offset"] = args[1] * 2
        return result
    if op == 0x16:
        return dict(
            vm_byte_offset=args[0] + (256 if args[2] & 128 else 0),
            value=args[1],
            comparison_opcode_raw=args[2] & 127,
            comparison_flags_raw=args[2],
            skip_bytes=args[3],
        )
    if op == 0xB8:
        return dict(bank=args[0], catalog_index=args[0] + 27)
    if op in (0xBB, 0xC0, 0xC1, 0xC2, 0xC3, 0xC4):
        result = dict(message_id=int.from_bytes(args[:2], "little"))
        if len(args) > 2:
            result["choice_flags_raw"] = args[2]
        return result
    if op in (0xCA, 0xCB):
        return dict(item_id_packed=int.from_bytes(args[:2], "little"))
    if op in (0xCD, 0xCE):
        return dict(amount=int.from_bytes(args[:2], "little"))
    if op == 0x83:
        return dict(enemy_id=int.from_bytes(args[:2], "little"), encounter_slot_flags_raw=args[2])
    if op == 0x88:
        return dict(mode=args[0] >> 4, selector_raw=args[0], parameters_raw=list(args[1:]))
    if op == 0xFF:
        return dict(service_selector=args[0], parameters_raw=list(args[1:]))
    if op in (0x48, 0x49, 0x4A, 0x4B, 0x4C, 0x4D):
        result = dict(address_page_selector=args[0], address_byte_offset=args[1])
        if op == 0x4A:
            result["value"] = args[2]
        elif op == 0x4B:
            result["value"] = int.from_bytes(args[2:4], "little")
        else:
            result["local_slot"] = args[2]
        return result
    if op == 0x4F:
        return dict(value=args[0], local_slot=args[1])
    if op == 0x50:
        return dict(value=int.from_bytes(args[:2], "little"), local_slot=args[2])
    if op in (0xDC, 0xDD, 0xDE, 0xDF, 0xE0, 0xE1):
        word = int.from_bytes(args[:2], "little")
        return dict(
            scene_id=word & 0x3FF,
            transition_word_raw=word,
            facing_flags_raw=args[2],
            x=args[3],
            y=args[4],
        )
    if op == 0xD8:
        return dict(battle_flags_raw=args[0], battle_parameter_raw=args[1])
    if op in (0x10, 0x11):
        return dict(displacement=args[0])
    return dict(bytes=list(args))


def special_handoff(selector: int) -> dict | None:
    """Native exit facts, distinct from the command's physical byte extent."""
    if not 0 <= selector < 0x90:
        return None
    result = dict(
        kind="nonlocal_service_handoff",
        sequential_fallthrough=False,
        dispatcher_exit_code=3,
        exit_classifier=0x02122B7C,
        native_next_cursor_delta=1,
        mode_global=0x020708EC,
        continuation="Service return/re-entry is not simulated; following bytes are decoded structurally.",
    )
    if selector < 0x80:
        result.update(
            service="special_event",
            field_mode=2,
            selector_storage=dict(owner_pointer=0x0207B520, offset=0x384, bytes=2, value=selector),
            handoff=0x020FD854,
            selector_setter=0x02046D14,
            service_asset="PS_BIN/SpecialEvent.bin",
            service_overlay=11,
        )
    else:
        variant = min(selector - 0x80, 3)
        result.update(
            service="field_transition",
            variant=variant,
            field_mode=variant + 3,
            handoff=0x0212FC34,
            callback_registration_helper=0x0212FC54,
            callback_table_address=0x0213F2EC,
            callback_address=(0x0204F990, 0x0204FAB0, 0x0204FBE8, 0x0204FD08)[variant],
        )
    return result


def decode_script(data: bytes, source: dict, handlers: list[int]) -> dict:
    header = script_header(data)
    starts = header["distinct_function_starts"]
    segments, instructions, unresolved = [], [], []
    for index, start in enumerate(starts):
        end = starts[index + 1] if index + 1 < len(starts) else len(data)
        offset = start
        segment_instructions = []
        reason = None
        while offset < end:
            try:
                size = instruction_length(data, offset)
            except ValueError as exc:
                reason = str(exc)
                break
            if size is None:
                reason = f"Unreviewed variable or reserved opcode {data[offset]:02X}"
                break
            if offset + size > end:
                reason = "Instruction crosses another declared function start"
                break
            raw = data[offset : offset + size]
            op = raw[0]
            row = dict(
                file_offset=offset,
                rom_offset=source["rom_offset"] + offset,
                opcode=op,
                name=NAMES.get(op, f"op_{op:02X}"),
                length=size,
                raw_hex=raw.hex(),
                handler_address=handlers[op] & ~1,
                handler_mode="thumb" if handlers[op] & 1 else "arm",
                operands=operands(op, raw),
            )
            if op == 0xFF:
                handoff = special_handoff(raw[1])
                if handoff:
                    row["control_flow"] = handoff
            if op in (0x10, 0x11):
                row["branch_target"] = offset + 1 + (raw[1] if op == 0x10 else -raw[1])
            elif op in (0x12, 0x13, 0x14, 0x15, 0x16, 0x6E, 0x79, 0xA4, 0xA5):
                row["branch_target"] = offset + size - 1 + raw[-1]
            segment_instructions.append(row)
            instructions.append(row)
            offset += size
        segment = dict(
            start=start,
            end=end,
            decoded_end=offset,
            instruction_count=len(segment_instructions),
            status="decoded" if offset == end else "partial",
        )
        if reason:
            opaque = dict(
                start=offset,
                end=end,
                reason=reason,
                rom_offset=source["rom_offset"] + offset,
                raw_hex=data[offset:end].hex(),
            )
            segment["opaque_tail"] = opaque
            unresolved.append(opaque)
        segments.append(segment)
    banks = sorted(set(r["operands"]["bank"] for r in instructions if r["opcode"] == 0xB8))
    return dict(
        source=source,
        actor_count=header["actor_count"],
        actor_function_file_offsets=header["actor_function_file_offsets"],
        message_bank_candidates=banks,
        segments=segments,
        instructions=instructions,
        unresolved=unresolved,
        body_bytes=len(data) - 1 - header["actor_count"] * 32,
        decoded_bytes=sum(r["length"] for r in instructions),
        limitation="Static segment boundaries and native operand extents. Control-flow execution, branch conditions and dialogue-bank dominance are not simulated.",
    )


def extract_events(
    out_dir: Path = ROOT / "build/generated/nds", evidence_dir: Path = ROOT / "build/re/nds"
) -> dict:
    out_dir, evidence_dir = Path(out_dir), Path(evidence_dir)
    overlay = (evidence_dir / "overlay_04-decoded.bin").read_bytes()
    if sha256(overlay) != OVERLAY_SHA256:
        raise ValueError("Unexpected native event interpreter identity")
    handlers = list(struct.unpack_from("<256I", overlay, DISPATCH_OFFSET))
    arm9 = (evidence_dir / "arm9-decoded.bin").read_bytes()
    from nds_program import ARM9_DECODED_SHA256

    if sha256(arm9) != ARM9_DECODED_SHA256:
        raise ValueError("Unexpected message bank catalog identity")
    banks = message_banks(arm9, out_dir / "messages")
    bank_tables = {
        row["bank"]: json.loads(
            (out_dir / "messages" / (row["table"] + ".json")).read_text(encoding="utf-8")
        )
        for row in banks
    }
    inventory = json.loads((out_dir / "filesystem.json").read_text(encoding="utf-8"))
    scripts = []
    for source in inventory:
        path = source["path"]
        if not path.startswith("PS_BIN/Atel/Atel_") or not path.endswith(".dat"):
            continue
        script_id = int(Path(path).stem.split("_")[-1])
        if script_id < 512:
            continue
        data = out_dir.joinpath("nitrofs", *path.split("/")).read_bytes()
        if sha256(data) != source["sha256"]:
            raise ValueError("Atel extraction hash mismatch")
        decoded = decode_script(data, source, handlers)
        decoded["script_id"] = script_id
        for row in decoded["instructions"]:
            if row["opcode"] in (0xBB, 0xC0, 0xC1, 0xC2, 0xC3, 0xC4):
                mid = row["operands"]["message_id"]
                row["message_candidates"] = [
                    dict(bank=bank, table=banks[bank]["table"], row=bank_tables[bank]["rows"][mid])
                    for bank in decoded["message_bank_candidates"]
                    if bank in bank_tables and mid < len(bank_tables[bank]["rows"])
                ]
        scripts.append(decoded)
    opcodes = Counter(r["opcode"] for s in scripts for r in s["instructions"])
    coverage = dict(
        scripts=len(scripts),
        instructions=sum(opcodes.values()),
        body_bytes=sum(s["body_bytes"] for s in scripts),
        decoded_bytes=sum(s["decoded_bytes"] for s in scripts),
        segments=sum(len(s["segments"]) for s in scripts),
        opaque_segments=sum(len(s["unresolved"]) for s in scripts),
        opcode_counts={f"{op:02X}": n for op, n in sorted(opcodes.items())},
    )
    catalog = [
        dict(
            opcode=op,
            handler_address=handlers[op] & ~1,
            handler_mode="thumb" if handlers[op] & 1 else "arm",
            fixed_length=FIXED_LENGTHS.get(op),
            name=NAMES.get(op, f"op_{op:02X}"),
        )
        for op in range(256)
    ]
    handoffs = [
        dict(script_id=s["script_id"], source=s["source"], instruction=r)
        for s in scripts
        for r in s["instructions"]
        if "control_flow" in r
    ]
    result = dict(
        schema_version=1,
        coverage=coverage,
        message_banks=banks,
        special_handoffs=handoffs,
        interpreter=dict(
            artifact="overlay_04-decoded.bin",
            sha256=sha256(overlay),
            dispatch_offset=DISPATCH_OFFSET,
            dispatch_address=BASE + DISPATCH_OFFSET,
            cursor_global=0x0207B448,
            next_cursor_global=0x0207B44C,
        ),
        opcode_catalog=catalog,
        scripts=scripts,
        evidence=dict(
            bundle="decoding-rea-evidence.json",
            battle_and_palette_extents="ev_3a6325d3d528f045c2723e598503209ca93c58fda503cfb077e930d09d3016b1",
            special_extents="ev_c48a3ec0ed787cec2aa63c978feb15e9e97e2dbe6b9cdc8aee361788e32043b6",
            inventory_service="ev_3a8cee6998c8b6be6c9f12457ef3d509e2bfa2bb01c32b5060d41ec6a6363e80",
            supplemental_native_handlers="event-handlers-ghidra.txt",
        ),
        special_handoff_evidence=dict(
            bundle="special-sections-rea-evidence.json",
            handler="ev_e0704438151625dbf387cbf709b9d52596e7db216a63f7d7c87d2cba831a54fe",
            exit_classifier="ev_cda30e13f39b3b1c18cbf64956a8ae77452df068f20b13d86eea05416b958fe0",
            dispatcher="ev_76212bfef97c14222e95aea231700d075df9e58cf80faa5edffa59047f7b5282",
            special_event_mode="ev_96193b9e7e68d32b7be5ba9f4e0c833fcfed059e9715fef278cd29ad58021819",
            main_mode_dispatcher="ev_05d05bae76873fd424960cbdf208890ff62b7b0a965d8efba19dda97a885a163",
            service_entry="ev_6fbe40a74e2cb565e44d1ea769e7e0b9061f9d64626537d977bce9e0fcaf9ee2",
            selector_storage="ev_60e5d07abf6eeacb4c73d52628ae1a0d26f73ba71449d7d2a1c2b1fd89c0ea93",
            transition_callbacks="ev_99512b6d31901898930d376a141c67845a09f6ebaac106639afc8f8458ecca4a",
            supplemental_native_handlers="special-sections-ghidra.txt",
        ),
        limitations=[
            "Opaque tails are retained completely; the decoder does not resynchronize by guessing.",
            "Low special-service selectors yield nonlocally. Physical extents do not imply sequential execution or completed playback.",
            "Message candidates use source bank selections; they do not prove branch dominance or active runtime state.",
            "Address page selectors are retained without inventing runtime pointer-table values.",
            "Some structurally decoded instructions have opaque semantics.",
        ],
    )
    write_json(out_dir / "event-decoding.json", result)
    write_json(evidence_dir / "event-coverage.json", coverage)
    return coverage


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=ROOT / "build/generated/nds")
    parser.add_argument("--evidence-dir", type=Path, default=ROOT / "build/re/nds")
    args = parser.parse_args()
    print(json.dumps(extract_events(args.out, args.evidence_dir), indent=2))


if __name__ == "__main__":
    main()
