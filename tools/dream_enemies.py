"""Battle data of the enemies the DS version adds.

Enemies 252-254 and 260-296 have no SNES records. Their DS records keep the
SNES layouts with some operands widened from a byte to a halfword, so they are
narrowed here to the shapes the SNES battle code already reads:

* AI programs become SNES scripts. The same conversion turns 246 of the 252
  original enemies' DS programs into the exact SNES bytes (verify_grammar).
* Techs 256 and up take one-byte names from ADDED_TECH_BASE.
* Announcements become ordinals into one message list.
* The twelve-byte sprite record drops its two padding bytes (E4:F600).
"""

import json
import struct

from battle_script_census import op_length, handler, END_HANDLERS, u16
from extras_viewer_assets import clean

ADDED_ENEMIES = (*range(252, 255), *range(260, 297))
ADDED_TECH_BASE = 0xC0
FIRST_ADDED_TECH = 256
LAST_ADDED_TECH = 265
FIRST_ADDED_BANK = 193
ORIGINAL_ENEMIES = 252
# The other six DS scripts of original enemies are edited.
SAME_SCRIPTS = 246

OVERLAY0_BASE = 0x020FD800
ENEMY_ACTIONS = 0x02115E44 - OVERLAY0_BASE
ENEMY_ATTACK_HEADERS = 0x02115D24 - OVERLAY0_BASE
ATTACK_TRACK_TABLE = 0x02116424 - OVERLAY0_BASE
TECH_TRACK_TABLE = 0x02116224 - OVERLAY0_BASE
PALETTE_WORDS = 0x02116024 - OVERLAY0_BASE
ANIMATION_WORDS = 0x02116624 - OVERLAY0_BASE
# Overlay 3, base 021216E0: 021456C0 reads five bytes per tech, 021451CC eight per enemy.
TECH_CONFIG = 0x702A8
ATTACK_CONFIG = 0x707DC
PC_TECH_CONFIG = 0x6F8C0
WEAPON_CONFIG = 0x6FEC0
WEAPONS = 86
# 021451A8 selects the weapon each Shade carries.
SHADE_WEAPONS = {252: 0x55, 253: 0x1A, 254: 0x27}

# ARM9 tables behind 02044DE0 / 02044DF0 and the enemy sprite records.
SPRITE_RECORDS = 0x58D48
SLOT_ADDRESSES = 0x58470
INTERVAL_ADDRESSES = 0x582DC

SNES_CD = 0x0D0000
SNES_CE = 0x0E0000
SEQUENCE_ORIGIN = 0x6E0C
ADDED_TRACK_BANK = 0x12
WEAPON_FRAMES = 0x00
EFFECT_FRAMES = 0x60

CONDITION_PRESENCE = 4
# Actions with a tech, by the offset of its widened number.
TECH_AT = {0x02: 1, 0x12: 1, 0x15: 1, 0x10: 2, 0x16: 2}
MESSAGE_OPS = (0x02, 0x0A, 0x0B, 0x0C, 0x0D, 0x0F, 0x10, 0x11, 0x12, 0x14, 0x15, 0x16)


def halfword(data, at):
    return struct.unpack_from("<H", data, at)[0]


def narrow_condition(condition):
    """One four-byte SNES condition. Presence keeps its enemy ID's high byte
    in the operand the SNES leaves zero."""
    if condition["kind"] == "condition_default":
        return b""
    raw = bytes.fromhex(condition["raw_hex"]).ljust(4, b"\0")
    if raw[0] == CONDITION_PRESENCE:
        return bytes((raw[0], raw[2], raw[1], raw[3]))
    return raw


def narrow_action(action, message, tech):
    raw = bytes.fromhex(action["raw_hex"])
    op = raw[0]
    if op not in MESSAGE_OPS:
        return raw
    tail = bytes((message(halfword(raw, len(raw) - 2)),))
    if op in TECH_AT:
        at = TECH_AT[op]
        return raw[:at] + bytes((tech(halfword(raw, at)),)) + raw[at + 2 : -2] + tail
    return raw[:-2] + tail


def narrow_program(entry, message, tech):
    out = b""
    for section in entry["sections"]:
        for block in section["blocks"]:
            out += b"".join(map(narrow_condition, block["conditions"])) + b"\xfe"
            out += b"".join(narrow_action(a, message, tech) for a in block["actions"]) + b"\xfe"
        out += b"\xff"
    return out


