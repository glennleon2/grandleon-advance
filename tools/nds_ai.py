"""Decode the verified DS MonAct AI grammar and stat/action operands.

This performs static parsing, not game execution. Opcode widths and dispatch
targets come from the shipped overlay, while partly understood behavior stays
explicit. All source bytes, delimiters, offsets and opaque operands survive.
"""

from __future__ import annotations

import argparse
from collections import Counter
import json
from pathlib import Path
import re
import struct

from extract_nds_assets import ROOT, ROM_SHA256, sha256, write_json

OVERLAY_SHA256 = "82658380dfe96179f1b2b344a46f770edea263dd64a7116d57482166278721be"
OVERLAY_BASE = 0x021216E0
LENGTH_TABLE_OFFSET = 0x6F698
EXPECTED_LENGTHS = bytes.fromhex(
    "04 04 08 00 ff ff 04 04 04 02 04 06 05 04 02 03 06 0b 12 03 0b 12 0e"
)
ADDED_IDS = (252, 253, 254, *range(260, 297))
DEATHCREEPER_SHA256 = "ef52756fc4f65a824451127d5e6a5863fe18f164ed74a378daa9fe323dc85895"
DEATHCREEPER_PROFILE = "monact_264_native_entry_v1"

EVIDENCE = {
    "length_table": "ev_ce949ba77b506b2c0170c118502a3e70b438b63bbf7bff48afcafe03ec5e9a98",
    "length_consumers": "ev_cd4b805b4491eaddc082952b61a342922c48791bddeafad0ab5b67f24dc92eb5",
    "dispatchers": "ev_12e48150e0c42987ce36a342b26186508f8e4b6b1fdd33ec841355cf90120e0f",
    "action_execution_dispatch": "ev_87649b48e8fdd92ed1b08c395a528c97493c7bdf8bd0a03c00ec3aca00ddb3f2",
    "condition_fields_and_random_choice": "ev_1949467e9d0208f5b7bf66901a06c64e597151af704c0238baf73e6283f9f51d",
    "comparison_helper": "ev_dcb110723d24c08e6a34e0ff56825eea99c2ea12ff83d3d8956574e1eecf781f",
    "initial_cursor": "ev_c4b0caf5aa49965c685d301a936e91f013041cf07d69b0098ef4ea4212ea9b42",
    "condition_default_scanner": "ev_31a37dba3da2c8a2e229047b8d091ae7da956335aff4316a96e2ca5e67f21cd4",
    "normal_planner_root": "ev_c00456593584c037f874bafc0b2efdd5699b999ddcbdbd02dd4abbe3bd35ea53",
    "byte_shift_helper": "ev_8eeeffedbff49ea3a1d0d4ff6d24a78a75d5de86d7eb6fa90a445e911a1eb213",
    "raw_loader_and_second_condition": "ev_b78496e64faec57a07b63e96585f64701f1b5234cc9b1b641adbdea74c11e27d",
    "native_prefix_dispatch_and_commit": "ev_cfb714e20a9c230b0b082fa5d96809e179df49b2561bd2f2d428b20c1b0b3fbe",
    "native_prefix_second_slot_guard": "ev_dabd82144a87440522a88f7d716139bccacfbe443c5731f771a88727c301d326",
}


def u16(data: bytes, offset: int) -> int:
    return struct.unpack_from("<H", data, offset)[0]


def branch_target(image: bytes, address: int) -> int:
    word = struct.unpack_from("<I", image, address - OVERLAY_BASE)[0]
    if word & 0x0E000000 != 0x0A000000:
        raise ValueError(f"Expected ARM branch at {address:#x}")
    displacement = ((word & 0xFFFFFF) ^ 0x800000) - 0x800000
    return address + 8 + displacement * 4


def dispatch_tables(image: bytes) -> dict:
    """Read the actual compiler branch tables, including shared/default cases."""
    tables = {}
    for kind, start, count in (("condition", 0x02133438, 41), ("action", 0x02135BEC, 23)):
        rows = []
        for opcode in range(count):
            branch_address = start + opcode * 4
            stub = branch_target(image, branch_address)
            word = struct.unpack_from("<I", image, stub - OVERLAY_BASE)[0]
            handler = branch_target(image, stub) if word & 0x0F000000 == 0x0B000000 else None
            rows.append(
                dict(
                    opcode=opcode,
                    dispatch_address=branch_address,
                    case_address=stub,
                    handler_address=handler,
                )
            )
        tables[kind] = rows
    return tables


