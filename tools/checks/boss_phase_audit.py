"""Enumerate original boss AI sections and retained source encounter evidence.

Every section remains unverified until a matched native phase replay exists.
Source movies, parsed instructions and bounded native stress tests cannot by
themselves satisfy the full encounter parity gate.
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path

import toolpath  # noqa: F401
from boss_checkpoints import slug
from boss_solver import BOSSES
from checkpoints import load_catalog
from combat_inventory import inventory_enemy
from extract_assets import ROOT, read_rom


def audit(reference):
    reports = []
    for path in sorted(reference.glob("*/report.json")):
        data = json.loads(path.read_text())
        if "inputs" in data and "encounters" in data:
            reports.append((path, data))
    catalog = {row["id"]: row for row in load_catalog()}
    rom = read_rom()
    bosses = []
    for name, enemies in BOSSES.items():
        if "Magus" in name:
            continue
        checkpoint = slug(name)
        records = []
        for path, report in reports:
            for index, encounter in enumerate(report["encounters"]):
                formations = encounter.get("formations", [{"enemies": encounter["enemies"]}])
                seen = {enemy for formation in formations for enemy in formation["enemies"]}
                if seen.intersection(enemies):
                    records.append(
                        dict(
                            report=str(path.relative_to(ROOT)),
                            encounter=index,
                            scene=encounter["scene"],
                            actions=len(encounter["actions"]),
                            end_reason=encounter["end_reason"],
                        )
                    )
        phases = []
        for enemy in enemies:
            program = inventory_enemy(rom, enemy)
            for section in program["sections"]:
                phases.append(
                    dict(
                        enemy=enemy,
                        mode=section["mode"],
                        address=section["snes_address"],
                        conditions=[item["hex"] for item in section["conditions"]],
                        actions=[item["hex"] for item in section["actions"]],
                        parity="unverified",
                    )
                )
        bosses.append(
            dict(
                boss=name,
                checkpoint=checkpoint if checkpoint in catalog else None,
                source_recordings=records,
                phases=phases,
            )
        )
    return dict(
        schema=1,
        source_rom_sha256="06d1c2b06b716052c5596aaa0c2e5632a027fee1a9a28439e509f813c30829a9",
        limits=[
            "AI sections are phase obligations, not proof of encounter reachability.",
            "This inventory performs no native section comparison and cannot count remaining defects.",
            "A recorded battle exit does not independently prove victory.",
            "No section is certified by the presence of an original movie.",
        ],
        summary=dict(
            bosses=len(bosses),
            sections=sum(len(row["phases"]) for row in bosses),
            source_movies=len(reports),
            source_encounters=sum(len(r["encounters"]) for _, r in reports),
            bosses_with_source_recordings=sum(bool(row["source_recordings"]) for row in bosses),
            section_verification_performed=False,
            verified_sections=0,
        ),
        bosses=bosses,
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reference", type=Path, default=ROOT / "build/boss-snes-reference")
    parser.add_argument(
        "--out", type=Path, default=ROOT / "build/boss-snes-reference/phase-audit.json"
    )
    parser.add_argument("--require-parity", action="store_true")
    args = parser.parse_args()
    report = audit(args.reference)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report["summary"]))
    return int(
        args.require_parity
        and report["summary"]["verified_sections"] != report["summary"]["sections"]
    )


if __name__ == "__main__":
    raise SystemExit(main())
