"""The Lost Sanctum: DS rooms with a shorter, self-contained quest line.

The scenes, scripts, maps, chests and enemies are the DS ones. This file holds
what the port changes in them, and why is in docs/lost-sanctum.md:

* scripts are edited as assembly and laid out again (event_relink.py);
* five tower rooms without a chest or an event are bypassed;
* every ordinary fight is recorded so that a cleared one stays cleared;
* four bosses announce their stances and answer fewer blows;
* the added items get native inventory IDs and their DS numbers.

The Dimensional Vortex shares its chest records and item table.
"""

from __future__ import annotations

import json
from collections import defaultdict

from event_relink import Program
from extract_nds_assets import ROOT
from extras_text import clean
from item_details import item_line
from nds_dungeons import script_header

QUESTS = ROOT / "data/lost-sanctum.json"
ENTRANCES = {"sanctum_prehistory": 653, "sanctum_middle_ages": 654}
BYPASSED_ROOMS = (561, 562, 566, 567, 572)
SCENES = tuple(s for s in (*range(532, 588), 589, 652, 653, 654, 668) if s not in BYPASSED_ROOMS)

# Exits that named a bypassed room: (scene, old destination) -> (destination, tile, flags).
EXIT_CHANGES = {
    (560, 561): (563, (11, 59), 0),
    (563, 562): (560, (11, 7), 1),
    (565, 566): (568, (31, 59), 0),
    (568, 567): (565, (31, 7), 1),
    (571, 572): (573, (51, 59), 0),
    (573, 572): (571, (43, 25), 0),
}

# Fights the story owns. Their own flags decide when they happen.
STORY_BATTLES = {(532, 8, 8), (538, 9, 5), (540, 8, 3), (555, 8, 3), (575, 8, 3)}
WOODS = (587, 589)
ENCOUNTER_ACTORS = 6
LOAD_ENEMY, BATTLE = 0x83, 0xD8
CALLS = (2, 3, 4)
# AI actions that name a tech, by the offset of its number.
TECH_AT = {0x02: 1, 0x16: 2}

# overlay_04: the chest count before each scene, then x, y, payload records.
CHEST_COUNTS, CHEST_RECORDS, FIRST_CHEST, CHESTS = 0x1F424, 0x1FE9C, 256, 88
CHEST_GOLD = 0x8000
FIRST_CHEST_SCENE, LAST_CHEST_SCENE = 532, 668
# The Vortex holds a second Angel's Tiara, the Arena's prize (src/bonus/arena.h).
ANGELS_TIARA, ARENA_TIARA = 0x201C, 0xF2

ITEM_KINDS = {"weapon": 0, "armor": 1, "helmet": 2, "accessory": 3, "key": 4}
STATS = ("power", "speed", "vigor", "hit", "evade", "magic", "magic_defence")


def quests():
    return json.loads(QUESTS.read_text(encoding="utf-8"))


def message(name, op="bb", flags=""):
    """The opcode bytes that show one of the added messages."""
    index = quests()["messages"][name]["index"]
    return op + index.to_bytes(2, "little").hex() + flags


def scene_change(scene, x, y, flags=0):
    return "e0" + scene.to_bytes(2, "little").hex() + bytes((flags, x, y)).hex()


def gate(program, other, x):
    """Each gate room offers the other age as well as the world outside."""
    program.replace(
        0x262,
        0x26A,
        [
            message("gate", "c0", "07"),
            "1a01 @not_other",
            "4f0120",
            "jump @026A",
            "@not_other",
            "1a02 @stay",
            "jump @026A",
            "@stay",
            "00",
        ],
        "c0070006",
    )
    program.insert(0x297, ["12200100 @world", scene_change(other, x, 0), "jump @029D", "@world"])


