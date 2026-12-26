"""DS backward-LZ decoding and source-bound combat table extraction.

The format was checked against ndspy's format documentation; this decoder is
independent, strict, and restricted to the verified cartridge's footer layout.
No program bytes are executed. Derived offsets are not direct ROM offsets.
"""

from __future__ import annotations

from pathlib import Path
import struct

from extract_nds_assets import sha256, write_json

STATS_OFFSET = 0x62868
REWARDS_OFFSET = 0x61B64
ENEMY_COUNT = 333
ARM9_DECODED_SHA256 = "4c5b89f97ef65ff14f0da9b3b27412857f875e8b2f9bd4b29233ce2379dddfb5"


def decompress_blz(data: bytes) -> tuple[bytes, dict]:
    if len(data) < 8:
        raise ValueError("Truncated BLZ footer")
    packed, extra = struct.unpack_from("<II", data, len(data) - 8)
    header = packed >> 24
    compressed = packed & 0xFFFFFF
    if not 8 <= header <= compressed <= len(data) or not extra:
        raise ValueError("Unsupported BLZ footer")
    if data[len(data) - header : len(data) - 8] != b"\xff" * (header - 8):
        raise ValueError("Invalid BLZ padding")
    prefix = len(data) - compressed
    size = len(data) + extra
    if size > 16 * 1024 * 1024:
        raise ValueError("Excessive BLZ output")
    out = bytearray(size)
    out[:prefix] = data[:prefix]
    src, dst = len(data) - header, size

    def take() -> int:
        nonlocal src
        if src <= prefix:
            raise ValueError("Truncated BLZ stream")
        src -= 1
        return data[src]

    while dst > prefix:
        flags = take()
        for bit in range(7, -1, -1):
            if dst == prefix:
                break
            if flags & (1 << bit):
                high, low = take(), take()
                length = (high >> 4) + 3
                displacement = ((high & 15) << 8 | low) + 3
                if length > dst - prefix or dst + displacement > size:
                    raise ValueError("Invalid BLZ back reference")
                for _ in range(length):
                    dst -= 1
                    out[dst] = out[dst + displacement]
            else:
                dst -= 1
                out[dst] = take()
    if src != prefix:
        raise ValueError("Unconsumed BLZ stream")
    return bytes(out), dict(
        codec="DS-backward-LZ",
        compressed_size=len(data),
        prefix_bytes=prefix,
        footer_bytes=header,
        output_size=size,
        output_sha256=sha256(out),
    )


def decode_programs(programs, payloads, evidence_dir: Path):
    decoded = {}
    records = []
    for row in programs:
        if row["path"] == "arm7.bin":
            continue
        raw = payloads[row["path"]]
        if row["path"] == "arm9.bin" or row.get("compressed"):
            data, codec = decompress_blz(raw)
        else:
            data, codec = raw, dict(codec="none", output_sha256=sha256(raw), output_size=len(raw))
        if row.get("kind") == "overlay" and len(data) != row["ram_size"]:
            raise ValueError("Decoded overlay size differs from header")
        if row["path"] == "arm9.bin" and sha256(data) != ARM9_DECODED_SHA256:
            raise ValueError("Unexpected decoded ARM9 identity")
        name = row["path"].replace(".bin", "-decoded.bin")
        (evidence_dir / name).write_bytes(data)
        records.append(dict(path=name, source=row, decoding=codec))
        decoded[row["path"]] = data
    write_json(evidence_dir / "decoded-programs.json", records)
    return decoded


