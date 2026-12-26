"""Retain the complete source-bound Vortex graph for the native field port.

Edges here are possible script/exit destinations, not a claim that every branch
is taken. In particular, random-room service byte20 controls their order.
"""

import json
import struct
from collections import Counter
from pathlib import Path
from extract_nds_assets import ROOT, sha256, write_json
from nds_dungeons import script_header
from nds_arena import ARENA_SCENE, arena_art_c, extract as extract_arena, training_c
from dream_content import ARM9_SHA
import room_recolour
import sanctum_quests
import vortex_rooms
from nds_runtime_assets import unpack_lz10
from nds_scenes import FIELD_SHA256, room_palette
from field_palette import PALETTE_COUNT, program_records, seed_row, sequences_c
from field_tiles import ds_records, ds_selector, records as tile_records, seeds_c
from extract_assets import read_rom

ENTRANCES = {"present": 595, "future": 661, "antiquity": 662}
SHADES = {"present": 646, "future": 647, "antiquity": 645}
WORLD_EXITS = {496, 498, 502}
VORTEX_WORLD_ERAS = {"present": 0, "future": 2, "antiquity": 6}
SANCTUM_WORLD_ERAS = {"sanctum_middle_ages": 1, "sanctum_prehistory": 3}
WORLD_ERAS = VORTEX_WORLD_ERAS | SANCTUM_WORLD_ERAS
WORLD_SCRIPT_BASE = 0x400
PORTAL_BRANCHES = {
    "present": (0x411, "26b21b016f"),
    "future": (0x453, "27b21b0434"),
    "antiquity": (0x46E, "27b21b4034"),
    "sanctum_middle_ages": (0x429, "26b21b0268"),
    "sanctum_prehistory": (0x426, "26b21b0834"),
}


def portal_records(source, era, entrance):
    """Read the portal cells in the DS world loader's four counted lists."""
    path = f"WorldMap/EventTable_{era:04d}.dat"
    data = unpack_lz10(source(path))
    position = 0
    records = []
    # Overlay02:020FFC4C copies the entrance list with an eight-byte stride.
    for stride in (8, 3, 3, 2):
        if position >= len(data):
            raise ValueError("DS world table ended before the next count")
        count = data[position]
        position += 1
        end = position + count * stride
        if end > len(data):
            raise ValueError("Truncated DS world record list")
        if stride == 8:
            for index, at in enumerate(range(position, end, stride)):
                raw = data[at : at + stride]
                destination = int.from_bytes(raw[3:5], "little") & 0x3FF
                if destination == entrance:
                    records.append(
                        dict(
                            index=index,
                            decoded_offset=at,
                            tile=[raw[0] & 0x7F, raw[1] & 0x3F],
                            destination=destination,
                            name_id=raw[2],
                            raw_hex=raw.hex(),
                        )
                    )
        position = end
    if position != len(data) or not records:
        raise ValueError(f"Unexpected DS entrance table {path}")
    return path, records


# Every other palette program is the original FD:FA77 one, whose entry state the
# cartridge already holds.
DS_PALETTE_PROGRAM = 90


def palette_programs(arm9, field, colors):
    """Palette animation records of every program the DS field can select.

    ARM9 0203E984 takes the program number from scene header byte 6, its offset
    from overlay 4's table at 0213FF30 and its bytes from 02057948. The color
    pointers keep their original bank F6 addresses: PaletteAnimeColor.bin
    holds that bank from F6:7380.
    """
    offsets = struct.unpack_from("<%dH" % PALETTE_COUNT, field, 0x213FF30 - 0x21216E0)
    return [program_records(arm9, 0x57948 + offset, colors, -0x7380) for offset in offsets]


