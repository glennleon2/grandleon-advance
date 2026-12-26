"""Reusable, execution-free original field-program/service audit.

The source dispatch addresses come from the verified ROM's C0:5D6E table.
Native opcode admission comes from the switch in event_opcodes.inc. Operand
services are classified separately: a case label is not proof its consumer
exists. This scans all encoded instructions, including unexecuted branches;
it makes no reachability or source-equivalence claim.
"""

from __future__ import annotations

import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
import sys

import toolpath  # noqa: F401
from roms import snes_rom
from extract_assets import ROOT, ROM_SHA256, read_rom

sys.path.insert(0, str(ROOT / "third_party/belthasar/assets"))
import script
from opening_content import EVENT_SCENES, NAMES
from event_memory import inspect_access
from event_services import ff_service


SOURCE_NOTES = {
    0x28: "Branch unless object lies inside source camera box",
    0x2D: "Branch unless filtered button or direction is held",
    0x33: "Claim a script-selected shared palette slot and upload source colors",
    0x47: "Set animation raster deadline",
    0x5D: "Add byte local to byte local, preserving high bytes",
    0x7B: "Direct ballistic jump with retained velocity high bytes",
    0x9A: "One literal-coordinate movement burst with script duration",
    0x8F: "Approach party member until adjacent or inside camera box",
    0x98: "One script-sized animated movement burst toward object",
    0x99: "One script-sized animated movement burst toward party slot",
    0x9E: "Approach object while preserving facing and animation",
    0x9F: "Approach party slot while preserving facing and animation",
    0xC7: "Add inventory item whose id is read from a local",
    0xC8: "Request/acknowledge native menu service",
    0xD6: "Detach active party object in place; keep roster holes",
    0xD5: "Scripted equipment exchange or full confiscation; preserve Ayla weapon",
    0xD7: "Copy inventory item count to a local",
    0xDB: "Source field no-operation (C0/3AEE)",
    0xDC: "Stage safe-return location independently of pending destination",
    0xF4: "Set automatic scroll mode; zero clears both deltas",
    0xFE: "Eight interpolated8.8 channels drive the quad color window",
    0xFF: "Switch to sequence machine or request screen service",
}
EVIDENCE_EVENT = "ev_627d7100f110e410230e7eb8fdd2720d4a8ee029c17cf8756dd82ce457273d4e"
PARTIAL_HOST_OPS = {
    0x2E: "Original eight-slot clock and live/base color pages; unbound composites and virtual OBJ rows use range adaptations",
}


def implemented_opcodes(path=ROOT / "src/event/event_opcodes.inc"):
    """Read the actual dispatcher, not a second hardcoded admission list."""
    source = Path(path).read_text(encoding="utf-8")
    start = re.search(r"switch\s*\(op\)\s*\{", source)
    if not start:
        raise ValueError("Cannot locate EventVm opcode switch")
    end = re.compile(r"default:\s*fail\(v, o, p, op\);\s*return 1;").search(source, start.end())
    if end is None:
        raise ValueError("Cannot locate EventVm unsupported-opcode arm")
    return {
        int(s, 16)
        for s in re.findall(r"case\s+0x([0-9A-Fa-f]+)\s*:", source[start.end() : end.start()])
    }


def source_catalog(rom, admitted=None):
    """Metadata table for all256 source opcode dispatch entries."""
    admitted = implemented_opcodes() if admitted is None else admitted
    result = {}
    for op in range(256):
        at = 0x5D6E + op * 2
        handler = int.from_bytes(rom[at : at + 2], "little")
        result[op] = {
            "opcode": f"{op:02X}",
            "dispatch_address": f"C0:{at:04X}",
            "source_handler": f"C0:{handler:04X}",
            "description": SOURCE_NOTES.get(op, f"Source field opcode {op:02X}"),
            "native_admitted": op in admitted,
            "source_invalid_handler": handler == 0x5F6E,
        }
        if op in (0x2D, 0x47, 0xC7, 0xD7, 0xF4):
            result[op]["evidence_id"] = EVIDENCE_EVENT
        if op in (0x33, 0xD6, 0xDC):
            # This retained record contains the complete D6/DC observations.
            record = ROOT / "build/re/rea-story-party-warp.json"
            if record.exists():
                raw = json.loads(record.read_text())
                data = raw.get("structuredContent", raw)
                if "evidence_id" in data:
                    result[op]["evidence_id"] = data["evidence_id"]
    return result


def service_status(op, operands):
    """Return disposition, consumer and limitation for operand-specific ops."""
    if op in PARTIAL_HOST_OPS:
        return "partial", "host effects", PARTIAL_HOST_OPS[op]
    if op in (0xED, 0xEE):
        return (
            "native",
            "audio output-port wait",
            "Polls original busy/counter bits; native audio host publishes ports before event visits",
        )
    if op in (0x29, 0x2A, 0x2B, 0x2C, 0x2F, 0x32):
        if op == 0x29 and operands[0] & 0x7F >= 47:
            return "unsupported", "caption record", "Outside47-record source text table"
        return (
            "native",
            "field caption plane",
            "Original text conversion, request/NMI order and scroll; native BG3 presentation",
        )
    if op == 0xFE:
        return (
            "partial",
            "native quad color window",
            "Source channel timing/raster geometry; additive fixed RGB is an exact window-clipped tint layer, subtraction uses palette copies or 8bpp tiles, else a fitted alpha blend",
        )
    if op == 0xC8:
        x = operands[0]
        if x >= 0xC0:
            return (
                ("native", "name entry", "")
                if x <= 0xC7
                else ("unsupported", "menu service", "Invalid character/menu id")
            )
        if x >= 0x80:
            return (
                ("native", "shop", "")
                if x < 0x98
                else ("unsupported", "shop", "Shop catalog has24 entries")
            )
        return (
            "native",
            ("party exchange" if not x else "load/new game" if x & 1 else "save picker"),
            "",
        )
    if op == 0x88:
        x = operands[0]
        if x == 0 or x in (0x20, 0x30) or 0x80 <= x < 0x90:
            return "native", "actor palette restore/rotation/blob", ""
        if 0x40 <= x < 0x60:
            return (
                "native",
                "actor palette ramp",
                "Shared source record clock, per-channel transform and retained live palette",
            )
        return (
            "native",
            "source palette no-operation",
            "Original C0/48BD consumes selectors outside the dispatched families",
        )
    if op == 0xFF:
        row = ff_service(operands[0])
        return row["status"], row["consumer"], row["limitation"]
    return "native", "EventVm", "Opcode family admitted; execution coverage is separate"


