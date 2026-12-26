"""Observe ARM person-approach boundaries with a prepared native FRAM fixture.

The seed is an existing controller-created native save. Only serialized scene
entry metadata/story are changed, using early_scene_test's checked FRAM codec,
and mounted before cold boot. Continue and every approach run normally on ARM.
No live WRAM, actor, event-PC, ROM or video writes are made. This is an isolated
stationary fair NPC15 regression, not uninterrupted travel or every NPC's AI.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path

import toolpath  # noqa: F401
from cartridge import GAME, GAME_SYMBOLS
from early_scene_test import SceneFixture, SceneProbe, prepare_save
from emulator_test import ROOT, emulator_lock, symbol
from gba_oracle import GbaOracle, gba_mask


NPC = 15
FIXTURE = SceneFixture(
    "fair-person-approach",
    5,
    392,
    736,
    0,
    story=3,
    previous_scene=496,
    previous_x=55,
    previous_y=27,
    era=0,
)
CASES = (
    ("up", [], (6016, 10319), 21, "DOWN"),
    ("left", [(24, ["RIGHT"]), (21, ["UP"]), (70, ["LEFT"])], (6352, 9983), 21, "RIGHT"),
    ("right", [(100, ["LEFT"]), (4, ["UP"]), (120, ["RIGHT"])], (5664, 10239), 22, "LEFT"),
    (
        "down",
        [(24, ["RIGHT"]), (50, ["UP"]), (24, ["LEFT"]), (70, ["DOWN"])],
        (6016, 9743),
        15,
        "UP",
    ),
)


def observe(oracle):
    state = oracle.state()
    opening = oracle.opening(state)
    vm = opening[31]
    ram = oracle.read(vm, 0x2000)

    def word(address):
        return int.from_bytes(ram[address : address + 2], "little")

    lead = opening[12]
    return {
        "ppu_frame": oracle.frame,
        "snapshot": state[11],
        "scene": state[25],
        "lead_object": lead,
        "lead_12_4": [word(0x1800 + lead * 2), word(0x1880 + lead * 2)],
        "lead_display": list(state[6:8]),
        "npc_object": NPC,
        "npc_12_4": [word(0x1800 + NPC * 2), word(0x1880 + NPC * 2)],
        "npc_display": [opening[32 + NPC] & 0xFFFF, opening[32 + NPC] >> 16],
        "npc_active": ram[0x0F00 + NPC * 2],
        "npc_solid": ram[0x1B01 + NPC * 2] & 1,
        "contact_object_byte": word(0x1EB),
        "control": opening[28],
        "fault": state[26],
    }


def ordinary_pad(oracle, frames, keys):
    """GbaOracle.tick's ordinary-input timing, recording each published frame.

    The game prepares input one update ahead. Keep the normal final neutral
    flush, but retain observations before it can clear the contact latch.
    This sets only the libretro controller callback; it never uses a mailbox.
    """
    before = oracle.state()[11]
    mask = gba_mask(keys)
    target = frames + bool(mask)
    observations = []
    previous = before
    oracle.keys = mask
    try:
        for _ in range(frames * 16 + 256):
            oracle._run_one()
            current = oracle.state()[11]
            if current == previous:
                continue
            previous = current
            observations.append(observe(oracle))
            completed = (current - before) & 0xFFFFFFFF
            if mask and completed >= frames:
                oracle.keys = 0
            if completed >= target:
                if mask:
                    oracle.system["neutral_input_flushes"] += 1
                return observations
    finally:
        oracle.keys = 0
    raise AssertionError("Ordinary controller input did not finish its updates")


def run(base_save, out, rom, symbols):
    out.mkdir(parents=True, exist_ok=True)
    seed = base_save.read_bytes()
    prepared, provenance = prepare_save(seed, FIXTURE)
    fixture_path = out / "fair-person-approach.fram"
    fixture_path.write_bytes(prepared)
    checks = []

    def check(condition, label):
        if not condition:
            raise AssertionError(label)
        checks.append(label)

    cases = []
    with emulator_lock(wait_seconds=60):
        boot_address = symbol(symbols, "g_boot_debug")
        for name, tail, expected, gap, reverse in CASES:
            with GbaOracle(rom) as oracle:
                oracle.load_battery_save(prepared)
                probe = SceneProbe(oracle, boot_address)
                probe.start_menu()
                check(
                    probe.boot()[14:16] == (1, 1),
                    f"{name}: cold boot validates and selects prepared file1",
                )
                oracle.tick(["A"])
                oracle.tick(0)
                initial = observe(oracle)
                check(
                    initial["scene"] == 5 and initial["lead_12_4"] == [6272, 11775],
                    f"{name}: Continue restores the fair entrance anchor; got {initial}",
                )
                check(
                    initial["lead_display"] == [392, 736],
                    f"{name}: source position mirror agrees with visible player anchor",
                )
                check(
                    initial["npc_12_4"] == [6016, 9983] and initial["npc_display"] == [376, 624],
                    f"{name}: original stationary fair NPC15 anchor is mirrored; got {initial}",
                )
                recipe = [(16, ["LEFT"]), (120, ["UP"])] + tail
                trace = []
                for frames, keys in recipe:
                    trace.extend(ordinary_pad(oracle, frames, keys))
                    probe.clean()
                stopped = observe(oracle)
                check(
                    stopped["scene"] == 5 and tuple(stopped["lead_12_4"]) == expected,
                    f"{name}: ARM approach matches the original fixed-point stop; got {stopped}",
                )
                check(
                    stopped["npc_12_4"] == [6016, 9983]
                    and stopped["npc_active"]
                    and stopped["npc_solid"],
                    f"{name}: stationary target remains source-active and solid",
                )
                axis = 0 if name in ("left", "right") else 1
                check(
                    abs(stopped["lead_12_4"][axis] - stopped["npc_12_4"][axis]) == gap * 16,
                    f"{name}: ARM anchor separation is the original {gap}px",
                )
                selected = [
                    s
                    for s in trace
                    if s["contact_object_byte"] == NPC * 2 and tuple(s["lead_12_4"]) == expected
                ]
                check(
                    bool(selected),
                    f"{name}: a rejected step selects actual fair NPC15 for its touch event",
                )
                oracle.tick(0, 2)
                capture = out / f"{name}.png"
                oracle.screenshot(capture)
                ordinary_pad(oracle, 8, [reverse])
                away = observe(oracle)
                check(
                    not away["fault"]
                    and abs(away["lead_12_4"][axis] - away["npc_12_4"][axis]) > gap * 16,
                    f"{name}: reversing walks away without a VM fault",
                )
                cases.append(
                    dict(
                        name=name,
                        controller_recipe=recipe,
                        stopped=stopped,
                        selected_contact=selected[-1],
                        anchor_separation_px=gap,
                        reversed=away,
                        capture=str(capture),
                    )
                )
                identity = dict(oracle.system)
                check(
                    hashlib.sha256(rom.read_bytes()).hexdigest() == identity["rom_sha256"],
                    f"{name}: tested ROM still matches its captured hash",
                )
        original_fixture = ROOT / "build/oracle/fair-entry.state"
        original_report = ROOT / "build/oracle/contact-audit/replay.json"
        report = dict(
            check_count=len(checks),
            checks=checks,
            cases=cases,
            **identity,
            fixture={**provenance, "path": str(fixture_path), "seed_path": str(base_save)},
            symbols_sha256=hashlib.sha256(symbols.read_bytes()).hexdigest(),
            original_rom_sha256="06d1c2b06b716052c5596aaa0c2e5632a027fee1a9a28439e509f813c30829a9",
            source_comparison="tools/checks/snes_contact_test.py input-only original SNES replay",
            original_fixture_sha256=hashlib.sha256(original_fixture.read_bytes()).hexdigest()
            if original_fixture.exists()
            else None,
            original_replay_sha256=hashlib.sha256(original_report.read_bytes()).hexdigest()
            if original_report.exists()
            else None,
            verification_scope="Prepared fair scene5 at story3; stationary NPC15; four cardinal approaches and reverse-away only",
            writes="FRAM mount before cold boot and ordinary libretro controller buttons only; no WRAM/VRAM/ROM/PC writes",
        )
        (out / "replay.json").write_text(json.dumps(report, indent=2) + "\n")
        print(
            json.dumps(
                dict(
                    passed=True,
                    checks=len(checks),
                    report=str(out / "replay.json"),
                    rom_sha256=identity["rom_sha256"],
                )
            )
        )
        return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--base-save", type=Path, default=ROOT / "build/test-fixtures/three-files.fram"
    )
    parser.add_argument("--out", type=Path, default=ROOT / "build/oracle/gba-person-contact")
    parser.add_argument("--rom", type=Path, default=GAME)
    parser.add_argument("--symbols", type=Path, default=GAME_SYMBOLS)
    args = parser.parse_args()
    run(args.base_save, args.out, args.rom, args.symbols)
