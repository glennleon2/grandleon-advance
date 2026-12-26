"""Record every battle action of an SNES tech-sweep movie, for tools/checks/tech_diff.py.

Plays a library movie (default: battle-tech-sweep-spekkio, every single,
double and triple tech of two trios against Spekkio) on the SNES oracle with
the sound-request log installed. For each action ($A013 rising to falling)
it keeps the frame it opened, the selector ($9877), tech ($AE93), actor
($AE91), the action record bytes $AE80-$AECF, the field-start WRAM needed to
replay it, and per frame the 16 script track cursors ($5DBD), the eleven
units' feet ($1D0C/$1D23) and the sound commands logged that frame.

    python tools/checks/snes_tech_sweep.py [MOVIE.ctm] [--out build/re/snes-tech-sweep.json]
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path

import toolpath  # noqa: F401
import snes_movie

ROOT = Path(__file__).resolve().parents[2]
DEFAULT = ROOT / "build/oracle/movies/battle-tech-sweep-spekkio.ctm"


def track_cursors(ram: bytes) -> list[int]:
    """Live cursors only; C1:4CF0 clears $5DAC while retaining $5DBD."""
    cursors = ram[0x5DBD:0x5DFD]
    return [
        (cursors[4 * track] | cursors[4 * track + 1] << 8 | cursors[4 * track + 2] << 16)
        if ram[0x5DAC + track]
        else 0
        for track in range(16)
    ]


def record(movie_path, limit=None, sound=True):
    movie = snes_movie.Movie(movie_path)
    oracle = snes_movie.start_oracle(movie, sound_trace=sound)
    snes_movie.play(oracle, movie, 200)
    _, since = snes_movie.sound_requests(oracle, 0x10000)
    actions, current, battles, in_battle = [], None, [], False
    end = movie.length if limit is None else min(movie.length, limit)
    while oracle.frame < end:
        snes_movie.step(oracle, movie.buttons(oracle.frame))
        ram = oracle.wram()
        sounds, since = snes_movie.sound_requests(oracle, since)
        battle = bool(ram[0x117] & 1)
        if battle and not in_battle:
            battles.append(dict(frame=oracle.frame, scene=ram[0x100] | ram[0x101] << 8))
        in_battle = battle
        if current is None and ram[0xA013]:
            current = dict(
                battle=len(battles) - 1,
                open=oracle.frame,
                selector=ram[0x9877],
                tech=ram[0xAE93],
                actor=ram[0xAE91],
                record=ram[0xAE80:0xAED0].hex(),
                trace=[],
            )
        if current is not None:
            current["trace"].append(
                (
                    oracle.frame - current["open"],
                    track_cursors(ram),
                    [(ram[0x1D0C + i], ram[0x1D23 + i]) for i in range(11)],
                    [list(s) for s in sounds],
                )
            )
            if not ram[0xA013]:
                current["close"] = oracle.frame - current["open"]
                actions.append(current)
                print(
                    f"action {len(actions):3d} battle {current['battle']} tech {current['tech']:3d} "
                    f"selector {current['selector']:3d} actor {current['actor']} close {current['close']}",
                    flush=True,
                )
                current = None
    oracle.close()
    return dict(movie=str(movie_path), battles=battles, actions=actions)


def main():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("movie", type=Path, nargs="?", default=DEFAULT)
    parser.add_argument("--out", type=Path, default=ROOT / "build/re/snes-tech-sweep.json")
    parser.add_argument("--limit", type=int)
    parser.add_argument(
        "--no-sound", action="store_true", help="without the sound log (checks it does not desync)"
    )
    args = parser.parse_args()
    result = record(args.movie, args.limit, not args.no_sound)
    args.out.write_text(json.dumps(result))
    print(
        json.dumps(
            dict(battles=len(result["battles"]), actions=len(result["actions"]), out=str(args.out))
        )
    )


if __name__ == "__main__":
    main()