def extract(out=None):
    root = ROOT / "build/generated/nds"
    inventory = {r["path"]: r for r in json.loads((root / "filesystem.json").read_text())}
    scenes = {
        r["scene_id"]: r for r in json.loads((root / "scene-decoding.json").read_text())["scenes"]
    }
    decoded = {
        r["script_id"]: r for r in json.loads((root / "event-decoding.json").read_text())["scripts"]
    }
    arm9 = (ROOT / "build/re/nds/arm9-decoded.bin").read_bytes()
    if sha256(arm9) != ARM9_SHA:
        raise ValueError("Changed DS scene headers")
    blobs = {}

    def source(path):
        if path not in blobs:
            data = (root / "nitrofs" / path).read_bytes()
            if sha256(data) != inventory[path]["sha256"]:
                raise ValueError("Changed route source: " + path)
            blobs[path] = data
        return blobs[path]

    def edges(scene):
        result = []
        row = scenes[scene]
        for e in sanctum_quests.change_exits(scene, row["exits"]):
            # The source table contains all-zero dummy entries.
            if not any(bytes.fromhex(e["source"]["raw_hex"])):
                continue
            destination = e["destination_word"] & 0x3FF
            result.append(
                dict(
                    kind="exit" if destination else "unresolved_exit",
                    destination=destination,
                    source=e["source"],
                )
            )
        for op in decoded[row["script_id"]]["instructions"]:
            if op["opcode"] in (0xDF, 0xE0, 0xE1):
                result.append(
                    dict(
                        kind="script",
                        destination=op["operands"]["scene_id"],
                        file_pc=op["file_offset"],
                        raw_hex=op["raw_hex"],
                    )
                )
        return result

    def world_portal(name, entrance):
        portal_path, portals = portal_records(source, WORLD_ERAS[name], entrance)
        event_path = f"WorldMap/Event_{WORLD_ERAS[name]:04d}.dat"
        world_program = unpack_lz10(source(event_path))
        branch_pc, branch_hex = PORTAL_BRANCHES[name]
        branch_offset = branch_pc - WORLD_SCRIPT_BASE
        branch = world_program[branch_offset : branch_offset + 5]
        if branch.hex() != branch_hex:
            raise ValueError(f"Changed DS entrance branch {event_path}")
        return dict(
            entrance=entrance,
            world_portal_source=inventory[portal_path],
            world_portal_cells=portals,
            world_portal_condition=dict(
                source=inventory[event_path],
                program_pc=branch_pc,
                raw_hex=branch_hex,
                mask=branch[3],
            ),
        )

    routes = {}
    for name, entrance in ENTRANCES.items():
        pending = [entrance]
        seen = set()
        world = set()
        while pending:
            scene = pending.pop()
            if scene in seen:
                continue
            if scene in WORLD_EXITS:
                world.add(scene)
                continue
            if scene < 512:
                raise ValueError(f"Unreviewed original scene {scene} in Vortex graph")
            seen.add(scene)
            pending.extend(e["destination"] for e in edges(scene) if e["kind"] != "unresolved_exit")
        if SHADES[name] not in seen:
            raise ValueError("Route does not reach its Shade")
        routes[name] = dict(
            world_portal(name, entrance),
            shade=SHADES[name],
            possible_scenes=sorted(seen),
            world_exit_scenes=sorted(world),
            conditional_graph=True,
        )
    vortex_scenes = set.union(*(set(r["possible_scenes"]) for r in routes.values()))
    for name, entrance in sanctum_quests.ENTRANCES.items():
        routes[name] = world_portal(name, entrance)
    encounter_rows = sanctum_quests.encounters(source, decoded, scenes)
    vortex_encounter_rows = vortex_rooms.encounters(source, decoded, scenes)
    vortex_rooms.check_layout(
        decoded, sorted(scenes[scene]["script_id"] for scene in vortex_scenes)
    )
    vortex_scripts = vortex_rooms.edited(source, decoded, scenes)
    # The edited scripts replace the DS ones from here on.
    for scene in sanctum_quests.SCENES:
        row = scenes[scene]
        path = row["script_source"]["path"]
        blobs[path] = sanctum_quests.relinked(
            scene, source(path), decoded[row["script_id"]]["instructions"]
        )
    for scene, data in vortex_scripts.items():
        blobs[scenes[scene]["script_source"]["path"]] = data
    ids = sorted(vortex_scenes | {591, 592, 593, 594} | set(sanctum_quests.SCENES))
    arena = extract_arena(root)
    decoded[ARENA_SCENE] = arena["script"]
    ids = sorted([*ids, ARENA_SCENE])
    programs = []
    opcodes = Counter()
    for scene in ids:
        row = scenes[scene]
        script = row["script_id"]
        data = source(row["script_source"]["path"])
        source(row["map_source"]["path"])
        h = script_header(data)
        ops = decoded[script]["instructions"]
        opcodes.update(x["opcode"] for x in ops)
        enemy_ids = sorted({x["operands"]["enemy_id"] for x in ops if x["opcode"] == 0x83})
        rewards = [
            dict(file_pc=x["file_offset"], raw_hex=x["raw_hex"], operands=x["operands"])
            for x in ops
            if x["opcode"] in (0xCA, 0xC7)
        ]
        programs.append(
            dict(
                scene=scene,
                script=script,
                map=row["map_asset_id"],
                actor_count=h["actor_count"],
                script_source=row["script_source"],
                map_source=row["map_source"],
                enemy_ids=enemy_ids,
                source_item_awards=rewards,
                edges=edges(scene),
            )
        )
    result = dict(
        routes=routes,
        scene_count=len(ids),
        scenes=programs,
        opcode_counts={f"{k:02X}": v for k, v in sorted(opcodes.items())},
        limitations=[
            "Graph edges retain conditional and random branches; this is not a traversal transcript.",
            "Scene604 has a nonempty exit with destination0/flag1; its native consumer must be resolved before activation.",
            "Native script, collision, combat and rendering integration is required before these routes are playable.",
        ],
    )
    write_json(root / "dream-routes.json", result)
    if out:
        lines = [
            "/* Source DS scripts and map display headers. Full 16-bit IDs and file-relative PCs. */",
            '#include "dream_routes.h"',
            '#include "arena.h"',
        ]
        lines.append("const CtDreamPortal ct_dream_portals[] = {")
        portal_count = 0
        for name, route in routes.items():
            for portal in route["world_portal_cells"]:
                raw = bytes.fromhex(portal["raw_hex"])
                if raw[5] != 0 or raw[4] & 0xFC:
                    raise ValueError("Unreviewed DS world portal arrival flags")
                tile_x, tile_y = portal["tile"]
                fields = (
                    route["entrance"],
                    WORLD_ERAS[name],
                    tile_x,
                    tile_y,
                    route["world_portal_condition"]["mask"],
                    raw[6],
                    raw[7],
                    raw[5],
                )
                lines.append("    {" + ", ".join(map(str, fields)) + "},")
                portal_count += 1
        lines.append("};")
        lines.append(f"const unsigned ct_dream_portal_count = {portal_count};")
        catalog = json.loads((root / "items.json").read_text(encoding="utf-8"))["entries"]
        sanctum_c = sanctum_quests.tables(encounter_rows, vortex_encounter_rows, catalog)
        (ROOT / "build/generated/sanctum_assets.c").write_text(
            "\n".join(sanctum_c) + "\n", encoding="utf-8"
        )
        lines.append("const char *const ct_arena_starter_status[CT_ARENA_STARTER_COUNT] = {")
        for monster in arena["monsters"][:4]:
            maximum_hp, *_, trust = monster["stat_record"]
            status = f"{monster['name']}\nClass: Smidge\nHP {maximum_hp}  Trust {trust}"
            lines.append(f"    {json.dumps(status)},")
        lines.append("};")
        overlay = (ROOT / "build/re/nds/overlay_13-decoded.bin").read_bytes()
        lines.extend(training_c(arena, arm9, overlay, root))
        lines.extend(arena_art_c(arena, source))

        def array(name, data, ctype="uint8_t"):
            lines.append(
                "static const " + ctype + " " + name + "[]={" + ",".join(map(str, data)) + "};"
            )

        end_of_time = source("PS_BIN/Atel/Atel_0283.dat")
        anchors = {
            0xCFF: "c3fe0007",
            0xD03: "1a0103",
            0xD18: "56015b00ea34",
            0xD23: "dd4f02000819",
            0xD33: "ff83",
            0xD80: "e30100",
            0x13AE: "e300",
            0x1429: "3a020a",
        }
        for offset, expected in anchors.items():
            want = bytes.fromhex(expected)
            if end_of_time[offset : offset + len(want)] != want:
                raise ValueError(f"Unexpected Eclipse access code at {offset:04X}")
        for name, start, stop in [("gaspar", 0x13AE, 0x1432), ("bucket", 0xCFF, 0xD83)]:
            code = end_of_time[start:stop] + (
                vortex_rooms.gaspar_rumours() if name == "gaspar" else b""
            )
            lines.append(
                f"const uint8_t ct_dream_{name}_script[] = {{" + ",".join(map(str, code)) + "};"
            )
            lines.append(f"const unsigned ct_dream_{name}_script_size = {len(code)};")
        source_colors = {}
        for row in programs:
            sid = row["scene"]
            data = blobs[row["script_source"]["path"]]
            h = script_header(data)
            array(f"functions_{sid}", sum(h["actor_function_file_offsets"], []), "uint16_t")
            array(f"program_{sid}", data)
            # The native field assets supply the map body. The event VM and
            # color window only read offsets 0, 4 and 5 from its source header.
            display_header = blobs[row["map_source"]["path"]][:6]
            if len(display_header) != 6:
                raise ValueError(f"Incomplete map display header for scene {sid}")
            array(f"map_display_{sid}", display_header)
            header = arm9[0x59E04 + sid * 20 : 0x59E04 + (sid + 1) * 20]
            array(f"header_{sid}", header)
            palette = source(f"Map/Bg/BgPlt_{header[5]:04d}_ncl.bin")
            colors = room_palette(palette)
            if len(colors) < 128:
                raise ValueError("Incomplete native field palette")
            source_colors[sid] = colors
            colors = room_recolour.palette(sid, colors)
            array(f"palette_{sid}", colors[:128], "uint16_t")
        field = (ROOT / "build/re/nds/overlay_04-decoded.bin").read_bytes()
        if sha256(field) != FIELD_SHA256:
            raise ValueError("Changed DS field program")
        animations = palette_programs(arm9, field, source("PS_BIN/PaletteAnimeColor.bin"))

        def header_byte(scene, index):
            return arm9[0x59E04 + scene * 20 + index]

        declared = {}

        def palette_array(name, ctype, values):
            key = (ctype, tuple(values))
            if key not in declared:
                declared[key] = name
                array(name, values, ctype)
            return declared[key]

        # A recoloured room cycles its own colours in place of the source program's.
        room_programs = {}
        for row in programs:
            sid = row["scene"]
            source_records = animations[header_byte(sid, 6)]
            records = room_recolour.program(sid, source_colors[sid], source_records)
            if records != list(source_records):
                room_programs[sid] = records
        for index in sorted(
            {header_byte(row["scene"], 6) for row in programs if row["scene"] not in room_programs}
        ):
            row = sequences_c(animations[index], f"palette_program_{index}", palette_array)
            lines.append(
                f"static const EventMapPaletteSequence palette_sequences_{index}[6]={row};"
            )
        array("palette_seed", seed_row(arm9, animations[DS_PALETTE_PROGRAM]))

        def palette_seed(index):
            return (
                "palette_seed"
                if index == DS_PALETTE_PROGRAM
                else f"event_map_palette_seeds[{index}]"
            )

        palette_refs = {
            row["scene"]: (
                palette_seed(header_byte(row["scene"], 6)),
                f"palette_sequences_{header_byte(row['scene'], 6)}",
            )
            for row in programs
        }
        # Recoloured rooms that share their colours share the arrays.
        for sid, records in room_programs.items():
            source_records = animations[header_byte(sid, 6)]
            seed_name = palette_array(
                f"room_seed_{sid}", "uint8_t", room_recolour.seed(arm9, source_records, records)
            )
            sequences = sequences_c(records, f"room_program_{sid}", palette_array)
            if sequences not in declared:
                declared[sequences] = f"room_sequences_{sid}"
                lines.append(
                    f"static const EventMapPaletteSequence room_sequences_{sid}[6]={sequences};"
                )
            palette_refs[sid] = (seed_name, declared[sequences])
        rom = read_rom()
        tile_programs = {}
        for row in programs:
            sid = row["scene"]
            selector = ds_selector(arm9[0x59E04 + sid * 20 : 0x59E04 + (sid + 1) * 20])
            seeds = list(ds_records(field, selector))
            tile_programs[sid] = f"ct_tile_dma_programs+{selector}"
            # Only the programs the DS changed are stored again.
            if seeds != list(tile_records(rom, selector)):
                name = f"tile_program_{selector}"
                tile_programs[sid] = "&" + name
                if name not in declared:
                    declared[name] = name
                    lines.append(seeds_c(f"tile_seeds_{selector}", seeds).rstrip())
                    lines.append(
                        f"static const CtTileDmaProgram {name}={{tile_seeds_{selector},{len(seeds)}}};"
                    )
        lines.append("const CtDreamRouteProgram ct_dream_route_programs[]={")
        for row in programs:
            sid = row["scene"]
            data = blobs[row["script_source"]["path"]]
            lines.append(
                f"{{{sid},{row['script']},{row['map']},{len(data)},{row['actor_count']},functions_{sid},program_{sid},map_display_{sid},header_{sid},palette_{sid},{palette_refs[sid][0]},{palette_refs[sid][1]},{tile_programs[sid]}}},"
            )
        lines += ["};", f"const unsigned ct_dream_route_program_count={len(programs)};"]
        lines.append("const EventProgram ct_dream_event_programs[]={")
        for row in programs:
            sid = row["scene"]
            data = blobs[row["script_source"]["path"]]
            lines.append(
                f"{{{sid},{row['script']},{len(data)},{row['actor_count']},functions_{sid},program_{sid}}},"
            )
        lines.append("};")
        Path(out).write_text("\n".join(lines) + "\n")
    return result


if __name__ == "__main__":
    result = extract(ROOT / "build/generated/dream_route_assets.c")
    print(json.dumps(dict(scene_count=result["scene_count"], routes=result["routes"])))