def condition_fields(raw: bytes) -> dict:
    op, p1, p2, p3 = raw
    result = dict(operands_raw=[p1, p2, p3], semantic_status="operands-retained")
    if op in (0, 0x16, 0x19):
        result.update(
            operation="commit_condition_alias", semantic_status="static-dispatch-confirmed"
        )
    elif op == 1:
        result.update(
            operation="selected_hp_at_most_half",
            target_selector_raw=p1,
            semantic_status="static-handler-confirmed",
        )
    elif op == 5:
        result.update(
            operation="active_enemy_count_at_most",
            count=p1,
            semantic_status="static-handler-confirmed",
        )
    elif op == 7:
        result.update(
            operation="turn_count_test",
            count=p1,
            comparison="at_most" if p2 else "at_least",
            direction_raw=p2,
            semantic_status="static-handler-confirmed" if p2 in (0, 1) else "partial",
        )
    elif op == 8:
        result.update(
            operation="selected_hp_threshold",
            target_selector_raw=p1,
            hp=u16(raw, 2),
            semantic_status="SNES-aligned-static-handler",
        )
    elif op in (9, 0x0A, 0x0B):
        result.update(
            operation={9: "stat_at_least", 0x0A: "stat_mask", 0x0B: "stat_at_most"}[op],
            target_selector_raw=p1,
            stat_byte_offset=p2,
            value=p3,
            semantic_status="SNES-aligned-static-handler",
        )
    elif op == 0x15:
        result.update(
            operation="reaction_mask_test",
            mask=p1,
            inversion_raw=p3,
            semantic_status="static-bitmask-confirmed; reaction-field-role-inferred",
        )
    elif op == 0x1B:
        result.update(
            operation="party_member_count_below",
            count=p1 + 1,
            semantic_status="static-handler-confirmed",
        )
    elif op == 0x20:
        result.update(
            operation="death_reaction_condition",
            semantic_status="SNES-aligned; DS handler retained",
        )
    return result


def action_fields(raw: bytes, announcement_rows=None) -> dict:
    op = raw[0]
    result = dict(operands_raw=list(raw[1:]), semantic_status="operands-retained")
    message = None
    if op == 4:
        result.update(
            operation="choose_one_of_four",
            choice_count=4,
            random_thresholds=[25, 50, 75],
            semantic_status="static-handler-confirmed",
        )
    elif op == 0:
        result.update(
            operation="non_attack_turn",
            target_selector_raw=raw[2],
            flags_raw=raw[3],
            semantic_status="SNES-aligned; movement/timing semantics pending",
        )
    elif op == 1:
        result.update(
            operation="physical_attack",
            variant_raw=raw[1],
            target_selector_raw=raw[2],
            flags_raw=raw[3],
            semantic_status="SNES-aligned-static-dispatch",
        )
    elif op in (2, 0x12, 0x15):
        result.update(
            operation={2: "tech", 0x12: "set_stats_and_tech", 0x15: "adjust_stats_and_tech"}[op],
            tech_id=u16(raw, 1),
            target_selector_raw=raw[3],
            additional_target_selectors_raw=list(raw[4:6]),
            semantic_status="static-handler-confirmed",
        )
        if op == 2:
            message = u16(raw, 6)
        else:
            result["stat_pairs"] = [dict(offset=raw[i], value=raw[i + 1]) for i in range(6, 16, 2)]
            result["stat_mode"] = "set" if op == 0x12 else "signed_magnitude_saturating_adjust"
            message = u16(raw, 16)
    elif op == 0x0A:
        result.update(
            operation="animation_and_announcement",
            animation_raw=raw[1],
            semantic_status="SNES-aligned; announcement-width-confirmed",
        )
        message = u16(raw, 2)
    elif op == 7:
        result.update(
            operation="swap_to_roster_enemy_form",
            enemy_id_byte=raw[1],
            target_mode_raw=raw[2],
            hp_mode_raw=raw[3],
            semantic_status="static-handler-confirmed; target-mode details partial",
        )
    elif op == 0x0B:
        result.update(
            operation="write_stat_byte",
            stat_byte_offset=raw[1],
            value=raw[2],
            merge_or=bool(raw[3]),
            merge_raw=raw[3],
            semantic_status="static-handler-confirmed",
        )
        message = u16(raw, 4)
    elif op == 0x0D:
        result.update(
            operation="battle_flag_action",
            flags_raw=raw[1],
            semantic_status="SNES-aligned; individual DS flag effects pending",
        )
        message = u16(raw, 2)
    elif op in (0x11, 0x14):
        result.update(
            operation="set_stats" if op == 0x11 else "adjust_stats",
            stat_pairs=[dict(offset=raw[i], value=raw[i + 1]) for i in range(1, 9, 2)],
            stat_mode="set" if op == 0x11 else "signed_magnitude_saturating_adjust",
            semantic_status="static-handler-confirmed",
        )
        message = u16(raw, 9)
    elif op == 0x16:
        result.update(
            operation="state_refresh_action",
            selector_raw=raw[1],
            mode_raw=raw[2],
            state_payload_hex=raw[3:12].hex(),
            semantic_status="partial; helper mutations and revive behavior remain unresolved",
        )
        message = u16(raw, 12)
    if message is not None:
        result["announcement_id"] = message
        if announcement_rows is not None and message < len(announcement_rows):
            result["announcement_text_candidate"] = announcement_rows[message]
    return result


