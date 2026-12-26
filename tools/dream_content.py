"""Source-bound Dream Devourer programs, access writes and ending handoff."""

import json
import re
from pathlib import Path
import struct
from extract_nds_assets import ROOT, sha256, write_json
from extras_viewer_assets import clean
from nds_events import FIXED_LENGTHS
from battle_text import letter_case, spoken
from battle_script_census import END_HANDLERS, handler, op_length, u16
import dream_enemies
import sanctum_quests
import vortex_rooms
from extract_battle_assets import decode as decode_battle
from roms import snes_rom

OVERLAY0_SHA = "f28b63604ddbc61bd1c781b169d08119a5c9ddc6dec70c1ba52dafdb87166f0a"
ARM9_SHA = "4c5b89f97ef65ff14f0da9b3b27412857f875e8b2f9bd4b29233ce2379dddfb5"


def sequence_headers(rom, sequences, tech_ids):
    """Locate the DS headers whose full pointer lists match after rebasing."""
    bank = 0x0D0000
    control = 0x5526
    header_table = 0x61F0
    sequence_base = 0x6E0C
    results = []
    for tech in tech_ids:
        selector = rom[bank + control + tech * 7]
        (header,) = struct.unpack_from("<H", rom, bank + header_table + selector * 2)
        masks = rom[bank + header : bank + header + 4]
        pointer_count = sum(byte.bit_count() for byte in masks)
        pointer_format = f"<{pointer_count}H"
        pointers = struct.unpack_from(pointer_format, rom, bank + header + 4)
        relocated = tuple(address - sequence_base for address in pointers)
        if any(pointer < 0 or pointer >= len(sequences) for pointer in relocated):
            raise ValueError(f"DS sequence pointer outside asset for tech {tech}")
        offset = header - sequence_base
        expected = masks + struct.pack(pointer_format, *relocated)
        if offset < 0 or sequences[offset : offset + len(expected)] != expected:
            raise ValueError(f"DS sequence header differs for tech {tech}")
        results.append(
            dict(
                tech_id=tech,
                snes_selector=selector,
                snes_header=bank + header,
                ds_header_offset=offset,
                masks_hex=masks.hex(),
                ds_tracks=relocated,
            )
        )
    return results


def verify_sequence_tracks(rom, sequences, subroutines, headers):
    """Verify the complete tracks and each called CE subroutine before reuse."""
    track_base = 0x0D6E0C
    subroutine_bank = 0x0E0000
    subroutine_file_bank = 0x10000
    verified = {}

    def verify(start, data, origin):
        if start in verified:
            return verified[start]
        cursor = start
        calls = set()
        for _ in range(1024):
            op = rom[cursor]
            terminal = op == 0x1F or handler(rom, op) in END_HANDLERS
            length = 1 if terminal else op_length(rom, cursor)
            offset = cursor - origin
            if (
                length < 1
                or offset < 0
                or rom[cursor : cursor + length] != data[offset : offset + length]
            ):
                raise ValueError(f"DS battle track differs at SNES ROM offset {cursor:06X}")
            if op == 0x1E:
                selector = rom[cursor + 1]
                source_pointer = subroutine_file_bank + selector * 2
                destination = u16(rom, subroutine_bank + selector * 2)
                if u16(subroutines, source_pointer) != destination:
                    raise ValueError(f"DS battle subroutine pointer differs for {selector:02X}")
                calls.add(subroutine_bank + destination)
            cursor += length
            if terminal:
                record = dict(snes_offset=start, bytes=cursor - start, calls=sorted(calls))
                verified[start] = record
                for subroutine in calls:
                    verify(subroutine, subroutines, subroutine_bank - subroutine_file_bank)
                return record
        raise ValueError(f"Unterminated battle track at {start:06X}")

    for header in headers:
        for offset in header["ds_tracks"]:
            verify(track_base + offset, sequences, track_base)
    return list(verified.values())


