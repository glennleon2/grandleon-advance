"""The items the original data holds but never gives out, and where they are found.

data/restored-items.json is the only list; docs/restored-items.md has the reasons.
"""

from __future__ import annotations

import functools
import json

from extract_nds_assets import ROOT

DATA = ROOT / "data/restored-items.json"
CATALOG_ITEMS = 32
# The weapon records in ROM bank CC: attack, a spare byte, critical rate, effect.
WEAPONS, WEAPON_BYTES, CRITICAL = 0x0262, 5, 2
# The weapon hit effects in ROM bank CD: a normal, a point-blank and a critical
# row, each two sheets, a frame table, a palette and an animation.
HIT_EFFECTS, HIT_EFFECT_ROWS = 0x4015, 3


@functools.lru_cache(maxsize=1)
def restored():
    return json.loads(DATA.read_text(encoding="utf-8"))


def shop_stock(shop, items):
    """A shop's original stock with each restored item placed beside its neighbour."""
    stock = list(items)
    for item, neighbour in restored()["shops"].get(str(shop), {}).items():
        stock.insert(stock.index(int(neighbour, 16)), int(item, 16))
    if len(stock) > CATALOG_ITEMS:
        raise ValueError(f"Shop {shop} is full")
    return stock


def drops():
    """(enemy, item) for each boss that carries a restored item."""
    return [(int(enemy, 16), int(item, 16)) for enemy, item in restored()["drops"].items()]


def item_text(item, field, original):
    """The restored text of a native item, or its original one."""
    return restored()["items"].get(f"{item:02X}", {}).get(field, original)


def rebalanced(bank):
    """ROM bank CC with the restored weapons' own attack and critical rate."""
    bank = bytearray(bank)
    for item, record in restored()["weapons"].items():
        at = WEAPONS + int(item, 16) * WEAPON_BYTES
        bank[at] = record["attack"]
        bank[at + CRITICAL] = record["critical"]
    return bytes(bank)


def with_hit_effects(bank):
    """ROM bank CD with the restored weapons' own hit effects."""
    bank = bytearray(bank)
    for item, effect in restored()["hit_effects"].items():
        rows = bytes.fromhex(effect) * HIT_EFFECT_ROWS
        at = HIT_EFFECTS + int(item, 16) * len(rows)
        bank[at : at + len(rows)] = rows
    return bytes(bank)


def shop_items(rom, shop):
    """What a shop sells. Original menu C2/DACA copies 32 bytes from CC:[CC:2C6D + shop*2]."""
    at = 0x0C0000 + int.from_bytes(rom[0x0C2C6D + shop * 2 : 0x0C2C6F + shop * 2], "little")
    items = list(rom[at : at + 32])
    return shop_stock(shop, items[: items.index(0)] if 0 in items else items)


def guide_rows(rows):
    """The DS item guide's rows with the restored names, effects and places."""
    changes = {int(row["packed"], 16): row for row in restored()["items"].values()}
    result = []
    for row in rows:
        change = changes.get(row["packed_id"])
        if change:
            row = dict(row)
            for source, target in (
                ("name", "name"),
                ("description", "description"),
                ("details", "details"),
                ("found", "acquisition"),
            ):
                if source in change:
                    row[target] = dict(row.get(target) or {}, text=change[source])
        result.append(row)
    return result


def guide_drops():
    """Enemy ID to the packed DS ID of the item it now drops."""
    packed = {item: int(row["packed"], 16) for item, row in restored()["items"].items()}
    return {int(enemy, 16): packed[item] for enemy, item in restored()["drops"].items()}


def c_tables():
    """Generated C for src/battle/battle.c and src/battle/battle_stats.c."""
    rows = drops()
    record = ",".join(str(value) for value in bytes.fromhex(restored()["relic_record"]))
    return (
        f"const uint8_t event_relic_record[4] = {{{record}}};\n"
        "const uint8_t event_restored_drops[][2] = {"
        + ",".join(f"{{{e},{i}}}" for e, i in rows)
        + "};\n"
        f"const unsigned event_restored_drop_count = {len(rows)};\n"
    )