def deathcreeper_entry_trace(data: bytes) -> dict:
    """Model the proven normal-entry data flow for this exact shipped program.

    This is not an emulator or a general extension of the ordinary grammar.
    The native interpreter advances to slot 2 even when slot 1 uses its default
    dispatch case. Slot 2's unconditional handler reads only the opcode, so its
    nominal four-byte span can overlap the delimiter and first action.
    """
    if sha256(data) != DEATHCREEPER_SHA256:
        raise ValueError("Native Deathcreeper entry profile requires the exact verified payload")

    def dispatch_index(value):
        return ((value << 1) & 0xFF) >> 1

    second_cursor = 4
    scan_cursor = second_cursor
    scan_reads = []
    while True:
        scan_cursor += 1  # 0x0213532C: advance before delimiter comparison.
        if scan_cursor >= len(data):
            raise ValueError("Native entry delimiter scan exceeds payload")
        scan_reads.append(scan_cursor)
        if data[scan_cursor] == 0xFE:
            break
    return dict(
        profile=DEATHCREEPER_PROFILE,
        source_sha256=DEATHCREEPER_SHA256,
        method="static native control/data flow; no target execution",
        entry_file_offset=0,
        status_override_applied=False,
        status_precondition="normal entry without confusion/berserk script redirection",
        lookahead=dict(
            file_offset=4,
            comparison_value=0xFE,
            enables_second_condition=data[4] != 0xFE,
            flag_state_offset=0x42E,
            flag_value=1,
        ),
        condition_slots=[
            dict(
                slot=0,
                file_offset=0,
                nominal_byte_length=4,
                opcode_read_file_offsets=[0],
                dispatch_index=dispatch_index(data[0]),
                dispatch_result="default_no_handler",
                handler_address=None,
                dispatch_address=0x02141E18,
                default_address=0x0214200C,
            ),
            dict(
                slot=1,
                file_offset=4,
                nominal_byte_length=4,
                opcode_read_file_offsets=[4],
                operand_read_file_offsets=[],
                dispatch_index=dispatch_index(data[4]),
                dispatch_result="unconditional_commit",
                handler_address=0x02135294,
                dispatch_address=0x021420A4,
                case_address=0x02142148,
                shared_file_offsets=[5, 6, 7],
            ),
        ],
        commit=dict(
            cursor_state_offset=0x432,
            starting_file_offset=second_cursor,
            scan_advance_before_read=True,
            scan_read_file_offsets=scan_reads,
            separator_file_offset=scan_cursor,
            action_file_offset=scan_cursor + 1,
            action_state_offset=0x4D4,
            cursor_load_address=0x0213530C,
            scan_increment_address=0x0213532C,
            scan_read_address=0x02135344,
            action_increment_address=0x02135364,
            action_pointer_store_address=0x0213537C,
        ),
        evidence_ids=[
            EVIDENCE[key]
            for key in (
                "normal_planner_root",
                "byte_shift_helper",
                "raw_loader_and_second_condition",
                "native_prefix_dispatch_and_commit",
                "native_prefix_second_slot_guard",
            )
        ],
    )