def attack_records(tech_ids):
    """DS getters021103E8/021103FC and consumer021280C0.

    Control+6 and+12 are arrays of three 16-bit effect/extra IDs.
    The host currently consumes the first effect, as all Dream attacks have
    FFFF secondary/tertiary effects. Reject widening or multiple effects here
    rather than truncating them to the original battle ABI.
    """
    base = ROOT / "build/re/nds"
    overlay = (base / "overlay_00-decoded.bin").read_bytes()
    arm9 = (base / "arm9-decoded.bin").read_bytes()
    if sha256(overlay) != OVERLAY0_SHA or sha256(arm9) != ARM9_SHA:
        raise ValueError("Changed DS combat program identity")
    records = []
    for tech in tech_ids:
        control = overlay[0x19EB0 + tech * 20 : 0x19EB0 + (tech + 1) * 20]
        effect = int.from_bytes(control[6:8], "little")
        extra = int.from_bytes(control[12:14], "little")
        if effect > 265 or extra > 53 or control[8:12] != b"\xff" * 4 or any(control[14:18]):
            raise ValueError("Dream attack exceeds single-effect native host")
        header = overlay[0x19238 + effect * 12 : 0x19238 + (effect + 1) * 12]
        target = overlay[0x19024 + tech * 2 : 0x19024 + (tech + 1) * 2]
        routine = arm9[0x60324 + extra * 3 : 0x60324 + (extra + 1) * 3]
        records.append(
            dict(
                tech_id=tech,
                control_hex=control.hex(),
                effect_id=effect,
                effect_header_hex=header.hex(),
                target_hex=target.hex(),
                extra_id=extra,
                extra_routine_hex=routine.hex(),
            )
        )
    return records


def announcement(text):
    """An announcement without the element icon that ends some of them."""
    return spoken(letter_case(clean(re.sub(r"\s*<[^>]+>$", "", text))))


