"""Build the focused animation-script cartridge, run it in mGBA, report.

tests/test_battle_script.c runs every dispatchable original animation script
(PC techs/combos, items, physicals, enemy techs and attacks) on the emulated
ARM to its end. This reads g_script_census back over GDB and lists the
scripts that time out or stop on an op, with their headers.
"""

from __future__ import annotations

import argparse
import json
import os
import socket
import struct
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import toolpath  # noqa: F401
import host
from cartridge import build_cartridge, proof
from roms import snes_rom
import emulator_test as emu  # noqa: E402
import battle_script_census as census  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
STEM = "script-tests"
SOURCES = [
    "src/core/startup.s",
    "src/core/irq.s",
    "src/core/platform.c",
    "src/field/palette_effect.c",
    "src/battle/battle_anim.c",
    "src/battle/battle_script.c",
    "src/battle/battle_program.c",
    "src/battle/battle_layer_motion.c",
    "src/battle/battle_window.c",
    "build/generated/battle_assets.c",
    "build/generated/battle_animation_assets.c",
    "build/generated/battle_script_assets.s",
    "build/generated/battle_fx_assets.c",
    "build/generated/events.c",
    "tests/test_battle_script.c",
    "tests/script_test_main.c",
]


def build() -> Path:
    return build_cartridge(proof(STEM, SOURCES))


def labels() -> list[tuple[str, int, int]]:
    out = [("tech", i, 0) for i in range(1, 0x75)]
    out += [("item", i, 0) for i in range(0xBC, 0xF2)]
    out += [("phys", i // 3, i % 3) for i in range(21)]
    out += [("etech", i, 0) for i in range(256)]
    out += [("eatk", i & 255, i >> 8) for i in range(512)]
    return out


def run(rom: Path) -> tuple[list[int], list[int]]:
    exe = host.emulator()
    symbols = ROOT / f"build/{STEM}.sym"
    with emu.emulator_lock(wait_seconds=120):
        startup = None
        if os.name == "nt":
            startup = subprocess.STARTUPINFO()
            startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
            startup.wShowWindow = 0
        args = [
            str(exe),
            "-g",
            "-C",
            "videoRenderer=0",
            "-l",
            "0",
            "-C",
            "fpsTarget=1000",
            "-C",
            "audioSync=0",
            "-C",
            "videoSync=0",
            str(rom),
        ]
        process = subprocess.Popen(
            args,
            cwd=ROOT,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.STDOUT,
            startupinfo=startup,
            creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
        )
        try:
            deadline = time.monotonic() + 20
            while True:
                try:
                    sock = socket.create_connection(("127.0.0.1", 2345), timeout=1)
                    break
                except OSError:
                    if process.poll() is not None or time.monotonic() > deadline:
                        raise RuntimeError("mGBA debugger did not start")
                    time.sleep(0.1)
            with sock:
                remote = emu.Remote(sock)
                sock.settimeout(600)
                remote.command("qSupported")
                remote.command("?")
                bp = emu.symbol(symbols, "debug_frame") & ~1
                remote.command(f"Z0,{bp:x},2")
                remote.command("c")
                state = remote.state()
                at = emu.symbol(symbols, "g_script_census")
                n = len(labels())
                values = list(struct.unpack(f"<{n}H", remote.read(at, n * 2)))
                at = emu.symbol(symbols, "g_script_stuck")
                stuck = list(struct.unpack(f"<{n}I", remote.read(at, n * 4)))
                at = emu.symbol(symbols, "g_script_debug")
                dbg = list(struct.unpack("<32I", remote.read(at, 128)))
                print(
                    "last timeout tracks:",
                    " ".join(
                        f"{i}:{dbg[2 * i]:08X}/{dbg[2 * i + 1]:08X}"
                        for i in range(16)
                        if dbg[2 * i]
                    ),
                )
                return values, list(state), stuck
        finally:
            if process.poll() is None:
                process.terminate()
            process.wait(timeout=5)


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--no-build", action="store_true")
    ap.add_argument("--show", type=int, default=60)
    args = ap.parse_args()
    rom = ROOT / f"build/tests/{STEM}.gba" if args.no_build else build()
    values, state, stuck = run(rom)
    data = census.load_rom(snes_rom())
    rows, bad = [], []
    for (kind, ident, variant), v, st in zip(labels(), values, stuck):
        entry = {"kind": kind, "id": ident, "variant": variant, "frames": v}
        if v == 0xFFFF:
            entry["result"] = f"timeout t{st >> 28} op {(st >> 20) & 0xFF:02X} @ {st & 0xFFFFF:05X}"
        elif v == 0xFFFE:
            entry["result"] = "no-script"
        elif v & 0x8000:
            entry["result"] = f"fault op {v & 0xFF:02X}"
        else:
            entry["result"] = "ended"
        if entry["result"] not in ("ended", "no-script"):
            bad.append(entry)
        rows.append(entry)
    summary = {
        k: sum(1 for r in rows if r["result"].split()[0] == k)
        for k in ("ended", "timeout", "fault", "no-script")
    }
    summary.update(failed_suites=state[14], assertions=state[20], first_failure_line=state[21])
    (ROOT / "build/battle-script-report.json").write_text(
        json.dumps({"summary": summary, "rows": rows}, indent=1)
    )
    print(json.dumps(summary))
    for entry in bad[: args.show]:
        print(entry["kind"], f"{entry['id']:02X}", entry["variant"], entry["result"])
    del data


if __name__ == "__main__":
    main()
