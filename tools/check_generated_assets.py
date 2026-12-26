"""Reject stale or interrupted scene/event generation before ARM compilation.

Compares source catalog, generated C records, API header and provenance
manifests. This is a consistency gate, not a gameplay coverage claim.
"""

import argparse
import hashlib
import json
from pathlib import Path
import re

from extract_assets import ROOT, ROM_SHA256
from opening_content import EVENT_SCENES, SCENE_ORDER, WORLD_ERAS
from event_memory import CONTRACT, generate_c
import event_services


def record_ids(path, declaration):
    active, result = False, []
    with Path(path).open(encoding="utf-8") as stream:
        for line in stream:
            if not active:
                if line.startswith(declaration):
                    active = True
                continue
            if line.strip() == "};":
                return result
            match = re.match(r"\s*\{(\d+),", line)
            if match:
                result.append(int(match[1]))
    raise ValueError(f"Missing or incomplete generated array: {declaration}")


def check(directory):
    directory = Path(directory)
    opening = json.loads((directory / "opening-assets-manifest.json").read_text())
    events = json.loads((directory / "events-manifest.json").read_text())
    for name, manifest in (("maps", opening), ("events", events)):
        if manifest["rom_sha256"] != ROM_SHA256:
            raise ValueError(name + ": generated assets belong to a different ROM")
    if [row["id"] for row in opening["scenes"]] != list(SCENE_ORDER):
        raise ValueError("Map manifest is stale: run extract_opening_assets.py to completion")
    if [row["scene"] for row in events["scenes"]] != list(EVENT_SCENES):
        raise ValueError("Event manifest is stale: run extract_events.py to completion")
    if (
        events.get("memory_contract") != CONTRACT
        or generate_c() not in (directory / "events.c").read_text()
        or event_services.generate_c() not in (directory / "events.c").read_text()
    ):
        raise ValueError("Event memory address contract is stale: run extract_events.py")
    usable = {r["index"] for r in events.get("packet_catalog", []) if r["status"] == "usable"}
    if not usable or usable != {s["script"] for s in events["scenes"]}:
        raise ValueError("Event packet census and included scripts disagree")
    included_sprites = {r["id"] for r in opening["sprites"]}
    script_sprites = {s for r in events["scenes"] for s in r["sprite_ids"]}
    if script_sprites - included_sprites:
        raise ValueError(
            "Missing event actor graphics: " + str(sorted(script_sprites - included_sprites))
        )
    if record_ids(
        directory / "opening_assets.c", "const CtOpeningScene ct_opening_scenes["
    ) != list(SCENE_ORDER):
        raise ValueError("Generated scene C records disagree with the catalog/manifest")
    if record_ids(directory / "events.c", "const EventProgram event_programs[") != list(
        EVENT_SCENES
    ):
        raise ValueError("Generated event C records disagree with the catalog/manifest")
    header = (directory / "opening_assets.h").read_text()
    match = re.search(r"#define CT_OPENING_SCENE_COUNT (\d+)", header)
    if not match or int(match[1]) != len(SCENE_ORDER):
        raise ValueError("Generated API header has a different scene count")
    ambient = json.loads((directory / "world-ambient-manifest.json").read_text())
    if ambient["rom_sha256"] != ROM_SHA256 or set(map(int, ambient["eras"])) != set(WORLD_ERAS):
        raise ValueError("World ambient data is stale or belongs to a different ROM")
    credits = json.loads((directory / "credits-assets-manifest.json").read_text())
    if credits["rom_sha256"] != ROM_SHA256 or len(credits["pages"]) != 5:
        raise ValueError("Staff credits are stale or belong to a different ROM")
    for name, digest in credits["files"].items():
        if hashlib.sha256((directory / name).read_bytes()).hexdigest() != digest:
            raise ValueError("Staff credit source/manifest disagree: " + name)
    animation = json.loads((directory / "field-animation-manifest.json").read_text())
    if (
        animation["rom_sha256"] != ROM_SHA256
        or len(animation["programs"]) != 91
        or animation["map_manifest_sha256"]
        != hashlib.sha256((directory / "opening-assets-manifest.json").read_bytes()).hexdigest()
        or [row["scene"] for row in animation["scenes"]] != list(SCENE_ORDER)
    ):
        raise ValueError("Field palette animation data is stale or has an incomplete map catalog")
    for name, digest in animation["files"].items():
        if hashlib.sha256((directory / name).read_bytes()).hexdigest() != digest:
            raise ValueError("Field animation source/manifest disagree: " + name)
    return dict(
        passed=True,
        maps=len(SCENE_ORDER),
        event_programs=len(EVENT_SCENES),
        dialogue_records=events["dialogue_records"],
        world_eras=list(WORLD_ERAS),
        staff_pages=len(credits["pages"]),
        animated_palette_maps=animation["animated_maps"],
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--directory", type=Path, default=ROOT / "build/generated")
    args = parser.parse_args()
    print(json.dumps(check(args.directory)))
