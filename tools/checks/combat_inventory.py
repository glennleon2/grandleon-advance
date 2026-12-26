"""Reusable, source-addressed combat dependency inventory for the native port.

Reads the verified local USA ROM and current native sources. It does not run a
battle or infer story reachability. JSON remains local generated game data.
Every support label is a bounded description of the current dispatcher, not a
claim that a battle or an enemy's complete animation has been verified.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path

import toolpath  # noqa: F401
from roms import snes_rom
from extract_assets import ROOT, ROM_SHA256, read_rom
from extract_battle_assets import fixed_name, u16


NATIVE_FILES = (
    "battle_ai.c",
    "battle.c",
    "battle_math.c",
    "battle_anim.c",
    "battle_stats.c",
    "battle_ai.h",
    "battle_math.h",
)
TARGETS = {
    0x00: "source request clears the target lists and returns no target",
    0x01: "all living PCs; native retains the first seat rather than the full list",
    0x02: "all living combatants; native retains the first seat rather than the full list",
    0x15: "living enemies except the actor; native retains the first seat",
    0x16: "living enemies; native retains the first seat",
    0x03: "self",
    0x04: "last attacker",
    0x05: "random living PC, thirds/re-roll",
    0x06: "nearest living PC",
    0x07: "farthest living PC",
    0x08: "lowest HP PC, original seat0-default quirk",
    0x0E: "sleeping PC",
    0x0F: "stopped PC",
    0x10: "confused PC",
    0x17: "nearest other living enemy",
    0x18: "farthest living enemy, self result rejected",
    0x19: "lowest HP living enemy",
    0x26: "lowest HP other living enemy",
    0x37: "highest HP PC, original later-seat tie",
    0x38: "random other living enemy",
}
NATIVE_TARGETS = {
    3,
    4,
    5,
    6,
    7,
    8,
    0x0E,
    0x0F,
    0x10,
    0x17,
    0x18,
    0x19,
    0x26,
    0x37,
    0x38,
    *range(0x27, 0x2F),
    *range(0x30, 0x37),
}
NATIVE_STAT_BYTES = {0, 1, 0x12, 0x19, *range(0x1D, 0x2B), *range(0x36, 0x44), 0x45}
NATIVE_STAT_READS = NATIVE_STAT_BYTES | set(range(3, 11))


def location(offset: int) -> dict:
    return {"rom_offset": offset, "snes_address": f"{0xC00000 + offset:06X}"}


def label(status: str, reason: str) -> dict:
    return {"status": status, "reason": reason}


def condition_support(op: int, args: bytes, counter: bool, enemy: int) -> dict:
    if op in (0, 4, 5, 7, 0x16, 0x17, 0x19, 0x1B):
        return label("implemented", "Native condition dispatcher has this family.")
    if op == 3 and args[0] in (0x17, 0x18):
        return label("implemented", "Spatial enemy selector and exact enemy-id match.")
    if op in (1, 8) and args[0] in NATIVE_TARGETS:
        return label(
            "implemented", "Scalar source target HP threshold through the transient live host view."
        )
    if op in (9, 0x0A, 0x0B) and args[0] in NATIVE_TARGETS and args[1] in NATIVE_STAT_READS:
        return label("implemented", "Scalar target stat byte threshold or bit test.")
    if (
        op in (0x18, *range(0x23, 0x29))
        and args[1] in NATIVE_TARGETS
        and args[2] in NATIVE_STAT_READS
    ):
        return label(
            "implemented", "Scalar target stat/equipment equality; source operand order preserved."
        )
    if op in (0x13, 0x15):
        return label("implemented", "Stored action-class bit4 or full element-mask reaction.")
    if op == 2 and args[1] < 10:
        return label(
            "implemented",
            "Each living seat must independently contain the entire requested status mask.",
        )
    if op == 0x20:
        return label("implemented", "Declared death reaction, armed by the battle lifecycle.")
    if op in (0x11, 0x12) and args[0] < 2:
        return label(
            "implemented",
            "Stored action class;12 also compares action id. Source inverted arm preserves AND.",
        )
    if op == 0x10:
        return label(
            "partial",
            "Screen threshold uses the battle entry viewport origin; moving-camera equivalence unverified.",
        )
    if op == 0x1A:
        return label(
            "implemented",
            "Literal live-enemy id exclusion and optional source self-slot exclusion.",
        )
    if op in (0x0C, 0x1F) and counter and args[0] in (4, 6, 0x17):
        return label(
            "implemented", "32/48px source squared-distance counter; selectors04/06/17 only."
        )
    return label(
        "boundary", "Native interpreter reports this condition/operand family unsupported."
    )


def target_support(selector: int) -> dict:
    if selector in NATIVE_TARGETS:
        return label("implemented", TARGETS.get(selector, "Fixed source battle seat."))
    if selector == 0:
        return label("implemented", TARGETS[selector])
    if selector in (1, 2, 0x15, 0x16):
        return label("partial", TARGETS[selector] + "; the full source list is not retained.")
    return label("partial", "Unimplemented source resolver; the host falls back to the nearest PC.")


def math_support(header: bytes, flags: int, extra: bytes, extra_id: int) -> dict:
    flags |= header[7]
    kind, formula = header[0], header[5]
    if kind == 6:
        ok = extra[0] == 12
    elif kind == 7:
        ok = True
    elif kind == 5:
        ok = header[1] & 0xC0 in (0x80, 0x40)
    elif kind < 3:
        ok = kind != 2 or header[1] < 6
    elif kind in (3, 8):
        ok = (
            (flags & 0x20 or header[3] in NATIVE_STAT_READS and header[4] in NATIVE_STAT_READS)
            and formula <= 6
            and (formula != 0 or header[9] == 0)
            and not flags & 2
        )
        if kind == 8:
            ok = ok and 0 < header[1] <= 4
        if extra_id not in (0, 1):
            ok = ok and (
                extra[0] in (2, 6, 8, 9, 10, 11, 14, 17, 18)
                or (extra[0] == 15 and extra[1] in (0x21, 0x23))
            )
    else:
        ok = False
    return label(
        "implemented" if ok else "boundary",
        "Matches current native effect validation; animation/target/AI are separate."
        if ok
        else "Effect/header/extra combination is outside native validation.",
    )


def effect_dependencies(rom: bytes, enemy: int, op: int, arg: int) -> dict:
    if op == 1:
        selector = rom[0xC4700 + enemy * 23 + 22] if arg == 1 else 0
        action_at, headers, first = 0xC88CA + selector * 11, 0xC89C6, 4
    else:
        selector = arg
        action_at, headers, first = 0xC6FCA + selector * 11, 0xC7AC9, 4
    action = rom[action_at : action_at + 11]
    effect_id = action[first]
    result = {
        "action_id": selector,
        "action_record": {**location(action_at), "hex": action.hex(" ")},
    }
    if effect_id == 255:
        result["native_math"] = label(
            "implemented",
            "Original enemy FF means no effect; retains animation without a damage/RNG substitute.",
        )
        return result
    header_at = headers + effect_id * 12
    header = rom[header_at : header_at + 12]
    extra_id = action[7]
    extra_at = 0xC2A05 + extra_id * 3
    extra = rom[extra_at : extra_at + 3]
    result.update(
        effect_id=effect_id,
        header={
            **location(header_at),
            "hex": header.hex(" "),
            "kind": header[0],
            "formula": header[5],
        },
        extra={
            **location(extra_at),
            "selector": extra_id,
            "hex": extra.hex(" "),
            "routine": extra[0],
        },
        native_math=math_support(header, 0x20 if action[0] & 0x40 else 0, extra, extra_id),
    )
    if op in (2, 0x12, 0x15):
        group_at = 0xC86C9 + arg * 2
        group, area = rom[group_at : group_at + 2]
        result["target_group"] = {
            **location(group_at),
            "group": group,
            "area": area,
            "native": label(
                "implemented" if group in (1, 8) and not area or area == 8 else "partial",
                "Source side-wide target set or native16px beam from the live arena feet."
                if group in (1, 8) and not area or area == 8
                else "Native keeps the seed target; other source group/area handling requires verification.",
            ),
        }
    result["choreography"] = label(
        "partial",
        "Special source tracks and generic native fallback have separate coverage; inspect battle_script inventory where available.",
    )
    return result


def action_support(op: int, args: bytes) -> dict:
    if op in (0, 1, 2, 4, 0x0F):
        return label(
            "implemented",
            "Native cursor/host dispatches this action; operands have separate support labels.",
        )
    if op in (7, 0x10):
        return label(
            "implemented",
            "Native hidden-formation transform or fallen-seat revival; presentation coverage is separate.",
        )
    if op in (9, 0x0A):
        return label(
            "implemented",
            "Departure or scripted death, original animation host, message, rewards and delayed outcome.",
        )
    if op == 0x0D:
        flag = next((bit for bit in (128, 64, 32, 16, 8, 4, 2, 1) if args[0] & bit), 0)
        return label(
            "boundary" if flag in (32, 8, 2) else "implemented",
            "Slot status/shared-damage writes require additional host context."
            if flag in (32, 8, 2)
            else "First-set-flag semantics, count increment/reset or source no-op.",
        )
    if op in (0x0B, 0x0C):
        return label(
            "implemented" if args[0] in NATIVE_STAT_BYTES else "boundary",
            "Typed actor stat set/OR or source saturating move; unrepresented offsets stop explicitly.",
        )
    if op == 0x16:
        return label(
            "implemented" if all(off in NATIVE_STAT_BYTES for off in args[2:10:2]) else "boundary",
            "Four source stat stores, then revive with the original HP mode.",
        )
    if op in (0x11, 0x12, 0x14, 0x15):
        tech = op in (0x12, 0x15)
        offsets = args[4:14:2] if tech else args[:8:2]
        return label(
            "implemented" if all(off in NATIVE_STAT_BYTES for off in offsets) else "boundary",
            "Ordered typed actor stat pairs;12/15 use the stored tech target and original tech/animation path.",
        )
    return label(
        "boundary", "Source action length is known, but native execution is not implemented."
    )


def inventory_enemy(rom: bytes, enemy: int) -> dict:
    bank = rom[0xC0000:0xD0000]
    lengths = rom[0x3DBA4A:0x3DBA61]
    pointer_at = 0xC8B08 + enemy * 2
    pointer = u16(rom, pointer_at)
    name_at = 0xC6500 + enemy * 11
    result = {
        "enemy_id": enemy,
        "name": fixed_name(rom[name_at : name_at + 11]),
        "ai_pointer": {**location(pointer_at), "value": f"CC{pointer:04X}"},
        "stats": location(0xC4700 + enemy * 23),
        "rewards": location(0xC5E00 + enemy * 7),
        "sections": [],
        "parse_complete": False,
        "diagnostics": [],
    }
    if pointer < 0x8D08 or pointer == 65535:
        result["diagnostics"].append("No valid AI start in the source script region.")
        return result
    cursor, block, steps = pointer, 0, 0
    try:
        while block < 2:
            if bank[cursor] == 255:
                cursor += 1
                block += 1
                continue
            section = {
                "mode": "counter" if block else "normal",
                **location(0xC0000 + cursor),
                "conditions": [],
                "actions": [],
            }
            result["sections"].append(section)
            while bank[cursor] != 254:
                if len(section["conditions"]) >= 2:
                    raise ValueError(f"More than two source conditions at CC{cursor:04X}.")
                raw = bank[cursor : cursor + 4]
                if len(raw) != 4:
                    raise ValueError("Condition crosses CC bank boundary.")
                section["conditions"].append(
                    {
                        **location(0xC0000 + cursor),
                        "op": raw[0],
                        "args": list(raw[1:]),
                        "hex": raw.hex(" "),
                        "native": condition_support(raw[0], raw[1:], bool(block), enemy),
                    }
                )
                cursor += 4
            cursor += 1
            while bank[cursor] not in (254, 255):
                steps += 1
                if steps > 1024:
                    raise ValueError("Inventory structural bound exceeded.")
                op = bank[cursor]
                length = 1 if op == 4 else lengths[op] if op < len(lengths) else 0
                if length in (0, 255):
                    raise ValueError(
                        f"Unsupported source grammar op{op:02X} at CC{cursor:04X}; no guessed skip."
                    )
                raw = bank[cursor : cursor + length]
                if len(raw) != length:
                    raise ValueError("Action crosses CC bank boundary.")
                action = {
                    **location(0xC0000 + cursor),
                    "op": op,
                    "hex": raw.hex(" "),
                    "native": action_support(op, raw[1:]),
                }
                if op in (0, 1, 2, 0x12, 0x15):
                    action["target"] = {"selector": raw[2], "native": target_support(raw[2])}
                if op in (0, 1):
                    mode = raw[3]
                    cls = bank[0xFBAB + mode] if mode < 32 else None
                    action["movement"] = {
                        "mode": mode,
                        "class": cls,
                        "native": label(
                            "implemented"
                            if mode <= 0x1F and cls is not None and cls <= 8
                            else "boundary",
                            "Native movement class/operand range; arena traversal has separate verification.",
                        ),
                    }
                if op in (1, 2, 0x12, 0x15):
                    action["effect"] = effect_dependencies(rom, enemy, op, raw[1])
                if op == 4:
                    action["branch_entries"] = 4
                section["actions"].append(action)
                cursor += length
            # C1:8CAC tests the sign bit before dispatch. Red Beast's last
            # normal list shares FF with the section terminator at CC:A3FC.
            # Leave that byte for the outer block scanner to consume.
            if bank[cursor] == 254:
                cursor += 1
        result["parse_complete"] = True
        result["script_extent"] = {
            **location(0xC0000 + pointer),
            "end_rom_offset": 0xC0000 + cursor,
        }
    except (ValueError, IndexError) as exc:
        result["diagnostics"].append(str(exc))
    return result


def build_inventory(rom: bytes, enemies=range(256)) -> dict:
    rows = [inventory_enemy(rom, enemy) for enemy in enemies]
    return {
        "schema": 1,
        "rom_sha256": ROM_SHA256,
        "native_source_sha256": {
            name: hashlib.sha256((ROOT / "src/battle" / name).read_bytes()).hexdigest()
            for name in NATIVE_FILES
        },
        "limits": [
            "Static dependency inventory only; no execution or story reachability is established.",
            "Support labels describe source-hashed dispatcher families; partial means a known difference remains.",
            "A complete parse retains instruction boundaries including FE/FF operand bytes.",
            "Runtime AI has a128-entry scan budget; this inventory has a1024-action structural bound.",
            "Not every combination of supported families has been exercised in a complete encounter.",
        ],
        "summary": {
            "enemies": len(rows),
            "complete_script_parses": sum(row["parse_complete"] for row in rows),
        },
        "enemies": rows,
    }


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=snes_rom())
    parser.add_argument(
        "--enemies", help="Comma-separated decimal or0x-prefixed enemy ids; default all256."
    )
    parser.add_argument("--out", type=Path, default=ROOT / "build/re/combat-inventory.json")
    args = parser.parse_args()
    enemies = (
        list(dict.fromkeys(int(value.strip(), 0) for value in args.enemies.split(",")))
        if args.enemies
        else range(256)
    )
    if any(enemy < 0 or enemy > 255 for enemy in enemies):
        parser.error("Enemy ids must be0..255.")
    report = build_inventory(read_rom(args.rom), enemies)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({"path": str(args.out.resolve()), **report["summary"]}))


if __name__ == "__main__":
    main()
