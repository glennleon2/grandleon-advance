"""Extract native combat tables from the verified local USA cartridge.

The 64 KiB CC data bank stays in GBA ROM. Its original AI pointers can therefore
be read directly without rebasing, C structure padding or a work-RAM image.
No upstream executable, CPU emulator, or translated battle engine is embedded.

Record locations and meanings were reviewed against pinned BelthasarProject
9dcdf6261fa1b85ad282bfa82222350008633032 src/battle.c and src/menu.c (MIT notice
in third_party/belthasar/LICENSE). The generated game data is local-use only.
"""

from __future__ import annotations
import argparse
import hashlib
import struct
import json
from pathlib import Path

from extract_assets import ROOT, ROM_SHA256, c_array, read_rom
import ds_names
import restored_items
from dialogue_restoration import name_letters, widest_names
from extras_text import c_string
from battle_text import DESCRIPTION_PIXELS, MESSAGE_PIXELS, full_words, letter_case, spoken
from item_details import pixel_width
import text  # BelthasarProject decoder; extract_assets puts it on sys.path
from roms import snes_rom

REFERENCE_COMMIT = "9dcdf6261fa1b85ad282bfa82222350008633032"
TABLES = {
    "pc_sheets": (0x0C0000, 80, 8),
    "weapons": (0x0C0262, 5, 90),
    "armor": (0x0C047E, 3, 33),
    "helmets": (0x0C04E1, 3, 25),
    "accessories": (0x0C052C, 4, 40),
    "item_amounts": (0x0C05CC, 4, 54),
    "weapon_bonuses": (0x0C06A4, 6, 90),
    "armor_bonuses": (0x0C08C0, 6, 33),
    "helmet_bonuses": (0x0C0986, 6, 25),
    "item_battle": (0x0C0ABC, 3, 54),
    "item_names": (0x0C0B5E, 11, 242),
    "tech_names": (0x0C15C4, 11, 117),
    "item_targets": (0x0C1BB5, 1, 54),
    "pc_actions": (0x0C1BEB, 11, 124),
    "pc_action_selector": (0x0C2583, 1, 7),
    "hp_growth": (0x0C258A, 8, 7),
    "mp_growth": (0x0C25C2, 8, 7),
    "stat_growth": (0x0C25FA, 7, 7),
    "tech_tp": (0x0C26FA, 16, 7),
    "tech_ranges": (0x0C276A, 2, 7),
    "stat_bonus": (0x0C29D7, 2, 23),
    "reload": (0x0C2E31, 16, 8),
    "enemy_stats": (0x0C4700, 23, 256),
    "rewards": (0x0C5E00, 7, 256),
    "enemy_names": (0x0C6500, 11, 256),
    "ai_pointers": (0x0C8B08, 2, 256),
    "ai_action_lengths": (0x3DBA4A, 1, 23),
    "rng": (0x3DBA61, 1, 256),
}
# These tables have variable consumers/counts; preserve their entire source bank
# rather than inventing record counts from the following unrelated symbol.
VARIABLE_TABLES = {
    "pc_attacks": (0x0C213F, 12),
    "tech_mp": (0x0C253B, 1),
    "xp_thresholds": (0x0C2632, 2),
    "tech_actions": (0x0C6FCA, 11),
    "tech_attacks": (0x0C7AC9, 12),
    "enemy_actions": (0x0C88CA, 11),
    "enemy_attacks": (0x0C89C6, 12),
}


def u16(data, offset=0):
    return data[offset] | data[offset + 1] << 8


# Bank E4 is stored as the two spans the cartridge reads (src/battle/battle_data.h).
E4_ANIMATION = (0x2600, 0xD060)
E4_RECORDS = 0xF600
E4_RECORD_BYTES = 10


