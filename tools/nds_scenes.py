"""Decode DS scene bindings, exit records and bonus MapTable payloads.

Based on the source ARM accessors and the field map loader, not filename identity.
Raw source ranges and opaque flags remain available alongside decoded planes.
"""

from __future__ import annotations

import struct
from pathlib import Path

from extract_nds_assets import sha256, write_json
from nds_program import ARM9_DECODED_SHA256

SCENE_TABLE = 0x59E04
SCENE_COUNT = 669
FIELD_LOAD = 0x021216E0
EXIT_INDEX = 0x02141040 - FIELD_LOAD
EXIT_RECORDS = 0x02141AD8 - FIELD_LOAD
FIELD_SHA256 = "017e0056c8c3165b21283f0d262526d6fe9b9297b696822473d20be7da6e5304"


def room_palette(data):
    """Colours of a Map/Bg/BgPlt file as the field shows them.

    ARM9 02035BBC clears colour 0 after each room palette load, so the backdrop
    is black whatever the file holds there.
    """
    count = int.from_bytes(data[4:8], "little")
    if data[:4] != b"NCL\0" or len(data) != 8 + count * 2:
        raise ValueError("Invalid room palette")
    return [0, *struct.unpack_from("<%dH" % (count - 1), data, 10)]


def decode_map(data: bytes) -> dict:
    if len(data) < 6:
        raise ValueError("Truncated MapTable header")
    sizes, flags = data[:2]
    dimensions = [
        (((sizes & 3) + 1) * 16, (((sizes >> 2) & 3) + 1) * 16),
        ((((sizes >> 4) & 3) + 1) * 16, (((sizes >> 6) & 3) + 1) * 16),
    ]
    if flags & 0x80:
        dimensions.append((((flags & 3) + 1) * 16, (((flags >> 2) & 3) + 1) * 16))
    pos = 6
    layers = []
    for index, (width, height) in enumerate(dimensions):
        size = width * height
        payload = data[pos : pos + size]
        if len(payload) != size:
            raise ValueError("Truncated map tile layer")
        layers.append(
            dict(
                index=index,
                width=width,
                height=height,
                file_offset=pos,
                byte_length=size,
                tiles_hex=payload.hex(),
            )
        )
        pos += size
    properties_start = pos
    count = dimensions[0][0] * dimensions[0][1]
    planes = [bytearray(), bytearray(), bytearray()]
    runs = []
    while len(planes[0]) < count:
        if pos + 3 > len(data):
            raise ValueError("Truncated map property triple")
        start = pos
        triple = data[pos : pos + 3]
        pos += 3
        if triple[0] & 0x80:
            if pos >= len(data):
                raise ValueError("Truncated property repeat count")
            run = data[pos] or 256
            pos += 1
            triple = bytes([triple[0] & 0x7F, triple[1], triple[2]])
        else:
            run = 1
        if len(planes[0]) + run > count:
            raise ValueError("Property run exceeds map bounds")
        runs.append(
            dict(file_offset=start, byte_length=pos - start, output_tile=len(planes[0]), repeat=run)
        )
        for plane, value in zip(planes, triple):
            plane.extend(bytes([value]) * run)
    if pos != len(data):
        raise ValueError("Unconsumed MapTable bytes")
    return dict(
        header_hex=data[:6].hex(),
        layers=layers,
        property_planes=dict(
            width=dimensions[0][0],
            height=dimensions[0][1],
            source_offset=properties_start,
            raw_plane_hex=[p.hex() for p in planes],
            runs=runs,
        ),
        consumed_bytes=pos,
        limitation="Property planes and header flag bytes are preserved; full collision/priority semantic labels require their consumers.",
    )


def decode_scenes(rom, decoded, out: Path) -> dict:
    arm9, field = decoded["arm9.bin"], decoded["overlay_04.bin"]
    if sha256(arm9) != ARM9_DECODED_SHA256 or sha256(field) != FIELD_SHA256:
        raise ValueError("Unexpected DS program identity")
    exit_offsets = struct.unpack_from(f"<{SCENE_COUNT + 1}H", field, EXIT_INDEX)
    if list(exit_offsets) != sorted(exit_offsets) or exit_offsets[0] != 0:
        raise ValueError("Invalid scene exit index")
    records = []
    for scene in range(SCENE_COUNT):
        at = SCENE_TABLE + scene * 20
        raw = arm9[at : at + 20]
        map_id, script_id = (
            struct.unpack_from("<H", raw, 8)[0],
            struct.unpack_from("<H", raw, 12)[0],
        )
        map_path = f"PS_BIN/MapTable/MapTable_{map_id:04d}.dat"
        script_path = f"PS_BIN/Atel/Atel_{script_id:04d}.dat"
        exits = []
        for ordinal, index in enumerate(range(exit_offsets[scene], exit_offsets[scene + 1])):
            off = EXIT_RECORDS + index * 8
            payload = field[off : off + 8]
            if len(payload) != 8:
                raise ValueError("Truncated scene exit")
            x, y, extent, flags, destination, tx, ty = struct.unpack("<4BH2B", payload)
            exits.append(
                dict(
                    index=index,
                    scene_local_index=ordinal,
                    source_tile=[x, y],
                    span_tiles=(extent & 127) + 1,
                    orientation="vertical" if extent & 128 else "horizontal",
                    transition_flags_raw=flags,
                    destination_word=destination,
                    destination_tile=[tx, ty],
                    source=dict(
                        artifact="overlay_04-decoded.bin", offset=off, raw_hex=payload.hex()
                    ),
                )
            )
        records.append(
            dict(
                scene_id=scene,
                map_asset_id=map_id,
                script_id=script_id,
                map_source=rom.provenance(map_path) if map_path in rom.by_path else None,
                script_source=rom.provenance(script_path) if script_path in rom.by_path else None,
                exits=exits,
                source=dict(artifact="arm9-decoded.bin", offset=at, raw_hex=raw.hex()),
            )
        )
    maps = []
    for source in rom.files:
        if not source["path"].startswith("PS_BIN/MapTable/MapTable_"):
            continue
        asset_id = int(Path(source["path"]).stem.split("_")[-1])
        if asset_id < 512:
            continue
        result = decode_map(rom.read(source["path"]))
        result["source"] = source
        result["asset_id"] = asset_id
        write_json(out / "maps" / f"map_{asset_id:04d}.json", result)
        maps.append(
            dict(
                asset_id=asset_id,
                width=result["layers"][0]["width"],
                height=result["layers"][0]["height"],
                layer_count=len(result["layers"]),
                source=source,
            )
        )
    result = dict(
        scene_count=SCENE_COUNT,
        expanded_scene_count=SCENE_COUNT - 512,
        scene_table=dict(
            artifact="arm9-decoded.bin",
            offset=SCENE_TABLE,
            stride=20,
            count=SCENE_COUNT,
            map_id_offset=8,
            script_id_offset=12,
        ),
        exit_table=dict(
            artifact="overlay_04-decoded.bin",
            index_offset=EXIT_INDEX,
            records_offset=EXIT_RECORDS,
            record_stride=8,
            count=exit_offsets[-1],
        ),
        maps=maps,
        scenes=records,
        limitations=[
            "Destination words and transition flags are kept raw; world routing and half-tile shifts require transition processing.",
            "Scene bindings do not by themselves prove unlock or event reachability.",
            "This strict map decoder is validated on all 137 expanded maps; three original-map special layouts require a separate path.",
        ],
    )
    write_json(out / "scene-decoding.json", result)
    return result