def combat_tables(arm9: bytes, messages, out: Path):
    if sha256(arm9) != ARM9_DECODED_SHA256:
        raise ValueError("Unexpected decoded ARM9 identity")
    names = messages["monster"]["rows"]
    rows = []
    for i in range(ENEMY_COUNT):
        at, rt = STATS_OFFSET + i * 24, REWARDS_OFFSET + i * 10
        s, r = arm9[at : at + 24], arm9[rt : rt + 10]
        if len(s) != 24 or len(r) != 10 or s[23]:
            raise ValueError("Unexpected enemy record boundary/padding")
        hp = struct.unpack_from("<H", s)[0]
        xp, gold, drop, charm, tp = struct.unpack("<5H", r)
        rows.append(
            dict(
                enemy_id=i,
                name=names[i]["text"],
                name_source=names[i],
                stats=dict(
                    hp=hp,
                    level=s[2],
                    status_immunity_raw=list(s[3:6]),
                    unknown_6_7=list(s[6:8]),
                    vigor=s[8],
                    speed=s[9],
                    magic=s[10],
                    hit=s[11],
                    evade=s[12],
                    magic_defense=s[13],
                    attack=s[14],
                    defense=s[15],
                    elemental_coefficients_raw=list(s[16:20]),
                    flags_raw=list(s[20:22]),
                    alternate_attack_selector=s[22],
                ),
                rewards=dict(xp=xp, gold=gold, drop_packed=drop, charm_packed=charm, tp=tp),
                source=dict(
                    artifact="arm9-decoded.bin",
                    artifact_sha256=sha256(arm9),
                    stats_offset=at,
                    stats_address=0x02000000 + at,
                    stats_hex=s.hex(),
                    rewards_offset=rt,
                    rewards_hex=r.hex(),
                ),
            )
        )
    payload = dict(
        count=ENEMY_COUNT,
        stats_stride=24,
        rewards_stride=10,
        stats_offset=STATS_OFFSET,
        rewards_offset=REWARDS_OFFSET,
        basis="REA ARM9 accessors 0x02044DB8 (24-byte stride) and 0x02044DCC (10-byte stride); original stat fields align with SNES records.",
        limitations=[
            "Packed loot values are DS item identities, not SNES item numbers.",
            "Raw elemental/status flags are retained without claiming UI label semantics.",
            "Trailing enemy/name slots include placeholders and noncombat objects.",
        ],
        entries=rows,
    )
    write_json(out / "enemies.json", payload)
    new = [r for r in rows if 260 <= r["enemy_id"] <= 296 or r["enemy_id"] in (252, 253, 254)]
    write_json(
        out / "ds-enemies.json",
        dict(
            entries=new,
            classification="DS additions occupy reused shade slots 252..254 and slots 260..296; boss forms remain separate records.",
        ),
    )
    return rows


def bestiary_tables(overlay: bytes, messages, enemies, out: Path):
    """Extract split boss/ordinary display tables; preserve opaque UI metadata."""
    entries = []
    tables = (("ordinary", 0x6C00, 158, 0), ("boss", 0x6520, 88, 160))
    for kind, start, count, text_base in tables:
        for i in range(count):
            at = start + i * 20
            raw = overlay[at : at + 20]
            words = list(struct.unpack("<10H", raw))
            enemy_id = words[0]
            if not 0 <= enemy_id < ENEMY_COUNT:
                raise ValueError("Bestiary enemy reference outside combat table")
            text_id = text_base + i
            entries.append(
                dict(
                    kind=kind,
                    group_index=i,
                    text_index=text_id,
                    enemy_id=enemy_id,
                    enemy_name=enemies[enemy_id]["name"],
                    name=messages["ex_mon"]["rows"][text_id],
                    locales=messages["ex_monspot"]["rows"][text_id],
                    techs=messages["ex_montec"]["rows"][text_id],
                    ui_words_raw=words,
                    source=dict(
                        artifact="overlay_18-decoded.bin",
                        artifact_sha256=sha256(overlay),
                        file_offset=at,
                        raw_hex=raw.hex(),
                    ),
                )
            )
    # Sequential group membership, source names, and shared table shape are
    # observed. Discovery flags and alternate-form controls need more tracing.
    write_json(
        out / "bestiary.json",
        dict(
            ordinary_count=158,
            boss_count=88,
            text_slots=260,
            entries=entries,
            limitation="Primary enemy IDs are recovered from display tables; opaque words, alternate-form selection and discovery persistence remain unverified.",
        ),
    )