def mountain_foot(program):
    """The beaten guardian stays by the path and carries the party up."""
    program.replace(0x494, 0x495, ["83200183", "8b113d", "aa01"], "91")
    # The Water Vines grow whether or not the Prismastone was asked for.
    program.replace(0x4AA, 0x4AF, ["6e100407 @0534"], "6e10040686")
    program.insert(
        0x4AA,
        [
            "6e1f2006 @unbeaten",
            message("guardian_ride", "c0", "06"),
            "1a01 @walk",
            "e300",
            scene_change(535, 4, 20),
            "@walk",
            "00",
            "@unbeaten",
        ],
    )


def mountain_top(program):
    program.replace(0x1DC, 0x1E1, ["6e310107 @0211"], "6e31010631")
    program.add_object(
        {
            0: ["6e1f2006 @absent", "83200183", "8b0513", "aa01", "@absent", "00", "b2"],
            1: [
                "6e1f2006 @quiet",
                message("guardian_descent", "c0", "06"),
                "1a01 @quiet",
                "e300",
                scene_change(532, 16, 61),
                "@quiet",
                "00",
            ],
            2: ["00"],
        }
    )


def middle_ages_village(program):
    # The cook's lunch goes along when the party agrees to look for the builder.
    program.replace(
        0x84D,
        0x855,
        [
            "bbe400",
            "c92250 @hand_over",
            "jump @have_lunch",
            "@hand_over",
            "ca2250",
            message("lunch"),
            "@have_lunch",
            "450419",
            "e301",
        ],
        "bbe400",
    )
    program.insert(
        0xD30,
        [
            "6e1d1006 @untraded",
            "jump @traded",
            "@untraded",
            "c91e40 @traded",
            "e300",
            "cb1e40",
            "45041d",
            message("banana"),
            "ca1340",
            "bb0000",
            "e301",
            "00",
            "@traded",
            "6e1a4006 @shop",
            message("bridge_ride", "c0", "07"),
            "1a01 @not_shopping",
            "jump @shop",
            "@not_shopping",
            "1a02 @leave",
            "e300",
            scene_change(556, 2, 9),
            "@leave",
            "00",
            "@shop",
        ],
    )


def bridge(program):
    """One meal is enough: the Nu finishes the bridge in the same visit."""
    program.replace(0x567, 0x62E, ["00"], "e300")
    program.replace(
        0x6C4,
        0x753,
        [
            message("bridge_work", "c1"),
            "02105d",
            "021469",
            "ad14",
            "460115",
            "450215",
            "45071b",
            "45071d",
            "jump @0630",
        ],
        "c18800",
    )


def swamp(program):
    program.replace(0x587, 0x58C, ["6e100107 @059A"], "6e1001060f")


def southern_glade(program):
    program.replace(0x390, 0x395, ["6e154007 @03A2"], "6e1540060e")


def dark_cave(program):
    program.replace(0x16B, 0x170, ["6e104007 @0179"], "6e1040060a")


def replace_foods(program, foods):
    """The five foods fed one hungry Nu. Each is now a useful find on the spot.

    The party's guesses about the Nu's taste followed `6E 30 mask 06 03`; that
    test becomes the flag write alone, and the jump after it leaves the function.
    """
    for node in program.nodes:
        if node.raw[:1] == b"\xca" and (item := foods.get(int.from_bytes(node.raw[1:3], "little"))):
            node.raw = b"\xca" + item.to_bytes(2, "little")
        elif node.raw[:2] == b"\x6e\x30":
            node.raw = bytes((0x45, node.raw[2].bit_length() - 1, 0x30))
            node.target = None


EDITS = {
    532: mountain_foot,
    535: mountain_top,
    556: bridge,
    576: swamp,
    577: southern_glade,
    580: dark_cave,
    585: middle_ages_village,
    653: lambda p: gate(p, 654, 17),
    654: lambda p: gate(p, 653, 24),
}


def relinked(scene, data, instructions):
    """One scene's edited program, linked."""
    program = Program(data, instructions)
    foods = {int(k, 16): int(v, 16) for k, v in quests()["food_replacements"].items()}
    if scene in EDITS:
        EDITS[scene](program)
    if scene in SCENES:
        replace_foods(program, foods)
        for pc, name in quests()["spoken"].get(str(scene), {}).items():
            program.insert(int(pc, 16), [message(name, "c1")])
    return program.link()


