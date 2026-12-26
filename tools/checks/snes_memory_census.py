"""Census of SNES-addressed RAM mirrors that the cartridge still keeps.

Three mirrors hold original work-RAM bytes at their original addresses:

* ``EventVm.system``   $7E:0000-$2FFF, indexed by address from C and by the
  literal operands of field event opcodes 48-4E.
* the overworld engine's register blocks (src/world/world_ambient.h), which the
  object scripts reach by address.
* the sequence hosts' ``low`` image, 64 KiB borrowed over ``g_world``.

The report lists which addresses each mirror is reached at, page by page, so
a translation can start from the bytes that are really used. It reads source
text and the original event programs; it runs nothing.
See docs/snes-memory-translation.md.
"""

from __future__ import annotations

import argparse
from collections import defaultdict
import json
from pathlib import Path
import re
import sys

import toolpath  # noqa: F401
from roms import snes_rom
from extract_assets import ROOT, read_rom
from event_memory import accesses, canonical

PAGE = 256
SYSTEM_BASE = 0x7E0000
SYSTEM_SIZE = 0x3000
HEX = r"(0[xX][0-9a-fA-F]+)"
SYSTEM_PATTERNS = (
    re.compile(r"\bsystem\s*\[\s*" + HEX),
    re.compile(r"\bsystem\s*\+\s*" + HEX),
    re.compile(r"\bSYS\s*\+\s*" + HEX),
)
# The overworld engine's blocks: first address and size, as src/world/world_ambient.h keeps them.
WORLD_BLOCKS = ((0x0000, 0x100), (0x0100, 0x10), (0x0270, 0x50), (0x0920, 0x12E0))
LOW_PATTERNS = (
    re.compile(r"\blow\s*\[\s*" + HEX),
    re.compile(r"\b(?:word|CtSeqRead8|CtSeqWrite8)\(\s*(?:r->)?low\s*,\s*" + HEX),
)
LOW_FILES = (
    "sequence_core.c",
    "sequence_host.c",
    "sequence_display.c",
    "race.c",
    "race_projection.c",
    "ending_sequence.c",
    "lavos_fall.c",
    "epoch_crash.c",
)


def source_constants(patterns, names=None):
    """Address -> set of files, for every literal address a pattern captures."""
    found = defaultdict(set)
    for path in sorted((ROOT / "src").rglob("*")):
        if path.suffix not in (".c", ".h", ".inc"):
            continue
        if names is not None and path.name not in names:
            continue
        text = path.read_text(encoding="utf-8", errors="replace")
        for pattern in patterns:
            for match in pattern.finditer(text):
                found[int(match.group(1), 16)].add(path.name)
    return found


def script_system_bytes(rom):
    """System-page offsets that a literal event operand reads or writes."""
    sys.path.insert(0, str(ROOT / "third_party/belthasar/assets"))
    import script

    touched = defaultdict(set)
    for scene in range(512):
        index = int.from_bytes(
            rom[0x360000 + scene * 14 + 8 : 0x360000 + scene * 14 + 10], "little"
        )
        try:
            _functions, body = script.load_script(rom, index)
        except (IndexError, ValueError):
            continue
        at = 0
        while at < len(body):
            try:
                length = script.op_len(body, at)
            except (IndexError, ValueError):
                break
            if length < 1:
                break
            span = accesses(body[at], body[at : at + length])
            if span:
                address, size, _write = span
                for byte in range(address, address + size):
                    offset = canonical(byte) - SYSTEM_BASE
                    if 0 <= offset < SYSTEM_SIZE:
                        touched[offset].add(scene)
            at += length
    return touched


def world_block_rows(rom):
    """Script-named overworld addresses per register block; the last row is any outside them."""
    import world_script_walk

    walk, _native = world_script_walk.walk_rom(rom)
    named = sorted(walk.addresses)
    rows = []
    for first, size in WORLD_BLOCKS:
        inside = [a for a in named if first <= a < first + size]
        rows.append({"block": f"{first:04X}", "bytes": size, "script_addresses": len(inside)})
    outside = [
        a for a in named if not any(first <= a < first + size for first, size in WORLD_BLOCKS)
    ]
    rows.append(
        {
            "block": "none",
            "bytes": 0,
            "script_addresses": len(outside),
            "addresses": [f"{a:04X}" for a in outside],
        }
    )
    return rows


def page_rows(code, scripts, size):
    rows = []
    for page in range(0, size, PAGE):
        code_hits = sorted(a for a in code if page <= a < page + PAGE)
        script_hits = sorted(a for a in scripts if page <= a < page + PAGE)
        if not code_hits and not script_hits:
            continue
        rows.append(
            {
                "page": f"{page:04X}",
                "code_addresses": len(code_hits),
                "script_bytes": len(script_hits),
                "files": sorted({name for a in code_hits for name in code[a]}),
                "first": f"{min(code_hits + script_hits):04X}",
                "last": f"{max(code_hits + script_hits):04X}",
            }
        )
    return rows


def print_mirror(title, rows, size):
    used = len(rows)
    print(f"{title}: {used} of {size // PAGE} pages reached")
    for row in rows:
        print(
            f"  ${row['page']}  code {row['code_addresses']:3d}  script {row['script_bytes']:3d}"
            f"  ${row['first']}-${row['last']}  {', '.join(row['files'])}"
        )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=snes_rom())
    parser.add_argument("--out", type=Path, help="Write the full report as JSON")
    args = parser.parse_args()
    rom = read_rom(args.rom)
    system_code = source_constants(SYSTEM_PATTERNS)
    system_code = {a - (SYSTEM_BASE if a >= SYSTEM_BASE else 0): f for a, f in system_code.items()}
    system_code = {a: f for a, f in system_code.items() if 0 <= a < 0x4000}
    report = {
        "event_system": page_rows(system_code, script_system_bytes(rom), 0x4000),
        "world_blocks": world_block_rows(rom),
        "sequence_low": page_rows(source_constants(LOW_PATTERNS, LOW_FILES), {}, 0x10000),
    }
    print_mirror(
        "EventVm.system ($7E:0000-$3FFF incl. private scratch)", report["event_system"], 0x4000
    )
    print("Overworld register blocks (addresses the object scripts name):")
    for row in report["world_blocks"]:
        print(
            f"  ${row['block']}  {row['bytes']:5d} bytes  {row['script_addresses']:3d} named"
            f"  {' '.join(row.get('addresses', []))}"
        )
    print_mirror("Sequence low image (literal addresses in C)", report["sequence_low"], 0x10000)
    if args.out:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(json.dumps(report, indent=2) + "\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
