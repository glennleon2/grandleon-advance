"""Build source-bound, read-only DS Extras text viewers for native GBA menus."""

from __future__ import annotations
import argparse
import hashlib
import json
from pathlib import Path
from extract_nds_assets import ROOT, ROM_SHA256, write_json
import extras_text
import restored_items
import sanctum_quests
import visit_guide
import visit_rooms
from extract_assets import read_rom

GUIDE = ROOT / "data/item-guide.json"
QUESTS = ROOT / "data/lost-sanctum.json"
PLACEHOLDER = "Dummy"


def packed_visit_sources(enemies):
    """{packed DS item: 1999 A.D. sources}, the drops of the era's own species among them."""
    sources = visit_guide.item_sources(read_rom())
    packed = {sanctum_quests.packed_item(item): places for item, places in sources.items()}
    for enemy, own in visit_guide.species().items():
        drop = enemies[enemy]["rewards"]["drop_packed"]
        packed.setdefault(drop, {})["won"] = [own["name"]]
    return packed


def item_guide(rows, enemies):
    """The encyclopedia's rows: no placeholders, and the port's own effects and places."""
    visits = packed_visit_sources(enemies)
    guide = json.loads(GUIDE.read_text(encoding="utf-8"))
    quest_items = json.loads(QUESTS.read_text(encoding="utf-8"))["items"]
    result = []
    for row in restored_items.guide_rows(rows):
        packed = f"{row['packed_id']:04X}"
        name = extras_text.label(row["name"]["text"])
        if not name or name == PLACEHOLDER or packed in guide["omitted"]:
            continue
        row = dict(row)
        for field, text in (
            ("description", quest_items.get(packed, {}).get("description")),
            ("acquisition", guide["found"].get(packed)),
        ):
            if text:
                row[field] = dict(row.get(field) or {}, text=text)
        if row["packed_id"] in visits:
            source = row.get("acquisition") or {}
            text = visit_guide.with_sources(source.get("text", ""), visits.pop(row["packed_id"]))
            row["acquisition"] = dict(source, text=text)
        result.append(row)
    if visits:
        raise ValueError(f"1999 A.D. items without a guide row: {sorted(visits)}")
    return result


# Bestiary entries that share a name, told apart by where or in which form they
# are fought. Scene 467 loads the Lavos entries: EB in the Ocean Palace, E7 as the
# last of the bosses the shell imitates and EC once it fights as itself. These are
# the port's own words, so Spekkio's frog keeps its name when Frog's is changed.
ENEMY_MOMENTS = {
    0xE0: "Frog",
    0xE1: "Kilwala",
    0xE2: "Goblin",
    0xE3: "Omnicrone",
    0xE4: "Gran & Leon",
    0xE5: "Nu",
    0xA6: "Zenan Bridge",
    0xA7: "Fiendlord's Keep",
    0xF9: "Fiendlord's Keep",
    0xFA: "North Cape",
    0xEB: "Ocean Palace",
    0xE7: "Phase 1",
    0xEC: "Phase 2",
    0xBA: "Alone",
    0xBB: "Alone",
    0xA5: "Trio",
    0xA0: "Trio",
}


def enemy_name(row):
    """An enemy's name in the list, with its moment when another entry has the same name."""
    moment = ENEMY_MOMENTS.get(row["enemy_id"])
    return extras_text.label(row["name"]["text"]) + (f" ({moment})" if moment else "")


