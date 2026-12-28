"""Index the supplied DS Arena field, monster records and wireless text."""

import json
from pathlib import Path
import struct
import textwrap

from dream_sprite_assets import decode_cells, decode_sequences, palette_colors
from extract_nds_assets import ROOT, sha256, write_json
from extract_assets import read_rom
from extract_battle_animation_assets import object_effect_sheet
from gfx import decode_tiles
from nds_events import DISPATCH_OFFSET, OVERLAY_SHA256, decode_script
from item_details import item_details, item_line
from nds_items import packed_to_linear
from nds_program import ARM9_DECODED_SHA256
from nds_runtime_assets import ARENA_EQUIPMENT_GUIDE, item_discovery_map, unpack_lz10


ARENA_SCENE = 667
END_OF_TIME = 464
ARENA_MONSTERS = 64
MONSTER_BYTES = 0x1090
ARENA_DIALOGUE_BANK = 32
MESSAGE_TABLE = 0x563F4
MESSAGE_NAMES = ("comu0", "wireless1", "wireless2", "wireless_mon", "wireless_mon2", "wireless_tec")
ARENA_OVERLAY_SHA256 = "ddc753b83b67fec67ae1b42925b7ebb47b92e1b2cd450685e33389dbc0ec41cb"
ARENA_OVERLAY_BASE = 0x021216E0
ARM9_BASE = 0x02000000
# Rows of the wireless1 table that describe training with each supply, then in each era.
TRAINING_ITEM_LINES = 88
TRAINING_ERA_LINES = 96
# Letters across the training pages, in the menu font.
TRAINING_LINE_LETTERS = 34


def source_calls(script, expected):
    by_pc = {row["file_offset"]: row for row in script["instructions"]}
    calls = {}
    for name, pc, opcode in expected:
        row = by_pc[pc]
        if row["raw_hex"] != opcode:
            raise ValueError(f"Unexpected Arena binding at {pc:04X}")
        calls[name] = row
    return calls


def pointed_rows(program, base, pointer, rows, row_format):
    (address,) = struct.unpack_from("<I", program, pointer - base)
    stride = struct.calcsize(row_format)
    return address, [
        struct.unpack_from(row_format, program, address - base + row * stride)
        for row in range(rows)
    ]


def prize_table(arm9, address):
    prizes = []
    offset = address - ARM9_BASE
    while True:
        weight, item = struct.unpack_from("<HH", arm9, offset)
        if weight == 0xFFFF:
            return dict(address=address, entries=prizes)
        if not 0 < weight <= 100:
            raise ValueError(f"Invalid prize weight at {offset + ARM9_BASE:08X}")
        prizes.append(dict(weight=weight, item=item))
        offset += 4


def solo_data(arm9, overlay):
    roster = []
    for tier in range(6):
        pointers = struct.unpack_from("<4I", arm9, 0x6512C + 16 * tier)
        tier_roster = []
        for address in pointers:
            offset = address - ARM9_BASE
            count = arm9[offset]
            if not 0 < count <= 8:
                raise ValueError("Unexpected solo opponent roster size")
            tier_roster.append(list(arm9[offset : offset + count + 1]))
        roster.append(tier_roster)
    _, profiles = pointed_rows(overlay, ARENA_OVERLAY_BASE, 0x0213CDF0, 28, "<6H")
    _, modifiers = pointed_rows(overlay, ARENA_OVERLAY_BASE, 0x0213CE04, 9, "<10h")
    _, ai = pointed_rows(overlay, ARENA_OVERLAY_BASE, 0x0213CE18, 16, "<H8B")
    (trust_address,) = struct.unpack_from("<I", arm9, 0x4CD70)
    win_ptr, wins = pointed_rows(arm9, ARM9_BASE, 0x0204CD78, 1, "<6I")
    loss_ptr, losses = pointed_rows(arm9, ARM9_BASE, 0x0204CD80, 1, "<6I")
    (challenger,) = struct.unpack_from("<I", arm9, 0x4CD7C)
    return dict(
        roster=roster,
        profile_table=0x02148BF8,
        profiles=profiles,
        modifiers=modifiers,
        ai=ai,
        trust=list(arm9[trust_address - ARM9_BASE :][:4]),
        win_pointer_table=win_ptr,
        loss_pointer_table=loss_ptr,
        prizes=[
            [prize_table(arm9, address) for address in row]
            for row in (wins[0], losses[0], (challenger,))
        ],
    )


