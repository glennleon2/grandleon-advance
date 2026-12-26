"""Run the unit test cartridges in the mGBA core, many suites at a time.

core-tests runs its suites one after another. To use every processor core, copies
of the cartridge are made in which all but some of the suites return at once.
"""

from __future__ import annotations

import re
import struct
import sys
import time
from concurrent.futures import ProcessPoolExecutor
from dataclasses import dataclass
from pathlib import Path

import toolpath  # noqa: F401
from cartridge import BUILD, UNIT_SYMBOLS, UNIT_TESTS
from emulator_test import symbol
from gba_oracle import GbaOracle

PARTS = 10
TIMEOUT_SECONDS = 300
FRAMES_BETWEEN_LOOKS = 60
SUITES_FINISHED = 0x54455354  # "TEST"
RETURN_ZERO = bytes.fromhex("00207047")  # movs r0, #0; bx lr
FAILED, ASSERTIONS, LINE, FINISHED = 14, 20, 21, 22  # g_debug words
OTHER_CARTRIDGES = ("logic-tests", "dream-tests")


@dataclass(frozen=True)
class Job:
    name: str
    rom: Path
    symbols: Path
    suites: tuple[str, ...] = ()


def run(job):
    """(job, failed suites, assertions, first failing line); -1 when it never finished."""
    mailbox = symbol(job.symbols, "g_debug")
    deadline = time.monotonic() + TIMEOUT_SECONDS
    with GbaOracle(rom=job.rom, directory=job.rom.with_suffix(".oracle")) as oracle:
        while time.monotonic() < deadline:
            for _ in range(FRAMES_BETWEEN_LOOKS):
                oracle._run_one()
            words = struct.unpack("<32I", oracle.read(mailbox, 128))
            if words[FINISHED] == SUITES_FINISHED:
                return job, words[FAILED], words[ASSERTIONS], words[LINE]
    return job, -1, 0, 0


def suite_addresses(symbols):
    pattern = re.compile(r"^([0-9a-f]+) [Tt] (\w+_run_tests)$", re.M)
    return [(int(at, 16) & ~1, name) for at, name in pattern.findall(symbols.read_text())]


def core_jobs():
    suites = suite_addresses(UNIT_SYMBOLS)
    image = UNIT_TESTS.read_bytes()
    folder = BUILD / "tests/parts"
    folder.mkdir(parents=True, exist_ok=True)
    for part in range(PARTS):
        patched = bytearray(image)
        for index, (address, _) in enumerate(suites):
            if index % PARTS != part:
                at = address - 0x08000000
                patched[at : at + len(RETURN_ZERO)] = RETURN_ZERO
        rom = folder / f"core-{part}.gba"
        rom.write_bytes(patched)
        names = tuple(name for _, name in suites[part::PARTS])
        yield Job(f"core-tests part {part}", rom, UNIT_SYMBOLS, names)


def main():
    jobs = list(core_jobs())
    for name in OTHER_CARTRIDGES:
        rom = BUILD / f"tests/{name}.gba"
        if rom.exists():
            jobs.append(Job(name, rom, BUILD / f"{name}.sym"))
    begin, failures, total = time.monotonic(), 0, 0
    with ProcessPoolExecutor(PARTS) as pool:
        for job, failed, assertions, line in pool.map(run, jobs):
            total += assertions
            if failed:
                failures += 1
                what = "did not finish" if failed < 0 else f"failed at line {line}"
                print(f"{job.name} {what}: {', '.join(job.suites)}")
    seconds = time.monotonic() - begin
    print(f"{len(jobs)} parts, {failures} failed, {total:,} assertions, {seconds:.0f} s")
    return 1 if failures or not total else 0


if __name__ == "__main__":
    sys.exit(main())