def extract(out=ROOT / "build/generated/dream_battle_assets.c"):
    root = ROOT / "build/generated/nds"
    inventory = {r["path"]: r for r in json.loads((root / "filesystem.json").read_text())}

    def source(path):
        data = (root / "nitrofs" / path).read_bytes()
        if sha256(data) != inventory[path]["sha256"]:
            raise ValueError("Source identity mismatch: " + path)
        return data

    ai = source("PS_BIN/MonActTable/MonAct_296.bin")
    decoded = next(
        r
        for r in json.loads((root / "ai-decoding.json").read_text())["entries"]
        if r["enemy_id"] == 296
    )
    assert len(ai) == 509 and [len(s["blocks"]) for s in decoded["sections"]] == [3, 4]
    enemy = json.loads((root / "enemies.json").read_text())["entries"][296]
    rewards = bytes.fromhex(enemy["source"]["rewards_hex"])
    arm9 = (ROOT / "build/re/nds/arm9-decoded.bin").read_bytes()
    reward_at = enemy["source"]["rewards_offset"]
    if (
        sha256(arm9) != ARM9_SHA
        or rewards != bytes(10)
        or arm9[reward_at : reward_at + 10] != rewards
    ):
        raise ValueError("Changed Dream Devourer zero-reward contract")
    tech_ids = sorted(
        {
            a["tech_id"]
            for s in decoded["sections"]
            for b in s["blocks"]
            for a in b["actions"]
            if "tech_id" in a
        }
    )
    attacks = attack_records(tech_ids)
    sequence_path = "PS_BIN/BattleAnimeDate/MonSeqDat.bin"
    sequence_source = source(sequence_path)
    original = snes_rom().read_bytes()
    animation_headers = sequence_headers(original, sequence_source, tech_ids)
    subroutine_path = "PS_BIN/YANBIN6.BIN"
    animation_tracks = verify_sequence_tracks(
        original, sequence_source, source(subroutine_path), animation_headers
    )
    # Overlay03:02142B60 sets animation kind 2 and selector 7A
    # for an enemy knockout, then calls the animation dispatcher.
    battle_overlay = (ROOT / "build/re/nds/overlay_03-decoded.bin").read_bytes()
    knockout_start = 0x02142FE4 - 0x021216E0
    knockout_selector = bytes.fromhex(
        "7a30a0e30b21c0e51430cde5b421dde1000091e50c21c0e5000091e5060c80e2be35c0e1"
    )
    if (
        battle_overlay[knockout_start : knockout_start + len(knockout_selector)]
        != knockout_selector
    ):
        raise ValueError("Changed DS knockout selector")
    knockout_headers = sequence_headers(original, sequence_source, [0x7A])
    knockout_tracks = verify_sequence_tracks(
        original, sequence_source, source(subroutine_path), knockout_headers
    )
    ai_decoding = json.loads((root / "ai-decoding.json").read_text())
    for config in (sanctum_quests.quests(), vortex_rooms.rooms()):
        sanctum_quests.tune_bosses(ai_decoding["entries"], config)
    enemy_lines, added_tech_ids, tech_names, ids, texts, enemy_report = dream_enemies.build(
        original,
        arm9,
        (ROOT / "build/re/nds/overlay_00-decoded.bin").read_bytes(),
        battle_overlay,
        source,
        ai_decoding,
        json.loads((root / "ds-enemies.json").read_text())["entries"],
        json.loads((root / "items.json").read_text())["entries"],
        decode_battle(original)["names"]["item"],
    )
    if not enemy_lines or not set(tech_ids) <= set(added_tech_ids):
        raise ValueError("Added enemy records are incomplete")
    lines = [
        "/* Generated from the supplied DS ROM; no substituted original enemy tech data. */",
        '#include "dream_battle.h"',
        "const uint8_t ct_dream_opcode_lengths[256]={"
        + ",".join(str(FIXED_LENGTHS.get(i, 0)) for i in range(256))
        + "};",
        *enemy_lines,
        'const char *const ct_dream_messages[]={"",'
        + ",".join(json.dumps(announcement(texts[i])).replace("?", r"\?") for i in ids)
        + "};",
        f"const unsigned ct_dream_message_count={len(ids) + 1};",
    ]
    lines += ["const CtDreamAttack ct_dream_attacks[]={"]
    for r in attack_records(added_tech_ids):
        c = bytes.fromhex(r["control_hex"])
        h = bytes.fromhex(r["effect_header_hex"])
        x = bytes.fromhex(r["extra_routine_hex"])
        t = bytes.fromhex(r["target_hex"])
        lines.append(
            "  {"
            + str(tech_names[r["tech_id"]])
            + ",{"
            + ",".join(map(str, h))
            + "},"
            + ",".join(map(str, [c[1], c[2], c[3], r["extra_id"], *x]))
            + ",{"
            + ",".join(map(str, t))
            + "}},"
        )
    lines += ["};", f"const unsigned ct_dream_attack_count={len(added_tech_ids)};"]
    out = Path(out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text("\n".join(lines) + "\n")
    checks = [
        (645, 0x35B, "450022"),
        (646, 0x333, "450222"),
        (647, 0x328, "450122"),
        (283, 0x1429, "3a020a"),
        (591, 0x27F, "3a030a"),
        (591, 0x2DE, "3a040a"),
        (594, 0x7A, "3acd42"),
    ]
    writes = []
    for script, pc, expected in checks:
        path = f"PS_BIN/Atel/Atel_{script:04d}.dat"
        data = source(path)
        if data[pc : pc + 3].hex() != expected:
            raise ValueError("Changed native Dream progress write")
        writes.append(dict(script=script, file_pc=pc, raw_hex=expected, source=inventory[path]))
    result = dict(
        ai_source=inventory["PS_BIN/MonActTable/MonAct_296.bin"],
        source_writes=writes,
        condition_correction="DS021391F0 commits1B when present member count<operand+1; old generic JSON label was inverted.",
        source_tech_ids=tech_ids,
        attacks=attacks,
        added_enemies=enemy_report,
        animation_source=inventory[sequence_path],
        animation_header_matches=animation_headers,
        animation_track_matches=animation_tracks,
        animation_subroutine_source=inventory[subroutine_path],
        knockout=dict(
            dispatch="02142B60",
            selector_write="02142FE4",
            overlay_sha256=sha256(battle_overlay),
            header=knockout_headers[0],
            track_matches=knockout_tracks,
        ),
        attack_evidence=dict(
            overlay0_sha256=OVERLAY0_SHA,
            arm9_sha256=ARM9_SHA,
            control_getter="021103E8",
            effect_getter="021103FC",
            consumer="021280C0",
            control_offset=0x19EB0,
            control_stride=20,
            effect_offset=0x19238,
            target_offset=0x19024,
            extra_offset=0x60324,
        ),
        announcement_ids=ids,
        access="completed file; all three Vortex clears; Gaspar warning; End of Time bucket",
        ending_handoff=dict(script=594, file_pc=0x7A, service_index=0x42, value=0xCD),
        limitations=["The animation comparison covers the command bytecode and its subroutines."],
    )
    write_json(root / "dream-content.json", result)
    return result


if __name__ == "__main__":
    print(json.dumps(extract()))