def decode_ai(
    data: bytes,
    lengths: bytes = EXPECTED_LENGTHS,
    source=None,
    announcements=None,
    native_entry_profile: str | None = None,
) -> dict:
    native_entry = None
    if native_entry_profile is not None:
        if native_entry_profile != DEATHCREEPER_PROFILE:
            raise ValueError("Unknown native AI entry profile")
        native_entry = deathcreeper_entry_trace(data)
    if not data:
        return dict(empty=True, sections=[], tokens=[], size=0)
    cursor = 0
    tokens = []
    sections = []

    def record(kind, length, fields=None):
        nonlocal cursor
        if cursor + length > len(data):
            raise ValueError(f"Truncated {kind} at {cursor:#x}")
        raw = data[cursor : cursor + length]
        row = dict(
            kind=kind, file_offset=cursor, byte_length=length, opcode=raw[0], raw_hex=raw.hex()
        )
        if source:
            row["rom_offset"] = source["rom_offset"] + cursor
        if fields:
            row.update(fields(raw))
        tokens.append(row)
        cursor += length
        return row

    while cursor < len(data):
        if len(sections) >= 2:
            raise ValueError("Unexpected bytes after two AI sections")
        section = dict(
            index=len(sections),
            start=cursor,
            role_candidate="turn" if not sections else "reaction",
            blocks=[],
        )
        while cursor < len(data) and data[cursor] != 0xFF:
            block = dict(file_offset=cursor, conditions=[], actions=[])
            if cursor == 0 and native_entry is not None:
                # Store each source byte once. The native second slot is based
                # at 4 but only its opcode is read; bytes 5..7 also belong to
                # the delimiter and action and must not be padded or copied.
                block["conditions"].append(
                    record(
                        "condition_default",
                        4,
                        lambda raw: dict(
                            operation="native_default_no_condition_handler",
                            dispatch_index=0x7E,
                            native_opcode_read_file_offsets=[0],
                            native_operand_read_file_offsets=[],
                            nominal_slot_byte_length=4,
                            handler_address=None,
                            semantic_status="static-native-entry-confirmed",
                        ),
                    )
                )
                block["conditions"].append(
                    record(
                        "condition",
                        1,
                        lambda raw: dict(
                            operation="commit_condition_alias",
                            dispatch_index=0,
                            native_opcode_read_file_offsets=[4],
                            native_operand_read_file_offsets=[],
                            nominal_slot_byte_length=4,
                            shared_file_offsets=[5, 6, 7],
                            semantic_status="static-native-entry-confirmed",
                        ),
                    )
                )
                block["native_entry_profile"] = DEATHCREEPER_PROFILE
            while cursor < len(data) and data[cursor] != 0xFE:
                if len(block["conditions"]) >= 2:
                    raise ValueError(
                        "DS condition dispatcher handles at most two records per block"
                    )
                if data[cursor] > 0x28:
                    raise ValueError(
                        f"Unsupported condition opcode {data[cursor]:#x} at {cursor:#x}"
                    )
                block["conditions"].append(record("condition", 4, condition_fields))
            if not block["conditions"] or cursor >= len(data):
                raise ValueError("Missing conditions or condition separator")
            record("conditions_end", 1)
            while cursor < len(data) and data[cursor] != 0xFE:
                opcode = data[cursor]
                if opcode == 4:
                    length = 1
                elif opcode >= len(lengths) or lengths[opcode] in (0, 255):
                    raise ValueError(f"Unsupported action opcode {opcode:#x} at {cursor:#x}")
                else:
                    length = lengths[opcode]
                block["actions"].append(
                    record("action", length, lambda raw: action_fields(raw, announcements))
                )
            if not block["actions"] or cursor >= len(data):
                raise ValueError("Missing actions or action separator")
            record("actions_end", 1)
            for i, action in enumerate(block["actions"]):
                if action["opcode"] == 4:
                    choices = block["actions"][i + 1 : i + 5]
                    if len(choices) != 4 or any(choice["opcode"] == 4 for choice in choices):
                        raise ValueError("Random chooser lacks four complete direct choices")
                    action["choice_file_offsets"] = [r["file_offset"] for r in choices]
            block["end"] = cursor
            section["blocks"].append(block)
        if cursor >= len(data):
            raise ValueError("Missing AI section terminator")
        record("section_end", 1)
        section["end"] = cursor
        sections.append(section)
    if len(sections) != 2:
        raise ValueError("Expected two AI sections")
    result = dict(
        empty=False, size=len(data), sections=sections, tokens=tokens, parse_status="structural"
    )
    if native_entry is not None:
        result["native_entry"] = native_entry
        result["layout_note"] = (
            "Native slot0 dispatch defaults without a condition handler; slot1 reads opcode00 at offset4 and commits by scanning FE at5. Actions start at6; no leading byte is removed."
        )
    return result


