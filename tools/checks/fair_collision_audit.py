"""Audit original Fair mover choices without changing the source collision policy.

This records static ROM and native-source facts. It does not run a controller
route or establish that every NPC crossing has been observed on either console.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import re
from pathlib import Path

import toolpath  # noqa: F401
from extract_events import script
from leene_event_inventory import ROOT, inventory, read_rom


CHOICES = {
    "0D",
    "0E",
    "84",
    "7A",
    "92",
    "94",
    "95",
    "96",
    "97",
    "98",
    "9C",
    "9D",
    "A0",
    "A1",
    "B5",
    "B6",
}


def audit():
    rom = read_rom()
    original = inventory(rom)
    generated = (ROOT / "build/generated/events.c").read_text()
    pointers = script.get_entries_3byte(rom, script.SCRIPT_PTRS, 513)
    scenes = []
    for scene in original["scenes"]:
        if scene["scene"] not in (5, 439, 6):
            continue
        objects, body = script.load_script(rom, scene["script"])
        found = re.search(
            r"\bevent_body_" + str(scene["scene"]) + r"\[\]\s*=\s*\{([^}]+)\}", generated
        )
        assert found is not None
        native = bytes(int(n) for n in re.findall(r"\d+", found[1]))
        assert native == body, "Native events must retain original mover commands"
        scenes.append(
            dict(
                scene=scene["scene"],
                script=scene["script"],
                compressed_packet_rom_offset=f"0x{pointers[scene['script']]:06X}",
                bytecode_sha256=hashlib.sha256(body).hexdigest(),
                native_generated_bytecode_matches=True,
                actor_movement_functions=[
                    dict(
                        start=f"0x{f['start']:04X}",
                        entry_uses=f["entry_uses"],
                        instructions=[
                            dict(pc=f"0x{i['address']:04X}", hex=i["hex"])
                            for i in f["instructions"]
                            if i["op"] in CHOICES
                        ],
                    )
                    for f in scene["functions"]
                    if any(i["op"] in CHOICES for i in f["instructions"])
                ],
            )
        )
    objects, body = script.load_script(rom, 111)
    raw = script.lz_decompress(rom, pointers[111])
    raw_at = 1 + len(objects) * 32 + 0xC8
    assert pointers[111] == 0x380000 and body[0xC8:0xCA] == b"\x0d\x02"
    assert raw[raw_at : raw_at + 2] == b"\x0d\x02"
    assert body[0xE4:0xE7] == b"\x96\x08\x08"
    return dict(
        source_rom_sha256=original["rom_sha256"],
        scenes=scenes,
        gato=dict(
            scene=6,
            script=111,
            actor=8,
            script_pointer_table_rom_offset="0x3CFB3D",
            script_pointer_bytes=rom[0x3CFB3D:0x3CFB40].hex(" ").upper(),
            compressed_packet_rom_offset="0x380000",
            collision_instruction_body_pc="0x00C8",
            collision_instruction_decompressed_packet_offset=f"0x{raw_at:04X}",
            collision_instruction="0D 02",
            person_deflection=True,
            scenery_collision=False,
            cleanup_move_body_pc="0x00E4",
            cleanup_move="96 08 08",
            native_path="0D stores system[0x1C80+actor*2]; target96 calls "
            "event_actor_mover_contact before velocity; bit1 enables "
            "the source directional person deflection. Bit0 alone "
            "gates mover_blocked scenery checks.",
        ),
        retained_dynamic_evidence=dict(
            stationary_player_approach="build/oracle/gba-person-contact/replay.json",
            collision_enabled_fair_npc20="build/re/npc-person-patrol-comparison.json",
        ),
        findings=[
            "Gato is 0D02, not the 0D00 formerly stated in the collision notes.",
            "Fair racers8..11 and object22 explicitly use0D01 and84 00: scenery "
            "checks remain enabled while person deflection and solidity are disabled.",
            "Scene5 object20 and scene439 object11 retain initialized0D03 for "
            "ordinary target-move patrols.",
            "Scene439 Marle/controller/cat choreography contains explicit "
            "collision-off commands; do not apply blanket player collision.",
        ],
        limitations=[
            "Static analysis only for this follow-up; retained dynamic "
            "evidence covers selected actors and prepared entry fixtures. "
            "Root verification reruns native contact and Gato routes separately."
        ],
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--out", type=Path, default=ROOT / "build/re/fair-collision-audit-20261025.json"
    )
    args = parser.parse_args()
    result = audit()
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(result, indent=2) + "\n")
    print(
        f"Fair collision audit: three original event programs match native; "
        f"Gato0D02 confirmed; {args.out}"
    )
