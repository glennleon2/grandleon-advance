"""Preflight all original field scenes against native asset limits.

Keeps source identity, exact failure reasons and a reusable JSON-only cache.
Passing this check establishes asset compatibility, not story playability.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import time

import toolpath  # noqa: F401
import extract_opening_assets as opening
import rom_scene_inventory as inventory
from scene_cache import SceneCache


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--start", type=int, default=0)
    parser.add_argument("--stop", type=int, default=496)
    parser.add_argument(
        "--out", type=Path, default=opening.ROOT / "build/re/content-preflight.json"
    )
    args = parser.parse_args()
    rom = opening.read_rom()
    cache = SceneCache(rom)
    admitted = inventory.dispatch_inventory()
    rows = []
    begin = time.monotonic()
    for sid in range(args.start, args.stop):
        row = {"id": sid, "compatible": False}
        try:
            record = inventory.field_record(rom, sid, admitted)
            row.update(
                kind=record["kind"],
                map=record["map"],
                script=record["script"],
                enemy_ids=record["enemy_ids"],
                missing_dispatch_cases=record["missing_dispatch_cases"],
            )
            if record["kind"] == "event-only":
                row["reason"] = (
                    "Original location has no drawable tileset; requires a sequence host."
                )
            else:
                scene = cache.load(sid)
                if scene is None:
                    scene = opening.field_data(rom, sid, compact=True)
                    if scene["width"] <= 0 or scene["height"] <= 0:
                        raise ValueError("Empty original camera extent")
                    if scene["map_w"] * scene["map_h"] > 4096:
                        raise ValueError("Collision map exceeds native tile buffer")
                    scene["gba"] = opening.native_video(scene)
                    if not scene["gba"]["plan"]:
                        raise ValueError("No drawable native background layers")
                    cache.store(scene)
                row.update(
                    compatible=True,
                    bounds=[scene[k] for k in ("x", "y", "width", "height")],
                    map_size=[scene["map_w"], scene["map_h"]],
                    native_tiles=scene["gba"]["tile_count"],
                    native_layers=len(scene["gba"]["plan"]),
                )
        except (ValueError, IndexError, KeyError, OverflowError) as error:
            row["reason"] = f"{type(error).__name__}: {error}"
        rows.append(row)
        data = dict(
            rom_sha256=hashlib.sha256(rom).hexdigest(),
            elapsed_seconds=round(time.monotonic() - begin, 2),
            complete=sid == args.stop - 1,
            limitations=[
                "Native asset compatibility does not establish executed story or service support."
            ],
            scenes=rows,
        )
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(json.dumps(data, indent=2) + "\n")
        if not row["compatible"] or sid % 8 == 0:
            print(sid, "OK" if row["compatible"] else row.get("reason"), flush=True)
    print("Compatible", sum(row["compatible"] for row in rows), "/", len(rows), flush=True)


if __name__ == "__main__":
    main()