def verify_grammar(rom, slots):
    """Prove the narrowing on the original enemies: count exact SNES scripts."""

    def byte(value):
        if value > 255:
            raise ValueError("Original enemy uses a widened operand")
        return value

    pointers = 0x0C8B08
    same = 0
    for entry in slots:
        enemy = entry["enemy_id"]
        if enemy >= ORIGINAL_ENEMIES or entry["empty"]:
            continue
        try:
            program = narrow_program(entry, byte, byte)
        except ValueError:
            continue
        start = 0x0C0000 | halfword(rom, pointers + enemy * 2)
        same += rom[start : start + len(program)] == program
    if same != SAME_SCRIPTS:
        raise ValueError(f"DS script grammar matches {same} SNES scripts, not {SAME_SCRIPTS}")
    return same


class Tracks:
    """The added animation tracks, relocated into one block with their headers."""

    def __init__(self, rom, sequences, subroutines):
        self.rom, self.sequences, self.subroutines = rom, sequences, subroutines
        self.data = bytearray()
        self.placed = {}
        self.headers = {}

    def length(self, at):
        op = self.sequences[at]
        if op == 0x1F or handler(self.rom, op) in END_HANDLERS:
            return 1, True
        if op == 0x80:
            return 1 + (self.sequences[at + 1] & 15), False
        # Fixed-width ops: the length comes from the op's SNES handler.
        return op_length(self.rom, self.rom.index(bytes((op,)), SNES_CE)), False

    def check_subroutine(self, selector):
        """A called CE subroutine must be the SNES one."""
        start = u16(self.rom, SNES_CE + selector * 2)
        if u16(self.subroutines, 0x10000 + selector * 2) != start:
            raise ValueError(f"Changed battle subroutine {selector:02X}")
        at = start
        for _ in range(1024):
            op = self.rom[SNES_CE + at]
            last = op == 0x1F or handler(self.rom, op) in END_HANDLERS
            size = 1 if last else op_length(self.rom, SNES_CE + at)
            if (
                self.rom[SNES_CE + at : SNES_CE + at + size]
                != self.subroutines[0x10000 + at : 0x10000 + at + size]
            ):
                raise ValueError(f"Changed battle subroutine {selector:02X}")
            if last:
                return
            at += size
        raise ValueError(f"Unterminated battle subroutine {selector:02X}")

    def track(self, start):
        if start not in self.placed:
            at = start
            for _ in range(1024):
                if self.sequences[at] == 0x1E:
                    self.check_subroutine(self.sequences[at + 1])
                size, last = self.length(at)
                if size < 1:
                    raise ValueError(f"Unknown battle track op at {at:04X}")
                at += size
                if last:
                    break
            else:
                raise ValueError(f"Unterminated battle track at {start:04X}")
            self.placed[start] = len(self.data)
            self.data += self.sequences[start:at]
        return self.placed[start]

    def header(self, offset, table, selector):
        """The 24-bit address of a track header: the SNES one when it is the same."""
        original = halfword(self.rom, SNES_CD + table + selector * 2)
        if original - SEQUENCE_ORIGIN == offset:
            return SNES_CD | original
        if offset not in self.headers:
            masks = self.sequences[offset : offset + 4]
            count = sum(value.bit_count() for value in masks)
            starts = struct.unpack_from(f"<{count}H", self.sequences, offset + 4)
            pointers = struct.pack(f"<{count}H", *map(self.track, starts))
            self.headers[offset] = len(self.data)
            self.data += masks + pointers
        return ADDED_TRACK_BANK << 16 | self.headers[offset]


def effect_sheets(rom, overlay3):
    """DS effect sheet number to the SNES pair of OBJ sheets and frame packet.

    Each DS table lists the same records in the same order as its SNES table,
    with the three SNES bytes replaced by one sheet number.
    """
    sheets = {}

    def add(number, record, frame_table):
        value = (*record, frame_table)
        if sheets.setdefault(number, value) != value:
            raise ValueError(f"DS effect sheet {number:02X} has two SNES records")

    for tech in range(256):
        add(
            overlay3[TECH_CONFIG + tech * 5 + 1],
            rom[SNES_CD + 0x5526 + tech * 7 + 1 :][:3],
            EFFECT_FRAMES,
        )
    for tech in range(1, 0x75):
        add(
            overlay3[PC_TECH_CONFIG + tech * 5 + 1],
            rom[SNES_CD + 0x45A6 + tech * 7 + 1 :][:3],
            EFFECT_FRAMES,
        )
    # A weapon has ranged, close and critical records.
    for kind in range(WEAPONS * 3):
        add(
            overlay3[WEAPON_CONFIG + kind * 3],
            rom[SNES_CD + 0x4015 + kind * 5 :][:3],
            WEAPON_FRAMES,
        )
    return sheets


