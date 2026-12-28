"""Compile every original field palette program and map color binding."""

from __future__ import annotations
import argparse
import hashlib
import json
from pathlib import Path
from extract_assets import ROOT, ROM_SHA256, c_array, read_rom
from opening_content import SCENE_ORDER
from field_palette import PALETTE_COUNT, records, source_palette, compile_tracks
from field_tiles import records as tile_records, seeds_c
from roms import snes_rom
import visit_maps


def extract(rom, out):
    out = Path(out)
    manifest = json.loads((out / "opening-assets-manifest.json").read_text())
    if manifest["rom_sha256"] != ROM_SHA256 or [s["id"] for s in manifest["scenes"]] != list(
        SCENE_ORDER
    ):
        raise ValueError("Palette extraction requires the complete source-bound map catalog")
    rom = visit_maps.image(rom)
    source = [
        '/* Generated source field palette timelines; native GBA data. */\n#include "field_animation.h"\n'
    ]
    dedup = {}

    def array(name, values):
        key = tuple(values)
        if key in dedup:
            return dedup[key]
        dedup[key] = name
        source.append(c_array(name, "uint16_t", f"[{len(values)}]", values))
        return name

    initializers = []
    programs = []
    for pi in range(PALETTE_COUNT):
        program = records(rom, pi)
        tracks = compile_tracks(source_palette(rom, pi), program)
        rows = []
        for ti, t in enumerate(tracks):
            name = f"ct_field_pal_{pi}_{ti}"
            colors = array(name + "_colors", [c for frame in t["colors"] for c in frame])
            dur = array(name + "_durations", t["durations"])
            rows.append(
                "{%s,%s,%d,%d,%d,%d,%d}"
                % (
                    colors,
                    dur,
                    len(t["durations"]),
                    t["intro"],
                    t["period"],
                    t["first"],
                    t["count"],
                )
            )
        name = f"ct_field_pal_{pi}_tracks" if rows else "0"
        if rows:
            source.append("static const CtPaletteTrack " + name + "[]={" + ",".join(rows) + "};\n")
        initializers.append("{%s,%d}" % (name, len(rows)))
        programs.append(
            dict(selector=pi, source_records=[r.__dict__ for r in program], tracks=tracks)
        )
    source.append(
        "const CtFieldPalette ct_field_palettes[CT_MAP_PALETTE_SETS]={\n"
        + ",\n".join(initializers)
        + "\n};\n"
    )
    scenes = []
    map_rows = []
    for s in manifest["scenes"]:
        data = s.get("palette_animation")
        if data is None:
            raise ValueError("Map color identities are stale; refresh native map generation")
        selector = data["selector"]
        bindings = data["bindings"]
        ref = "0"
        if bindings:
            if len(bindings) > 128 or any(
                not 128 <= d < 256 or not 0 <= v < 128 for d, v in bindings
            ):
                raise ValueError("Composite palette binding exceeds GBA BG palette")
            ref = f"ct_map_pal_{s['id']}_bindings"
            source.append(
                "static const CtPaletteBinding "
                + ref
                + "[]={"
                + ",".join("{%d,%d}" % tuple(b) for b in bindings)
                + "};\n"
            )
        program = (
            f"ct_field_palettes+{selector}"
            if selector is not None and programs[selector]["tracks"]
            else "0"
        )
        map_rows.append("{%s,%s,%d}" % (program, ref, len(bindings)))
        scenes.append(
            dict(
                scene=s["id"],
                selector=selector,
                binding_count=len(bindings),
                tracks=len(programs[selector]["tracks"]) if selector is not None else 0,
            )
        )
    source.append(
        "const CtMapPalette ct_map_palettes[CT_OPENING_SCENE_COUNT]={\n"
        + ",\n".join(map_rows)
        + "\n};\n"
    )
    tile_rows = []
    for selector in range(64):
        seeds = list(tile_records(rom, selector))
        name = f"ct_tile_dma_{selector}" if seeds else "0"
        if seeds:
            source.append(seeds_c(name, seeds))
        tile_rows.append(f"{{{name},{len(seeds)}}}")
    source.append(
        "const CtTileDmaProgram ct_tile_dma_programs[64]={\n" + ",\n".join(tile_rows) + "\n};\n"
    )
    source.append(
        c_array(
            "ct_tile_dma_selectors",
            "uint8_t",
            "[512]",
            [rom[0x360001 + i * 14] & 63 for i in range(512)],
        )
    )
    path = out / "field_animation_assets.c"
    path.write_text("".join(source))
    result = dict(
        rom_sha256=ROM_SHA256,
        map_manifest_sha256=hashlib.sha256(
            (out / "opening-assets-manifest.json").read_bytes()
        ).hexdigest(),
        programs=programs,
        scenes=scenes,
        animated_maps=sum(bool(s["tracks"]) for s in scenes),
        tracks=sum(len(p["tracks"]) for p in programs),
        generated_bytes=path.stat().st_size,
        files={path.name: hashlib.sha256(path.read_bytes()).hexdigest()},
    )
    (out / "field-animation-manifest.json").write_text(json.dumps(result, indent=2) + "\n")
    return result


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--rom", type=Path, default=snes_rom())
    p.add_argument("--out", type=Path, default=ROOT / "build/generated")
    args = p.parse_args()
    r = extract(read_rom(args.rom), args.out)
    print(
        json.dumps(
            dict(
                passed=True,
                palette_tracks=r["tracks"],
                animated_maps=r["animated_maps"],
                generated_bytes=r["generated_bytes"],
            )
        )
    )
