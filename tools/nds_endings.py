"""Extract the DS Ending Log, including Dream's Epilogue and completion flags."""

from __future__ import annotations

import json
from pathlib import Path

from extract_nds_assets import ROOT, sha256, write_json
from nds_discovery import ENDING_STATE_OFFSET, ENDING_PAYLOAD_OFFSET, flag_location, read_flag
from nds_program import ARM9_DECODED_SHA256

ENDING_COUNT = 13
ENDING_OVERLAY_SHA256 = "c9d282f2f0731883437ce536bab46d022e55abc300eaaec2bb6036f071d312c2"
EXTRAS_SHA256 = "36a1669b3935acdad9fa81233e1c9acb84c5e721fad08bfe592b63f57b3cebad"


def ending_flag_location(index: int, serialized: bool = False) -> dict:
    if not 0 <= index < ENDING_COUNT:
        raise ValueError("Ending index outside the thirteen-entry DS log")
    return flag_location(index, ENDING_PAYLOAD_OFFSET if serialized else ENDING_STATE_OFFSET, 2)


def ending_discovered(data: bytes, index: int, serialized: bool = False) -> bool:
    return read_flag(data, ending_flag_location(index, serialized))


def extract_endings(
    out: Path = ROOT / "build/generated/nds", evidence_dir: Path = ROOT / "build/re/nds"
) -> dict:
    arm9 = (evidence_dir / "arm9-decoded.bin").read_bytes()
    ending = (evidence_dir / "overlay_06-decoded.bin").read_bytes()
    extras = (evidence_dir / "overlay_09-decoded.bin").read_bytes()
    if (sha256(arm9), sha256(ending), sha256(extras)) != (
        ARM9_DECODED_SHA256,
        ENDING_OVERLAY_SHA256,
        EXTRAS_SHA256,
    ):
        raise ValueError("Unexpected Ending Log program identity")
    table = json.loads((out / "messages/ex_ending.json").read_text(encoding="utf-8"))
    ui = json.loads((out / "messages/extra.json").read_text(encoding="utf-8"))
    if table["count"] != ENDING_COUNT * 3:
        raise ValueError("Unexpected Ending Log text layout")
    inventory = json.loads((out / "filesystem.json").read_text(encoding="utf-8"))
    assets = [r for r in inventory if r["path"].startswith("menu/Extra/ending/")]
    rows = []
    for index in range(ENDING_COUNT):
        rows.append(
            dict(
                index=index,
                number=index + 1,
                title=table["rows"][26 + index],
                timing=table["rows"][index],
                notes=table["rows"][13 + index],
                ds_added=index == 12,
                completion=dict(
                    state=ending_flag_location(index),
                    serialized_payload=ending_flag_location(index, True),
                    registration_ending_number=index + 1,
                ),
            )
        )
    result = dict(
        schema_version=1,
        count=ENDING_COUNT,
        source_text=table["source"],
        ui=dict(
            menu_label=ui["rows"][15],
            help=ui["rows"][57],
            timing_label=ui["rows"][21],
            notes_label=ui["rows"][22],
            undiscovered_label=ui["rows"][17],
            behavior="Undiscovered rows/details use ???. Discovered entries show title and Timing/Notes text.",
            title_row_formula="26 + ending_index",
            timing_row_formula="ending_index",
            notes_row_formula="13 + ending_index",
        ),
        flag_layout=dict(
            state_offset=ENDING_STATE_OFFSET,
            serialized_payload_offset=ENDING_PAYLOAD_OFFSET,
            bytes=2,
            storage_bits=16,
            catalog_entries=13,
            byte_index="ending_index >> 3",
            mask="1 << (ending_index & 7)",
            getter=0x0202DFC0,
            setter=0x0202DF6C,
            registration_method=0x02122AC4,
            registration_call=0x02122B3C,
            registration="Ending presentation method subtracts1 from the supplied one-based ending number, then marks that bit.",
            persistence="Included in the125-byte collection copy from state+0x2486 to serialized payload+0x20AC.",
            reset="Fresh collection reset clears completion bits; observed story-reset mode2 preserves them.",
            movie_flags_are_separate=True,
        ),
        source_programs=dict(
            arm9=ARM9_DECODED_SHA256,
            ending_overlay=ENDING_OVERLAY_SHA256,
            extras_overlay=EXTRAS_SHA256,
        ),
        evidence=dict(
            bundle="decoding-rea-evidence.json",
            flags="ev_80b0cd234c426c17379f2dc02ea7dcdd7f881ba1c6b2b5f1b213daa5cd863185",
            registration="ev_ddab80357f4a97e0ecf842c50cead1e2ba12483460646c86c945e3350cdd19f3",
            tracker="ev_2d7cd2429834e33d71a5ecf6e56474e0f8f7865317b988e56d7b1318f8ca2880",
        ),
        entries=rows,
        raw_menu_art=assets,
        limitations=[
            "Timing/Notes are the ROM's guide text, not a reconstructed gameplay predicate for every ending.",
            "Save payload offsets are relative to the serialized slot payload, not a physical save-file/chip offset.",
            "Menu-art payloads are preserved; filename indices alone do not prove UI image binding.",
            "No ending was executed and no GBA menu/runtime was changed.",
        ],
    )
    write_json(out / "ending-tracker.json", result)
    return result


if __name__ == "__main__":
    print(json.dumps(dict(endings=extract_endings()["count"])))
