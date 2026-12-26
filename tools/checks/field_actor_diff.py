"""Compare every field object's movement on the SNES and the port, frame by frame.

An oracle movie (see tools/checks/movie_diff.py) is played on both machines. After
every game update each machine's field object table is recorded from the same
WRAM layout the port mirrors in EventVm.system: kind ($1100), 12.4 position
($1800/$1880), facing ($1600), burst countdown ($1A01) and visibility
($1A81). An object is compared while both machines show it (visible, not
dead). Both machines load a room at their own pace, so each visit to a
scene is aligned on its own: the offset (within +-SEARCH frames of the entry)
that best matches the leader's path is used for every object in that visit.

For each object the report gives the first aligned frame where it is more
than TOLERANCE pixels from the SNES, with both positions, its kind and its
facing, and the largest difference in the visit. A wall walked through, a
chase that turns the other way or an enemy that starts late all show here,
in any room a movie passes through, without a probe written for that room.

    python tools/checks/field_actor_diff.py MOVIE.ctm [--scenes 0x0D3,0x0DA] [--frames N]

Reports go to build/field-actor-diff/<movie>/report.json. As with movie_diff,
a difference is a lead: once the leader's path itself differs (a battle fought
differently, a dialogue answered by default) later objects follow it.
"""

from __future__ import annotations

import argparse
import json
import pickle
from pathlib import Path

import toolpath  # noqa: F401
import movie_diff
import snes_movie

ROOT = Path(__file__).resolve().parents[2]
OBJECTS = 0x40  # object slots compared ($1100,x for x = 0..7E)
TOLERANCE = 2  # pixels
SEARCH = 90  # frames either way when aligning a visit
SETTLE = 32  # a room's first frames still show the last room's objects
TABLE = (0x1100, 0x1600, 0x1800, 0x1880, 0x1A00)
WORLD_FIRST = 0x1F0


ACTOR_RECORDS = 0x4400  # EventVm.actors: after system[0x4000], global[0x200], local[0x200]
ACTOR_SIZE, ACTOR_VISIBLE, ACTOR_DEAD = 48, 25, 27


def port_shown(read):
    """The port keeps visibility in its EventActor records, not in $1A81."""
    raw = read(ACTOR_RECORDS, ACTOR_SIZE * OBJECTS)
    return [
        raw[i * ACTOR_SIZE + ACTOR_VISIBLE] == 1 and not raw[i * ACTOR_SIZE + ACTOR_DEAD]
        for i in range(OBJECTS)
    ]


def table_row(read, shown_list=None):
    """One machine's object table from a reader of its $7E:0000 mirror."""
    low = read(0x100, 0x30)
    blocks = {base: read(base, 0x100) for base in TABLE}
    objects = []
    for i in range(OBJECTS):
        o = i * 2
        x = blocks[0x1800][o] | blocks[0x1800][o + 1] << 8
        y = blocks[0x1880][o] | blocks[0x1880][o + 1] << 8
        if shown_list is None:
            shown = blocks[0x1A00][o + 0x81] & 0x81 == 1 and not blocks[0x1100][o] & 0x80
        else:
            shown = shown_list[i] and not blocks[0x1100][o] & 0x80
        objects.append(
            (
                shown,
                blocks[0x1100][o],
                blocks[0x1100][o + 1],
                blocks[0x1600][o] & 3,
                x,
                y,
                blocks[0x1A00][o + 1],
            )
        )
    return dict(
        scene=(low[0] | low[1] << 8) & 0x3FF,
        control=low[0x1F],
        battle=low[0x17] & 1,
        lead=read(0x197, 1)[0],
        objects=objects,
    )


