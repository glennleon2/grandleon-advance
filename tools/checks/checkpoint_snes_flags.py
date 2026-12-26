"""Record the SNES globals each checkpoint row starts from, from the oracle movies.

`data/checkpoint-snes-flags.json` names, for a catalog row, an oracle library movie
and the SNES frame on which that movie's play enters the row's scene. This tool
replays each movie on the SNES oracle from power-on, checks the scene and story
counter on that frame, and stores the 512 global bytes ($7F:0000-01FF) and the
roster ($7E:2980-2988: three active slots, then the reserve) there.
`tools/checkpoints.py` lays those bytes over the story-timeline replay when it
compiles the row and requires the row's party and reserve to be that roster, so
the row starts with the flags and members the original has at that point.

    python tools/checks/checkpoint_snes_flags.py            # re-record every listed row
    python tools/checks/checkpoint_snes_flags.py --check    # fail if a stored state differs
    python tools/checks/checkpoint_snes_flags.py --add ID MOVIE FRAME

Movies are read from build/oracle/movies/ (revision in SOURCE_REVISION there).
"""

from __future__ import annotations

import argparse
import ctypes as C
import json
from pathlib import Path
import sys
import toolpath  # noqa: F401

ROOT = Path(__file__).resolve().parents[2]
FLAGS_PATH = ROOT / "data/checkpoint-snes-flags.json"
MOVIES = ROOT / "build/oracle/movies"
GLOBALS = 0x10000
GLOBAL_BYTES = 0x200
ROSTER = 0x2980
EMPTY = 0x80


def record(movie_name: str, frames: list[int]) -> dict[int, tuple[int, int, bytes, bytes]]:
    """(scene, story, globals, roster) on each requested SNES frame of one movie."""
    import snes_movie

    movie = snes_movie.Movie(MOVIES / movie_name)
    oracle = snes_movie.start_oracle(movie)
    base = oracle.lib.retro_get_memory_data(2)
    result = {}
    try:
        for frame in sorted(frames):
            while oracle.frame < frame:
                snes_movie.step(oracle, movie.buttons(oracle.frame))
            low = C.string_at(base + 0x100, 2)
            state = C.string_at(base + GLOBALS, GLOBAL_BYTES)
            roster = C.string_at(base + ROSTER, 9)
            result[frame] = ((low[0] | low[1] << 8) & 0x3FF, state[0], state, roster)
    finally:
        oracle.close()
    return result


def load_flags(path: Path = FLAGS_PATH) -> dict:
    return json.loads(path.read_text(encoding="utf-8"))


def refresh(data: dict, check: bool) -> list[str]:
    """Re-record every row; returns the rows whose stored state differs."""
    changed = []
    by_movie: dict[str, list[str]] = {}
    for ident, row in data["rows"].items():
        by_movie.setdefault(row["movie"], []).append(ident)
    for movie_name, idents in sorted(by_movie.items()):
        states = record(movie_name, [data["rows"][i]["frame"] for i in idents])
        for ident in idents:
            row = data["rows"][ident]
            scene, story, state, roster = states[row["frame"]]
            if scene != row["scene"] or story != row["story"]:
                raise SystemExit(
                    f"{ident}: {movie_name} frame {row['frame']} is scene {scene} story {story}, "
                    f"not scene {row['scene']} story {row['story']}"
                )
            members = roster_members(roster)
            if (
                row.get("global") != state.hex()
                or [row.get("party"), row.get("reserve")] != members
            ):
                changed.append(ident)
                if not check:
                    row["global"] = state.hex()
                    row["party"], row["reserve"] = members
    return changed


def roster_members(roster: bytes) -> list[list[int]]:
    """[active party, reserve] character ids from the roster's nine slots; a slot
    with bit 7 set holds no member."""
    return [[c for c in roster[:3] if c < EMPTY], [c for c in roster[3:] if c < EMPTY]]


def add(data: dict, ident: str, movie_name: str, frame: int) -> None:
    scene, story, state, roster = record(movie_name, [frame])[frame]
    party, reserve = roster_members(roster)
    data["rows"][ident] = {
        "movie": movie_name,
        "frame": frame,
        "scene": scene,
        "story": story,
        "party": party,
        "reserve": reserve,
        "global": state.hex(),
    }


def main() -> int:
    sys.path.insert(0, str(ROOT / "tools"))
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument(
        "--check", action="store_true", help="fail if any stored state differs from its movie"
    )
    parser.add_argument("--add", nargs=3, metavar=("ID", "MOVIE", "FRAME"), help="record a new row")
    args = parser.parse_args()
    data = load_flags()
    data["revision"] = (MOVIES / "SOURCE_REVISION").read_text().strip()
    if args.add:
        add(data, args.add[0], args.add[1], int(args.add[2]))
    changed = refresh(data, args.check)
    if args.check:
        if changed:
            print("stored SNES states differ:", ", ".join(changed))
            return 1
        print(f"{len(data['rows'])} rows match their movies")
        return 0
    data["rows"] = dict(sorted(data["rows"].items()))
    FLAGS_PATH.write_text(json.dumps(data, indent=1) + "\n", encoding="utf-8", newline="\n")
    print(f"{len(data['rows'])} rows recorded; {len(changed)} changed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
