"""Shared source address contract for extraction, audits and the native VM.

The high part of the existing native system array is private scratch, not an
extra SNES memory image. Literal bytecode accesses never alias that scratch.
"""

import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CONTRACT = json.loads((ROOT / "data/event-memory.json").read_text())
REGIONS = [dict(r, address=int(r["address"], 16)) for r in CONTRACT["regions"]]


def canonical(address):
    bank, low = address >> 16, address & 65535
    if (bank < 0x40 or 0x80 <= bank < 0xC0) and low < 0x2000:
        return 0x7E0000 + low
    return address


def region_at(address, write=False):
    address = canonical(address)
    for r in REGIONS:
        if r["address"] <= address < r["address"] + r["size"]:
            return r["name"]
    if (
        not write
        and (address & 0xFFFF) in (0x2140, 0x2142)
        and (address >> 16 < 0x40 or 0x80 <= address >> 16 < 0xC0)
    ):
        return "audio_port"
    return None


def accesses(op, data):
    """Literal source spans. data includes the opcode; blobs are one span."""
    if op in range(0x48, 0x4F):
        address = int.from_bytes(data[1:4], "little")
        size = len(data) - 6 if op == 0x4E else 2 if op in (0x49, 0x4B, 0x4D) else 1
        return address, size, op >= 0x4A
    if op == 0x1C:
        return 0x7F0000 + int.from_bytes(data[1:3], "little"), 2, False
    if op in (0x53, 0x54):
        return 0x7F0000 + int.from_bytes(data[1:3], "little"), 2 if op == 0x54 else 1, False
    if op in (0x56, 0x58, 0x59):
        return 0x7F0000 + int.from_bytes(data[2:4], "little"), 2 if op == 0x59 else 1, True
    return None


def inspect_access(op, data):
    span = accesses(op, data)
    if span is None:
        return None
    address, size, write = span
    names = set()
    unmapped = []
    for at in range(address, address + size):
        name = region_at(at, write)
        if name:
            names.add(name)
        else:
            unmapped.append(f"{at:06X}")
    return dict(
        address=f"{address:06X}", size=size, write=write, regions=sorted(names), unmapped=unmapped
    )


def generate_c():
    rows = []
    for r in REGIONS:
        rows.append(
            "{0x%06Xu,%d,%d,EVENT_MEMORY_%s}"
            % (r["address"], r["size"], r["offset"], r["storage"].upper())
        )
    return (
        "const EventMemoryRegion event_memory_regions[] = {\n"
        + ",\n".join(rows)
        + "\n};\nconst unsigned event_memory_region_count=sizeof(event_memory_regions)/sizeof(event_memory_regions[0]);\n"
    )
