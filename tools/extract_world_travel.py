"""Extract unchanged C2:2A44 world entrance/event/transition lists and pointers."""

import hashlib
import json
import argparse
from pathlib import Path

from extract_assets import ROOT, read_rom, c_array
from extract_world_ambient import descriptor
from extract_opening_assets import packet
import world_1999
from roms import snes_rom


def era_data(rom, era):
    d = descriptor(rom, era)
    raw = packet(rom, 0x6FFC0, d[21])
    at = 0
    lists = []
    counts = []
    for stride in (7, 3, 3, 2):
        if at >= len(raw):
            raise ValueError(f"World {era} trigger count leaves original packet")
        count = raw[at]
        at += 1
        if not count or at + count * stride > len(raw):
            raise ValueError(f"World {era} trigger list leaves original packet")
        lists.append(raw[at : at + count * stride])
        counts.append(count)
        at += count * stride
    if era == world_1999.ERA:
        # The ROM leaves this era's entrance list with one unarmed record.
        lists[0] = world_1999.entrance_records()
        counts[0] = len(lists[0]) // 7
    script = packet(rom, 0x6FFE0, d[22])
    pointers = [int.from_bytes(lists[3][i : i + 2], "little") for i in range(0, len(lists[3]), 2)]
    for r in range(counts[1]):
        index = ((lists[1][r * 3 + 2] << 1) & 255) // 2
        if index >= len(pointers):
            raise ValueError(f"World {era} event index outside source pointer table")
        if lists[1][r * 3] & 0x80 and not 0x400 <= pointers[index] < 0x400 + len(script):
            raise ValueError(f"World {era} event script leaves original world program")
    return dict(
        records=lists[:3],
        pointers=pointers,
        counts=counts,
        decoded_bytes=len(raw),
        consumed_bytes=at,
        sha256=hashlib.sha256(raw).hexdigest(),
    )


def extract(rom, out):
    source = ['/* Original USA ROM, local use only. */\n#include "world_travel.h"\n']
    initializers = []
    report = dict(rom_sha256=hashlib.sha256(rom).hexdigest(), eras={})
    for era in range(8):
        data = era_data(rom, era)
        names = []
        for table, records in enumerate(data["records"]):
            name = f"ct_world_travel_{era}_{table}"
            names.append(name)
            source.append(c_array(name, "uint8_t", f"[{len(records)}]", records))
        name = f"ct_world_travel_{era}_scripts"
        source.append(c_array(name, "uint16_t", f"[{len(data['pointers'])}]", data["pointers"]))
        initializers.append(
            "    {{"
            + ",".join(names)
            + "},"
            + name
            + ",{"
            + ",".join(map(str, data["counts"][:3]))
            + "},"
            + str(data["counts"][3])
            + "},"
        )
        report["eras"][era] = {
            k: data[k] for k in ("counts", "decoded_bytes", "consumed_bytes", "sha256")
        }
    source.append(
        "const CtWorldTravelEra ct_world_travel_eras[8]={\n" + "\n".join(initializers) + "\n};\n"
    )
    out.mkdir(parents=True, exist_ok=True)
    (out / "world_travel_assets.c").write_text("".join(source), encoding="ascii")
    (out / "world-travel-manifest.json").write_text(json.dumps(report, indent=2), encoding="ascii")
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=snes_rom())
    parser.add_argument("--out", type=Path, default=ROOT / "build/generated")
    args = parser.parse_args()
    print(json.dumps(extract(read_rom(args.rom), args.out), indent=2))
