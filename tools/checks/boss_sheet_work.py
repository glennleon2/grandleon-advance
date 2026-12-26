"""Measure CD:1368 sheet work separately from interrupts and scanline stalls.

The bounded original-ROM leaf produces the same 1,024 bytes as the asset
extractor. Work counts charge original instruction paths, rather than a sheet
size or an encounter-specific delay. Captures independently verify the costs
and uninterrupted completion clocks. This tool does not set native timings.
"""

from __future__ import annotations

import argparse
from collections import Counter
import gzip
import hashlib
import json
from pathlib import Path

import toolpath  # noqa: F401
from extract_assets import ROOT, read_rom
from extract_battle_animation_assets import object_effect_sheet
from boss_source_clock_analysis import preserved
from snes_cpu_clock_trace import compare
from snes_oracle import TESTED_CORE_SHA256
from snes_leaf import Leaf

START = 0xCD1368
RETURN = 0xCD133D
LAST = 0xCD15D5
LINE_CYCLES = 1364
BRANCHES = {0xD0, 0xF0}
INTERRUPTS = {0xC1007E, 0xD1E77C, 0xD1FE97}
MODE_BYTES = (1, 2, 2, 4, 4, 4, 2, 4)
WINDOWS = (
    ("guardian", "battle-guardian", 399, 40),
    ("heckran", "battle-heckran", 368, 40),
    ("rust", "battle-rust-tyrano", 128, 40),
    ("sun-1", "battle-son-of-sun", 100, 40),
    ("sun-2", "battle-son-of-sun", 283, 45),
    ("dragon", "battle-dragon-tank", 143, 40),
    ("slash", "battle-castle-slash", 299, 60),
    ("giga", "battle-giga-gaia", 176, 60),
    ("lavos", "late-lavos", 157, 65),
)

# Master cycles for the instruction forms reached by CD:1368 with D=0,
# X16 and ROM in fast banks. Entries are (M16, M8). Each reached PC/form
# is checked against minimum uninterrupted source instruction boundaries.
INSTRUCTION_CYCLES = {
    0x05: (28, None),
    0x0A: (12, 12),
    0x18: (12, None),
    0x19: (40, None),
    0x20: (40, 40),
    0x25: (28, None),
    0x29: (18, 12),
    0x4A: (12, 12),
    0x4C: (18, None),
    0x5A: (28, None),
    0x60: (40, 40),
    0x64: (28, None),
    0x69: (18, None),
    0x7A: (34, None),
    0x7B: (12, None),
    0x7C: (None, 36),
    0x85: (28, 20),
    0x8A: (12, None),
    0x8D: (34, None),
    0x98: (12, None),
    0x99: (40, 32),
    0xA5: (28, 20),
    0xA6: (28, None),
    0xA7: (48, None),
    0xA8: (12, None),
    0xA9: (None, 12),
    0xAA: (12, 12),
    0xB9: (40, 32),
    0xBD: (None, 32),
    0xBF: (36, 30),
    0xC2: (None, 18),
    0xC6: (50, 34),
    0xC8: (None, 12),
    0xE2: (18, None),
    0xE6: (50, None),
    0xEB: (18, None),
    0xFC: (52, None),
}


def instruction_cycles(rom, pc, flags, next_pc):
    if not START <= pc < LAST or flags & 0x10:
        raise ValueError("Unsupported sheet instruction context")
    opcode = rom[pc - 0xC00000]
    if opcode in BRANCHES:
        return 12 if next_pc == pc + 2 else 18
    cycles = INSTRUCTION_CYCLES[opcode][bool(flags & 0x20)]
    if cycles is None:
        raise ValueError(f"Unsupported sheet instruction mode at {pc:06X}")
    return cycles