def animations(rom, overlay0, overlay3, tracks):
    """Animation records: two attacks per enemy, then the added techs."""
    sheets = effect_sheets(rom, overlay3)
    records = []

    def add(selector, snes_table, track_table, sheet, palette, animation, program, weapon):
        offset = halfword(overlay0, track_table + selector * 2)
        row = (
            tracks.header(offset, snes_table, selector),
            halfword(overlay0, PALETTE_WORDS + palette * 2),
            halfword(overlay0, ANIMATION_WORDS + animation * 2),
            *sheet,
            program,
            selector,
            weapon,
        )
        if row not in records:
            records.append(row)
        return records.index(row)

    attacks = {}
    for enemy in ADDED_ENEMIES:
        weapon = SHADE_WEAPONS.get(enemy, 0)
        pair = []
        for alternate in range(2):
            selector, number, palette, animation = overlay3[
                ATTACK_CONFIG + enemy * 8 + alternate * 4 :
            ][:4]
            pair.append(
                add(
                    selector,
                    0x5FF0,
                    ATTACK_TRACK_TABLE,
                    sheets[number],
                    palette,
                    animation,
                    0xFF,
                    weapon,
                )
            )
        attacks[enemy] = pair
    techs = {}
    for tech in range(FIRST_ADDED_TECH, LAST_ADDED_TECH + 1):
        selector, number, palette, animation, program = overlay3[TECH_CONFIG + tech * 5 :][:5]
        techs[tech] = add(
            selector, 0x61F0, TECH_TRACK_TABLE, sheets[number], palette, animation, program, 0
        )
    return records, attacks, techs


def item_ids(items, names):
    """DS packed item IDs to SNES inventory IDs, matched by DS name."""
    ids = {name.lower(): index for index, name in enumerate(names) if name}
    return {
        item["packed_id"]: ids.get(clean(item["name"]["text"]).strip("? ").lower(), 0)
        for item in items
    }


def sprite_record(arm9, enemy):
    raw = arm9[SPRITE_RECORDS + enemy * 12 :][:12]
    bank = halfword(raw, 4)
    if bank > 255:
        raise ValueError(f"Enemy {enemy} pose bank does not fit its record")
    return bytes((*raw[:3], bank, *raw[6:]))