def audit_program(rom, scene, functions, body, admitted=None, catalog=None):
    """Audit any already-extracted EventProgram (function rows + body bytes)."""
    admitted = implemented_opcodes() if admitted is None else admitted
    catalog = source_catalog(rom, admitted) if catalog is None else catalog
    instructions = []
    counts = Counter()
    p = 0
    while p < len(body):
        op = body[p]
        try:
            n = script.op_len(body, p)
        except (IndexError, ValueError) as e:
            raise ValueError(f"Scene{scene} malformed opcode at{p:04X}") from e
        if n < 1 or p + n > len(body):
            raise ValueError(f"Scene{scene} instruction overruns body at{p:04X}")
        status, consumer, limitation = service_status(op, body[p + 1 : p + n])
        if op not in admitted:
            status, consumer, limitation = "unsupported", "EventVm", "Opcode has no native handler"
        row = {
            "pc": f"{p:04X}",
            "opcode": f"{op:02X}",
            "length": n,
            "source_handler": catalog[op]["source_handler"],
            "status": status,
            "consumer": consumer,
        }
        if op in (0x88, 0xC8, 0xFF):
            row["selector"] = f"{body[p + 1]:02X}"
        if limitation:
            row["limitation"] = limitation
        access = inspect_access(op, body[p : p + n])
        if access:
            row["memory"] = access
            if access["unmapped"]:
                row["status"] = "unsupported"
                status = "unsupported"
                row["consumer"] = "source memory"
                row["limitation"] = "Unmapped source byte access"
        instructions.append(row)
        counts[status] += 1
        p += n
    boundaries = {int(row["pc"], 16) for row in instructions}
    flat = [n for obj in functions for n in obj]
    invalid_functions = sorted({n for n in flat if n not in boundaries})
    return {
        "scene": scene,
        "name": NAMES.get(scene, ""),
        "body_sha256": hashlib.sha256(body).hexdigest(),
        "body_size": len(body),
        "actor_count": len(functions),
        "scan_scope": "all encoded instructions, not executed paths",
        "counts": dict(counts),
        "invalid_function_entries": invalid_functions,
        "instructions": instructions,
    }


def load_program(rom, scene):
    if not 0 <= scene < 512:
        raise ValueError("Original field scene must be0..511")
    at = 0x360000 + scene * 14
    index = int.from_bytes(rom[at + 8 : at + 10], "little")
    functions, body = script.load_script(rom, index)
    return index, functions, body


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=snes_rom())
    parser.add_argument(
        "--scenes",
        help="Comma-separated original decimal/0xhex scene ids; defaults to extracted catalog",
    )
    parser.add_argument(
        "--body",
        type=Path,
        help="Audit an arbitrary extracted raw EventProgram body instead of loading scenes",
    )
    parser.add_argument(
        "--functions", type=Path, help="Optional JSON array of actor/function rows for --body"
    )
    parser.add_argument("--out", type=Path)
    parser.add_argument(
        "--strict",
        action="store_true",
        help="Exit1 for unsupported services or invalid function entries",
    )
    args = parser.parse_args()
    rom = read_rom(args.rom)
    admitted = implemented_opcodes()
    catalog = source_catalog(rom, admitted)
    rows = []
    if args.body:
        functions = json.loads(args.functions.read_text()) if args.functions else []
        rows.append(audit_program(rom, -1, functions, args.body.read_bytes(), admitted, catalog))
    else:
        scenes = (
            [int(s.strip(), 0) for s in args.scenes.split(",")] if args.scenes else EVENT_SCENES
        )
        for scene in dict.fromkeys(scenes):
            index, functions, body = load_program(rom, scene)
            row = audit_program(rom, scene, functions, body, admitted, catalog)
            row["source_script"] = index
            rows.append(row)
    counts = Counter()
    for row in rows:
        counts.update(row["counts"])
    report = {
        "schema_version": 1,
        "source_rom_sha256": ROM_SHA256,
        "native_dispatch_sha256": hashlib.sha256(
            (ROOT / "src/event/event_opcodes.inc").read_bytes()
        ).hexdigest(),
        "scope": "Static data/service admission audit; no original or native game execution",
        "counts": dict(counts),
        "opcode_catalog": list(catalog.values()),
        "programs": rows,
    }
    if args.out:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(json.dumps(report, indent=2) + "\n")
    else:
        print(json.dumps(report, indent=2))
    print(
        f"Event audit: {len(rows)} programs; {dict(counts)}; static admission only", file=sys.stderr
    )
    if args.strict and (
        counts["unsupported"] or any(row["invalid_function_entries"] for row in rows)
    ):
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