def e4_spans(bank):
    """Bank E4's animation span and enemy records, after proving the reads fit.

    battle_anim_entry and battle_stats_pose read the pointer words at
    E4:2600 + a*2 (and a+1) and E4:2800 + a*2 for an animation a: sprites
    0-6, or byte 3 of an enemy record. They then read the pose at
    pa + facing*stride + window + entry and the dwell at pb + window + entry,
    with facing <= 3, window <= 1023 and entry <= 255. Every address those
    can form must lie in the animation span; nothing else reads below
    E4:F600.
    """
    start, end = E4_ANIMATION
    animations = set(range(7)) | {bank[E4_RECORDS + i * E4_RECORD_BYTES + 3] for i in range(256)}
    for a in sorted(animations):
        pa, pb = u16(bank, 0x2600 + a * 2), u16(bank, 0x2800 + a * 2)
        stride = ((u16(bank, 0x2600 + (a + 1) * 2) - pa) & 0xFFFF) // 4
        reads = (
            0x2600 + a * 2,
            0x2601 + (a + 1) * 2,
            0x2801 + a * 2,
            pa,
            pa + 3 * stride + 1023 + 255,
            pb,
            pb + 1023 + 255,
        )
        if min(reads) < start or max(reads) >= end:
            raise ValueError(f"E4 animation {a:#x} reads outside E4:{start:04X}-{end - 1:04X}")
    return bank[start:end], bank[E4_RECORDS:]


def fixed_name(data):
    """Original fixed-width character mapping; EF spaces are not terminators.

    Item type icons have no ASCII glyph and are omitted from this text view;
    their original bytes remain available in the bank for a future icon UI.
    """
    chars = []
    punctuation = {
        0xDE: "!",
        0xDF: "?",
        0xE0: "/",
        0xE1: '"',
        0xE2: '"',
        0xE3: ":",
        0xE4: "&",
        0xE5: "(",
        0xE6: ")",
        0xE7: "'",
        0xE8: ".",
        0xE9: ",",
        0xEA: "=",
        0xEB: "-",
        0xEC: "+",
        0xED: "%",
        0xEF: " ",
        0xF3: "#",
    }
    for value in data:
        if 0xA0 <= value <= 0xB9:
            chars.append(chr(65 + value - 0xA0))
        elif 0xBA <= value <= 0xD3:
            chars.append(chr(97 + value - 0xBA))
        elif 0xD4 <= value <= 0xDD:
            chars.append(chr(48 + value - 0xD4))
        else:
            chars.append(punctuation.get(value, " "))
    return "".join(chars).strip()


def original_ai_script(bank, enemy_id):
    """Diagnostic view of the introductory scripts, whose operands contain no FF.

    Runtime retains the entire original bank, including arbitrary FF operand
    bytes in other scripts; this helper never truncates the runtime data.
    """
    pointer = u16(bank, 0x8B08 + enemy_id * 2)
    if pointer < 0x8D08:
        raise ValueError("AI pointer is inside another table")
    # The scripts' FF block delimiters are unescaped. A bounded raw scan is
    # sufficient for the introductory Blue Imp/Gato diagnostics; retaining the
    # original bank means no runtime instruction can lose its operand bytes.
    end = pointer
    for _ in range(2):
        try:
            end = bank.index(0xFF, end) + 1
        except ValueError as exc:
            raise ValueError("Unterminated AI block") from exc
    return pointer, bank[pointer:end]


# Item and tech descriptions (Config "Skill/Item Info"): CC-bank pointers
# indexed by item ID ($2EB1, loaded at C2:F317) and tech ID ($3A09, loaded by
# the menu at C2:BE63 and the battle window at CD:0322) to dictionary-coded
# strings. Tech entries run to 117; 0 and unused IDs are empty strings.
DESCRIPTIONS = {"item": (0x2EB1, 242), "tech": (0x3A09, 118)}
DESCRIPTION_BYTES = 40  # CT_BATTLE_DESCRIPTION_BYTES
# The DS names (ds_names) run longer than the ROM's 11-byte fields.
NAME_BYTES = 18


def shown_line(row, size, codes="\x7f"):
    """`row` with its name letters, after checking its letters and length."""
    if not all(32 <= ord(c) < 127 or c == "é" or c in codes for c in row):
        raise ValueError(f"Unexpected letters in {row!r}")
    row = name_letters(row)
    if len(widest_names(row)) >= size:
        raise ValueError(f"{row!r} does not fit {size} bytes")
    return row


def descriptions(rom):
    subs = text.load_dict(rom)
    out = {}
    for category, (table, count) in DESCRIPTIONS.items():
        rows = []
        for i in range(count):
            at = 0x0C0000 + table + 2 * i
            row = text.decode_string(rom, 0x0C0000 + (rom[at] | rom[at + 1] << 8), subs).strip()
            row = letter_case(full_words(ds_names.rename_text(row), DESCRIPTION_PIXELS))
            rows.append(shown_line(row, DESCRIPTION_BYTES))
        out[category] = rows
    return out


