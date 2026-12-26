"""Bind packed DS item identities to names, guide notes and discovery bits."""

from __future__ import annotations

import json
from pathlib import Path
import struct

from extract_nds_assets import ROOT, sha256, write_json
from nds_program import ARM9_DECODED_SHA256

EXTRAS_SHA256 = "36a1669b3935acdad9fa81233e1c9acb84c5e721fad08bfe592b63f57b3cebad"
BASES_OFFSET = 0x5FB2C
LENGTHS_OFFSET = 0x5FB38
ACQUISITION_BASES_OFFSET = 0x20136
CATEGORIES = ("weapons", "armor", "helms", "accessories", "consumables", "key_items")


def packed_to_linear(packed: int, bases, lengths) -> int:
    if not 0 <= packed <= 65535:
        raise ValueError("Packed item identity is not a halfword")
    category, index = packed >> 12, packed & 4095
    if category >= len(bases) or index >= lengths[category]:
        raise ValueError("Packed item identity is outside source category")
    return bases[category] + index


def bind_items(
    out: Path = ROOT / "build/generated/nds", evidence_dir: Path = ROOT / "build/re/nds"
) -> dict:
    arm9 = (evidence_dir / "arm9-decoded.bin").read_bytes()
    extras = (evidence_dir / "overlay_09-decoded.bin").read_bytes()
    if sha256(arm9) != ARM9_DECODED_SHA256 or sha256(extras) != EXTRAS_SHA256:
        raise ValueError("Unexpected item mapping program identity")
    bases = list(struct.unpack_from("<6H", arm9, BASES_OFFSET))
    lengths = list(struct.unpack_from("<6H", arm9, LENGTHS_OFFSET))
    acquisition_bases = list(struct.unpack_from("<6H", extras, ACQUISITION_BASES_OFFSET))
    if (bases, lengths, acquisition_bases) != (
        [0, 111, 161, 200, 259, 302],
        [111, 50, 39, 59, 43, 45],
        [0, 111, 161, 200, 259, 292],
    ):
        raise ValueError("Unexpected item category table")
    items = json.loads((out / "items.json").read_text(encoding="utf-8"))["entries"]
    acquisition = json.loads((out / "messages/ex_itemget.json").read_text(encoding="utf-8"))["rows"]
    entries = []
    for category, (base, count) in enumerate(zip(bases, lengths)):
        for index in range(count):
            linear, packed = base + index, (category << 12) | index
            if packed_to_linear(packed, bases, lengths) != linear:
                raise ValueError("Inconsistent item conversion")
            acquisition_index = acquisition_bases[category] + index
            entry = dict(
                linear_index=linear,
                packed_id=packed,
                category=CATEGORIES[category],
                category_index=index,
                name=items[linear]["name"],
                acquisition_index=acquisition_index,
                acquisition=acquisition[acquisition_index]
                if acquisition_index < len(acquisition)
                else None,
                discovery=dict(
                    state_byte_offset=0x24A4 + (linear >> 3),
                    serialized_payload_byte_offset=0x20CA + (linear >> 3),
                    bit_mask=1 << (linear & 7),
                ),
            )
            entries.append(entry)
            items[linear].update(
                packed_id=packed,
                category=CATEGORIES[category],
                category_index=index,
                acquisition_index=acquisition_index,
                acquisition=entry["acquisition"],
                discovery=entry["discovery"],
            )
    if len(entries) != 347:
        raise ValueError("Incomplete item identity map")
    result = dict(
        schema_version=1,
        categories=[
            dict(
                category=CATEGORIES[i],
                packed_category=i,
                linear_base=bases[i],
                count=lengths[i],
                acquisition_base=acquisition_bases[i],
            )
            for i in range(6)
        ],
        sources=dict(
            name_bases=dict(
                artifact="arm9-decoded.bin", offset=BASES_OFFSET, sha256=ARM9_DECODED_SHA256
            ),
            category_lengths=dict(artifact="arm9-decoded.bin", offset=LENGTHS_OFFSET),
            acquisition_bases=dict(
                artifact="overlay_09-decoded.bin",
                offset=ACQUISITION_BASES_OFFSET,
                sha256=EXTRAS_SHA256,
            ),
        ),
        accessors=dict(
            packed_to_linear="0x02040204", acquisition_consumer="0x02134034..0x021340D0"
        ),
        evidence=dict(
            acquisition_consumer="ev_23313687a5d0cac98500a55a3e45d61666ecf908c56d40ef5c9621b10a630e8f"
        ),
        entries=entries,
        limitations=[
            "Catalog slots include empty/dummy items and do not establish obtainability.",
            "The packed-to-linear helper itself does not enforce the category bounds this offline parser checks.",
            "Serialized payload offsets do not establish the save chip/file slot base.",
            "ex_item remains a distinct treasure/reward label ordering.",
        ],
    )
    write_json(
        out / "items.json",
        dict(
            entries=items,
            limitation="Packed IDs and acquisition indices are source-mapped; ex_item treasure labels are a separate catalog.",
        ),
    )
    write_json(out / "item-guide-decoding.json", result)
    return result


if __name__ == "__main__":
    print(json.dumps({"mapped_slots": len(bind_items()["entries"])}))