def shop_data(arm9, overlay, script):
    (stock_address,) = struct.unpack_from("<I", overlay, 0x0213F714 - ARENA_OVERLAY_BASE)
    stock = list(struct.unpack_from("<9H", overlay, stock_address - ARENA_OVERLAY_BASE))
    if stock != [*range(0x4014, 0x401C), 0]:
        raise ValueError("Unexpected Arena shop stock")
    (price_address,) = struct.unpack_from("<I", arm9, 0x0204039C - ARM9_BASE)
    records = []
    for packed in stock[:-1]:
        address = price_address + (packed & 0xFFF) * 6
        raw = arm9[address - ARM9_BASE : address - ARM9_BASE + 6]
        flags, _, price, _ = struct.unpack("<BBHH", raw)
        records.append(
            dict(packed_id=packed, address=address, flags=flags, price=price, raw_hex=raw.hex())
        )
    native_items = item_discovery_map(read_rom())
    categories = (
        (0, 111, 0x02040354, 8),
        (111, 50, 0x02040364, 8),
        (161, 39, 0x02040374, 8),
        (259, 43, 0x0204039C, 6),
    )
    sell_prices = [0xFFFF] * len(native_items)
    sell_records = []
    for item, linear in enumerate(native_items):
        if item == 0:
            continue
        for base, count, pointer, stride in categories:
            if not base <= linear < base + count:
                continue
            (address,) = struct.unpack_from("<I", arm9, pointer - ARM9_BASE)
            address += (linear - base) * stride
            raw = arm9[address - ARM9_BASE : address - ARM9_BASE + stride]
            (price,) = struct.unpack_from("<H", raw, 2)
            if not raw[0] & 4:
                sell_prices[item] = price // 2
            sell_records.append(
                dict(
                    native_item=item,
                    guide_item=linear,
                    address=address,
                    flags=raw[0],
                    price=price,
                    raw_hex=raw.hex(),
                )
            )
            break
    return dict(
        stock_address=stock_address,
        item_table=price_address,
        records=records,
        native_sell_prices=sell_prices,
        native_sell_records=sell_records,
        field_calls=source_calls(script, (("open_shop", 0x0956, "c80a"),)),
        stock_loader="overlay13:0213F600",
        price_getter="ARM9:0204038C",
        price_reader="overlay13:02144924",
        buy_multiplier="overlay13:02144CB8",
        sell_filter="overlay13:02144D3C",
        inventory_loader="overlay13:0213F718",
        sell_categories=[4, 0, 2, 1],
    )