def pose_banks(arm9, slots, intervals, banks):
    """Pose and dwell rows of the banks the SNES does not have."""
    out = []
    for bank in range(FIRST_ADDED_BANK, max(banks) + 1):
        if bank not in banks:
            out.append((b"", b""))
            continue
        start, end = struct.unpack_from("<HH", arm9, SLOT_ADDRESSES + bank * 2)
        dwell = halfword(arm9, INTERVAL_ADDRESSES + bank * 2)
        out.append((slots[start:end], intervals[dwell : dwell + (end - start) // 4]))
    return out


def verify_attacks(rom, overlay0, selectors):
    """The physical attack records the added enemies use are the SNES ones."""
    for selector in selectors:
        action = overlay0[ENEMY_ACTIONS + selector * 20 :][:20]
        original = rom[0x0C88CA + selector * 11 :][:11]
        effect = halfword(action, 6)
        if (action[1], action[3], effect) != (original[0], original[2], original[4]):
            raise ValueError(f"Changed DS enemy attack {selector}")
        if (
            overlay0[ENEMY_ATTACK_HEADERS + effect * 12 :][:12]
            != rom[0x0C89C6 + effect * 12 :][:12]
        ):
            raise ValueError(f"Changed DS enemy attack effect {effect}")


def c_bytes(data):
    return "{" + ",".join(map(str, data)) + "}"


def build(rom, arm9, overlay0, overlay3, source, decoded, catalog, items, item_names):
    """Everything the battle needs, as C lines, plus the tech IDs and a report."""
    matches = verify_grammar(rom, decoded["all_slots"])
    entries = {row["enemy_id"]: row for row in decoded["entries"]}
    records = {row["enemy_id"]: row for row in catalog}
    if tuple(sorted(entries)) != ADDED_ENEMIES:
        raise ValueError("Unexpected added enemy set")
    actions = [
        a
        for e in entries.values()
        for s in e["sections"]
        for b in s["blocks"]
        for a in b["actions"]
    ]
    texts = {
        a["announcement_id"]: a["announcement_text_candidate"]["text"]
        for a in actions
        if a.get("announcement_id")
    }
    message_ids = sorted(
        {
            halfword(raw, len(raw) - 2)
            for raw in (bytes.fromhex(a["raw_hex"]) for a in actions)
            if raw[0] in MESSAGE_OPS
        }
        - {0}
    )
    if set(message_ids) - set(texts) or len(message_ids) > 254:
        raise ValueError("Added enemy announcement without its text")
    tech_ids = sorted({a["tech_id"] for a in actions if "tech_id" in a})

    def message(value):
        return message_ids.index(value) + 1 if value else 0

    def tech(value):
        if value < FIRST_ADDED_TECH:
            if (
                value >= ADDED_TECH_BASE
                and value <= ADDED_TECH_BASE + LAST_ADDED_TECH - FIRST_ADDED_TECH
            ):
                raise ValueError(f"Tech {value} collides with an added tech name")
            return value
        if value > LAST_ADDED_TECH:
            raise ValueError(f"Unknown added tech {value}")
        return value - FIRST_ADDED_TECH + ADDED_TECH_BASE

    tracks = Tracks(
        rom, source("PS_BIN/BattleAnimeDate/MonSeqDat.bin"), source("PS_BIN/YANBIN6.BIN")
    )
    animation_rows, attacks, techs = animations(rom, overlay0, overlay3, tracks)
    verify_attacks(
        rom, overlay0, {0} | {r["stats"]["alternate_attack_selector"] for r in records.values()}
    )
    inventory = item_ids(items, item_names)
    programs, rows, lost = b"", [], {}
    banks = set()
    for enemy in ADDED_ENEMIES:
        program = narrow_program(entries[enemy], message, tech)
        # C1:B49A finds the reactions after the first FF byte of the script.
        if (
            program.index(0xFF)
            != len(narrow_program(dict(sections=entries[enemy]["sections"][:1]), message, tech)) - 1
        ):
            raise ValueError(f"Enemy {enemy} program hides its reactions")
        row = records[enemy]
        stats = bytes.fromhex(row["source"]["stats_hex"])[:23]
        reward = row["rewards"]
        loot = []
        for key in ("drop_packed", "charm_packed"):
            packed = reward[key]
            loot.append(inventory[packed] if packed else 0)
            if packed and not loot[-1]:
                lost[enemy] = packed
        rewards = struct.pack("<HHBBB", reward["xp"], reward["gold"], *loot, reward["tp"])
        sprite = sprite_record(arm9, enemy)
        if sprite[3] >= FIRST_ADDED_BANK:
            banks.add(sprite[3])
        name = clean(row["name"]).strip()
        rows.append(
            "  {"
            + ",".join(
                (
                    c_bytes(stats),
                    c_bytes(rewards),
                    c_bytes(sprite),
                    c_bytes(attacks[enemy]),
                    str(len(programs)),
                    json.dumps(name),
                )
            )
            + "},"
        )
        programs += program
    poses = pose_banks(
        arm9, source("PS_BIN/SlotAddress.bin"), source("PS_BIN/IntervalAddress.bin"), banks
    )
    lines = [
        f"const uint8_t ct_dream_ai_programs[{len(programs)}]={c_bytes(programs)};",
        "const CtDreamEnemy ct_dream_enemies[CT_DREAM_ENEMY_COUNT]={",
        *rows,
        "};",
        f"const uint8_t ct_dream_battle_tracks[{len(tracks.data)}]={c_bytes(tracks.data)};",
        "const CtDreamAnimation ct_dream_animations[]={",
        *(
            "  {"
            + f"0x{r[0]:06X},0x{r[1]:04X},0x{r[2]:04X},{{{r[3]},{r[4]}}},"
            + ",".join(map(str, r[5:]))
            + "},"
            for r in animation_rows
        ),
        "};",
        f"const uint8_t ct_dream_tech_animations[CT_DREAM_ADDED_TECH_COUNT]={c_bytes(techs.values())};",
    ]
    for index, (pose, dwell) in enumerate(poses):
        if pose:
            lines.append(f"static const uint8_t pose_bank_{index}[]={c_bytes(pose)};")
            lines.append(f"static const uint8_t dwell_bank_{index}[]={c_bytes(dwell)};")
    lines.append(
        f"const CtDreamPoseBank ct_dream_pose_banks[{len(poses)}]={{"
        + ",".join(
            f"{{pose_bank_{i},dwell_bank_{i},{len(p) // 4}}}" if p else "{0,0,0}"
            for i, (p, _) in enumerate(poses)
        )
        + "};"
    )
    lines.append(f"const unsigned ct_dream_pose_bank_count={len(poses)};")
    report = dict(
        added_enemies=len(rows),
        snes_scripts_reproduced=matches,
        ai_bytes=len(programs),
        track_bytes=len(tracks.data),
        animation_records=len(animation_rows),
        pose_bytes=sum(len(p) + len(d) for p, d in poses),
        added_techs=len(techs),
        loot_without_inventory_item=lost,
    )
    return (
        lines,
        tech_ids,
        {tech_id: tech(tech_id) for tech_id in tech_ids},
        message_ids,
        texts,
        report,
    )
