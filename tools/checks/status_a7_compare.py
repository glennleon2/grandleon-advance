"""Compare A7's native MP-regen actions against the original SNES.

Uses the Blue Imp checkpoint/recorded original state and substitutes A7 only
in emulated RAM. No ROM or save is modified. Requires the canonical playable
cartridge, matching symbols, original ROM, and installed libretro cores.
"""

import argparse
import hashlib
import json
from pathlib import Path
import toolpath  # noqa: F401
from cartridge import GAME, GAME_SYMBOLS
import battle_trace as trace
from emulator_test import emulator_lock


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--frames", type=int, default=1800)
    parser.add_argument(
        "--out", type=Path, default=trace.ROOT / "build/re/status-a7-comparison.json"
    )
    args = parser.parse_args()
    if not 1 <= args.frames <= 5000:
        parser.error("frames must be in 1..5000")
    scenario = json.loads(trace.CATALOG.read_text())["scenarios"][0]
    sym = GAME_SYMBOLS
    rom = GAME
    original_symbol, original_oracle = trace.symbol, trace.GbaOracle
    trace.symbol = lambda ignored, name: original_symbol(sym, name)
    trace.GbaOracle = lambda ignored: original_oracle(rom)
    with emulator_lock(wait_seconds=60):
        snes, _ = trace.record_snes(scenario["snes"], args.frames, 0xA7, None)
        gba, _ = trace.record_port(scenario["port"], args.frames, 0xA7, None)
    results = {}
    for name, rows, is_snes in [("snes", snes, True), ("gba", gba, False)]:
        start = trace.battle_start(rows, is_snes)
        results[name] = dict(start=start, spans=trace.spans(rows[start : start + args.frames]))
    results.update(
        enemy="A7",
        frames=args.frames,
        rom_sha256=hashlib.sha256(rom.read_bytes()).hexdigest(),
        scope="Controlled enemy substitution in emulated RAM; no ROM or save changes",
    )
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(results, indent=2) + "\n")
    print(
        json.dumps(
            {k: v["spans"][:6] for k, v in results.items() if k in ("snes", "gba")}, indent=2
        )
    )
    return results


if __name__ == "__main__":
    main()