def enemy_pages(row, enemy, drop, charm):
    """The Bestiary's Stats, Places and Techs, beside the enemy's picture."""
    stats, rewards = enemy["stats"], enemy["rewards"]
    column = extras_text.COLUMN
    strengths = (
        ("HP", stats["hp"]),
        ("Defense", stats["defense"]),
        ("M. Defense", stats["magic_defense"]),
    )
    gains = (("EXP", rewards["xp"]), ("Tech Points", rewards["tp"]), ("Gold", rewards["gold"]))
    page = [f"{name}\t{value}" for name, value in strengths]
    page += [f"{extras_text.GAIN}{name}\t{value}" for name, value in gains]
    for name, item in (("Drop", drop), ("Charm", charm)):
        if item is None:
            page += [extras_text.HEADING + name, extras_text.MUTED + " --"]
            continue
        if extras_text.width(item) > extras_text.ENEMY_ITEM:
            raise ValueError(f"{item!r} is wider than its column")
        line = item if extras_text.width(item) == extras_text.ENEMY_ITEM else " " + item
        page += [extras_text.HEADING + name, extras_text.GAIN + line]
    return [
        page,
        extras_text.places(row["locales"]["text"], column),
        extras_text.techs(row["techs"]["text"], column),
    ]


def bestiary_rows(rows, enemies):
    """The Bestiary's rows with the places and the species of 1999 A.D.

    A species of the era follows the row of the enemy that has its look: the
    ROM enemy's DS name leads to it. It has no techs of its own.
    """
    places = visit_guide.encounters()
    result = []
    for row in rows:
        places_1999 = places.pop(row["enemy_id"], None)
        if places_1999:
            text = visit_guide.with_places(row["locales"]["text"], places_1999)
            row = dict(row, locales=dict(row["locales"], text=text))
        result.append(row)
        for enemy, own in visit_guide.species().items():
            if enemies[enemy]["name"] == enemies[row["enemy_id"]]["name"]:
                text = visit_guide.with_places("", places.pop(own["record"]))
                result.append(
                    dict(
                        enemy_id=own["record"],
                        source_enemy=enemy,
                        name=dict(text=own["name"]),
                        locales=dict(text=text),
                        techs=dict(text=""),
                    )
                )
    if places:
        raise ValueError(f"1999 A.D. enemies without a Bestiary row: {sorted(places)}")
    return result


def in_1999(enemy, strength):
    """An enemy's Bestiary values with its strength in 1999 A.D."""
    stats = {name: strength.get(name, enemy["stats"][name]) for name in enemy["stats"]}
    rewards = dict(
        enemy["rewards"], xp=strength["exp"], tp=strength["tech_points"], gold=strength["gold"]
    )
    return dict(enemy, stats=stats, rewards=rewards)


def entry(name, pages, index):
    return dict(name=name, details=extras_text.page_text(pages), discovery_index=index)