def owners(functions):
    """(start, object, function) of every distinct function, by address."""
    first = {}
    for actor, row in enumerate(functions):
        for function, pc in enumerate(row):
            first.setdefault(pc, (actor, function))
    return sorted((pc, *owner) for pc, owner in first.items())


def scene_encounters(scene, data, instructions, shared=False):
    """The ordinary fights of a scene: where each starts and who fights in it.

    A fight function calls the enemies it wakes and is called by the ones that
    spot the party, so its enemies are the callers and callees that load one.
    With `shared`, a scene may keep its battle opcode in a function of its own:
    then every function that calls it and wakes enemies is a fight.
    """
    functions = script_header(data)["actor_function_file_offsets"]
    starts = owners(functions)

    def owner(pc):
        return next(row[1:] for row in reversed(starts) if row[0] <= pc)

    enemies, calls, callers, battles = set(), defaultdict(set), defaultdict(set), []
    for row in instructions:
        raw, here = bytes.fromhex(row["raw_hex"]), owner(row["file_offset"])
        if raw[0] == LOAD_ENEMY:
            enemies.add(here[0])
        elif raw[0] in CALLS:
            target = (raw[1] // 2, raw[2] & 15)
            calls[here].add(target)
            callers[target].add(here)
        elif raw[0] == BATTLE:
            battles.append(here)
    fights = set(battles)

    def reach(start, edges, wanted):
        seen, pending = {start}, [start]
        while pending:
            for node in edges[pending.pop()]:
                if node not in seen and node not in fights and wanted(node):
                    seen.add(node)
                    pending.append(node)
        return seen

    def fighters(fight):
        actors = reach(fight, callers, lambda node: node[0] in enemies) | reach(
            fight, calls, lambda node: True
        )
        return sorted({actor for actor, _ in actors} & enemies)

    rows = []
    pairs = []
    for battle in battles:
        shares = shared and not fighters(battle)
        pairs += [(fight, battle) for fight in (sorted(callers[battle]) if shares else [battle])]
    for fight, battle in pairs:
        if (scene, *fight) in STORY_BATTLES:
            continue
        actors = fighters(fight)
        if actors:
            if len(actors) > ENCOUNTER_ACTORS:
                raise ValueError(f"Scene {scene} fight {fight} has {len(actors)} enemies")
            rows.append((scene, *fight, *battle, actors))
    return rows


def encounters(source, decoded, scenes):
    rows = []
    for scene in SCENES:
        if scene in WOODS:
            continue
        data = source(scenes[scene]["script_source"]["path"])
        rows += scene_encounters(scene, data, decoded[scenes[scene]["script_id"]]["instructions"])
    return rows


def chests(field):
    """Chest rows of every Sanctum and Vortex scene: x, y, native payload, saved flag index."""
    config = quests()
    better = {int(k): int(v, 16) for k, v in config["better_chests"].items()}
    result = defaultdict(list)
    for scene in range(FIRST_CHEST_SCENE, LAST_CHEST_SCENE + 1):
        first, last = (
            int.from_bytes(field[CHEST_COUNTS + i * 2 :][:2], "little") for i in (scene, scene + 1)
        )
        for index in range(first, last):
            x, y, payload = (
                field[CHEST_RECORDS + index * 4],
                field[CHEST_RECORDS + index * 4 + 1],
                int.from_bytes(field[CHEST_RECORDS + index * 4 + 2 :][:2], "little"),
            )
            if index < FIRST_CHEST:
                continue
            if index >= FIRST_CHEST + CHESTS:
                raise ValueError(f"Chest {index} has no saved bit")
            payload = better.get(index, payload)
            if not payload & CHEST_GOLD:
                payload = native_item(payload)
            result[scene].append((x, y, payload, index))
    return result


# (first packed DS item, count, first native item) of the runs both catalogues share.
ITEM_RUNS = (
    (0x0001, 0x55, 0x01),
    (0x1000, 0x21, 0x5A),
    (0x2000, 0x19, 0x7B),
    (0x3000, 0x28, 0x94),
    (0x4001, 0x13, 0xBD),
    (0x5001, 0x18, 0xD0),
)


def packed_item(native):
    """The packed DS item of an original inventory ID."""
    for first, count, start in ITEM_RUNS:
        if start <= native < start + count:
            return native - start + first
    raise ValueError(f"Item {native:02X} has no DS item")


def native_item(packed):
    """The native inventory ID of a packed DS item."""
    added = {int(k, 16): int(v["id"], 16) for k, v in quests()["items"].items()}
    if packed in added:
        return added[packed]
    if packed == ANGELS_TIARA:
        return ARENA_TIARA
    for first, count, native in ITEM_RUNS:
        if first <= packed < first + count:
            return packed - first + native
    raise ValueError(f"Item {packed:04X} has no native ID")


def c_text(value):
    return json.dumps(value)


NATIVE_ITEMS = 256


def item_rows(catalog):
    """Names, texts and numbers of the added items."""
    texts = {row["packed_id"]: row for row in catalog}
    rows = []
    for packed, item in sorted(quests()["items"].items(), key=lambda row: int(row[1]["id"], 16)):
        source = texts[int(packed, 16)]
        name, details = (
            clean(source[key]["text"]).strip("? ").strip() for key in ("name", "details")
        )
        description = item.get("description", clean(source["description"]["text"]).strip())
        flags = sum(0x80 >> STATS.index(stat) for stat in item.get("stats", []))
        rows.append(
            "    {{"
            + ", ".join(
                (
                    c_text(name),
                    c_text(item_line(name, details, description)),
                    str(ITEM_KINDS[item["kind"]]),
                    str(int(item.get("equip", "0"), 16)),
                    str(item.get("power", 0)),
                    str(item.get("chance", 0)),
                    "CT_GEAR_" + item.get("effect", "plain").upper(),
                )
            )
            + "}, "
            + ", ".join(
                (
                    "0x" + item["id"],
                    str(int(item.get("look", "0"), 16)),
                    str(flags),
                    str(item.get("amount", 0)),
                    str(item.get("critical", 0)),
                    "{" + ", ".join(map(str, bytes.fromhex(item.get("row", "000000")))) + "}",
                )
            )
            + "},"
        )
    return rows


def tables(rows, vortex_rows, catalog):
    """The generated C that src/bonus/sanctum.c reads. The Vortex's fights follow the Sanctum's."""
    lines = ['#include "sanctum.h"', "const CtSanctumEncounter ct_sanctum_encounters[] = {"]
    for scene, actor, function, battle_actor, battle_function, actors in [*rows, *vortex_rows]:
        padded = [*actors, *[0] * (ENCOUNTER_ACTORS - len(actors))]
        lines.append(
            f"    {{{scene}, {actor}, {function}, {battle_actor}, {battle_function}, "
            f"{{{', '.join(map(str, padded))}}}}},"
        )
    lines += [
        "};",
        f"const unsigned ct_sanctum_encounter_count = {len(rows) + len(vortex_rows)};",
        f"const unsigned ct_sanctum_first_vortex_encounter = {len(rows)};",
    ]
    items = item_rows(catalog)
    lines += [
        "const CtSanctumItem ct_sanctum_items[] = {",
        *items,
        "};",
        f"const unsigned ct_sanctum_item_count = {len(items)};",
    ]
    native = sorted(int(item["id"], 16) for item in quests()["items"].values())
    places = [native.index(item) + 1 if item in native else 0 for item in range(NATIVE_ITEMS)]
    lines += [
        f"const uint8_t ct_sanctum_item_places[{NATIVE_ITEMS}] = {{",
        *(
            "    " + ", ".join(map(str, places[at : at + 16])) + ","
            for at in range(0, NATIVE_ITEMS, 16)
        ),
        "};",
    ]
    pairs = sorted((int(k, 16), int(v["id"], 16)) for k, v in quests()["items"].items())
    lines += [
        "const uint16_t ct_sanctum_item_ids[][2] = {",
        *(f"    {{0x{packed:04X}, 0x{native:02X}}}," for packed, native in pairs),
        "};",
        f"const unsigned ct_sanctum_item_id_count = {len(pairs)};",
    ]
    shops = quests()["shops"]
    lines.append("const EventShopCatalog ct_sanctum_shops[CT_SANCTUM_SHOPS] = {")
    for shop in shops:
        stock = [native_item(int(packed, 16)) for packed in shop["stock"]]
        lines.append(f"    {{{len(stock)}, {{{', '.join(map(str, stock))}}}}},")
    lines.append("};")
    return lines


def change_exits(scene, rows):
    """Exit rows with every bypassed room replaced by the room behind it."""
    result = []
    for row in rows:
        change = EXIT_CHANGES.get((scene, row["destination_word"] & 0x3FF))
        if change:
            destination, tile, flags = change
            row = dict(
                row,
                destination_word=destination,
                destination_tile=list(tile),
                transition_flags_raw=flags,
            )
        result.append(row)
    return result


def tune_bosses(entries, config):
    """Apply the AI changes of a data file to decoded DS programs."""
    texts = {
        str(action["announcement_id"]): action["announcement_text_candidate"]["text"]
        for entry in entries
        for section in entry["sections"]
        for block in section["blocks"]
        for action in block["actions"]
        if action.get("announcement_id")
    }
    texts.update(config.get("announcements", {}))
    for change in config["boss_ai"]:
        entry = next(row for row in entries if row["enemy_id"] == change["enemy"])
        section = entry["sections"][change["section"]]
        block = section["blocks"][change["block"]]
        if [action["raw_hex"] for action in block["actions"]] != change["from"]:
            raise ValueError(f"Changed DS program of enemy {change['enemy']}")
        if "condition" in change:
            block["conditions"].append(dict(kind="condition", raw_hex=change["condition"]))
        block["actions"] = [announced(action, texts) for action in change["to"]]


def announced(raw_hex, texts):
    raw = bytes.fromhex(raw_hex)
    action = dict(kind="action", raw_hex=raw_hex, opcode=raw[0])
    if raw[0] in TECH_AT:
        action["tech_id"] = int.from_bytes(raw[TECH_AT[raw[0]] :][:2], "little")
    index = str(int.from_bytes(raw[-2:], "little"))
    if index in texts:
        action.update(
            announcement_id=int(index), announcement_text_candidate=dict(text=texts[index])
        )
    return action


def message_records():
    """Added dialogue as (bank, index, text, choice flags)."""
    rows = []
    for row in quests()["messages"].values():
        rows += [
            (bank, row["index"], row["text"], int(row["choice"], 16) if "choice" in row else None)
            for bank in row["banks"]
        ]
    return rows


ROOM_NAMES = (
    (532, 535, "Mount Emerald"),
    (536, 539, "Mount Emerald"),
    (540, 555, "Primeval Fortress"),
    (556, 558, "Emerald Bridge"),
    (559, 575, "Tower of the Ancients"),
    (576, 576, "Great Southern Swamp"),
    (577, 577, "Southern Glade"),
    (578, 578, "Western Passage"),
    (579, 580, "Lightless Cave"),
    (581, 581, "Western Passage"),
    (582, 582, "Lightless Cave"),
    (583, 586, "Lost Sanctum"),
    (587, 589, "Millennia Wood"),
    (652, 652, "Tower of the Ancients"),
    (653, 654, "Lost Sanctum"),
    (668, 668, "Mount Emerald"),
)


def room_name(scene):
    return next(name for first, last, name in ROOM_NAMES if first <= scene <= last)