# Battle messages: the enemy-tech name boxes and announcements. CD/0295
# points the message renderer at this CC:CBC9 pointer table ($020D/$020F)
# and posts the id an enemy's tech record carries (C1/9B2A: the record's
# last byte). Strings are dictionary coded like the descriptions; the count
# runs to the first string. The HUD font's 127 is the heart and ` the note.
MESSAGE_TABLE = 0xCBC9
MESSAGE_COUNT = 227
MESSAGE_BYTES = 48
MESSAGE_GLYPHS = {"…": "...", "♥": "\x7f", "♫": "`"}


def battle_messages(rom):
    subs = text.load_dict(rom)

    def pointer(i):
        return rom[0x0C0000 + MESSAGE_TABLE + 2 * i] | rom[0x0C0001 + MESSAGE_TABLE + 2 * i] << 8

    count = (min(pointer(i) for i in range(64)) - MESSAGE_TABLE) // 2
    if count != MESSAGE_COUNT:
        raise ValueError(f"Battle message table has {count} entries")
    rows = []
    for i in range(count):
        row = text.decode_string(rom, 0x0C0000 + pointer(i), subs).strip()
        row = ds_names.rename_text("".join(MESSAGE_GLYPHS.get(c, c) for c in row))
        row = spoken(letter_case(full_words(row, MESSAGE_PIXELS)))
        rows.append(shown_line(row, MESSAGE_BYTES))
        if pixel_width(widest_names(rows[-1])) > MESSAGE_PIXELS:
            raise ValueError(f"Battle message {i} is wider than its window: {row!r}")
    return rows


# Battle system messages: CD/01B3 (CD:0021) points the renderer at this
# CE:EF11 pointer table, plays D1:EE99[id] when it is not FF, and holds the
# window for the message speed's dwell. Ids 3 ("Got 1x {item}!") and 13 are
# Charm's results (C1/BC20). {item} is stored as \x1f and {num} as \x0e; the
# name and tech codes of ids 4-7 and 9 are left out.
SYSTEM_MESSAGE_TABLE = 0x0EEF11
SYSTEM_MESSAGE_COUNT = 14
SYSTEM_MESSAGE_BYTES = 40


def system_messages(rom):
    subs = text.load_dict(rom)
    rows = []
    for i in range(SYSTEM_MESSAGE_COUNT):
        at = SYSTEM_MESSAGE_TABLE + 2 * i
        row = text.decode_string(rom, 0x0E0000 + (rom[at] | rom[at + 1] << 8), subs).strip()
        row = row.replace("{item}", "\x1f").replace("{num}", "\x0e")
        row = ds_names.rename_text("".join(MESSAGE_GLYPHS.get(c, c) for c in row))
        rows.append(shown_line(row, SYSTEM_MESSAGE_BYTES, "\x7f\x0e\x1f"))
    return rows


