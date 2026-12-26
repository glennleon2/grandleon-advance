"""Input-only original SNES person-contact regression from a recorded fair entry.

Uses the verified USA ROM and existing SNES9x core. It never patches ROM, WRAM,
coordinates, PC, or actor flags. The fixture was reached by ordinary play; every
approach here is controller input. Reports the source actor anchors and feelers
alongside a video capture, rather than inferring a hitbox from image pixels.
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path

import toolpath  # noqa: F401
from roms import snes_rom
from snes_oracle import ROOT, SnesOracle


def observe(core: SnesOracle) -> dict:
    ram = core.wram()

    def word(address):
        return int.from_bytes(ram[address : address + 2], "little")

    lead = ram[0x197]
    return {
        "frame": core.frame,
        "scene": word(0x100),
        "lead_object_byte": lead,
        "lead_12_4": [word(0x1800 + lead), word(0x1880 + lead)],
        "npc_object_byte": 30,
        "npc_12_4": [word(0x181E), word(0x189E)],
        "npc_active": ram[0x0F1E],
        "npc_solid": ram[0x1B1F] & 1,
        "probe_12_4": [word(0x1D66), word(0x1D68)],
        "contact_object_byte": word(0x1EB),
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=snes_rom())
    parser.add_argument("--base-state", type=Path, default=ROOT / "build/oracle/fair-entry.state")
    parser.add_argument("--out", type=Path, default=ROOT / "build/oracle/contact-audit")
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    core = SnesOracle(args.rom)
    checks, cases = 0, []

    def check(condition, message):
        nonlocal checks
        checks += 1
        if not condition:
            raise AssertionError(message)

    try:
        for name, tail, expected, gap in (
            ("up", [], (6016, 10319), 21),
            ("left", [(24, ["RIGHT"]), (21, ["UP"]), (70, ["LEFT"])], (6352, 9983), 21),
            ("right", [(100, ["LEFT"]), (4, ["UP"]), (120, ["RIGHT"])], (5664, 10239), 22),
            (
                "down",
                [(24, ["RIGHT"]), (50, ["UP"]), (24, ["LEFT"]), (70, ["DOWN"])],
                (6016, 9743),
                15,
            ),
        ):
            core.load(args.base_state)
            core.run(1)
            initial = observe(core)
            check(
                initial["scene"] == 5 and initial["lead_12_4"] == [6272, 11775],
                "Unexpected original fair-entry fixture",
            )
            recipe = [(16, ["LEFT"]), (120, ["UP"])] + tail
            for frames, keys in recipe:
                core.run(frames, keys)
            stopped = observe(core)
            check(
                stopped["scene"] == 5 and tuple(stopped["lead_12_4"]) == expected,
                f"Original {name} approach changed: {stopped}",
            )
            check(
                stopped["npc_12_4"] == [6016, 9983]
                and stopped["npc_active"] != 0
                and stopped["npc_solid"] == 1,
                "Expected stationary solid source NPC15",
            )
            check(stopped["contact_object_byte"] == 30, "Source contact did not select NPC15")
            axis = 0 if name in ("left", "right") else 1
            check(
                abs(stopped["lead_12_4"][axis] - stopped["npc_12_4"][axis]) == gap * 16,
                f"Unexpected {name} anchor separation",
            )
            core.screenshot(args.out / f"{name}.png")
            reverse = {"up": "DOWN", "left": "RIGHT", "right": "LEFT", "down": "UP"}[name]
            core.run(8, [reverse])
            away = observe(core)
            check(
                abs(away["lead_12_4"][axis] - away["npc_12_4"][axis]) > gap * 16,
                "Reversing away from contact failed",
            )
            cases.append(
                {
                    "name": name,
                    "controller_recipe": recipe,
                    "stopped": stopped,
                    "anchor_separation_px": gap,
                    "reversed": away,
                }
            )
        report = {
            **core.system,
            "fixture": str(args.base_state),
            "checks": checks,
            "cases": cases,
            "memory_writes": False,
            "limitation": "Observed stationary fair NPC15; not every NPC or map.",
        }
        (args.out / "replay.json").write_text(json.dumps(report, indent=2) + "\n")
        print(
            json.dumps({"checks": checks, "passed": True, "report": str(args.out / "replay.json")})
        )
    finally:
        core.close()


if __name__ == "__main__":
    main()