def training_c(manifest, arm9, overlay, root):
    training = manifest["training"]
    lines = ["const CtArenaSpecies ct_arena_species[64] = {", "    {0},"]
    # ARM9:0204CE5C initializes the nine stable stat records in this order.
    stat_order = (0, 1, 4, 7, 6, 2, 3, 5, 8)
    for row in manifest["monsters"]:
        record = row["stable_record"]
        if not record:
            continue
        stats = ", ".join(str(row["stat_record"][index]) for index in stat_order)
        techs = ", ".join(map(str, (record[9], record[10], record[8], record[7])))
        lines.append(
            f"    {{{json.dumps(row['name'])}, {{{stats}}}, "
            f"{record[5] & 255}, {record[11] & 255}, {record[6]}, {{{techs}}}}},"
        )
    lines.append("};")

    def table(name, ctype, dimensions, values):
        def initializer(value):
            if isinstance(value, (list, tuple)):
                return "{" + ", ".join(map(initializer, value)) + "}"
            return str(value)

        lines.append(f"const {ctype} ct_arena_{name}{dimensions} = {initializer(values)};")

    for name, count in (("class", 4), ("era", 5), ("item", 8)):
        table(f"{name}_deltas", "int8_t", f"[{count}][9]", training[f"{name}_deltas"])
    for name, pointer in (
        ("promote_smidge", 0x0204D918),
        ("promote_initiate", 0x0204D91C),
        ("rebirth", 0x0204D924),
    ):
        table(name, "uint8_t", "[4][5]", pointed_rows(arm9, ARM9_BASE, pointer, 4, "<5B")[1])
    table(
        "promote_veteran",
        "uint8_t",
        "[5]",
        pointed_rows(arm9, ARM9_BASE, 0x0204D920, 1, "<5B")[1][0],
    )
    transform = pointed_rows(arm9, ARM9_BASE, 0x0204DD0C, 60, "<3B")[1]
    table(
        "transform",
        "uint8_t",
        "[3][4][5][3]",
        [
            [transform[start + elem * 5 : start + (elem + 1) * 5] for elem in range(4)]
            for start in range(0, 60, 20)
        ],
    )
    used_techs = {
        row["stable_record"][i]
        for row in manifest["monsters"]
        if row["stable_record"]
        for i in (6, 7, 8, 9, 10)
    }
    lines.append("const uint8_t ct_arena_tech_elements[256] = {")
    (tech_at,) = struct.unpack_from("<I", overlay, 0x0213CDDC - ARENA_OVERLAY_BASE)
    for tech in sorted(used_techs):
        lines.append(f"    [{tech}] = {overlay[tech_at - ARENA_OVERLAY_BASE + tech * 8 + 4]},")
    lines.append("};")
    lines.append("const uint8_t ct_arena_tech_power[256] = {")
    for tech in sorted(used_techs):
        lines.append(f"    [{tech}] = {overlay[tech_at - ARENA_OVERLAY_BASE + tech * 8 + 6]},")
    lines.append("};")
    lines.append("const uint8_t ct_arena_tech_ailment[256] = {")
    for tech in sorted(used_techs):
        lines.append(f"    [{tech}] = {overlay[tech_at - ARENA_OVERLAY_BASE + tech * 8 + 5]},")
    lines.append("};")

    solo = manifest["solo"]
    table("solo_roster", "uint8_t", "[6][4][9]", solo["roster"])
    table(
        "solo_modifiers",
        "int16_t",
        "[9][9]",
        [[row[index + 1] for index in stat_order] for row in solo["modifiers"]],
    )
    table(
        "solo_profiles",
        "CtArenaSoloProfile",
        "[4][7]",
        [
            [
                (row[3], row[4] & 255, row[4] >> 8, row[5] & 255)
                for row in solo["profiles"][start : start + 7]
            ]
            for start in range(0, 28, 7)
        ],
    )
    table("solo_ai", "uint8_t", "[16][8]", [row[1:] for row in solo["ai"]])
    table("solo_trust", "uint8_t", "[4]", solo["trust"])
    table("tier_fees", "uint16_t", "[6]", [row["fee"] for row in manifest["solo_tiers"]])
    table("supply_prices", "uint16_t", "[8]", [row["price"] for row in manifest["shop"]["records"]])
    table("shop_sell_prices", "uint16_t", "[256]", manifest["shop"]["native_sell_prices"])
    groups = training["prize_groups"] + solo["prizes"]
    training_rewards = {
        p["item"] for row in training["prize_groups"] for group in row for p in group["entries"]
    }
    match_rewards = {p["item"] for row in solo["prizes"] for group in row for p in group["entries"]}
    rewards = sorted(training_rewards) + sorted(match_rewards - training_rewards)
    if len(rewards) > 255:
        raise ValueError("Arena reward index exceeds saved width")
    reward_index = {item: index + 1 for index, item in enumerate(rewards)}
    names = json.loads((root / "items.json").read_text())["entries"]
    lines.append("const char *const ct_arena_supply_descriptions[CT_ARENA_SUPPLY_COUNT] = {")
    for index in range(279, 287):
        description = names[index]["description"]["text"].replace("<GLYPH_72>", "x")
        lines.append(f"    {json.dumps(description)},")
    lines.append("};")
    guidance = manifest["messages"]["wireless1"]["rows"]
    for name, count, first in (
        ("item", "CT_ARENA_SUPPLY_COUNT", TRAINING_ITEM_LINES),
        ("era", "CT_ARENA_ERAS", TRAINING_ERA_LINES),
    ):
        size = len(training[f"{name}_deltas"])
        lines.append(f"const char *const ct_arena_training_{name}_lines[{count}] = {{")
        lines.extend(
            f"    {json.dumps(textwrap.fill(row['text'], TRAINING_LINE_LETTERS))},"
            for row in guidance[first : first + size]
        )
        lines.append("};")
    lines.append("const char *const ct_arena_supply_lines[CT_ARENA_SUPPLY_COUNT] = {")
    for index in range(279, 287):
        name = names[index]["name"]["text"].removeprefix("<GLYPH_3E>")
        line = item_line(name, item_details(index), names[index]["description"]["text"])
        lines.append(f"    {json.dumps(line)},")
    lines.append("};")
    native = {linear: item for item, linear in enumerate(item_discovery_map(read_rom()))}
    # ARM9 equipment getters 02040314, 02040328 and 020403EC.
    _, helms = pointed_rows(arm9, ARM9_BASE, 0x02040324, 29, "<3B")
    _, helm_masks = pointed_rows(arm9, ARM9_BASE, 0x02040494, 29, "<8B")
    _, accessories = pointed_rows(arm9, ARM9_BASE, 0x02040334, 49, "<4B")
    _, accessory_masks = pointed_rows(arm9, ARM9_BASE, 0x02040498, 49, "<6B")
    effects = (
        "CT_ARENA_GEAR_TIARA",
        "CT_ARENA_GEAR_ARCANA",
        "CT_ARENA_GEAR_LIGHT",
        "CT_ARENA_GEAR_WATER",
        "CT_ARENA_GEAR_FIRE",
        "CT_ARENA_GEAR_SHADOW",
        "CT_ARENA_GEAR_PHYSICAL",
    )
    lines.append("const CtArenaEquipment ct_arena_equipment[CT_ARENA_GEAR_COUNT] = {")
    for index, (guide, effect) in enumerate(zip(ARENA_EQUIPMENT_GUIDE, effects, strict=True)):
        slot = 0x2A + index
        helm = index == 0
        name = names[guide]["name"]["text"].removeprefix("<GLYPH_3E>")
        mask = helm_masks[28][4] if helm else accessory_masks[slot][4]
        power = helms[28][0] if helm else 0
        # Overlay 03:021297A0 compares the Arcana roll with 10, inclusively.
        chance = 0 if helm else 11 if index == 1 else accessories[slot][3]
        description = names[guide]["description"]["text"]
        line = item_line(name, item_details(guide), description)
        lines.append(
            f"    {{{json.dumps(name)}, {json.dumps(line)}, "
            f"{2 if helm else 3}, {mask}, {power}, {chance}, {effect}}},"
        )
    lines.append("};")
    lines.extend(("const CtArenaReward ct_arena_rewards[] = {", "    {0},"))
    for packed in rewards:
        linear = packed_to_linear(packed, (0, 111, 161, 200, 259, 302), (111, 50, 39, 59, 43, 45))
        gba_item = native.get(linear, 0)
        name = names[linear]["name"]["text"].removeprefix("<GLYPH_3E>")
        if not (gba_item or 0x4014 <= packed <= 0x401B):
            raise ValueError(f"Unmapped Arena reward: {packed:04X}")
        lines.append(f"    {{{packed}, {linear}, {gba_item}, {json.dumps(name)}}},")
    lines.append("};")
    addresses = {}
    for row in groups:
        for group in row:
            address = group["address"]
            if address in addresses:
                continue
            label = addresses[address] = f"ct_arena_prize_{address:x}"
            values = [f"{{{p['weight']}, {reward_index[p['item']]}}}" for p in group["entries"]]
            lines.append(
                f"static const CtArenaPrize {label}[] = {{" + ", ".join(values + ["{0, 0}"]) + "};"
            )
    lines.append("const CtArenaPrize *const ct_arena_training_prizes[4][5] = {")
    lines.extend(
        "    {" + ", ".join(addresses[group["address"]] for group in row) + "},"
        for row in training["prize_groups"]
    )
    lines.append("};")
    lines.append("const CtArenaPrize *const ct_arena_solo_prizes[2][6] = {")
    lines.extend(
        "    {" + ", ".join(addresses[group["address"]] for group in row) + "},"
        for row in solo["prizes"][:2]
    )
    lines.append("};")
    lines.append(
        f"const CtArenaPrize *const ct_arena_challenger_prizes = {addresses[solo['prizes'][2][0]['address']]};"
    )
    return lines


