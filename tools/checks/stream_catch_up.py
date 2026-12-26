"""Stream frames the player applies while catching up, for relative rasters.

When a presented frame runs late, attract_frame (src/sequence/attract.c) applies
several stream frames in one call and expands only the last raster. A
relative raster there makes it expand the one before as well, which makes the
next frame later still; on the Epoch crash that compounded until frames took
over a second. This plays every captured sequence on a cartridge whose streams hold op 4 rasters only,
and lists, per stream, every frame applied after another in the same call,
widened by MARGIN frames on each side, and the measured cycles of frames
close enough to the frame budget that a relative raster's extra reads could
push them past it. tools/stream_relative_raster.py keeps op 4 for both.

    python tools/checks/stream_catch_up.py --rom "build/Grandleon Advance (USA).gba"

Regenerate when a stream, the player or the cartridge's frame cost changes,
from a build made with an empty data/stream-catch-up.json.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path

import toolpath  # noqa: F401
from cartridge import GAME
from emulator_test import ROOT
import sequence_route_test
from stream_relative_raster import CATCH_UP as OUT, MOST_RELATIVE_CYCLES, SAFE_CYCLES

MARGIN = 16
# Where a sequence needs a particular room (tools/checks/sequence_route_test.py).
PLACES = {"9B": ("boss-magus", 0x10F)}


def catch_up(positions):
    """Frames applied after another frame in the same call, with the margin."""
    frames = set()
    previous = None
    for position, _ in positions:
        if previous is not None and position - previous > 1:
            for frame in range(previous + 1, position):
                frames.update(range(max(0, frame - MARGIN), frame + MARGIN + 1))
        previous = position
    return frames


def tight(positions):
    """{frame: cycles} for frames whose call cost could pass SAFE_CYCLES with
    a relative raster. A call's cost is the work plus interrupt cycles of the
    update presented next; it is given to every frame the call applied."""
    found = {}
    previous = None
    for index, (position, _) in enumerate(positions):
        if previous is not None and position != previous:
            cost = max(c for _, c in positions[index : index + 3])
            if cost + MOST_RELATIVE_CYCLES > SAFE_CYCLES:
                for frame in range(previous, position):
                    found[frame] = max(found.get(frame, 0), cost)
        previous = position
    return found


def limits(positions):
    return dict(
        catch_up=ranges(catch_up(positions)),
        tight={str(frame): cycles for frame, cycles in sorted(tight(positions).items())},
    )


def ranges(frames):
    out = []
    for frame in sorted(frames):
        if out and frame == out[-1][1] + 1:
            out[-1][1] = frame
        else:
            out.append([frame, frame])
    return out


def measure(rom):
    result = {}
    manifest = json.loads((ROOT / "build/generated/sequence-streams-manifest.json").read_text())
    for row in manifest["streams"]:
        selector = row["selector"]
        checkpoint, destination = PLACES.get(selector, ("bedroom", None))
        positions = []
        try:
            sequence_route_test.run(
                int(selector, 16),
                row["frames"] * row["stride"] + 300,
                0,
                rom=rom,
                checkpoint=checkpoint,
                destination=destination,
                positions=positions,
            )
        except AssertionError as error:
            print(f"FF{selector}: {error}")
        result[selector] = limits(positions)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=GAME)
    parser.add_argument("--out", type=Path, default=OUT)
    args = parser.parse_args()
    streams = measure(args.rom)
    args.out.write_text(
        json.dumps(
            dict(
                measured_on=hashlib.sha256(args.rom.read_bytes()).hexdigest(),
                margin=MARGIN,
                note="Stream frames that keep op 4 rasters; written by tools/checks/stream_catch_up.py.",
                streams=streams,
            ),
            indent=1,
        )
        + "\n"
    )
    for name, data in streams.items():
        print(
            name,
            sum(b - a + 1 for a, b in data["catch_up"]),
            "catch-up frames,",
            len(data["tight"]),
            "near the limit",
        )


if __name__ == "__main__":
    main()
