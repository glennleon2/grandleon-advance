"""Run an immutable unit cartridge with libretro, independent of the shared GDB port."""

import argparse
import hashlib
import json
import struct
import time
import re
from pathlib import Path
import toolpath  # noqa: F401
from gba_oracle import GbaOracle
from emulator_test import ROOT, symbol


def run(rom, symbols, out, timeout=240):
    rom = Path(rom).resolve()
    identity = hashlib.sha256(rom.read_bytes()).hexdigest()
    mailbox = symbol(Path(symbols), "g_debug")
    deadline = time.monotonic() + timeout
    with GbaOracle(rom=rom, directory=ROOT / "build/oracle/extras-unit") as oracle:
        while time.monotonic() < deadline:
            # Unit cartridges use mailbox27 for assertion traces rather than
            # the playable build's opening-state pointer. Advance raw PPU
            # frames without asking its application-specific status decoder.
            for _ in range(60):
                oracle._run_one()
            state = struct.unpack("<32I", oracle.read(mailbox, 128))
            if state[22] == 0x54455354:
                break
        else:
            raise TimeoutError("Unit cartridge did not finish within the replay deadline")
        diagnostics = {}
        if state[14]:
            for label in re.findall(r"\b(\w+_test_fail_line)$", Path(symbols).read_text(), re.M):
                address = symbol(Path(symbols), label)
                failure = struct.unpack("<I", oracle.read(address, 4))[0]
                if failure:
                    diagnostics[label] = failure
            for label in ["event_test_failures", "event_test_trace"]:
                try:
                    address = symbol(Path(symbols), label)
                    diagnostics[label] = list(struct.unpack("<32I", oracle.read(address, 128)))
                except (ValueError, KeyError, AssertionError):
                    pass
    result = dict(
        failed_suites=state[14],
        assertions=state[20],
        first_failure_line=state[21],
        emulator="mGBA libretro",
        rom=str(rom),
        rom_sha256=identity,
        rom_matches_current_file=hashlib.sha256(rom.read_bytes()).hexdigest() == identity,
        executed_on="emulated ARM7TDMI",
        shared_GDB_port=False,
    )
    if diagnostics:
        result["diagnostics"] = diagnostics
    Path(out).write_text(json.dumps(result, indent=2) + "\n")
    print(json.dumps(result, indent=2))
    if result["failed_suites"] or not result["rom_matches_current_file"]:
        raise AssertionError("Unit cartridge failed")
    return result


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--rom", required=True, type=Path)
    p.add_argument("--symbols", required=True, type=Path)
    p.add_argument("--out", required=True, type=Path)
    p.add_argument(
        "--timeout", type=int, default=240, help="Maximum unit replay duration in seconds"
    )
    a = p.parse_args()
    if a.timeout < 1:
        p.error("--timeout must be positive")
    run(a.rom, a.symbols, a.out, a.timeout)