def cheer_heart_c(rom):
    """The small and the large heart that Charm throws on the SNES, with their colours."""
    sheet, first_cell, size, sheet_tiles = 5, 1, 16, 16
    palette_table, palette_row, first_color, colors = 0x114400, 0x18, 9, 7
    tiles = list(decode_tiles(object_effect_sheet(rom, sheet), 4))
    lines = []
    for cell in range(2):
        pixels = [
            tiles[(first_cell + cell) * 2 + x // 8 + y // 8 * sheet_tiles][y % 8 * 8 + x % 8]
            for y in range(size)
            for x in range(size)
        ]
        packed = ",".join(
            str(low | high << 4) for low, high in zip(pixels[::2], pixels[1::2], strict=True)
        )
        lines.append(
            f"static const uint8_t arena_heart_{cell}[] __attribute__((aligned(4))) = {{{packed}}};"
        )
    lines.append("const CtArenaArtFrame ct_arena_heart_art[2] = {")
    lines.extend(
        f"    {{arena_heart_{cell}, {size}, {size}, {-size // 2}, {-size}, 0}},"
        for cell in range(2)
    )
    lines.append("};")
    values = struct.unpack_from(f"<{colors}H", rom, palette_table + palette_row * colors * 2)
    lines.append(
        "const uint16_t ct_arena_heart_palette[16] = {"
        + ", ".join(map(str, [0] * first_color + [value & 0x7FFF for value in values]))
        + "};"
    )
    return lines


def arena_art_c(manifest, source):
    """Retain the bridge colours and native Arena cell banks at source scale."""
    lines = []
    arrays = {}

    def array(name, kind, data):
        key = kind, tuple(data)
        if key in arrays:
            return arrays[key]
        arrays[key] = name
        values = ",".join(map(str, data))
        lines.append(f"const {kind} {name}[] __attribute__((aligned(4))) = {{{values}}};")
        return name

    paths = ("bridge_battle_ncg.bin", "bridge_Battle_nsc.bin", "wireless_battle_ncl.bin")
    graphics, layout, palette = (unpack_lz10(source("wireless/bg/" + path)) for path in paths)
    colors = struct.unpack_from("<128H", palette, 8)
    bridge = bytearray()
    bridge_colors = {}
    # All 128 bridge rows reach behind the bottom battler panels.
    for y in range(128):
        for x in range(8, 248):
            (entry,) = struct.unpack_from("<H", layout, 12 + 2 * ((y // 8) * 32 + x // 8))
            sx = x % 8 ^ (7 if entry & 0x400 else 0)
            sy = y % 8 ^ (7 if entry & 0x800 else 0)
            color = colors[graphics[8 + (entry & 1023) * 64 + sy * 8 + sx]]
            bridge.append(177 + bridge_colors.setdefault(color, len(bridge_colors)))
    if len(bridge_colors) > 47:
        raise ValueError("Bridge palette overlaps the menu hand")
    array("ct_arena_bridge", "uint8_t", bridge)
    array(
        "ct_arena_bridge_palette", "uint16_t", list(bridge_colors) + [0] * (47 - len(bridge_colors))
    )

    def sprite(name, root, numbers):
        data = [unpack_lz10(source(f"{root}.{ext}")) for ext in ("NCGR", "NCER", "NANR")]
        cells = decode_cells(*data[:2], transfers=True)
        sequences = decode_sequences(data[2], len(cells["frames"]), translations=True)
        width = cells["width"]
        labels = {}
        chosen = [sequences[number] for number in numbers]
        for seq in chosen:
            for index in seq["cells"]:
                if index in labels:
                    continue
                left, top, right, bottom = cells["bounds"][4 * index : 4 * index + 4]
                right += (right - left) & 1
                pixels = cells["frames"][index]
                packed = [
                    (pixels[y * width + x] if x < width else 0)
                    | ((pixels[y * width + x + 1] if x + 1 < width else 0) << 4)
                    for y in range(top, bottom)
                    for x in range(left, right, 2)
                ]
                label = array(f"arena_cell_{name}_{index}", "uint8_t", packed or [0])
                labels[index] = (
                    label,
                    right - left,
                    bottom - top,
                    left - cells["anchor_x"],
                    top - cells["anchor_y"],
                )
        for number, seq in enumerate(chosen):
            label = f"arena_frames_{name}_{number}"
            lines.append(f"static const CtArenaArtFrame {label}[] = {{")
            for index, duration, (dx, dy) in zip(
                seq["cells"], seq["durations"], seq["offsets"], strict=True
            ):
                data, w, h, x, y = labels[index]
                lines.append(f"    {{{data}, {w}, {h}, {x + dx}, {y + dy}, {duration}}},")
            lines.append("};")
            seq["label"] = label
        return [
            f"    {{{seq['label']}, {len(seq['cells'])}, {sum(seq['durations'])}}},"
            for seq in chosen
        ]

    # Overlay 13:0213CE20 indexes the class at +2 and the palette at +4.
    used = [row["stable_record"] for row in manifest["monsters"] if row["name"]]
    for monster_class in sorted({record[1] for record in used}):
        rows = sprite(monster_class, f"Chara_Trans/obj_cmu_mon_{monster_class:02d}", range(7))
        lines.append(
            f"static const CtArenaArtSequence arena_class_{monster_class}[CT_ARENA_ART_SEQUENCES] = {{"
        )
        lines.extend((*rows, "};"))
    # Overlay 13:021455CC lists the animations of blinded, confused and slowed;
    # 021481A8 and 02148190 name their cells and colours.
    rows = sprite("ailment", "Chara_Trans/Chara_0180", (10, 19, 23))
    lines.extend(
        ("const CtArenaArtSequence ct_arena_ailment_art[CT_ARENA_AILMENTS] = {", *rows, "};")
    )
    ailment_colors = palette_colors(unpack_lz10(source("Chara/ObjPlt_0218.NCLR")))[:16]
    array("ct_arena_ailment_palette", "uint16_t", ailment_colors)
    lines.extend(cheer_heart_c(read_rom()))
    bindings = []
    for species, monster_class, palette_index, *_ in used:
        data = unpack_lz10(source(f"Chara/ObjPlt_{palette_index:04d}.NCLR"))
        label = array(f"arena_palette_{palette_index}", "uint16_t", palette_colors(data))
        bindings.append(f"    [{species}] = {{arena_class_{monster_class}, {label}}},")
    lines.extend(("const CtArenaArtMonster ct_arena_art_monsters[64] = {", *bindings, "};"))
    return lines


def extract(out: Path = ROOT / "build/generated/nds") -> dict:
    programs = ROOT / "build/re/nds"
    arm9 = (programs / "arm9-decoded.bin").read_bytes()
    field = (programs / "overlay_04-decoded.bin").read_bytes()
    arena = (programs / "overlay_13-decoded.bin").read_bytes()
    for data, expected in (
        (arm9, ARM9_DECODED_SHA256),
        (field, OVERLAY_SHA256),
        (arena, ARENA_OVERLAY_SHA256),
    ):
        if sha256(data) != expected:
            raise ValueError("Unexpected DS program identity")

    inventory = {row["path"]: row for row in json.loads((out / "filesystem.json").read_text())}

    def verified(path):
        source = inventory[path]
        contents = (out / "nitrofs" / path).read_bytes()
        if len(contents) != source["size"] or sha256(contents) != source["sha256"]:
            raise ValueError(f"Unexpected source asset {path}")
        return source, contents

    scenes = json.loads((out / "scene-decoding.json").read_text())["scenes"]
    scene = next(row for row in scenes if row["scene_id"] == ARENA_SCENE)
    map_source, _ = verified(scene["map_source"]["path"])
    script_source, body = verified(scene["script_source"]["path"])
    handlers = struct.unpack_from("<256I", field, DISPATCH_OFFSET)
    script = decode_script(body, script_source, handlers)
    if script["unresolved"] or script["message_bank_candidates"] != [ARENA_DIALOGUE_BANK]:
        raise ValueError("Unexpected Arena field program")

    end_of_time = next(row for row in scenes if row["scene_id"] == END_OF_TIME)
    entry_source, entry_body = verified(end_of_time["script_source"]["path"])
    entry_script = decode_script(entry_body, entry_source, handlers)
    entry_actor = entry_script["actor_function_file_offsets"][37]
    if entry_actor[0] != 0x1A39:
        raise ValueError("Unexpected Arena entrance actor")
    entrance = source_calls(
        entry_script,
        (
            ("availability_bit", 0x1A3A, "6e0f010674"),
            ("chapter_test", 0x1A3F, "184d03"),
            ("tile_x", 0x1A4B, "12091b005f"),
            ("tile_y", 0x1A50, "120a10005a"),
            ("choice", 0x1A7E, "c3ff000b"),
            ("set_arrival_flag", 0x1A93, "45000e"),
            ("destination", 0x1A96, "dd9b0201020d"),
            ("handoff", 0x1AA1, "ff82"),
        ),
    )
    field_calls = source_calls(
        script,
        (
            ("stable_refresh", 0x0361, "fd00"),
            ("dialogue_bank", 0x0367, "b820"),
            ("iris_start", 0x09D6, "ff90a0a81e"),
            ("iris_restart", 0x09EA, "ff90a0a81e"),
            ("iris_stop", 0x09F2, "ff91"),
            ("first_exit_mode_test", 0x0A54, "6e0e020628"),
            ("first_title_prompt", 0x0A59, "c0200006"),
            ("first_title_return", 0x0A79, "fd01"),
            ("first_field_prompt", 0x0A80, "c01f0006"),
            ("first_field_destination", 0x0A9F, "ddd001011b10"),
            ("first_field_handoff", 0x0AAB, "ff82"),
            ("second_exit_mode_test", 0x0B49, "6e0e020629"),
            ("second_title_prompt", 0x0B4E, "c0200006"),
            ("second_title_return", 0x0B6E, "fd01"),
            ("second_field_prompt", 0x0B76, "c01f0006"),
            ("second_field_destination", 0x0B95, "ddd001011b10"),
            ("second_field_handoff", 0x0BA1, "ff82"),
        ),
    )
    services = dict(
        stable_init=dict(
            handler="ARM9:0204C6F4",
            caller="ARM9:020298D0",
            cleared_bytes=0x8C,
            initial_flag_offset=0x5F,
            initial_flag_mask=2,
        ),
        stable_refresh=dict(
            handler="overlay04:02127634",
            callback="ARM9:0204CB1C",
            state_address=0x020FD770,
            field_species_address=0x02074596,
            completion_test=dict(
                clock="ARM9:0202CA08",
                state_offset=4,
                pending_value=2,
                threshold_offset=0x68,
                ready_offset=0x8C,
            ),
        ),
        title_return=dict(
            handler="overlay04:02127634",
            mode_global=0x020708EC,
            mode_value=0xFD,
            state_getter="ARM9:020322EC",
            cleared_offset=0x64,
        ),
        iris=dict(start="overlay04:0212FA44", stop="overlay04:0212FB18"),
        match_results=dict(
            dispatcher="overlay13:02130004",
            counter_cap=999,
            stat_cap=99,
            paths=[
                dict(
                    result=2, call="overlay13:021300D4", handler="ARM9:0204CC10", stable_mode=0x0C
                ),
                dict(
                    result=3, call="overlay13:02130148", handler="ARM9:0204CD8C", stable_mode=0x0D
                ),
            ],
        ),
    )

    adoption = []
    for species, actor_pc in enumerate((0x0BE5, 0x0C6F, 0x0CF1, 0x0D73)):
        calls = source_calls(
            script,
            (
                ("field_actor", actor_pc, f"83{0x45 + species:02x}01{species:02x}"),
                ("confirm", actor_pc + 0x15, f"c3{66 + species:02x}000b"),
                ("store_species", actor_pc + 0x27, f"3a{species + 1:02x}0b"),
                ("set_adopted_bit", actor_pc + 0x2A, "45020e"),
                ("confirmation_text", actor_pc + 0x30, "bb0800"),
            ),
        )
        adoption.append(dict(species=species, calls=calls))

    messages = {}
    for relative_index, name in enumerate(MESSAGE_NAMES):
        catalog_index = ARENA_DIALOGUE_BANK + 27 + relative_index
        (pointer,) = struct.unpack_from("<I", arm9, MESSAGE_TABLE + catalog_index * 8)
        start = pointer - 0x02000000
        path = f"msg/big/{name}.msg"
        if arm9[start : arm9.index(0, start)].decode("ascii") != "/" + path:
            raise ValueError(f"Unmatched Arena message table {name}")
        source, _ = verified(path)
        table = json.loads((out / "messages" / f"{name}.json").read_text())
        messages[name] = dict(source=source, catalog_index=catalog_index, rows=table["rows"])

    monsters = []
    species_table, species_rows = pointed_rows(
        arena, ARENA_OVERLAY_BASE, 0x0213CDB8, ARENA_MONSTERS, "<12H"
    )
    stats_table, stat_rows = pointed_rows(
        arena, ARENA_OVERLAY_BASE, 0x0213CDCC, ARENA_MONSTERS, "<10H"
    )
    records_by_asset = {record[3]: record for record in species_rows[1:]}
    for species in range(ARENA_MONSTERS):
        source, contents = verified(f"wireless/MonsDat/wMD_{species:04d}.dat")
        if len(contents) != MONSTER_BYTES:
            raise ValueError(f"Unexpected Arena monster record size for species {species}")
        name = messages["wireless_mon"]["rows"][species]["text"]
        record = records_by_asset.get(species)
        stats = stat_rows[record[4]] if record else None
        if record and (record[0] != species + 1 or stats[0] != record[4]):
            raise ValueError(f"Unexpected Arena stat record for species {species}")
        monsters.append(
            dict(
                species=species,
                name=name,
                source=source,
                stable_record=record,
                stat_record=stats[1:] if stats else None,
            )
        )

    class_table, class_deltas = pointed_rows(arm9, ARM9_BASE, 0x0204CAA8, 4, "<9b")
    era_table, era_deltas = pointed_rows(arm9, ARM9_BASE, 0x0204CAC8, 5, "<9b")
    item_table, item_deltas = pointed_rows(arm9, ARM9_BASE, 0x0204CAF0, 8, "<9b")
    prize_pointer_table, prize_pointers = pointed_rows(arm9, ARM9_BASE, 0x0204DD54, 4, "<5I")
    prize_groups = [[prize_table(arm9, address) for address in row] for row in prize_pointers]
    training_calls = source_calls(
        script,
        (
            ("return_ready", 0x0385, "6e0c80061f"),
            ("stable_menu", 0x095F, "c804"),
            ("release_requested", 0x0961, "6e0c100605"),
            ("training_requested", 0x096A, "6e0c200604"),
            ("departed_dialogue", 0x106A, "c21000"),
            ("mark_away", 0x106D, "45060c"),
            ("clear_departure_request", 0x1070, "46050c"),
            ("returned_dialogue", 0x1081, "bb1100"),
            ("clear_away", 0x1084, "46060c"),
            ("clear_ready", 0x1087, "46070c"),
        ),
    )
    training = dict(
        start="ARM9:0204C750",
        start_dispatch="overlay13:0212CB40",
        settle="ARM9:0204CE5C",
        duration_seconds=600,
        base_random_bounds=[20, 3, 3, 3, 3, 3, 3, 3],
        class_table=class_table,
        class_deltas=class_deltas,
        era_table=era_table,
        era_deltas=era_deltas,
        item_table=item_table,
        item_deltas=item_deltas,
        prize_pointer_table=prize_pointer_table,
        prize_groups=prize_groups,
        prize_picker="ARM9:0204D5FC",
        field_calls=training_calls,
        event_order=[
            dict(kind="class_change", handler="ARM9:0204D684"),
            dict(kind="learn_tech", handler="ARM9:0204D92C"),
            dict(kind="species_change", handler="ARM9:0204DB88"),
            dict(kind="find_item", handler="ARM9:0204DD10"),
        ],
    )

    solo_tiers = []
    for tier, (pc, cost) in enumerate(
        zip(
            (0x0835, 0x0851, 0x086D, 0x0889, 0x08A5, 0x08C1),
            (100, 500, 1000, 3000, 5000, 10000),
            strict=True,
        )
    ):
        amount = struct.pack("<H", cost).hex()
        calls = source_calls(
            script,
            (
                ("check_funds", pc, f"cc{amount}06"),
                ("charge_entry", pc + 4, f"ce{amount}"),
                ("cancel_refund", 0x08FB + 10 * tier, f"cd{amount}"),
            ),
        )
        solo_tiers.append(dict(tier=tier + 1, fee=cost, calls=calls))
    match_menus = source_calls(
        script,
        (
            ("start_solo", 0x08E9, "c806"),
            ("start_wireless", 0x08ED, "c808"),
            ("wireless_settled", 0x08EF, "6e0d800603"),
        ),
    )

    result = dict(
        scene=ARENA_SCENE,
        map_source=map_source,
        script=script,
        entrance=dict(scene=END_OF_TIME, actor=37, source=entry_source, calls=entrance),
        field_calls=field_calls,
        services=services,
        adoption=adoption,
        training=training,
        species_table=species_table,
        stats_table=stats_table,
        solo_tiers=solo_tiers,
        match_menus=match_menus,
        solo=solo_data(arm9, arena),
        shop=shop_data(arm9, arena, script),
        monster_loader="overlay13:0213495C",
        monsters=monsters,
        messages=messages,
        limitations=[
            "Field extents do not establish Arena training or match rules.",
            "The DS wireless menu records define gameplay text, rather than a GBA transport.",
        ],
    )
    write_json(out / "arena-decoding.json", result)
    return result


if __name__ == "__main__":
    manifest = extract()
    print(
        json.dumps(
            dict(
                scene=manifest["scene"],
                monsters=len(manifest["monsters"]),
                instructions=len(manifest["script"]["instructions"]),
            )
        )
    )