def generate(out=ROOT / "build/generated/extras_viewer_assets.c"):
    root = ROOT / "build/generated/nds"
    manifest = json.loads((root / "manifest.json").read_text(encoding="utf-8"))
    if manifest["source"]["sha256"] != ROM_SHA256:
        raise ValueError("Unexpected DS source")

    def load(name):
        return json.loads((root / (name + ".json")).read_text(encoding="utf-8"))

    enemies = {r["enemy_id"]: r for r in load("enemies")["entries"]}
    item_rows = item_guide(load("items")["entries"], enemies)
    restored_drops = restored_items.guide_drops()
    item_names = {r["packed_id"]: extras_text.label(r["name"]["text"]) for r in item_rows}
    wide = extras_text.WIDE
    groups = {"enemies": [], "items": [], "endings": []}
    for r in bestiary_rows(load("bestiary")["entries"], enemies):
        e = enemies[r.get("source_enemy", r["enemy_id"])]
        if "source_enemy" in r:
            e = in_1999(e, visit_rooms.strengths()[r["source_enemy"]])
        w = e["rewards"]
        drop = item_names.get(restored_drops.get(r["enemy_id"], w["drop_packed"]))
        charm = item_names.get(w["charm_packed"])
        groups["enemies"].append(
            entry(enemy_name(r), enemy_pages(r, e, drop, charm), r["enemy_id"])
        )
    for r in item_rows:
        about = [
            extras_text.paragraphs(r[key]["text"], wide)
            for key in ("description", "details")
            if r[key]["text"].strip()
        ]
        if len(about) > 1:
            about[0] = [extras_text.GAIN + line for line in about[0]]
        info = [line for i, lines in enumerate(about) for line in (["", *lines] if i else lines)]
        found = extras_text.sources((r.get("acquisition") or {}).get("text", ""), wide)
        groups["items"].append(
            entry(extras_text.label(r["name"]["text"]), [info, found], r["name_index"])
        )
    for r in load("ending-tracker")["entries"]:
        pages = [extras_text.paragraphs(r[key]["text"], wide) for key in ("timing", "notes")]
        groups["endings"].append(entry(extras_text.label(r["title"]["text"]), pages, r["index"]))
    lines = [
        "/* Generated from the verified USA DS Extras catalogs. */",
        '#include "extras_viewer_assets.h"',
        '#include "nds_runtime_assets.h"',
    ]
    aliases = []
    offsets = [0]
    for r in load("discovery-flags")["enemies"]:
        aliases += r["setter"]["discovered_enemy_ids"]
        offsets.append(len(aliases))
    if len(offsets) != 381 or any(i >= 384 for i in aliases):
        raise ValueError("Unexpected enemy registration catalog")
    for own in visit_guide.species().values():
        if own["record"] != len(offsets) - 1 or own["record"] >= 384:
            raise ValueError("1999 A.D. species records do not follow the DS catalog")
        aliases.append(own["record"])
        offsets.append(len(aliases))
    lines += [
        f"const uint16_t ct_extras_enemy_alias_offsets[{len(offsets)}] = {{"
        + ",".join(map(str, offsets))
        + "};",
        "const uint16_t ct_extras_enemy_alias_ids[] = {" + ",".join(map(str, aliases)) + "};",
    ]
    lines += [
        "void extras_register_enemy(uint8_t *collection,unsigned enemy_id) {",
        f"unsigned i;if(enemy_id>={len(offsets) - 1})return;",
        "for(i=ct_extras_enemy_alias_offsets[enemy_id];i<ct_extras_enemy_alias_offsets[enemy_id+1];i++){",
        "unsigned id=ct_extras_enemy_alias_ids[i];collection[id>>3]|=(uint8_t)(1u<<(id&7));}}",
    ]
    lines += [
        "void extras_register_item_index(uint8_t *collection, unsigned id) {",
        "    if (id < 347) collection[48 + (id >> 3)] |= (uint8_t)(1u << (id & 7));",
        "}",
        "void extras_register_item(uint8_t *collection, unsigned snes_id) {",
        "    if (snes_id < 256) extras_register_item_index(collection, ct_nds_item_discovery_map[snes_id]);",
        "}",
    ]
    for group, rows in groups.items():
        lines.append(f"const CtExtrasEntry ct_extras_{group}[] = {{")
        for r in rows:
            lines.append(
                "    {"
                + extras_text.c_string(r["name"])
                + ","
                + extras_text.c_string(r["details"])
                + ","
                + str(r["discovery_index"])
                + "},"
            )
        lines += [
            "};",
            f"const unsigned ct_extras_{'enemy' if group == 'enemies' else 'item' if group == 'items' else 'ending'}_count = {len(rows)};",
        ]
    symbols = extras_text.symbol_rows()
    lines += [
        "const uint32_t ct_extras_symbols[CT_EXTRAS_SYMBOL_COUNT][CT_EXTRAS_SYMBOL_ROWS] = {",
        *("    {" + ", ".join(f"0x{row:04x}" for row in rows) + "}," for rows in symbols),
        "};",
    ]
    out = Path(out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    write_json(
        root / "extras-viewer-catalog.json",
        dict(
            source_rom_sha256=ROM_SHA256,
            groups=groups,
            generated_c_sha256=hashlib.sha256(out.read_bytes()).hexdigest(),
            limitations=[
                "Pages are wrapped and coloured for the native display; exact source text and raw encodings remain in the extraction.",
                "Read-only source catalogs do not alter original SNES combat or inventory values.",
            ],
        ),
    )
    return {k: len(v) for k, v in groups.items()}


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--out", type=Path, default=ROOT / "build/generated/extras_viewer_assets.c")
    print(json.dumps(generate(p.parse_args().out)))