def decode(rom):
    if len(rom) != 0x400000:
        raise ValueError("Expected verified headerless USA ROM")
    bank = rom[0x0C0000:0x0D0000]
    names = {}
    snes_names = {}
    for category, count, offset in [
        ("enemy", 256, 0x6500),
        ("item", 242, 0x0B5E),
        ("tech", 117, 0x15C4),
    ]:
        raw = [fixed_name(bank[offset + i * 11 : offset + (i + 1) * 11]) for i in range(count)]
        names[category] = ds_names.rename_table(category, raw)
        snes_names[category] = [ds_names.snes_name(name) for name in raw]
        if max(map(len, names[category])) >= NAME_BYTES:
            raise ValueError(f"A {category} name does not fit {NAME_BYTES} bytes")
    descs = descriptions(rom)
    messages = battle_messages(rom)
    system = system_messages(rom)
    tables = {}
    for name, (start, stride, count) in TABLES.items():
        data = rom[start : start + stride * count]
        if len(data) != stride * count:
            raise ValueError("Truncated combat table")
        tables[name] = dict(
            rom_offset=start, stride=stride, count=count, sha256=hashlib.sha256(data).hexdigest()
        )
    for name, (start, stride) in VARIABLE_TABLES.items():
        tables[name] = dict(rom_offset=start, stride=stride, extent="original CC bank")
    intro = {}
    for enemy_id in (0x0C, 0x92):
        offset = 0x4700 + enemy_id * 23
        rec = bank[offset : offset + 23]
        reward = bank[0x5E00 + enemy_id * 7 : 0x5E00 + (enemy_id + 1) * 7]
        ai_pointer, ai_script = original_ai_script(bank, enemy_id)
        intro[str(enemy_id)] = dict(
            name=names["enemy"][enemy_id],
            hp=u16(rec),
            level=rec[2],
            speed=rec[9],
            magic=rec[10],
            hit=rec[11],
            evasion=rec[12],
            magic_defense=rec[13],
            attack=rec[14],
            defense=rec[15],
            xp=u16(reward),
            gold=u16(reward, 2),
            drop=reward[4],
            charm=reward[5],
            tp=reward[6],
            ai_pointer=ai_pointer,
            ai_hex=ai_script.hex(" "),
        )
    manifest = dict(
        rom_sha256=ROM_SHA256,
        reference_commit=REFERENCE_COMMIT,
        bank_cc_sha256=hashlib.sha256(bank).hexdigest(),
        bank_e4_sha256=hashlib.sha256(rom[0x240000:0x250000]).hexdigest(),
        rom_data_bytes=65536 * 2
        + 256
        + 23
        + DEMO_RECORDS * DEMO_RECORD_BYTES
        + DEMO_PARTY_BYTES
        + (256 + 242 + 117) * NAME_BYTES
        + (242 + 118) * DESCRIPTION_BYTES
        + MESSAGE_COUNT * MESSAGE_BYTES
        + SYSTEM_MESSAGE_COUNT * SYSTEM_MESSAGE_BYTES,
        descriptions={
            c: dict(pointer_table=0xCC0000 + t, count=n) for c, (t, n) in DESCRIPTIONS.items()
        },
        messages=dict(pointer_table=0xCC0000 + MESSAGE_TABLE, count=MESSAGE_COUNT),
        system_messages=dict(
            pointer_table=0xC00000 + SYSTEM_MESSAGE_TABLE, count=SYSTEM_MESSAGE_COUNT
        ),
        work_ram_bytes=0,
        tables=tables,
        intro_enemies=intro,
        limits=[
            "The data bank is preserved whole; presence of a table is not a claim that every combat effect is implemented.",
            "ASCII item/tech names omit type icons; all original name bytes remain in the bank.",
        ],
    )
    return dict(
        bank_cc=restored_items.rebalanced(bank),
        bank_e4=rom[0x240000:0x250000],
        rng=rom[0x3DBA61:0x3DBB61],
        demo_records=demo_records(rom),
        demo_party=demo_party(rom),
        ai_action_lengths=rom[0x3DBA4A:0x3DBA61],
        names=names,
        snes_names=snes_names,
        descriptions=descs,
        messages=messages,
        system_messages=system,
        manifest=manifest,
    )


DEMO_RECORD_TABLE, DEMO_RECORDS, DEMO_RECORD_BYTES = 0x3DB957, 3, 21


def demo_records(rom):
    """The attract demo's battle records, FD:B957[7E:29AC] (C1/B743): one
    21-byte action-queue image each. The pointers must be the contiguous run
    the cartridge stores."""
    first = struct.unpack_from("<H", rom, DEMO_RECORD_TABLE)[0]
    for k in range(DEMO_RECORDS):
        pointer = struct.unpack_from("<H", rom, DEMO_RECORD_TABLE + 2 * k)[0]
        if pointer != first + k * DEMO_RECORD_BYTES:
            raise ValueError(f"FD:B957 record {k} at {pointer:04X} is not contiguous")
    start = 0x3D0000 + first
    return rom[start : start + DEMO_RECORDS * DEMO_RECORD_BYTES]


DEMO_PARTY_TABLE, DEMO_PARTY_STRIDE, DEMO_PARTY_ENTRIES, DEMO_PARTY_ENTRY_BYTES = 0x3DB99C, 56, 8, 8
DEMO_PARTY_BYTES = (
    DEMO_RECORDS - 1
) * DEMO_PARTY_STRIDE + DEMO_PARTY_ENTRIES * DEMO_PARTY_ENTRY_BYTES


