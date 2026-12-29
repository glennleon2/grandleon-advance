"""Compare every imported map grid and collision word with its supplied source.

SNES field rows are checked against the ROM decoder, with authored dome-map
additions recorded separately. DS rows are checked against their original map
packets. Packed runtime tables are covered by test_scene_map_packing.py.
"""

from __future__ import annotations

import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path

import toolpath  # noqa: F401
from c_source import array_text, fields
import extract_opening_assets as opening
from dream_field_assets import Sources, decode_map
from test_scene_map_packing import Arrays

BASE = opening.ROOT / "build/generated"


def digest(values):
    return hashlib.sha256(b"".join(int(v).to_bytes(4, "little") for v in values)).hexdigest()


def table(source, name):
    return [fields(row) for row in fields("{" + array_text(source, name) + "}") if row]


def difference(actual, expected, width):
    rows = []
    for index in range(max(len(actual), len(expected))):
        a = actual[index] if index < len(actual) else None
        b = expected[index] if index < len(expected) else None
        if a != b:
            rows.append(dict(cell=[index % width, index // width], actual=a, expected=b))
    return dict(count=len(rows), examples=rows[:16])


def snes_fields():
    raw = opening.read_rom()
    image = opening.visit_maps.image(raw)
    arrays = Arrays(BASE / "opening_assets.c")
    rows = []
    for values in table(arrays.text, "ct_opening_scenes"):
        sid, width, height = int(values[0]), int(values[5]), int(values[6])
        if values[19] != "0":
            rows.append(
                dict(scene=sid, kind="world", separate_check="test_world_property_assets.py")
            )
            continue
        sw, sh, shape, plane, flags, mover = opening.maps.scene_props(image, sid)
        expected = [
            a | b << 8 | c << 16 | d << 24 for a, b, c, d in zip(shape, plane, flags, mover)
        ]
        _, actual = arrays.values(values[27])
        decoded = opening.field_maps.decode(image, sid)
        layers = []
        for layer, (entry, source) in enumerate(zip(fields(values[16]), decoded.layers)):
            ref = fields(entry)[3]
            if not source:
                continue
            _, current = arrays.values(ref)
            layers.append(
                dict(
                    layer=layer,
                    cells=len(source),
                    difference=difference(current, source, decoded.widths[layer]),
                )
            )
        props = difference(actual, expected, sw)
        authored = sid == opening.visit_maps.SCENE
        if not authored:
            raw_props = opening.maps.scene_props(raw, sid)
            original = [a | b << 8 | c << 16 | d << 24 for a, b, c, d in zip(*raw_props[2:])]
            original_diff = difference(expected, original, sw)
        else:
            original_diff = None
        rows.append(
            dict(
                scene=sid,
                kind="authored-dome-map" if authored else "snes-field",
                size=[width, height],
                source_size=[sw, sh],
                properties=props,
                properties_sha256=digest(actual),
                layers=layers,
                source_differences=original_diff,
                screens=[int(v) for v in values[20:23]],
                source_screens=[
                    decoded.packet[4] & 7,
                    decoded.packet[4] >> 4 & 7,
                    decoded.packet[5],
                ],
            )
        )
    return rows


def ds_fields():
    arrays = Arrays(BASE / "dream_field_assets.c")
    sources = Sources()
    rows = []
    for fields_row in table(arrays.text, "ct_dream_field_scenes"):
        values = dict(value.removeprefix(".").split("=", 1) for value in fields_row)
        sid = int(values["id"])
        header = sources.arm9[0x59E04 + sid * 20 : 0x59E04 + (sid + 1) * 20]
        map_id = int.from_bytes(header[8:10], "little")
        packet = sources.read(f"PS_BIN/MapTable/MapTable_{map_id:04d}.dat")
        decoded = decode_map(packet)
        props = decoded["property_planes"]
        planes = [bytes.fromhex(value) for value in props["raw_plane_hex"]]
        width, height = props["width"], props["height"]
        # C0:A630's streamed property fields; DS retains the same three-plane format.
        expected = []
        for a, b, c in zip(*planes):
            shape, plane = a >> 2 & 31, c & 3
            flags = ((c >> 2 & 7) & 3) | ((c >> 5 & 1) << 2)
            flags |= (b >> 4 & 1) << 3 | (c >> 6 & 1) << 4 | (b >> 6 & 1) << 5
            mover = c >> 7 | (c >> 4 & 1) << 1 | (b >> 7) << 2 | (b & 15) << 3
            expected.append(shape | plane << 8 | flags << 16 | mover << 24)
        _, actual = arrays.values(values["properties"])
        layers = []
        for layer, (entry, source) in enumerate(zip(fields(values["layers"]), decoded["layers"])):
            w, h = source["width"], source["height"]
            cells = list(bytes.fromhex(source["tiles_hex"]))
            if layer < 2:
                cells = [
                    v | ((planes[0][i // w * width + i % w] >> layer & 1) << 8)
                    for i, v in enumerate(cells)
                ]
            _, current = arrays.values(fields(entry)[3])
            layers.append(
                dict(layer=layer, cells=len(cells), difference=difference(current, cells, w))
            )
        main, sub = packet[4] & 7, packet[4] >> 4 & 7
        rows.append(
            dict(
                scene=sid,
                kind="ds-field",
                size=[width, height],
                source_size=[width, height],
                properties=difference(actual, expected, width),
                properties_sha256=digest(actual),
                layers=layers,
                screens=[
                    int(values.get(key, "0"))
                    for key in ("main_layers", "sub_layers", "effect_flags")
                ],
                source_screens=[main, sub, packet[5]],
            )
        )
    return rows


def run(out):
    rows = snes_fields() + ds_fields()
    failures = []
    for row in rows:
        if row["kind"] == "world":
            continue
        if row["properties"]["count"] or row["size"] != row["source_size"]:
            failures.append(dict(scene=row["scene"], problem="collision", detail=row["properties"]))
        for layer in row["layers"]:
            if layer["difference"]["count"]:
                failures.append(dict(scene=row["scene"], problem="layer-map", detail=layer))
        if row["screens"] != row["source_screens"]:
            failures.append(
                dict(
                    scene=row["scene"],
                    problem="screen-masks",
                    actual=row["screens"],
                    expected=row["source_screens"],
                )
            )
    counts = dict(Counter(row["kind"] for row in rows))
    summary = dict(
        maps=counts,
        property_cells=sum(
            row["size"][0] * row["size"][1] for row in rows if row["kind"] != "world"
        ),
        layer_cells=sum(layer["cells"] for row in rows for layer in row.get("layers", [])),
        mismatches=len(failures),
    )
    manifest = json.loads((BASE / "opening-assets-manifest.json").read_text())
    recorded = [
        dict(
            scene=row["id"],
            pixels=row["gba"]["background_mismatch_pixels"],
            composite_error=row["gba"]["composite_max_squared_error"],
            preview_adaptation=row["preview_color_adaptation"],
        )
        for row in manifest["scenes"]
        if row["gba"]["background_mismatch_pixels"]
    ]
    report = dict(
        scope=__doc__,
        summary=summary,
        failures=failures,
        maps=rows,
        recorded_visual_differences=recorded,
    )
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(summary, indent=2))
    if failures:
        print(json.dumps(failures[:12], indent=2))
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--out", type=Path, default=opening.ROOT / "build/map-layer-audit/maps.json"
    )
    raise SystemExit(bool(run(parser.parse_args().out)["failures"]))