def sheet_work(rom, sheet, *, forms=None):
    cpu = Leaf()
    cpu.bank = 0xCD
    cpu.x = sheet
    cpu.write(0x67, 32)
    visits = []
    cpu.run(
        0x1368,
        0x13C9,
        observe=lambda machine: visits.append((machine.bank * 65536 + machine.pc, machine.p)),
    )
    decoded = bytes(cpu.mem[0x2D00:0x3100])
    if decoded != object_effect_sheet(rom, sheet):
        raise ValueError(f"Original sheet output differs for {sheet:02X}")
    visits.extend(((0xCD13C9, cpu.p), (RETURN, cpu.p)))
    if forms is not None:
        forms.update(
            (pc, flags & 0x30, next_pc if rom[pc - 0xC00000] in BRANCHES else 0)
            for (pc, flags), (next_pc, _) in zip(visits, visits[1:])
        )
    cycles = sum(
        instruction_cycles(rom, pc, flags, next_pc)
        for (pc, flags), (next_pc, _) in zip(visits, visits[1:])
    )
    return dict(
        sheet=sheet, master_cycles=cycles, instructions=len(visits) - 1, decoded_bytes=len(decoded)
    )


def hdma_calendar(hardware):
    """Read the eight live indirect HDMA descriptors at the sheet boundary.

    End-of-refresh DMA registers are unsuitable: uploads repurpose channel 7.
    The normal battle table enables all eight indirect channels. Reject other
    layouts instead of silently modelling them as a normal battle table.
    """
    dma = bytes.fromhex(hardware["dma"])
    ram = bytes.fromhex(hardware["descriptors"])
    channels = []
    for channel in range(8):
        row = dma[channel * 22 : channel * 22 + 22]
        if len(row) != 22 or row[1] != 1 or row[10] != 0x7E:
            raise ValueError("Unsupported battle HDMA layout")
        address = int.from_bytes(row[8:10], "little") - 0xC800
        if not 0 <= address < len(ram):
            raise ValueError("HDMA descriptor outside captured RAM")
        count = ram[address]
        channels.append(
            dict(
                address=address + 3,
                count=(count & 127) or 128,
                repeat=not (count & 128) or count == 128,
                transfer=True,
                active=bool(count),
                size=MODE_BYTES[row[5]],
            )
        )
    result = []
    for _ in range(224):
        cycles = 18 if any(c["active"] for c in channels) else 0
        cycles += sum(c["size"] * 8 for c in channels if c["active"] and c["transfer"])
        for index, channel in enumerate(channels):
            if not channel["active"]:
                continue
            channel["transfer"] = not channel["repeat"]
            channel["count"] -= 1
            if channel["count"]:
                cycles += 8
                continue
            count = ram[channel["address"]]
            channel["address"] += 3
            cycles += 24
            if not count:
                channel["active"] = False
                if not any(c["active"] for c in channels[index + 1 :]):
                    cycles -= 8
                continue
            channel["count"] = (count & 127) or 128
            channel["repeat"] = not (count & 128) or count == 128
            channel["transfer"] = True
        result.append(cycles)
    return result


def uninterrupted_end(start, work):
    """Integrate one field's DRAM/HDMA stalls, retaining the subscanline phase."""
    origin = start["scanline"] * LINE_CYCLES + start["cycles"]
    now = origin
    events = [(line * LINE_CYCLES + 538, 40) for line in range(262)]
    events.extend(
        (line * LINE_CYCLES + 1106, cycles)
        for line, cycles in enumerate(hdma_calendar(start["sheet_hardware"]))
        if cycles
    )
    for position, cycles in sorted(events):
        if position < origin:
            continue
        if position > now + work:
            break
        work -= position - now
        now = position + cycles
    return now + work