def demo_party(rom):
    """FD:B99C[7E:29AC] (FD:B2E8): HP/max HP/MP/max MP entries, records 56
    bytes (7 entries) apart. FD:B2FD writes eight entries, so each record's
    eighth is the next one's first, and the last record's runs to FD:BA4A."""
    stride = DEMO_PARTY_STRIDE
    first = struct.unpack_from("<H", rom, DEMO_PARTY_TABLE)[0]
    for k in range(DEMO_RECORDS):
        pointer = struct.unpack_from("<H", rom, DEMO_PARTY_TABLE + 2 * k)[0]
        if pointer != first + k * stride:
            raise ValueError(f"FD:B99C record {k} at {pointer:04X} is not contiguous")
    start = 0x3D0000 + first
    return rom[start : start + DEMO_PARTY_BYTES]


def extract(rom, output):
    data = decode(rom)
    output.mkdir(parents=True, exist_ok=True)
    source = [
        '/* Generated from verified local USA ROM. DO NOT distribute. */\n#include "battle_data.h"\n'
    ]
    for name in ("bank_cc", "rng", "ai_action_lengths", "demo_records", "demo_party"):
        source.append(c_array("ct_battle_" + name, "uint8_t", "[%d]" % len(data[name]), data[name]))
    animation, records = e4_spans(data["bank_e4"])
    source.append(c_array("ct_battle_e4_animation", "uint8_t", "[%d]" % len(animation), animation))
    source.append(c_array("ct_battle_e4_records", "uint8_t", "[%d]" % len(records), records))
    for category in ("enemy", "tech"):
        rows = [c_string(name_letters(name)) for name in data["names"][category]]
        source.append(
            "const char ct_battle_%s_names[%d][%d] = {\n%s\n};\n"
            % (category, len(rows), NAME_BYTES, ",\n".join(rows))
        )
        # Share the DS row whenever the two spellings agree.
        variants = [
            c_string(name_letters(old)) if old and old != new else "0"
            for old, new in zip(data["snes_names"][category], data["names"][category])
        ]
        source.append(
            "const char *const ct_snes_%s_names[%d] = {\n%s\n};\n"
            % (category, len(variants), ",\n".join(variants))
        )
    for category in ("item", "tech"):
        rows = [c_string(desc) for desc in data["descriptions"][category]]
        source.append(
            "const char ct_battle_%s_descs[%d][%d] = {\n%s\n};\n"
            % (category, len(rows), DESCRIPTION_BYTES, ",\n".join(rows))
        )
    parts = ds_names.enemy_parts()
    if any(data["names"]["enemy"][index] for index in parts):
        raise ValueError("An enemy part already has a name")
    source.append(
        "const CtBattlePartName ct_battle_part_names[CT_BATTLE_PART_NAMES] = {\n%s\n};\n"
        % ",\n".join("{%d, %s}" % (index, c_string(name)) for index, name in parts.items())
    )
    source.append(
        "const char ct_battle_messages[%d][%d] = {\n%s\n};\n"
        % (MESSAGE_COUNT, MESSAGE_BYTES, ",\n".join(map(c_string, data["messages"])))
    )
    source.append(
        "const char ct_battle_system_messages[%d][%d] = {\n%s\n};\n"
        % (
            SYSTEM_MESSAGE_COUNT,
            SYSTEM_MESSAGE_BYTES,
            ",\n".join(map(c_string, data["system_messages"])),
        )
    )
    (output / "battle_assets.c").write_text("".join(source), encoding="ascii")
    (output / "battle_manifest.json").write_text(
        json.dumps(data["manifest"], indent=2) + "\n", encoding="utf-8"
    )
    return data["manifest"]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=snes_rom())
    parser.add_argument("--out", type=Path, default=ROOT / "build/generated")
    args = parser.parse_args()
    manifest = extract(read_rom(args.rom), args.out)
    print(
        "Extracted native battle data: 256 enemy records, original PC/item/AI tables; 0 bytes work RAM"
    )
    print(
        "Blue Imp: %s; Gato: %s"
        % (manifest["intro_enemies"]["12"]["name"], manifest["intro_enemies"]["146"]["name"])
    )


if __name__ == "__main__":
    main()
