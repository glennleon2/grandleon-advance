"""Extract the four source DS-only Music Box sequences, banks and samples.

Nitro file layout follows the published ndspy format structures, implemented
independently here with source bounds and SHA256 retained. No ROM is executed.
"""

from __future__ import annotations
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import struct
import math
from extract_music import half_rate_pcm

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "build/generated/nds/nitrofs/sound/sound_data.sdat"
IDS = (92, 93, 94, 95)
STEP = (
    7,
    8,
    9,
    10,
    11,
    12,
    13,
    14,
    16,
    17,
    19,
    21,
    23,
    25,
    28,
    31,
    34,
    37,
    41,
    45,
    50,
    55,
    60,
    66,
    73,
    80,
    88,
    97,
    107,
    118,
    130,
    143,
    157,
    173,
    190,
    209,
    230,
    253,
    279,
    307,
    337,
    371,
    408,
    449,
    494,
    544,
    598,
    658,
    724,
    796,
    876,
    963,
    1060,
    1166,
    1282,
    1411,
    1552,
    1707,
    1878,
    2066,
    2272,
    2499,
    2749,
    3024,
    3327,
    3660,
    4026,
    4428,
    4871,
    5358,
    5894,
    6484,
    7132,
    7845,
    8630,
    9493,
    10442,
    11487,
    12635,
    13899,
    15289,
    16818,
    18500,
    20350,
    22385,
    24623,
    27086,
    29794,
    32767,
)


def u16(b, o):
    return struct.unpack_from("<H", b, o)[0]


def u32(b, o):
    return struct.unpack_from("<I", b, o)[0]


def sha(b):
    return hashlib.sha256(b).hexdigest()


class Sdat:
    def __init__(self, b):
        if b[:4] != b"SDAT" or u32(b, 8) != len(b):
            raise ValueError("Invalid SDAT header")
        self.data = b
        self.info = u32(b, 24)
        self.fat = u32(b, 32)
        self.tables = struct.unpack_from("<8I", b, self.info + 8)

    def entry(self, kind, index):
        table = self.info + self.tables[kind]
        if not 0 <= index < u32(self.data, table):
            raise ValueError("SDAT record outside table")
        offset = u32(self.data, table + 4 + index * 4)
        if not offset:
            raise ValueError("Empty SDAT record")
        return self.info + offset

    def file(self, index):
        if not 0 <= index < u32(self.data, self.fat + 8):
            raise ValueError("SDAT FAT index outside table")
        o, n = struct.unpack_from("<II", self.data, self.fat + 12 + index * 16)
        if o + n > len(self.data):
            raise ValueError("SDAT FAT range outside source")
        return self.data[o : o + n], dict(
            file_id=index, offset=o, size=n, sha256=sha(self.data[o : o + n])
        )


def varint(b, o):
    n = 0
    for _ in range(4):
        v = b[o]
        o += 1
        n = n * 128 + (v & 127)
        if not v & 128:
            return n, o
    raise ValueError("Overlong SSEQ variable integer")


def inspect_sequence(data):
    """Walk reachable command boundaries, including calls and track opens."""
    start = u32(data, 24)
    b = data[start:]
    pending = [0]
    seen = {}
    branches = []
    while pending:
        p = pending.pop()
        while p not in seen:
            if not 0 <= p < len(b):
                raise ValueError("SSEQ branch outside sequence")
            begin = p
            op = b[p]
            p += 1
            if op < 128:
                p += 1
                _, p = varint(b, p)
            elif op in (0x80, 0x81):
                _, p = varint(b, p)
            elif op in (0x93, 0x94, 0x95):
                if op == 0x93:
                    p += 1
                target = int.from_bytes(b[p : p + 3], "little")
                p += 3
                pending.append(target)
                branches.append(dict(offset=begin, opcode=op, target=target))
            elif 0xB0 <= op <= 0xBD:
                p += 3
            elif 0xC0 <= op <= 0xD6:
                p += 1
            elif op in (0xE0, 0xE1, 0xE3, 0xFE):
                p += 2
            elif op in (0xA2, 0xFC, 0xFD, 0xFF):
                pass
            else:
                raise ValueError(f"Unreviewed SSEQ opcode {op:02X} at {begin:X}")
            if p > len(b):
                raise ValueError("Truncated SSEQ instruction")
            seen[begin] = (op, p - begin)
            if op in (0x94, 0xFD, 0xFF):
                break
    return dict(
        data_offset=start,
        command_count=len(seen),
        command_counts={
            f"{k:02X}": v for k, v in sorted(Counter(op for op, n in seen.values()).items())
        },
        branches=branches,
        decoded_bytes=sum(n for op, n in seen.values()),
        body_bytes=len(b),
    )


