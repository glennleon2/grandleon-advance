"""Replay the current port with actual mGBA video, using controller input only."""

from __future__ import annotations
import argparse
import hashlib
import json
from pathlib import Path

import toolpath  # noqa: F401
from cartridge import GAME_SYMBOLS, TITLE
import emulator_test as replay
from gba_oracle import GbaOracle

ROOT = Path(__file__).resolve().parents[2]


def run(skip_title=True, capture_labels=None):
    with replay.emulator_lock(wait_seconds=60):
        symbols = GAME_SYMBOLS
        replay._symbol_snapshots[symbols] = symbols.read_text()
        with GbaOracle() as oracle:
            # Let native startup initialize its debug mailbox before inspection.
            for _ in range(256):
                oracle._run_one()
                try:
                    state = oracle.state()
                    if state[11] and state[27]:
                        break
                except RuntimeError:
                    pass
            else:
                raise RuntimeError("Native startup did not initialize its debug mailbox")
            if skip_title:
                replay.skip_startup(oracle, TITLE)
            result = replay.exercise(
                oracle,
                TITLE,
                capture_labels=capture_labels,
                opening_skipped=skip_title,
            )
            result.update(
                oracle.system,
                video_capture="actual mGBA video callback",
                ppu_frames=oracle.frame,
                title_skipped_with_controller=skip_title,
                rom_matches_current_file=hashlib.sha256(oracle.rom_path.read_bytes()).hexdigest()
                == oracle.system["rom_sha256"],
            )
            (ROOT / f"build/{TITLE}-video-test-report.json").write_text(
                json.dumps(result, indent=2) + "\n"
            )
            print(
                json.dumps(
                    {k: v for k, v in result.items() if k not in ("checkpoints", "dialogues")},
                    indent=2,
                )
            )
            return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--full-title", action="store_true")
    parser.add_argument(
        "--capture-only", help="Comma-separated PNG labels; every state check still runs"
    )
    args = parser.parse_args()
    run(not args.full_title, set(args.capture_only.split(",")) if args.capture_only else None)