class Recorder:
    """Wraps both machines' step so every update, lockstep or catch-up, is kept."""

    def __init__(self, limit):
        self.snes, self.gba, self.limit = [], [], limit

    def attach(self, snes, gba):
        snes_step, gba_step = snes.step, gba.step

        def snes_wrapped():
            snes_step()
            if len(self.snes) < self.limit:
                self.snes.append(table_row(snes.ram))

        def gba_wrapped(keys):
            gba_step(keys)
            if len(self.gba) < self.limit:
                read = lambda a, n: gba.oracle.read(gba.vm + a, n)  # noqa: E731
                self.gba.append(table_row(read, port_shown(read)))

        snes.step, gba.step = snes_wrapped, gba_wrapped


def visits(rows):
    """[(scene, first, last)] runs of one field scene, from its first frame of control."""
    out, start = [], None
    for i, r in enumerate(rows + [dict(scene=-1, battle=0, control=0)]):
        if start is not None and r["scene"] != rows[start]["scene"]:
            first = next((k for k in range(start, i) if rows[k]["control"] == 1), None)
            if first is not None and rows[start]["scene"] < WORLD_FIRST and i - 1 - first > SETTLE:
                out.append((rows[start]["scene"], first + SETTLE, i - 1))
            start = None
        if start is None and r["scene"] != -1:
            start = i
    return out


def pixel(obj):
    return obj[4] >> 4, (obj[5] + 1) >> 4


def placed(obj):
    """Shown, and not at the SNES's unplaced $FF00 word or the port's zero."""
    return obj[0] and obj[4] < 0xF000 and obj[5] < 0xF000 and (obj[4] or obj[5])


