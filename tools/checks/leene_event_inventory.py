"""Inventory the supplied USA ROM's fair scripts, without rewriting events.

Each function is a static byte range ending at the next distinct entry point;
conditional paths are retained. This is coverage evidence, not a claim that a
default-state dialogue simulator exercises every branch.
"""

from __future__ import annotations
import argparse
import hashlib
import json
import re
from pathlib import Path
import toolpath  # noqa: F401
from roms import snes_rom
from extract_assets import ROOT, read_rom
from extract_events import script, text
from opening_content import NAMES

SCENES = (5, 439, 6, 7, 434, 8)
TEXT_OPS = (0xBB, 0xC0, 0xC1, 0xC2, 0xC3, 0xC4)


def inventory(rom):
    dictionary = text.load_dict(rom)
    supported = {
        int(s, 16)
        for s in re.findall(
            r"case 0x([0-9A-Fa-f]{2}):", (ROOT / "src/event/event_opcodes.inc").read_text()
        )
    }
    scenes = []
    for scene in SCENES:
        h = rom[0x360000 + scene * 14 : 0x360000 + scene * 14 + 14]
        index = int.from_bytes(h[8:10], "little")
        objects, body = script.load_script(rom, index)
        actors, _ = script.extract_actors(rom, scene)
        entries = sorted({p for obj in objects for p in obj} | {len(body)})
        instructions = []
        p = 0
        while p < len(body):
            n = script.op_len(body, p)
            instructions.append((p, body[p], body[p : p + n]))
            p += n
        tables = sorted(
            {int.from_bytes(b[1:4], "little") - 0xC00000 for _, op, b in instructions if op == 0xB8}
        )
        dialogues = {}
        for _, op, b in instructions:
            if op not in TEXT_OPS:
                continue
            for table in tables:
                ptr = table + b[1] * 2
                address = (table & 0xFF0000) | int.from_bytes(rom[ptr : ptr + 2], "little")
                dialogues[f"{table:06X}:{b[1]:02X}"] = text.decode_string(
                    rom, address, dictionary, namesub=True, pb="\f", ind="  "
                )
        funcs = []
        for start, end in zip(entries, entries[1:]):
            uses = [
                (i, k)
                for i, obj in enumerate(objects)
                for k, entry in enumerate(obj)
                if entry == start
            ]
            ins = [(p, op, b) for p, op, b in instructions if start <= p < end]
            funcs.append(
                dict(
                    start=start,
                    end=end,
                    entry_uses=uses,
                    instructions=[
                        dict(
                            address=p,
                            op=f"{op:02X}",
                            hex=b.hex(" ").upper(),
                            text=[dialogues[f"{t:06X}:{b[1]:02X}"] for t in tables]
                            if op in TEXT_OPS
                            else [],
                        )
                        for p, op, b in ins
                    ],
                )
            )
        scenes.append(
            dict(
                scene=scene,
                name=NAMES[scene],
                script=index,
                actor_count=len(objects),
                bytecode_size=len(body),
                sha256=hashlib.sha256(body).hexdigest(),
                actors=actors,
                unsupported_opcodes=sorted(
                    {f"{op:02X}" for _, op, _ in instructions if op not in supported}
                ),
                dialogues=dialogues,
                functions=funcs,
                host_calls=[
                    dict(address=p, opcode=f"{op:02X}", hex=b.hex(" ").upper())
                    for p, op, b in instructions
                    if op in (0xC8, 0xFF, 0xD8)
                ],
            )
        )
    return dict(rom_sha256=hashlib.sha256(rom).hexdigest(), scenes=scenes)


def write_dump(result):
    lines = []
    for s in result["scenes"]:
        lines.append(f"\nSCENE {s['scene']} {s['name']} script {s['script']}\n")
        for a in s["actors"]:
            lines.append("ACTOR " + json.dumps(a))
        for f in s["functions"]:
            uses = ", ".join(f"{o:02X}/{slot:X}" for o, slot in f["entry_uses"])
            lines.append(f"\nFUNCTION {f['start']:04X}..{f['end']:04X} ({uses})")
            for ins in f["instructions"]:
                extra = " | ".join(t.replace("\n", "\\n").replace("\f", "\\f") for t in ins["text"])
                lines.append(f"{ins['address']:04X} {ins['hex']:<29} {extra}")
    return "\n".join(lines) + "\n"


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--rom", type=Path, default=snes_rom())
    parser.add_argument("--out", type=Path, default=ROOT / "build/re/leene-events")
    args = parser.parse_args()
    result = inventory(read_rom(args.rom))
    args.out.mkdir(parents=True, exist_ok=True)
    (args.out / "inventory.json").write_text(json.dumps(result, indent=2) + "\n")
    (args.out / "functions.txt").write_text(write_dump(result), encoding="utf-8")
    for s in result["scenes"]:
        print(
            s["scene"],
            s["name"],
            s["actor_count"],
            s["bytecode_size"],
            "unsupported=" + ",".join(s["unsupported_opcodes"]),
            "host=" + str(s["host_calls"]),
        )