def extract(out=ROOT / "build/generated/nds/music"):
    b = SOURCE.read_bytes()
    if sha(b) != "feb24ccf0b7961055bfb8bd02de1dc4e3de39b41b6ca8540d720337d47b9c81a":
        raise ValueError("Unexpected source SDAT identity")
    s = Sdat(b)
    out = Path(out)
    out.mkdir(parents=True, exist_ok=True)
    records = []
    for sid in IDS:
        seq_entry = s.entry(0, sid)
        seq_fid = u16(b, seq_entry)
        bank_id = u16(b, seq_entry + 4)
        sequence, seq_source = s.file(seq_fid)
        bank_entry = s.entry(2, bank_id)
        bank, bank_source = s.file(u16(b, bank_entry))
        waves = []
        for wave_id in struct.unpack_from("<4H", b, bank_entry + 4):
            if wave_id == 0xFFFF:
                continue
            entry = s.entry(3, wave_id)
            wave, wave_source = s.file(u16(b, entry))
            path = f"wave_archive_{wave_id}.swar"
            (out / path).write_bytes(wave)
            waves.append(dict(archive_id=wave_id, path=path, source=wave_source))
        seq_path = f"bgm_{sid}.sseq"
        bank_path = f"bank_{bank_id}.sbnk"
        (out / seq_path).write_bytes(sequence)
        (out / bank_path).write_bytes(bank)
        records.append(
            dict(
                bgm_id=sid,
                volume=b[seq_entry + 6],
                sequence=dict(
                    path=seq_path, source=seq_source, structure=inspect_sequence(sequence)
                ),
                bank=dict(id=bank_id, path=bank_path, source=bank_source),
                waves=waves,
            )
        )
    result = dict(
        source=dict(path=str(SOURCE.relative_to(ROOT)), size=len(b), sha256=sha(b)), songs=records
    )
    (out / "manifest.json").write_text(json.dumps(result, indent=2) + "\n")
    return result


def decode_wave(b, offset):
    codec, looped, rate, timer, loop_words, length_words = struct.unpack_from("<BBHHHI", b, offset)
    encoded = b[offset + 12 : offset + 12 + (loop_words + length_words) * 4]
    if len(encoded) != (loop_words + length_words) * 4:
        raise ValueError("Truncated SWAR wave")
    if codec != 2:
        raise ValueError("This source profile requires the observed IMA-ADPCM samples")
    predictor = struct.unpack_from("<h", encoded)[0]
    index = encoded[2]
    if index > 88:
        raise ValueError("Invalid IMA-ADPCM starting index")
    pcm = []
    for value in encoded[4:]:
        for nibble in (value & 15, value >> 4):
            step = STEP[index]
            delta = step >> 3
            if nibble & 1:
                delta += step >> 2
            if nibble & 2:
                delta += step >> 1
            if nibble & 4:
                delta += step
            predictor = max(-32768, min(32767, predictor + (-delta if nibble & 8 else delta)))
            index = max(0, min(88, index + (-1, -1, -1, -1, 2, 4, 6, 8)[nibble & 7]))
            pcm.append(predictor)
    loop = max(0, (loop_words - 1) * 8) if looped else len(pcm)
    if not 0 <= loop < len(pcm) and looped:
        raise ValueError("Invalid ADPCM loop")
    return pcm, loop, rate


