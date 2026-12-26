"""Reproduce static DS event, AI, collection-flag and scene decoding."""

from __future__ import annotations

import argparse
import json
from pathlib import Path

from extract_nds_assets import ROOT, NdsRom, write_json
from nds_ai import extract_ai
from nds_discovery import extract_discovery
from nds_events import extract_events
from nds_endings import extract_endings
from nds_items import bind_items
from nds_scenes import decode_scenes
from nds_extras import extract_extras
from roms import nds_rom


def decode_content(out: Path, evidence_dir: Path, rom=None, decoded=None) -> dict:
    if rom is None:
        rom = NdsRom(nds_rom())
    if decoded is None:
        decoded = {
            name: (evidence_dir / name.replace(".bin", "-decoded.bin")).read_bytes()
            for name in ("arm9.bin", "overlay_04.bin")
        }
    scenes = decode_scenes(rom, decoded, out)
    ai = extract_ai(out, evidence_dir)
    discovery = extract_discovery(out, evidence_dir)
    items = bind_items(out, evidence_dir)
    endings = extract_endings(out, evidence_dir)
    extract_extras(out)
    events = extract_events(out, evidence_dir)
    flags_by_enemy = {r["enemy_id"]: r for r in discovery["enemies"]}
    bestiary = json.loads((out / "bestiary.json").read_text(encoding="utf-8"))
    for entry in bestiary["entries"]:
        mapping = flags_by_enemy[entry["enemy_id"]]
        entry["discovery"] = dict(
            state=mapping["state"], serialized_payload=mapping["serialized_payload"]
        )
        entry["registration_aliases"] = mapping["setter"]["discovered_enemy_ids"]
    bestiary["limitation"] = (
        "Primary enemy bindings and discovery bit locations are decoded. Opaque UI words and alternate-form selection behavior remain separate."
    )
    write_json(out / "bestiary.json", bestiary)
    enemies = json.loads((out / "enemies.json").read_text(encoding="utf-8"))
    for entry in enemies["entries"]:
        mapping = flags_by_enemy[entry["enemy_id"]]
        entry["discovery"] = dict(
            state=mapping["state"], serialized_payload=mapping["serialized_payload"]
        )
        entry["registration_aliases"] = mapping["setter"]["discovered_enemy_ids"]
    write_json(out / "enemies.json", enemies)
    # Join by actual scene-header script IDs, retaining clones/aliases.
    event_data = json.loads((out / "event-decoding.json").read_text(encoding="utf-8"))
    script_scenes = {}
    for scene in scenes["scenes"]:
        script_scenes.setdefault(scene["script_id"], []).append(scene["scene_id"])
    summary_rows = []
    important = {
        0x10,
        0x11,
        0x12,
        0x13,
        0x14,
        0x15,
        0x16,
        0x48,
        0x49,
        0x4A,
        0x4B,
        0x4C,
        0x4D,
        0x4F,
        0x50,
        0x83,
        0xB8,
        0xBB,
        0xC0,
        0xC1,
        0xC2,
        0xC3,
        0xC4,
        0xCA,
        0xCB,
        0xCC,
        0xCD,
        0xCE,
        0xD8,
        0xDC,
        0xDD,
        0xDE,
        0xDF,
        0xE0,
        0xE1,
        0xFF,
    }
    for script in event_data["scripts"]:
        summary_rows.append(
            dict(
                script_id=script["script_id"],
                source=script["source"],
                scene_ids=script_scenes.get(script["script_id"], []),
                selected_operations=[r for r in script["instructions"] if r["opcode"] in important],
                unresolved=script["unresolved"],
            )
        )
    write_json(
        out / "dungeon-events.json",
        dict(
            scripts=summary_rows,
            limitation="Selected static operations and scene bindings; branch execution and quest unlock logic are not simulated.",
        ),
    )
    summary = dict(
        source_rom_sha256=rom.sha256,
        static_only=True,
        scenes=scenes["scene_count"],
        expanded_maps=len(scenes["maps"]),
        expanded_scenes=scenes["expanded_scene_count"],
        expanded_exits=sum(len(s["exits"]) for s in scenes["scenes"][512:]),
        events=events,
        ai=ai["coverage"],
        discovery=dict(
            item_rows=len(discovery["items"]),
            enemy_rows=len(discovery["enemies"]),
            layout=discovery["layout"],
        ),
        mapped_item_guide_slots=len(items["entries"]),
        ending_log_entries=endings["count"],
        added_ending=endings["entries"][12]["title"]["text"],
        limitations=[
            "Static decoding does not establish DS runtime behavior or GBA integration.",
            "Special-service handoffs retain native exit/cursor facts separately from physical instruction extents.",
            "Discovery offsets are relative to state/serialized payload; physical save framing is unverified.",
        ],
    )
    write_json(out / "decoding-summary.json", summary)
    return summary


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=nds_rom())
    parser.add_argument("--out", type=Path, default=ROOT / "build/generated/nds")
    parser.add_argument("--evidence-dir", type=Path, default=ROOT / "build/re/nds")
    args = parser.parse_args()
    result = decode_content(args.out, args.evidence_dir, rom=NdsRom(args.rom))
    print(
        json.dumps(
            {k: v for k, v in result.items() if k not in ("events", "ai", "discovery")}, indent=2
        )
    )


if __name__ == "__main__":
    main()