def analyze(paths):
    rom = read_rom()
    forms = set()
    sheets = [sheet_work(rom, sheet, forms=forms) for sheet in range(256)]
    minima = {}
    packets = []
    for path in paths:
        opener = gzip.open if path.suffix == ".gz" else open
        with opener(path, "rt") as handle:
            report = json.load(handle)
        if (
            not preserved(report)
            or report["system"]["core_sha256"] != TESTED_CORE_SHA256
            or report["system"]["rom_sha256"] != hashlib.sha256(rom).hexdigest()
        ):
            raise ValueError(f"Unverified source capture: {path}")
        start = None
        interrupted = False
        events = report["events"]
        for left, right in zip(events, events[1:]):
            pc = left["pc"]
            if pc == START:
                start = left
                interrupted = False
            if start and pc in INTERRUPTS:
                interrupted = True
            if pc == RETURN and start:
                row = dict(
                    label=report.get("label", path.stem),
                    sheet=start["x"],
                    frame=start["frame"],
                    interrupted=interrupted,
                    crosses_refresh=start["frame"] != left["frame"],
                )
                if not interrupted and not row["crosses_refresh"]:
                    expected = uninterrupted_end(start, sheets[start["x"]]["master_cycles"])
                    observed = left["scanline"] * LINE_CYCLES + left["cycles"]
                    row["completion_error_master_cycles"] = observed - expected
                packets.append(row)
                start = None
            if not START <= pc < LAST:
                continue
            if not (START <= right["pc"] < LAST or right["pc"] == RETURN):
                continue
            if left["frame"] != right["frame"] or left["scanline"] <= 240 <= right["scanline"]:
                continue
            duration = (
                (right["scanline"] - left["scanline"]) * LINE_CYCLES
                + right["cycles"]
                - left["cycles"]
            )
            if not 0 < duration < 150:
                continue
            if left["direct_page"]:
                raise ValueError("Sheet instruction requires D=0")
            key = (
                pc,
                left["processor_flags"] & 0x30,
                right["pc"] if rom[pc - 0xC00000] in BRANCHES else 0,
            )
            minima[key] = min(minima.get(key, duration), duration)
    mismatches = []
    for (pc, flags, next_pc), duration in minima.items():
        predicted = instruction_cycles(rom, pc, flags, next_pc)
        if duration != predicted:
            mismatches.append(dict(pc=pc, flags=flags, observed=duration, predicted=predicted))
    exact = [p for p in packets if "completion_error_master_cycles" in p]
    missing = [
        dict(pc=pc, flags=flags, next_pc=next_pc)
        for pc, flags, next_pc in sorted(forms - minima.keys())
    ]
    return dict(
        sheets=sheets,
        measured_instruction_forms=len(minima),
        instruction_mismatches=mismatches,
        unmeasured_instruction_forms=missing,
        packets=packets,
        classification=dict(
            Counter(
                "interrupted"
                if p["interrupted"]
                else "crosses_refresh"
                if p["crosses_refresh"]
                else "uninterrupted"
                for p in packets
            )
        ),
        passed=bool(exact)
        and not mismatches
        and not missing
        and all(p["completion_error_master_cycles"] == 0 for p in exact),
    )


def capture_windows(directory):
    directory.mkdir(parents=True, exist_ok=True)
    paths = []
    for label, folder, start, frames in WINDOWS:
        reference = ROOT / "build/boss-snes-reference" / folder / "encounter-00.state"
        report = compare(reference, frames, start=start, sheet_work=True)
        if not preserved(report):
            raise ValueError(f"Sheet capture changed the source machine: {label}")
        report["label"] = label
        path = directory / f"{label}.json.gz"
        with gzip.open(path, "wt") as handle:
            json.dump(report, handle)
        paths.append(path)
        print(f"{label}: {len(report['events'])} boundaries; source machine identical", flush=True)
    return paths


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("captures", nargs="*", type=Path)
    parser.add_argument("--capture", type=Path, help="Record the nine original-ROM windows here")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    if bool(args.captures) == bool(args.capture):
        parser.error("Supply existing captures or --capture, exclusively")
    paths = capture_windows(args.capture) if args.capture else args.captures
    report = analyze(paths)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(report, indent=2) + "\n")
    print(
        json.dumps(
            {key: value for key, value in report.items() if key not in {"sheets", "packets"}},
            indent=2,
        )
    )
    return 0 if report["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