def generate_assets(out=ROOT / "build/generated"):
    manifest = extract()
    base = ROOT / "build/generated/nds/music"
    waves = []
    wave_ids = {}
    zones = []
    zone_ids = {}
    songs = []
    for song in manifest["songs"]:
        archive = {}
        bank = (base / song["bank"]["path"]).read_bytes()
        for row in song["waves"]:
            b = (base / row["path"]).read_bytes()
            n = u32(b, 0x38)
            for i in range(n):
                pcm, loop, rate = decode_wave(b, u32(b, 0x3C + i * 4))
                original_rate = rate
                key = (sha(struct.pack("<" + "h" * len(pcm), *pcm)), loop)
                if key not in wave_ids:
                    wave_ids[key] = len(waves)
                    levels = []
                    # The native output is13.379kHz. Keep a filtered half-rate
                    # base and two further mips; retain source clock in each
                    # zone, and halve the native sample step correspondingly.
                    pcm, loop = half_rate_pcm([v / 256 for v in pcm], loop)
                    rate /= 2
                    for level in range(3):
                        # The same 47-tap periodic-loop filter and mip
                        # selection used by the SNES path keep alias
                        # energy bounded when a note transposes above the root.
                        sample = [max(-128, min(127, round(v))) for v in pcm]
                        levels.append(dict(pcm=sample, loop=loop, rate=rate))
                        if level < 2:
                            pcm, loop = half_rate_pcm(sample, loop)
                            rate /= 2
                    waves.append(levels)
                archive[i] = (wave_ids[key], original_rate)

        def note_definition(kind, raw):
            if kind != 1:
                raise ValueError(f"Unsupported source instrument kind {kind}")
            wid, archive_slot, pitch, attack, decay, sustain, release, pan = struct.unpack_from(
                "<HH6B", raw
            )
            if archive_slot != 0:
                raise ValueError("Unexpected nonzero wave archive slot")
            w, rate = archive[wid]
            key = (w, round(rate), pitch, attack, decay, sustain, release, pan)
            if key not in zone_ids:
                zone_ids[key] = len(zones)
                zones.append(key)
            return zone_ids[key]

        maps = []
        count = u32(bank, 0x38)
        for i in range(count):
            kind = bank[0x3C + i * 4]
            o = u16(bank, 0x3D + i * 4)
            mapping = [0xFFFF] * 128
            if kind == 1:
                mapping = [note_definition(kind, bank[o : o + 10])] * 128
            elif kind == 16:
                lo, hi = bank[o : o + 2]
                o += 2
                for key in range(lo, hi + 1):
                    mapping[key] = note_definition(u16(bank, o), bank[o + 2 : o + 12])
                    o += 12
            elif kind == 17:
                ends = list(bank[o : o + 8])
                o += 8
                lo = 0
                for j, hi in enumerate(ends):
                    if not hi and j:
                        break
                    z = note_definition(u16(bank, o), bank[o + 2 : o + 12])
                    o += 12
                    for key in range(lo, hi + 1):
                        mapping[key] = z
                    lo = hi + 1
            elif kind:
                raise ValueError("Unexpected SBNK instrument type")
            maps.append(mapping)
        songs.append(
            dict(
                id=song["bgm_id"],
                volume=song["volume"],
                sequence=(base / song["sequence"]["path"]).read_bytes()[28:],
                maps=maps,
            )
        )
    out = Path(out)
    out.mkdir(parents=True, exist_ok=True)
    lines = [
        "/* Generated from source Nitro SSEQ/SBNK/SWAR, no rendered music. */",
        '#include "nds_audio.h"',
    ]

    def array(name, ctype, values):
        lines.append(f"static const {ctype} {name}[] = {{")
        for a in range(0, len(values), 32):
            lines.append(",".join(map(str, values[a : a + 32])) + ",")
        lines.append("};")

    for i, levels in enumerate(waves):
        for j, w in enumerate(levels):
            array(f"nds_wave_{i}_{j}", "int8_t", w["pcm"])
    lines.append("const CtNdsWave ct_nds_waves[][3] = {")
    for i, levels in enumerate(waves):
        lines.append(
            "{"
            + ",".join(
                "{" + f"nds_wave_{i}_{j},{len(w['pcm'])},{w['loop']}" + "}"
                for j, w in enumerate(levels)
            )
            + "},"
        )
    lines.append("};")
    lines.append("const CtNdsZone ct_nds_zones[] = {")

    def fall(n):
        return (
            65535
            if n == 127
            else 0x3C00
            if n == 126
            else n * 2 + 1
            if n < 50
            else 0x1E00 // (126 - n)
        )

    attack_top = [143, 137, 132, 127, 123, 116, 109, 100, 92, 84, 73, 63, 51, 38, 26, 14, 5, 1, 0]
    gains = [round(32767 * 10 ** (-i / 200)) for i in range(724)]
    for w, rate, pitch, a, d, s, r, pan in zones:
        sustain = next((i for i, g in enumerate(gains) if g <= s * 32767 // 127), 723) if s else 723
        attack = 255 - a if a < 109 else attack_top[a - 109]
        pitch_base, remainder = divmod(65536 * rate, 13379 * 16)
        if 65535 * rate + remainder >= 2**32:
            raise ValueError("Pitch numerator exceeds native profile")
        lines.append(
            "{"
            + f"{w},{rate},{pitch},{pan},{attack},{fall(d)},{fall(r)},{sustain},{pitch_base},{remainder}"
            + "},"
        )
    lines.append("};")
    for i, s in enumerate(songs):
        array(f"nds_seq_{i}", "uint8_t", list(s["sequence"]))
        array(f"nds_map_{i}", "uint16_t", [z for m in s["maps"] for z in m])
    lines.append("const CtNdsSong ct_nds_songs[4] = {")
    for i, s in enumerate(songs):
        lines.append(
            "{"
            + f"nds_seq_{i},nds_map_{i},{len(s['sequence'])},{len(s['maps'])},{s['id']},{s['volume']}"
            + "},"
        )
    lines.append("};")
    lines.append(
        "const uint16_t ct_nds_env_gain[724] = {"
        + ",".join(str(round(32767 * 10 ** (-i / 200))) for i in range(724))
        + "};"
    )
    lines.append(
        "const uint32_t ct_nds_semitone[13] = {"
        + ",".join(str(round(65536 * 2 ** (i / 12))) for i in range(13))
        + "};"
    )
    lines.append(
        "const int8_t ct_nds_sine[128] = {"
        + ",".join(str(round(127 * math.sin(i * math.tau / 128))) for i in range(128))
        + "};"
    )
    (out / "nds_music_assets.c").write_text("\n".join(lines) + "\n")
    summary = dict(
        unique_samples=len(waves),
        zones=len(zones),
        pcm_bytes=sum(len(w["pcm"]) for levels in waves for w in levels),
        sequence_bytes=sum(len(s["sequence"]) for s in songs),
        base_downsample=2,
        derived_waves=[
            dict(
                index=i,
                levels=[
                    dict(
                        samples=len(w["pcm"]),
                        loop=w["loop"],
                        sha256=sha(bytes(v & 255 for v in w["pcm"])),
                    )
                    for w in levels
                ],
            )
            for i, levels in enumerate(waves)
        ],
    )
    (base / "conversion.json").write_text(json.dumps(summary, indent=2) + "\n")
    return summary


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=ROOT / "build/generated/nds/music")
    parser.add_argument("--generate-assets", action="store_true")
    args = parser.parse_args()
    if args.generate_assets:
        print(json.dumps({k: v for k, v in generate_assets().items() if k != "derived_waves"}))
    else:
        r = extract(args.out)
        print(
            json.dumps(
                [
                    dict(
                        id=x["bgm_id"], command_counts=x["sequence"]["structure"]["command_counts"]
                    )
                    for x in r["songs"]
                ],
                indent=2,
            )
        )
