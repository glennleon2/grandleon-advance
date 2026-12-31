"""Extract original USA-ROM opening bytecode and text, without story rewrites.

Outputs are generated locally in ignored build/, never source-controlled ROM data.
The VM consumes original control flow and exact object/function pointers. The
manifest records bytecode/text identities for diagnostics and independent audits.
"""

from __future__ import annotations
import argparse
import hashlib
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "third_party/belthasar/assets"))
sys.path.insert(0, str(ROOT / "tools"))
import script
import text
import ds_names
from story_catalog import snes_message, catalog_c
from dialogue_restoration import name_letters
from story_text import StoryText
import visit_maps
import visit_rooms
import sprites
from lz import lz_decompress
from extract_assets import ROM_SHA256, read_rom
from opening_content import COMPOSED_SCENES, EVENT_SCENES as SCENES, EVENT_ONLY_SCENES, NAMES
from event_memory import generate_c
import event_services
import restored_items
from field_palette import records as palette_records, seed_row, sequences_c, source_palette
from event_catalog import census
from event_memory import CONTRACT
from roms import snes_rom

PC_LOADS = {0x57: 0, 0x5C: 1, 0x62: 2, 0x6A: 3, 0x68: 4, 0x6C: 5, 0x6D: 6}

# Presentation wording: the Enertron's second notice trails off ("...")
# instead of ending on the ROM's "." (table 374900) or "!" (table 3701B2).
# Only the words change, never control codes.
TEXT_WORDING = {
    (0x374900, 0x17): ("still hungry.", "still hungry…"),
    (0x3701B2, 0x68): ("still hungry!", "still hungry…"),
}


def reword(table, idx, s):
    if (table, idx) not in TEXT_WORDING:
        return s
    old, new = TEXT_WORDING[table, idx]
    if old not in s:
        raise ValueError("Reworded text changed: %06X:%02X" % (table, idx))
    return s.replace(old, new)


def display_string(s):
    substitutions = {"…": "...", "”": '"', "♫": "~", "♥": "*", "∞": "8", "�": "?"}
    for a, b in substitutions.items():
        s = s.replace(a, b)
    return s


def cstring(s):
    # C octal escapes cannot accidentally eat a following hex digit.
    s = display_string(s)
    return (
        '"'
        + "".join(
            "\\%03o" % ord(c) if ord(c) < 32 or ord(c) >= 127 else "\\" + c if c in '\\"' else c
            for c in s
        )
        + '"'
    )


def carray(name, typ, values):
    rows = [",".join(str(n) for n in values[k : k + 24]) for k in range(0, len(values), 24)]
    return "static const %s %s[] = {\n%s\n};\n" % (typ, name, ",\n".join(rows))


def movement_boxes(rom, scenes=SCENES):
    """C0:7477 fills $1D1A-$1D1D from the location header or BG1 size."""
    pointers = sprites.get_entries_3byte(rom, 0x361E00, 202)
    sizes = {}
    boxes = {}
    for scene in scenes:
        h = rom[0x360000 + scene * 14 : 0x36000E + scene * 14]
        if not h[10] & 0x80:
            boxes[scene] = (h[10], h[12], h[11], h[13])
            continue
        index = int.from_bytes(h[4:6], "little")
        if index not in sizes:
            # C0:A3D9 derives BG1's dimensions from the first map byte.
            sizes[index] = lz_decompress(rom, pointers[index])[0]
        size = sizes[index]
        boxes[scene] = (0, ((size & 3) + 1) * 16 - 1, 0, ((size >> 2 & 3) + 1) * 16 - 1)
    return boxes


def display_seeds(rom, scenes=SCENES):
    """C0:A40B–A456 loads CGADSUB and the available map screen layers."""
    pointers = sprites.get_entries_3byte(rom, 0x361E00, 202)
    maps = {}
    for scene in scenes:
        at = 0x360004 + scene * 14
        index = int.from_bytes(rom[at : at + 2], "little")
        if index not in maps:
            maps[index] = lz_decompress(rom, pointers[index])[4:6]
        screens, math = maps[index]
        main = (screens & 7) | ((screens & 8) << 1)
        sub = ((screens & 0x70) >> 4) | ((screens & 0x80) >> 3)
        # C0:6DCF sets $01BB when the location has no BG3 graphics.
        # C0:A429/A44C then remove that layer from both screen masks.
        if rom[0x360002 + scene * 14] == 0xFF:
            main &= 0x13
            sub &= 0x13
        yield scene, main, sub, math


