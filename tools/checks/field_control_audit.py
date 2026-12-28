"""Inventory field instruction admission and control-sensitive operands.

SNES programs come from the verified ROM. DS programs come from the current
generated, relinked catalogue, including intentional dungeon edits. This is
static coverage, not proof that every branch executes or releases control.
"""

from __future__ import annotations

import toolpath  # noqa: F401

import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re

from event_audit import ROOT, audit_program, implemented_opcodes, load_program, read_rom
from event_memory import accesses, canonical
from event_services import ff_service
from lead_tile_triggers import instructions
from nds_events import instruction_length
from opening_content import EVENT_SCENES
from c_source import byte_array
from roms import snes_rom


DS_ADDRESS_PAGES = {3, 5, 0x12, 0x20, 0x2A, 0x2B, 0x2E, 0x2F, 0x3A, 0x47, 0x48}
MOVERS = {0x7A, 0x7B, 0x8F, *range(0x92, 0xA2), 0xB5, 0xB6, 0xD9, 0xDA}
CAMERA_OPS = {0xE6: "layer-scroll", 0xE7: "corner-seek", 0xF4: "automatic-scroll"}
DS_CAMERA_OPS = {0x85: "centered-reload", 0x9B: "local-seek"}
DISPLAY_OPS = {
    0x2E: "background-palette",
    0x88: "actor-palette",
    0xF0: "brightness",
    0xF1: "fixed-color",
    0xF2: "brightness-wait",
    0xF3: "fixed-color-wait",
    0xFE: "color-window",
}


def display_kind(op, raw):
    if op in DISPLAY_OPS:
        return DISPLAY_OPS[op]
    if op == 0xFF and (raw[1] < 0x90 or 0x90 <= raw[1] <= 0x9E):
        return "screen-handoff"
    if op == 0xE8 and raw[1] == 0x0B:
        return "save-point-cue"
    return None


def sensitive(op, raw):
    if op in MOVERS:
        return "movement"
    if op in (0x0B, 0x0C, 0x0D, 0x0E, 0x84, 0x87, 0xE3):
        return "control-flags"
    if op in (0x21, 0x22, 0x79):
        return "position-check"
    if op in range(0xDC, 0xE3):
        return "transition"
    span = accesses(op, raw)
    if span and span[2]:
        address, size, _ = span
        if any(0x7E1600 <= canonical(address + i) < 0x7E1700 for i in range(size)):
            return "literal-actor-write"
    return None


def ds_status(op, raw, admitted):
    if op not in admitted:
        return "unsupported", "No native opcode handler"
    if op in range(0x48, 0x4F) and raw[1] not in DS_ADDRESS_PAGES:
        return "unsupported", "Unmapped DS address page"
    if op == 0x2E and raw[1] >> 4 == 8:
        return "unsupported", "DS inline background palette upload is rejected"
    if op == 0xA2:
        return "adapted", "Lower-screen map rectangle is replaced by the native area map"
    if op == 0xA3:
        return "omitted", "Native handler advances without consuming the display change"
    if op == 0xFF:
        row = ff_service(raw[1])
        return row["status"], row["limitation"]
    return "admitted", "Handler admission only; semantics and reachability need execution"


def inventory():
    rom = read_rom(snes_rom())
    source = (ROOT / "src/event/event_opcodes.inc").read_text(encoding="utf-8")
    admitted = implemented_opcodes()
    prefix = source[: re.search(r"switch\s*\(op\)\s*\{", source).start()]
    ds_admitted = admitted | {
        int(op, 16) for op in re.findall(r"\bop\s*==\s*0x([\dA-Fa-f]+)", prefix)
    }
    snes, ds = [], []
    for scene in EVENT_SCENES:
        script, functions, body = load_program(rom, scene)
        result = audit_program(rom, scene, functions, body)
        sensitive_rows, display_rows, camera_rows = [], [], []
        for pc, raw in instructions(body):
            if raw[0] in CAMERA_OPS:
                camera_rows.append(dict(pc=pc, raw_hex=raw.hex(), category=CAMERA_OPS[raw[0]]))
            category = sensitive(raw[0], raw)
            if category:
                sensitive_rows.append(dict(pc=pc, raw_hex=raw.hex(), category=category))
            display = display_kind(raw[0], raw)
            if display:
                display_rows.append(dict(pc=pc, raw_hex=raw.hex(), category=display))
        snes.append(
            dict(
                scene=scene,
                script=script,
                counts=result["counts"],
                sensitive=sensitive_rows,
                display=display_rows,
                camera=camera_rows,
            )
        )
    route_path = ROOT / "build/generated/nds/dream-routes.json"
    routes = json.loads(route_path.read_text())
    generated_path = ROOT / "build/generated/dream_route_assets.c"
    generated = generated_path.read_text()
    for row in routes["scenes"]:
        scene = row["scene"]
        _, _, body = byte_array(generated, f"program_{scene}")
        pc = 1 + body[0] * 32
        counts, entries, display_rows, camera_rows = Counter(), [], [], []
        while pc < len(body):
            size = instruction_length(body, pc)
            if size is None:
                raise ValueError(f"Undecoded DS scene {scene} at {pc:04X}")
            raw = body[pc : pc + size]
            op = raw[0]
            camera = DS_CAMERA_OPS.get(op, CAMERA_OPS.get(op))
            if camera:
                camera_rows.append(dict(pc=pc, raw_hex=raw.hex(), category=camera))
            status, reason = ds_status(op, raw, ds_admitted)
            counts[status] += 1
            category = sensitive(op, raw) if op not in range(0x48, 0x4F) else "address-service"
            if category or status != "admitted":
                entries.append(
                    dict(pc=pc, raw_hex=raw.hex(), category=category, status=status, reason=reason)
                )
            display = display_kind(op, raw)
            if display:
                display_rows.append(dict(pc=pc, raw_hex=raw.hex(), category=display))
            pc += size
        ds.append(
            dict(
                scene=scene,
                script=row["script"],
                body_sha256=hashlib.sha256(body).hexdigest(),
                counts=dict(counts),
                sensitive=entries,
                display=display_rows,
                camera=camera_rows,
            )
        )
    counts = {}
    for label, programs in (("snes", snes), ("ds", ds)):
        total = Counter()
        for row in programs:
            total.update(row["counts"])
        display = Counter(entry["category"] for row in programs for entry in row["display"])
        counts[label] = dict(
            programs=len(programs),
            instructions=dict(total),
            display=dict(display),
            camera=dict(Counter(entry["category"] for row in programs for entry in row["camera"])),
        )
    return dict(
        scope=__doc__,
        counts=counts,
        snes=snes,
        ds=ds,
        identities={
            str(path.relative_to(ROOT)): hashlib.sha256(path.read_bytes()).hexdigest()
            for path in (
                snes_rom(),
                ROOT / "src/event/event_opcodes.inc",
                generated_path,
                route_path,
            )
        },
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=ROOT / "build/re/field-control-inventory.json")
    args = parser.parse_args()
    report = inventory()
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(report["counts"], indent=2))


if __name__ == "__main__":
    main()