def extract_ai(
    out_dir: Path = ROOT / "build/generated/nds", evidence_dir: Path = ROOT / "build/re/nds"
) -> dict:
    manifest = json.loads((out_dir / "manifest.json").read_text(encoding="utf-8"))
    if manifest["source"]["sha256"] != ROM_SHA256:
        raise ValueError("Unexpected source manifest")
    image = (evidence_dir / "overlay_03-decoded.bin").read_bytes()
    if sha256(image) != OVERLAY_SHA256:
        raise ValueError("Unexpected battle overlay identity")
    lengths = image[LENGTH_TABLE_OFFSET : LENGTH_TABLE_OFFSET + 23]
    if lengths != EXPECTED_LENGTHS:
        raise ValueError("Unexpected action length table")
    filesystem = json.loads((out_dir / "filesystem.json").read_text(encoding="utf-8"))
    names = json.loads((out_dir / "messages/monster.json").read_text(encoding="utf-8"))["rows"]
    announcements = json.loads((out_dir / "messages/mon_tec.json").read_text(encoding="utf-8"))[
        "rows"
    ]
    tables = dispatch_tables(image)
    condition_handlers = {r["opcode"]: r["handler_address"] for r in tables["condition"]}
    action_handlers = {r["opcode"]: r["handler_address"] for r in tables["action"]}
    action_handlers[4] = 0x02139F1C  # Preparation dispatcher, rather than execution dispatcher.
    all_rows = []
    counts_c, counts_a = Counter(), Counter()
    for source in filesystem:
        match = re.fullmatch(r"PS_BIN/MonActTable/MonAct_(\d+)\.bin", source["path"])
        if not match:
            continue
        enemy_id = int(match[1])
        raw = out_dir.joinpath("nitrofs", *source["path"].split("/")).read_bytes()
        if sha256(raw) != source["sha256"]:
            raise ValueError("AI payload identity mismatch")
        if enemy_id == 264:
            try:
                decode_ai(raw, lengths, source, announcements)
            except ValueError as error:
                row = decode_ai(
                    raw, lengths, source, announcements, native_entry_profile=DEATHCREEPER_PROFILE
                )
                row["ordinary_grammar_failure"] = str(error)
            else:
                raise ValueError("Deathcreeper source no longer has its known strict-parse anomaly")
        else:
            row = decode_ai(raw, lengths, source, announcements)
        row.update(enemy_id=enemy_id, name=names[enemy_id]["text"], source=source)
        for token in row["tokens"]:
            if token["kind"] == "condition":
                token["handler_address"] = condition_handlers[token["opcode"]]
                counts_c[token["opcode"]] += 1
            elif token["kind"] == "action":
                token["handler_address"] = action_handlers[token["opcode"]]
                counts_a[token["opcode"]] += 1
        all_rows.append(row)
    all_rows.sort(key=lambda row: row["enemy_id"])
    added = [row for row in all_rows if row["enemy_id"] in ADDED_IDS]
    if len(all_rows) != 333 or len(added) != 40:
        raise ValueError("Incomplete AI catalog")
    result = dict(
        schema_version=2,
        source_rom_sha256=ROM_SHA256,
        static_only=True,
        grammar=dict(
            condition_bytes=4,
            max_conditions_per_block=2,
            condition_action_separator=254,
            section_terminator=255,
            sections=2,
            action_length_source=dict(
                artifact="overlay_03-decoded.bin",
                sha256=OVERLAY_SHA256,
                file_offset=LENGTH_TABLE_OFFSET,
                address=OVERLAY_BASE + LENGTH_TABLE_OFFSET,
                raw_hex=lengths.hex(),
            ),
            special_action_04_bytes=1,
            native_entry_profiles=[
                dict(
                    profile=DEATHCREEPER_PROFILE,
                    enemy_id=264,
                    source_sha256=DEATHCREEPER_SHA256,
                    exception="two native condition slots at0/4; slot1 reads only its opcode; FE at5, actions at6",
                )
            ],
        ),
        dispatch_tables=tables,
        evidence=EVIDENCE,
        coverage=dict(
            numeric_slots=len(all_rows),
            nonempty=sum(not r["empty"] for r in all_rows),
            empty_ids=[r["enemy_id"] for r in all_rows if r["empty"]],
            structural_scripts=sum(r.get("parse_status") == "structural" for r in all_rows),
            ordinary_structural_scripts=sum(
                r.get("parse_status") == "structural" and "native_entry" not in r for r in all_rows
            ),
            native_entry_profile_ids=[r["enemy_id"] for r in all_rows if "native_entry" in r],
            native_default_condition_slots=sum(
                t["kind"] == "condition_default" for r in all_rows for t in r["tokens"]
            ),
            candidate_script_ids=[
                r["enemy_id"] for r in all_rows if r.get("parse_status") == "candidate"
            ],
            added_structural_scripts=sum(r.get("parse_status") == "structural" for r in added),
            added_scripts=len(added),
            condition_opcodes=dict(sorted(counts_c.items())),
            action_opcodes=dict(sorted(counts_a.items())),
        ),
        limitations=[
            "Static syntax and selected operands are decoded; this is not a DS AI runtime.",
            "Target selector interpretation, many condition meanings and state-refresh helper effects remain partial.",
            "Section roles follow the corresponding turn/reaction interpreter shape and remain labeled candidates.",
            "Announcement text references use matching mon_tec rows; resource binding is not independently traced here.",
            "Deathcreeper264 uses an exact-payload native entry profile. Its first dispatch defaults, its second commits, and its two nominal condition slots share delimiter/action bytes.",
            "Stat offsets address the DS 128-byte battle block, not the 24-byte base-stat record.",
        ],
        entries=added,
        all_slots=all_rows,
    )
    write_json(out_dir / "ai-decoding.json", result)
    lines = [
        "Static DS AI listing. Raw bytes and unknowns are retained in ai-decoding.json.",
        "Sections are labeled turn/reaction candidates; this listing is not a runtime replay.",
        "",
    ]
    for row in added:
        lines.append(f"Enemy {row['enemy_id']}: {row['name']} ({row['parse_status']})")
        if row.get("layout_note"):
            lines.append("  NATIVE ENTRY: " + row["layout_note"])
        for section in row["sections"]:
            lines.append(
                f"  Section {section['index']} ({section['role_candidate']}) @0x{section['start']:x}"
            )
            for block in section["blocks"]:
                condition = "; ".join(
                    f"{c.get('operation', 'condition_' + format(c['opcode'], '02x'))} [{c['raw_hex']}]"
                    for c in block["conditions"]
                )
                lines.append(f"    @0x{block['file_offset']:x}: {condition}")
                for action in block["actions"]:
                    text = f"      @0x{action['file_offset']:x} {action.get('operation', 'action_' + format(action['opcode'], '02x'))}"
                    if "tech_id" in action:
                        text += f" tech={action['tech_id']}"
                    if "announcement_id" in action:
                        text += f" message={action['announcement_id']}"
                    if action.get("announcement_text_candidate", {}).get("text"):
                        text += " " + action["announcement_text_candidate"]["text"].replace(
                            "\n", " / "
                        )
                    lines.append(text + " [" + action["raw_hex"] + "]")
        lines.append("")
    (evidence_dir / "ai-listing.txt").write_text("\n".join(lines) + "\n", encoding="utf-8")
    write_json(
        evidence_dir / "ai-findings.json",
        dict(
            source_sha256=ROM_SHA256,
            overlay_sha256=OVERLAY_SHA256,
            evidence=EVIDENCE,
            coverage=result["coverage"],
            findings=[
                "333 numbered files:329 structural programs, including328 ordinary layouts and the verified native Deathcreeper entry, plus four empty statue slots.",
                "All40 added programs have structural coverage. Deathcreeper264 uses two native condition slots at0/4; its first dispatch defaults, the second commits, FE is read at5 and actions start at6.",
                "The shipped action-length table widens tech/message fields and multiple stat actions compared with SNES.",
                "Op04 uses25/50/75 thresholds to choose one of four following complete actions.",
                "Op11/12 setfour/fivestat-byte pairs; op14/15 adjustfour/fivepairs with signed-magnitude clamping.",
                "Op07 swaps to a roster enemy form and calls the Bestiary discovery setter for the newly active identity.",
                "Deathcreeper's source prefix is preserved. Its second unconditional slot reads only opcode00 at4; its nominal remaining slot bytes overlap FE5 and actionbytes6/7, which are stored once. The native profile requires the exact shipped payload hash.",
                "The normal-entry trace is static. Status override helper0x021435B4 can redirect to confusion/berserk scripts.",
            ],
            supplemental_generated_pseudocode=["ai-ghidra.txt", "ai-start-ghidra.txt"],
            limitations=result["limitations"],
        ),
    )
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=ROOT / "build/generated/nds")
    parser.add_argument("--evidence-dir", type=Path, default=ROOT / "build/re/nds")
    args = parser.parse_args()
    result = extract_ai(args.out, args.evidence_dir)
    print(json.dumps(result["coverage"], indent=2))


if __name__ == "__main__":
    main()