def extract(rom, out):
    out.mkdir(parents=True, exist_ok=True)
    rom = visit_maps.image(rom)
    source = [
        '/* Generated from verified local USA ROM. DO NOT distribute. */\n#include "event_vm.h"\n#include "opening_assets.h"\n'
    ]
    source.append(generate_c())
    source.append(event_services.generate_c())
    seeds = []
    palette_sequences = []

    def palette_array(name, ctype, values):
        source.append(carray(name, ctype, values))
        return name

    for index in range(91):
        program = palette_records(rom, index)
        seed = seed_row(rom, program)
        seeds.append("{" + ",".join(map(str, seed)) + "}")
        palette_sequences.append(sequences_c(program, f"event_map_palette_{index}", palette_array))
    source.append(
        "const uint8_t event_map_palette_seeds[91][72] = {\n" + ",\n".join(seeds) + "\n};\n"
    )
    source.append(
        "const EventMapPaletteSequence event_map_palette_sequences[91][6] = {\n"
        + ",\n".join(palette_sequences)
        + "\n};\n"
    )
    source.append(
        "const uint16_t event_map_palette_initial[91][128] = {\n"
        + ",\n".join(
            "{" + ",".join(map(str, source_palette(rom, index))) + "}" for index in range(91)
        )
        + "\n};\n"
    )
    source.append(
        carray(
            "event_scene_palette_ids",
            "uint8_t",
            [rom[0x360003 + i * 14] if rom[0x360003 + i * 14] < 91 else 0 for i in range(512)],
        ).replace("static const", "const")
    )
    boxes = movement_boxes(rom, SCENES + COMPOSED_SCENES)
    source.append(
        "const uint8_t event_scene_movement_boxes[512][4] = {\n"
        + ",\n".join("[%d]={%d,%d,%d,%d}" % (scene, *box) for scene, box in boxes.items())
        + "\n};\n"
    )
    source.append(
        "const uint8_t event_scene_display_seeds[512][3] = {\n"
        + ",\n".join(
            "[%d]={%d,%d,%d}" % row for row in display_seeds(rom, SCENES + COMPOSED_SCENES)
        )
        + "\n};\n"
    )
    stages = []
    for scene in EVENT_ONLY_SCENES:
        # 271 retains its introduction screen. 1F0+ belongs to the world loader.
        if scene == 271 or scene >= 496:
            continue
        header = rom[0x360000 + scene * 14 : 0x36000E + scene * 14]
        if header[1:3] != b"\xff\xff":
            raise ValueError(f"Event stage {scene} has graphics")
        x, right, y, bottom = boxes[scene]
        width, height = right - x + 1, bottom - y + 1
        stages.append(
            "{.id=%d,.x=%d,.y=%d,.width=%d,.height=%d,.map_w=%d,.map_h=%d,.name=%s}"
            % (
                scene,
                x * 16,
                y * 16,
                width * 16,
                height * 16,
                width,
                height,
                cstring(name_letters(NAMES[scene])),
            )
        )
    source.append("const CtOpeningScene ct_event_stages[] = {\n" + ",\n".join(stages) + "\n};\n")
    source.append(
        "const unsigned ct_event_stage_count=sizeof(ct_event_stages)/sizeof(ct_event_stages[0]);\n"
    )
    subs = text.load_dict(rom)
    scenes = []
    tables = {}
    choices = {}
    all_ops = set()
    sprite_ids = set(range(7))
    for scene in SCENES:
        h = rom[0x360000 + scene * 14 : 0x360000 + scene * 14 + 14]
        index = h[8] | (h[9] << 8)
        objects, body = script.load_script(rom, index)
        if not 0 < len(objects) <= 64:
            raise ValueError("Invalid actor count")
        for obj in objects:
            # Some shipped optional functions point exactly one past the
            # packet's final instruction. Preserve that source pointer: the
            # bounded VM parks it without reading beyond the original body.
            # The manifest/audit keep these empty-tail entries explicit.
            if any(p < 0 or p > len(body) for p in obj):
                raise ValueError("Invalid function pointer")
        source.append(
            carray("event_functions_%d" % scene, "uint16_t", [n for o in objects for n in o])
        )
        source.append(carray("event_body_%d" % scene, "uint8_t", list(body)))
        p = 0
        table_refs = set()
        text_refs = set()
        scene_sprites = set()
        ops = {}
        scene_choices = {}
        while p < len(body):
            op = body[p]
            length = script.op_len(body, p)
            if p + length > len(body):
                raise ValueError("Instruction overruns body")
            ops[op] = ops.get(op, 0) + 1
            all_ops.add(op)
            if op in (0x80, 0x81, 0x82, 0x83):
                sprite_id = body[p + 1] + (7 if op == 0x82 else 256 if op == 0x83 else 0)
                sprite_ids.add(sprite_id)
                scene_sprites.add(sprite_id)
            if op in PC_LOADS:
                scene_sprites.add(PC_LOADS[op])
            if op == 0xB8:
                ptr = int.from_bytes(body[p + 1 : p + 4], "little") - 0xC00000
                if not 0 <= ptr < len(rom) - 512:
                    raise ValueError("Bad text table")
                table_refs.add(ptr)
            if op in (0xBB, 0xC0, 0xC1, 0xC2, 0xC3, 0xC4):
                text_refs.add(body[p + 1])
            if op in (0xC0, 0xC3, 0xC4):
                scene_choices.setdefault(body[p + 1], set()).add(body[p + 2])
            p += length
        for table in table_refs:
            for idx, flags in scene_choices.items():
                choices.setdefault((table, idx), set()).update(flags)
            for idx in text_refs:
                ptr = table + idx * 2
                start = (table & 0xFF0000) | int.from_bytes(rom[ptr : ptr + 2], "little")
                # '\x02' marks an original indented line break (codes 06/08/0A);
                # the field window draws it as the original three-space indent.
                s = text.decode_string(rom, start, subs, pb="\f", namesub=True, ind="\x02")
                if len(s) > 1800:
                    raise ValueError("Dialogue too long")
                tables[table, idx] = s
        scenes.append(
            dict(
                scene=scene,
                script=index,
                actor_count=len(objects),
                bytecode_size=len(body),
                sha256=hashlib.sha256(body).hexdigest(),
                opcodes={"%02X" % op: n for op, n in sorted(ops.items())},
                tables=sorted(table_refs),
                text_indices=sorted(text_refs),
                sprite_ids=sorted(scene_sprites),
                tail_function_entries=[
                    (i, j)
                    for i, functions in enumerate(objects)
                    for j, pointer in enumerate(functions)
                    if pointer == len(body)
                ],
            )
        )
    snes = {key: snes_message(key, value, choices.get(key, ())) for key, value in tables.items()}
    story_text = StoryText(scenes)
    tables = {
        key: story_text.message(
            *key, ds_names.rename_text(reword(*key, value)), choices.get(key, ())
        )
        for key, value in tables.items()
    }
    story_text.report(len(tables))
    tables.update(visit_rooms.text_records())
    source.append(
        "const EventProgram event_programs[] = {\n"
        + ",\n".join(
            "{%d,%d,%d,%d,event_functions_%d,event_body_%d}"
            % (
                s["scene"],
                s["script"],
                s["bytecode_size"],
                s["actor_count"],
                s["scene"],
                s["scene"],
            )
            for s in scenes
        )
        + "\n};\nconst unsigned event_program_count=sizeof(event_programs)/sizeof(event_programs[0]);\n"
    )
    source.append(catalog_c(tables, snes, display_string, carray))
    (out / "event-dialogue-snes.json").write_text(
        json.dumps({"%06X:%02X" % k: v for k, v in snes.items()}, indent=2) + "\n"
    )
    original_items = text.item_names(rom)
    names = ds_names.rename_table("item", original_items)
    source.append(
        "const char *const event_snes_item_names[] = {\n"
        + ",\n".join(cstring(ds_names.grandleon(s)) for s in original_items)
        + "\n};\n"
    )
    source.append(
        "const char *const event_item_names[] = {\n"
        + ",\n".join(cstring(s) for s in names)
        + "\n};\n"
    )
    # C0:20F2's treasure message table, selected by 0154 bit5. Keep the
    # original item/number substitution tokens used by the ordinary textbox.
    treasure_messages = []
    for i in range(3):
        at = 0x1EFF00 + i * 2
        pointer = 0x1E0000 + int.from_bytes(rom[at : at + 2], "little")
        treasure_messages.append(
            ds_names.rename_text(
                text.decode_string(rom, pointer, subs, pb="\f", namesub=True, ind="\x02")
            )
        )
    source.append(
        "const char *const event_treasure_messages[3] = {\n"
        + ",\n".join(cstring(s) for s in treasure_messages)
        + "\n};\n"
    )
    # C0:5D37/5D50 templates copied to7F:3700/3720/3740/3760 by the engine.
    # D9 patches each scatter destination; DA returns followers at speed40.
    # C0:5D68 is the push script at 7F:3780 (96 tile x, tile y; FF 9D; 00):
    # C0:31B1 writes the target tile into it and runs it on the pushed object.
    party_code = bytearray(136)
    party_code[:25] = rom[0x5D37:0x5D50]
    for at in (32, 64, 96):
        party_code[at : at + 25] = rom[0x5D50:0x5D69]
    party_code[128:134] = rom[0x5D68:0x5D6E]
    source.append(
        "const uint8_t event_party_code[136] = {" + ",".join(map(str, party_code)) + "};\n"
    )
    source.append(
        "const uint8_t event_random_table[256] = {"
        + ",".join(str(v) for v in rom[0xFE00:0xFF00])
        + "};\n"
    )
    source.append(
        "const uint8_t event_mover_table[0x600] = {"
        + ",".join(str(v) for v in rom[0xF300:0xF900])
        + "};\n"
    )
    source.append(
        "const uint8_t event_bit_masks[224] = {" + ",".join(map(str, rom[0xFF20:0x10000])) + "};\n"
    )
    animation_rows = {tuple([0] * 128): "event_animation_idle_row"}
    animation_refs = {}
    for sprite in sorted(sprite_ids):
        ticks = tuple(
            sum(duration for _, duration in sprites.build_anim(rom, sprite, action))
            for action in range(128)
        )
        animation_refs[sprite] = animation_rows.setdefault(ticks, f"event_animation_row_{sprite}")
    for ticks, name in animation_rows.items():
        source.append(
            f"static const uint16_t {name}[128] = {{" + ",".join(map(str, ticks)) + "};\n"
        )
    source.append(
        "const uint16_t *const event_animation_ticks[512] = {\n"
        + ",\n".join(
            animation_refs.get(sprite, "event_animation_idle_row") for sprite in range(512)
        )
        + "\n};\n"
    )
    source.append(
        "const uint16_t event_sprite_palette_keys[512] = {\n"
        + ",\n".join(
            "[%d]=%d" % (sid, sprites.read_header(rom, sid)["palette"])
            for sid in sorted(sprite_ids)
        )
        + "\n};\n"
    )
    catalogues = []
    for shop in range(24):
        items = restored_items.shop_items(rom, shop)
        count = len(items)
        items += [0] * (32 - count)
        catalogues.append("{%d,{%s}}" % (count, ",".join(map(str, items))))
    source.append(
        "const EventShopCatalog event_shops[24] = {\n" + ",\n".join(catalogues) + "\n};\n"
    )
    source.append(restored_items.c_tables())
    # Original item class records C2/88AD, FF:CF0E bases / FF:CF18 strides.
    bases = [int.from_bytes(rom[0x3FCF0E + c * 2 : 0x3FCF10 + c * 2], "little") for c in range(5)]
    strides = list(rom[0x3FCF18:0x3FCF1D])
    limits = [0x5A, 0x7B, 0x94, 0xBC]
    starts = [0, 0x5A, 0x7B, 0x94, 0xBC]
    records = []
    for item in range(256):
        if item >= 0xF2:
            records.append("{0,0,0,4}")
            continue
        cls = sum(item >= lim for lim in limits)
        rec = 0x0C0000 + ((bases[cls] + (item - starts[cls]) * strides[cls]) & 0xFFFF)
        price = int.from_bytes(rom[rec + 1 : rec + 3], "little")
        flags = rom[rec] & 0x1E
        equip = rom[rec + 3] if cls < 4 else 0
        records.append("{%d,%d,%d,%d}" % (price, flags, equip, cls))
    source.append("const EventItemInfo event_items[256] = {\n" + ",\n".join(records) + "\n};\n")
    (out / "events.c").write_text("".join(source), encoding="ascii")
    (out / "visit_room_assets.c").write_text(visit_rooms.generate_c(carray, rom), encoding="ascii")
    packet_catalog = census(rom)
    missing = {r["index"] for r in packet_catalog if r["status"] == "usable"} - {
        s["script"] for s in scenes
    }
    if missing:
        raise ValueError("Usable original script packets omitted: " + str(sorted(missing)))
    manifest = {
        "rom_sha256": ROM_SHA256,
        "source": "original script pointers @3CF9F0; original text dictionary @1EFA00",
        "decoder_commit": "9dcdf6261fa1b85ad282bfa82222350008633032",
        "scenes": scenes,
        "dialogue_records": len(tables),
        "opcodes": ["%02X" % n for n in sorted(all_ops)],
        "packet_catalog": packet_catalog,
        "memory_contract": CONTRACT,
    }
    (out / "events-manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    (out / "event-dialogue.json").write_text(
        json.dumps({"%06X:%02X" % k: v for k, v in tables.items()}, indent=2) + "\n"
    )
    return manifest


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--rom", type=Path, default=snes_rom())
    parser.add_argument("--out", type=Path, default=ROOT / "build/generated")
    args = parser.parse_args()
    m = extract(read_rom(args.rom), args.out)
    print(
        "Extracted %d original event programs and %d dialogue records"
        % (len(m["scenes"]), m["dialogue_records"])
    )