def leader(row):
    lead = row["lead"]
    return pixel(row["objects"][lead // 2]) if lead < 0x80 and lead // 2 < OBJECTS else None


def align(snes, gba, s_visit, g_visit):
    """The GBA offset that best follows the SNES leader through this visit."""
    best = (1 << 30, 0)
    s0, s1 = s_visit[1], s_visit[2]
    for offset in range(-SEARCH, SEARCH + 1):
        error = count = 0
        for k in range(0, s1 - s0 + 1, 2):
            j = g_visit[1] + k + offset
            if j < g_visit[1] or j > g_visit[2]:
                continue
            a, b = leader(snes[s0 + k]), leader(gba[j])
            if a and b and not snes[s0 + k]["battle"] and not gba[j]["battle"]:
                error += min(abs(a[0] - b[0]) + abs(a[1] - b[1]), 64)
                count += 1
        if count > 20 and error / count < best[0]:
            best = (error / count, offset)
    return best[1], best[0]


def compare_visit(snes, gba, s_visit, g_visit):
    offset, lead_error = align(snes, gba, s_visit, g_visit)
    first, worst, shown = {}, {}, {}
    s0, s1 = s_visit[1], s_visit[2]
    for k in range(s1 - s0 + 1):
        j = g_visit[1] + k + offset
        if j < g_visit[1] or j > g_visit[2]:
            continue
        sr, gr = snes[s0 + k], gba[j]
        if sr["battle"] or gr["battle"]:
            continue
        for i in range(1, OBJECTS):
            so, go = sr["objects"][i], gr["objects"][i]
            if not placed(so) and not placed(go):
                continue
            if bool(placed(so)) != bool(placed(go)):
                shown[i] = shown.get(i, 0) + 1
                continue
            (sx, sy), (gx, gy) = pixel(so), pixel(go)
            d = max(abs(sx - gx), abs(sy - gy))
            if d > TOLERANCE:
                first.setdefault(
                    i,
                    dict(
                        frame=k,
                        kind="position",
                        snes_xy=(sx, sy),
                        gba_xy=(gx, gy),
                        object_kind=so[1],
                        facing=(so[3], go[3]),
                        burst=(so[6], go[6]),
                    ),
                )
                if d > worst.get(i, (0,))[0]:
                    worst[i] = (d, k, (sx, sy), (gx, gy))
    return dict(
        scene=f"0x{s_visit[0]:03X}",
        snes_frames=[s0, s1],
        gba_frames=[g_visit[1], g_visit[2]],
        offset=offset,
        leader_error=round(lead_error, 2),
        objects={f"{i * 2:02X}": dict(first=first[i], worst=worst.get(i)) for i in sorted(first)},
        visibility_frames={f"{i * 2:02X}": n for i, n in sorted(shown.items())},
    )


def pair_visits(snes, gba, scenes):
    s_visits, g_visits = visits(snes), visits(gba)
    used, pairs = set(), []
    for sv in s_visits:
        if sv[2] - sv[1] < 60 or (scenes and sv[0] not in scenes):
            continue
        for n, gv in enumerate(g_visits):
            if n not in used and gv[0] == sv[0]:
                used.add(n)
                pairs.append((sv, gv))
                break
    return pairs


def main():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("movie", type=Path)
    parser.add_argument("--scenes", help="comma-separated scene numbers to report (default: all)")
    parser.add_argument("--frames", type=int, default=200000, help="updates recorded per machine")
    parser.add_argument("--out", type=Path)
    parser.add_argument(
        "--reuse", action="store_true", help="analyse the last recording of this movie again"
    )
    parser.add_argument(
        "--path", help="SCENE:OBJECT (hex) prints that object on both machines every frame"
    )
    args = parser.parse_args()
    out = args.out or ROOT / "build/field-actor-diff" / args.movie.stem
    out.mkdir(parents=True, exist_ok=True)
    scenes = {int(s, 0) for s in args.scenes.split(",")} if args.scenes else set()
    recorder = Recorder(args.frames)

    # movie_diff.run builds both sides itself; attach as soon as the GBA exists.
    original = movie_diff.GbaSide.__init__

    def init(self, *a, **k):
        original(self, *a, **k)
        recorder.attach(init.snes, self)

    def snes_init(self, movie):
        snes_original(self, movie)
        init.snes = self

    snes_original = movie_diff.SnesSide.__init__
    movie_diff.SnesSide.__init__ = snes_init
    movie_diff.GbaSide.__init__ = init
    recording = out / "recording.pkl"
    if args.reuse:
        recorder.snes, recorder.gba = pickle.loads(recording.read_bytes())
    else:
        movie_diff.run(args.movie, out / "movie-diff")
        recording.write_bytes(pickle.dumps((recorder.snes, recorder.gba)))
    results = [
        compare_visit(recorder.snes, recorder.gba, sv, gv)
        for sv, gv in pair_visits(recorder.snes, recorder.gba, scenes)
    ]
    report = dict(
        movie=str(args.movie), header=snes_movie.Movie(args.movie).header[:2], visits=results
    )
    (out / "report.json").write_text(json.dumps(report, indent=1))
    if args.path:
        scene, obj = (int(v, 16) for v in args.path.split(":"))
        for sv, gv in pair_visits(recorder.snes, recorder.gba, {scene}):
            offset = align(recorder.snes, recorder.gba, sv, gv)[0]
            for k in range(sv[2] - sv[1] + 1):
                j = gv[1] + k + offset
                if gv[1] <= j <= gv[2]:
                    so, go = (
                        recorder.snes[sv[1] + k]["objects"][obj // 2],
                        recorder.gba[j]["objects"][obj // 2],
                    )
                    print(
                        f"{k:5d} snes {pixel(so)} f{so[3]} b{so[6]:3d} v{int(so[0])} | "
                        f"gba {pixel(go)} f{go[3]} b{go[6]:3d} v{int(go[0])}"
                    )
    for v in results:
        print(
            f"scene {v['scene']} snes {v['snes_frames']} offset {v['offset']:+d} "
            f"leader error {v['leader_error']} objects differing {len(v['objects'])} "
            f"visibility mismatches {v['visibility_frames']}"
        )
        for name, o in v["objects"].items():
            f = o["first"]
            print(
                f"   obj {name} frame {f['frame']:5d} {f['kind']:8s} snes {f['snes_xy']} gba {f['gba_xy']} "
                f"worst {o['worst']}"
            )
    print(out / "report.json")


if __name__ == "__main__":
    main()
