"""Observe original Gato defeat from a genuine input-reached battle entry.

Only neutral controller frames drive combat. A closes the original loss-song
textbox afterwards. No ROM, WRAM, RNG, status or PPU memory is modified.
"""

from __future__ import annotations
import argparse
import hashlib
import json
from pathlib import Path

import toolpath  # noqa: F401
from roms import snes_rom
from extract_assets import ROOT, read_rom
from snes_oracle import SnesOracle
import text


def view(o):
    ram = o.wram()

    def word(at):
        return int.from_bytes(ram[at : at + 2], "little")

    return dict(
        frame=o.frame,
        battle=ram[0x117] & 1,
        flags_2a1f=ram[0x2A1F],
        outcome=ram[0x101EC],
        points=word(0x10052),
        live_hp=[word(0x5E30 + i * 128) for i in range(3)],
        live_status=[ram[0x5E4A + i * 128] for i in range(3)],
        sheet_hp=[word(0x2603 + i * 80) for i in range(7)],
        sheet_status=[ram[0x261D + i * 80] for i in range(7)],
        control=ram[0x11F],
        dialogue=ram[0x129],
        text_index=ram[0x12A],
        text_table=int.from_bytes(ram[0x12B:0x12E], "little"),
        party=list(ram[0x2980:0x2983]),
    )


def run(state):
    rom = read_rom()
    dictionary = text.load_dict(rom)
    trace, checks = [], []

    def check(value, label):
        if not value:
            raise AssertionError(label)
        checks.append(label)

    o = SnesOracle(snes_rom())
    try:
        o.load(state)
        o.run(1)
        initial = view(o)
        check(
            initial["battle"] == 1 and initial["party"] == [0, 1, 128],
            "Genuine source state is a two-member Gato battle entry",
        )
        check(
            initial["flags_2a1f"] & 32,
            "Original training battle allows scripted defeat through $2A1F bit20",
        )
        returned, saw_loss, first_zero, previous, dialogue = False, False, None, None, None
        for frame in range(40000):
            row = view(o)
            signature = tuple(
                row[key] if not isinstance(row[key], list) else tuple(row[key])
                for key in (
                    "battle",
                    "flags_2a1f",
                    "outcome",
                    "points",
                    "live_hp",
                    "live_status",
                    "sheet_hp",
                    "sheet_status",
                    "control",
                    "dialogue",
                    "text_index",
                )
            )
            if signature != previous:
                trace.append(row)
                previous = signature
            if not row["live_hp"][0] and not row["live_hp"][1] and first_zero is None:
                first_zero = row
            if not row["battle"]:
                returned = True
            if returned and row["dialogue"] and row["text_table"] >= 0xC00000:
                table = row["text_table"] - 0xC00000
                pointer = (table & 0xFF0000) | int.from_bytes(
                    rom[table + row["text_index"] * 2 : table + row["text_index"] * 2 + 2], "little"
                )
                current = text.decode_string(rom, pointer, dictionary)
                if "You're so weak" in current or "You’re so weak" in current:
                    saw_loss = True
                    dialogue = current
            if returned and saw_loss and row["control"] == 1 and not row["dialogue"]:
                final = row
                break
            # A is inert during the no-input battle; only the source's
            # completed field-text state gets normal confirm presses.
            keys = ("A",) if returned and row["dialogue"] == 7 and frame % 8 == 0 else ()
            o.run(1, keys)
        else:
            raise AssertionError(
                "Original Gato loss did not return to field control within40000 frames"
            )
        check(
            first_zero is not None, "Both original battle HP words reach zero through Gato attacks"
        )
        check(
            returned and final["outcome"] == 1, "Original defeat returns to the field with7F:01EC=1"
        )
        check(saw_loss, "Original script selects the You're so weak loss song")
        check(final["points"] == initial["points"], "Losing awards no Silver Points")
        check(final["sheet_hp"][:2] == [1, 1], "Both defeated active members recover to1HP")
        check(final["sheet_status"][:2] == [0, 0], "Source field sheets clear both KO statuses")
        check(
            final["sheet_hp"][2:] == initial["sheet_hp"][2:],
            "The five inactive member HP words remain intact",
        )
        o.screenshot(ROOT / "build/oracle/gato-loss-field-confirmed.png")
        report = dict(
            checks=checks,
            passed=len(checks),
            initial=initial,
            first_both_zero=first_zero,
            final=final,
            trace=trace,
            dialogue=dialogue,
            **o.system,
            state=str(state),
            state_sha256=hashlib.sha256(state.read_bytes()).hexdigest(),
            inputs="Neutral combat frames, ordinary A only on completed field dialogue; no memory/ROM writes",
            scope="Original two-member Gato training defeat from genuine captured battle entry",
        )
        (ROOT / "build/re/snes-gato-loss-test-report.json").write_text(
            json.dumps(report, indent=2) + "\n"
        )
        print(
            json.dumps(
                dict(
                    passed=len(checks),
                    initial_frame=initial["frame"],
                    final_frame=final["frame"],
                    initial_hp=initial["sheet_hp"],
                    final_hp=final["sheet_hp"],
                    outcome=final["outcome"],
                )
            )
        )
        return report
    finally:
        o.close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--state", type=Path, default=ROOT / "build/oracle/crossbow-gato-approach.state"
    )
    run(parser.parse_args().state)
