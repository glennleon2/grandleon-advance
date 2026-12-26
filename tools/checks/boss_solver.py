"""Find a state that starts each boss's fight through its own event script.

Needs a probe cartridge, copied to build/probe/ so other builds leave it alone:
python tools/build.py --define CTA_BOSS_PROBE, then copy build/variant.gba and .sym there. For each boss
the script gives its scene, its object's placement and each battle instruction (D8).
The conditions guarding the path to a D8 give the story value and flags. The solver
enters the scene by its real entrances, walks at the boss and presses A, and accepts
only a battle with that enemy among its combatants. Results go to
data/boss_solutions.json, which tools/checks/boss_checkpoints.py turns into catalog rows.

    python tools/checks/boss_solver.py
    python tools/checks/boss_solver.py --only Magus,Guardian
"""

from __future__ import annotations

import argparse
import json
import struct
import sys

import toolpath  # noqa: F401
from cartridge import VARIANT
from battle_trace import ROOT, poke_gba
from checkpoints import load_catalog
from emulator_test import emulator_lock, symbol
from gba_oracle import GbaOracle

sys.path.insert(0, str(ROOT / "third_party/belthasar/assets"))
import script  # noqa: E402
from extract_assets import read_rom  # noqa: E402

# Story bosses by enemy id, in story order. Names are the ROM's, ids its E4 table.
# An encounter's first battle counts: Gran and Leon (97, 98) before they merge, and
# "Flea?" (F0) before Flea. Scene 467 holds both Lavos fights: $CE=3 (set by scene
# 415) is the Ocean Palace's, Lavos EB; $DE=1 (scene 347) opens 1999's shell, CA first.
BOSSES = {
    "Guardian": [0xD4],
    "R-Series": [0xF8],
    "Heckran": [0xA9],
    "Zombor": [0xB3],
    "Dragon Tank": [0x93],
    "Yakra": [0x90],
    "Gran & Leon": [0x97, 0x98, 0x99],
    "Nizbel": [0x9B],
    "Slash": [0x9D, 0x9E],
    "Flea": [0x9F, 0xF0],
    "Ozzie": [0xA7],
    "Magus": [0xF9],
    "Nizbel II": [0x9C],
    "Black Tyranno": [0xBC],
    "Dalton": [0xA1],
    "Golem": [0x95],
    "Golem Sisters": [0x95],
    "Golem Boss": [0xF3],
    "King Dalton": [0xA2],
    "Mammon Machine": [0x0A],
    "Queen Zeal": [0xB0],
    "Queen Zeal (final)": [0x25],
    "Lavos Spawn": [0x6F, 0xD7],
    "Giga Gaia": [0xD1],
    "Son of the Sun": [0xF6],
    "Melphyx": [0x3A],
    "Rust Tyranno": [0xBD],
    "Yakra XIII": [0xC7],
    "Mother Brain": [0xBE],
    "Atropos XR": [0xC0],
    "Giga Mutant": [0x35],
    "Terra Mutant": [0x37],
    "Mega Mutant": [0xB8],
    "Ozzie the Great": [0xA8],
    "Super Slash": [0xBA],
    "Diva Flea": [0xBB],
    "Blue Mudbeast": [0x7D],
    "Lavos Shell": [0xCA, 0xEC],
    "Lavos (Ocean Palace)": [0xEB],
    "Lavos Inner": [0xCD],
    "Lavos Core": [0xCE],
    "Magus (Ocean)": [0xFA],
    "Krawlie": [0x04],
    "Vilepillar": [0xEE],
}
# Fights that share an enemy id are told apart by scene: one Golem (95) guards
# Zeal Palace (332); scene 414 loads two for the Golem Twins. Enemy F3 is the
# Golem Boss on the bridge of scene 363, a different fight.
# Giga Gaia's source summit is 397; unused scene 396 aliases its event script.
BOSS_SCENES = {
    "R-Series": 230,
    "Golem": 332,
    "Golem Sisters": 414,
    "Golem Boss": 363,
    "Giga Gaia": 397,
}


def load(rom, scene):
    h = rom[0x360000 + scene * 14 : 0x360000 + scene * 14 + 14]
    return script.load_script(rom, h[8] | h[9] << 8)


def analyse(rom, ids):
    """Scenes that load the enemy, with its object's tile and every story compare."""
    out = []
    for scene in range(512):
        try:
            objects, body = load(rom, scene)
        except Exception:
            continue
        starts = sorted((f[0], i) for i, f in enumerate(objects))
        p, hit, stories, cur = 0, None, set(), None
        while p < len(body):
            try:
                n = script.op_len(body, p)
            except Exception:
                break
            for at, i in starts:
                if at == p:
                    cur = i
            op = body[p]
            if op == 0x18:
                stories.add(body[p + 1])
            if op == 0x12 and body[p + 1] == 0x10:
                stories.add(body[p + 2])
            if op == 0x83 and body[p + 1] in ids and hit is None:
                hit = cur
                sprite_at = p
            p += n or 1
        if hit is None:
            continue
        where = None
        p = objects[hit][0]
        end = objects[hit][1]
        while p < end:
            n = script.op_len(body, p)
            if body[p] == 0x8B:
                where = (body[p + 1] * 16 + 8, body[p + 2] * 16 + 15)
            if body[p] == 0x8D:
                where = (
                    int.from_bytes(body[p + 1 : p + 3], "little") >> 4,
                    int.from_bytes(body[p + 3 : p + 5], "little") >> 4,
                )
            p += n or 1
        shown, shown_story = path_needs(body, objects[hit][0], sprite_at)
        out.append(
            dict(
                scene=scene,
                object=hit,
                where=where,
                stories=sorted(stories),
                shown=shown,
                shown_story=shown_story,
            )
        )
    return out


def path_needs(body, start, target):
    """Flags and story that take the straight path from start to target."""
    flags, story = {}, None
    p = start
    while p < target:
        n = script.op_len(body, p)
        op = body[p]
        if op == 0x16 and p + 5 <= len(body):
            jump = p + body[p + 4] + 4
            if jump > target:
                x, y, z = body[p + 1], body[p + 2], body[p + 3]
                at = x + (256 if z & 0x80 else 0)
                kind = z & 7
                want = {
                    0: y,
                    1: (y ^ 1),
                    2: y + 1,
                    3: max(y - 1, 0),
                    4: y,
                    5: y,
                    6: flags.get(at, 0) | y,
                    7: y | 1,
                }[kind]
                flags[at] = want & 255
        elif op == 0x18:
            if p + body[p + 2] + 2 > target:
                story = max(body[p + 1] - 1, 0)
        elif op == 0x12 and body[p + 1] == 0x10:
            if p + body[p + 4] + 4 > target:
                y, kind = body[p + 2], body[p + 3] & 7
                story = {0: y, 1: y + 1, 2: y + 1, 3: max(y - 1, 0), 4: y, 5: y}.get(kind, y)
        p += n or 1
    # $0057 bit 2 marks the attract demo's versions of these fights, never the story's.
    flags.pop(0x57, None)
    return flags, story


def tile_needed(body, start, target):
    """The tile a startup trigger compares the player against. Op 22 fills two
    locals, often in another object. None for an axis the trigger leaves open."""
    xvars, yvars = set(), set()
    p = 0
    while p < len(body):
        n = script.op_len(body, p)
        if body[p] == 0x22:
            xvars.add(body[p + 2])
            yvars.add(body[p + 3])
        p += n or 1
    box = {"x": [None, None], "y": [None, None]}
    p = start
    while p < target:
        n = script.op_len(body, p)
        if (
            body[p] == 0x12
            and (body[p + 1] in xvars or body[p + 1] in yvars)
            and p + body[p + 4] + 4 > target
        ):
            axis = box["x" if body[p + 1] in xvars else "y"]
            y, kind = body[p + 2], body[p + 3] & 7
            if kind == 0:
                axis[0] = axis[1] = y
            elif kind in (2, 4):
                axis[0] = y + (kind == 2)
            elif kind in (3, 5):
                axis[1] = y - (kind == 3)
        p += n or 1

    def centre(axis):
        if axis[0] is None and axis[1] is None:
            return None
        lo = axis[0] if axis[0] is not None else axis[1]
        hi = axis[1] if axis[1] is not None else axis[0]
        return (lo + hi) // 2

    x, y = centre(box["x"]), centre(box["y"])
    return None if x is None and y is None else (x, y)


def battle_chains(rom, scene):
    """Each function a fight can start from: the one holding a D8, then its callers."""
    objects, body = load(rom, scene)
    bounds = sorted({f for o in objects for f in o if f <= len(body)})

    def owners(at):
        start = max(b for b in bounds if b <= at)
        return start, [(i, j) for i, o in enumerate(objects) for j, f in enumerate(o) if f == start]

    ops, p = [], 0
    while p < len(body):
        n = script.op_len(body, p)
        ops.append((p, n))
        p += n or 1
    seen, queue, out = set(), [], []
    for at, _ in ops:
        if body[at] == 0xD8:
            queue.append((at, 0))
    while queue and len(out) < 24:
        at, depth = queue.pop(0)
        start, who = owners(at)
        for obj, fn in who[:1]:
            if (obj, fn, at) in seen:
                continue
            seen.add((obj, fn, at))
            flags, story = path_needs(body, start, at)
            tile = tile_needed(body, start, at) if fn == 0 else None
            out.append(
                dict(
                    obj=obj,
                    fn=fn,
                    flags=tuple(sorted(flags.items())),
                    story=story,
                    tile=tile,
                    depth=depth,
                )
            )
            for caller, _ in ops:
                if (
                    body[caller] in (2, 3, 4, 5)
                    and body[caller + 1] == obj * 2
                    and body[caller + 2] & 15 == fn
                ):
                    queue.append((caller, depth + 1))
    # The top of a chain has the whole cutscene: it sets the enemies up.
    return sorted(out, key=lambda c: -c["depth"])


def battle_recipes(rom, scene):
    """One (flags, story) for each D8 in the scene, from its function's start."""
    objects, body = load(rom, scene)
    bounds = sorted({f for o in objects for f in o if f <= len(body)})
    recipes, p = [], 0
    while p < len(body):
        n = script.op_len(body, p)
        if body[p] == 0xD8:
            start = max(b for b in bounds if b <= p)
            flags, story = path_needs(body, start, p)
            recipe = (tuple(sorted(flags.items())), story)
            if recipe not in recipes:
                recipes.append(recipe)
        p += n or 1
    return recipes


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--only", default="")
    ap.add_argument("--frames", type=int, default=4400)
    ap.add_argument("--tries", type=int, default=24)
    ap.add_argument("--retry", action="store_true", help="also rerun bosses already solved")
    a = ap.parse_args()
    rom = read_rom()
    rows = json.loads((ROOT / "build/generated/opening-assets-manifest.json").read_text())["scenes"]
    scenes = {s["id"] for s in rows}
    entrances = {}
    for row in rows:
        for e in row["exits"]:
            if e.get("kind") == "scene" and e["dest"] != row["id"]:
                entrances.setdefault(e["dest"], []).append((e["dpos"][0], e["dpos"][1]))
    sym = VARIANT.with_suffix(".sym")
    ui, warp, fighters, empty = (
        symbol(sym, n)
        for n in ("g_developer_debug", "g_boss_probe", "g_battle_ids", "g_battle_empty")
    )
    catalog = load_catalog()
    base = [c["id"] for c in catalog].index("death-peak")
    baseline = json.loads((ROOT / "data/checkpoints.json").read_text(encoding="utf-8"))["baseline"][
        "global"
    ]
    path = ROOT / "data/boss_solutions.json"
    done = json.loads(path.read_text()) if path.exists() else {}
    wanted = [x for x in a.only.split(",") if x] or list(BOSSES)
    with emulator_lock(wait_seconds=500), GbaOracle(VARIANT) as o:
        for _ in range(200):
            try:
                o.state()
                break
            except RuntimeError:
                o.run(1)

        name_now = [None]

        def load_base():
            o.tick(12)
            for _ in range(60):
                if struct.unpack("<8I", o.read(ui, 32))[1] == 1:
                    break
                o.tick(0)
            for _ in range(len(catalog) + 2):
                cur = struct.unpack("<8I", o.read(ui, 32))[2]
                if cur == base:
                    break
                o.tick(128 if cur < base else 64)
            o.tick(1)
            o.tick(0, 30)

        def attempt(place, recipe, start, ids, still=False):
            flags, story = recipe
            load_base()
            vm = o.opening(o.state())[31]
            # A clean story: the base checkpoint's flags say later events are over.
            poke_gba(o, vm + 0x4000, bytes(512))
            for at, value in baseline.items():
                if int(at) < 512:
                    poke_gba(o, vm + 0x4000 + int(at), [value])
            poke_gba(o, vm + 0x4000, [story])
            for at, value in flags:
                poke_gba(o, vm + 0x4000 + at, [value])
            poke_gba(o, warp, struct.pack("<IHH", place["scene"] + 1, *start))
            o.tick(0, 4)
            goal = place["where"]
            mask = {"A": 1, "UP": 64, "DOWN": 128, "LEFT": 32, "RIGHT": 16}
            steps = []
            for f in range(a.frames // 20):
                st = o.state()
                vm = o.opening(st)[31]
                # $0117 bit 0, the live request: the debug word keeps its last
                # phase after a fight, so it would pass every later attempt.
                if vm >> 24 in (2, 3) and o.read(vm + 0x117, 1)[0] & 1:
                    o.tick(0, 2)
                    present = {v - 1 for v in o.read(fighters, 8) if v}
                    if f and present & set(ids):
                        return dict(
                            scene=place["scene"],
                            x=start[0],
                            y=start[1],
                            story=story,
                            flags={str(k): v for k, v in flags},
                            steps=steps,
                            frames=f * 20,
                            enemies=sorted(present),
                        )
                    print(
                        "  near miss",
                        name_now[0],
                        place["scene"],
                        "walk story",
                        story,
                        sorted(present),
                        flush=True,
                    )
                    return None
                if st[25] != place["scene"] or o.opening(st)[31] >> 24 not in (2, 3):
                    return None
                if still or st[28] & 257:
                    keys = ("A",) if f % 2 else ()
                else:
                    x, y = st[6], st[7]
                    gx, gy = goal if goal else (x, y - 64)
                    if f % 6 == 5:
                        keys = ("A",)
                    elif abs(gy + 24 - y) > 8:
                        keys = ("UP",) if gy + 24 < y else ("DOWN",)
                    elif abs(gx - x) > 8:
                        keys = ("LEFT",) if gx < x else ("RIGHT",)
                    else:
                        keys = (("UP",), ("LEFT",), ("RIGHT",), ("DOWN",))[f // 6 % 4]
                o.run(20, keys)
                k = mask[keys[0]] if keys else 0
                if steps and steps[-1][0] == k:
                    steps[-1][1] += 20
                else:
                    steps.append([k, 20])
            return None

        def call_attempt(place, call, guess, start, ids):
            obj, fn, flags, _ = call
            load_base()
            vm = o.opening(o.state())[31]
            poke_gba(o, vm + 0x4000, bytes(512))
            for at, value in baseline.items():
                if int(at) < 512:
                    poke_gba(o, vm + 0x4000 + int(at), [value])
            poke_gba(o, vm + 0x4000, [guess])
            merged = dict(place["shown"])
            merged.update(dict(flags))
            for at, value in merged.items():
                poke_gba(o, vm + 0x4000 + at, [value])
            poke_gba(o, warp, struct.pack("<IHH", place["scene"] + 1, *start))
            o.tick(0, 60)
            poke_gba(o, warp + 8, struct.pack("<I", (obj | fn << 6) + 1))
            o.tick(0, 2)
            steps = [[0, 60], ["invoke", obj | fn << 6]]
            for f in range(a.frames // 20):
                st = o.state()
                vm = o.opening(st)[31]
                if vm >> 24 in (2, 3) and o.read(vm + 0x117, 1)[0] & 1:
                    o.tick(0, 2)
                    present = {v - 1 for v in o.read(fighters, 8) if v}
                    if present & set(ids):
                        return dict(
                            scene=place["scene"],
                            x=start[0],
                            y=start[1],
                            story=guess,
                            flags={str(k): v for k, v in merged.items()},
                            steps=steps,
                            frames=60 + f * 20,
                            enemies=sorted(present),
                            invoked=[obj, fn],
                        )
                    print(
                        "  near miss",
                        name_now[0],
                        place["scene"],
                        "call",
                        obj,
                        fn,
                        "story",
                        guess,
                        sorted(present),
                        flush=True,
                    )
                    return None
                if st[25] != place["scene"] or vm >> 24 not in (2, 3):
                    return None
                keys = ("A",) if f % 2 else ()
                o.run(20, keys)
                k = 1 if keys else 0
                if steps[-1][0] == k:
                    steps[-1][1] += 20
                else:
                    steps.append([k, 20])
            return None

        for name in wanted:
            name_now[0] = name
            if not a.retry and name in done and "failed" not in done[name]:
                continue
            ids = BOSSES[name]
            result, tried = None, 0
            places = [
                p for p in analyse(rom, set(ids)) if BOSS_SCENES.get(name, p["scene"]) == p["scene"]
            ]
            for place in places:
                if place["scene"] not in scenes or result:
                    continue
                recipes = battle_recipes(rom, place["scene"])[:6] or [((), None)]
                starts = entrances.get(place["scene"], [])[:3]
                if place["where"]:
                    gx, gy = place["where"]
                    starts = starts + [
                        (gx, gy + 32),
                        (gx, gy - 24),
                        (gx - 32, gy + 8),
                        (gx + 32, gy + 8),
                    ]
                stories = sorted(
                    {s + d for s in place["stories"] for d in (-1, 0) if 0 <= s + d < 256}
                ) or [120]
                for flags, story in recipes:
                    merged = dict(place["shown"])
                    merged.update(dict(flags))
                    merged = tuple(sorted(merged.items()))
                    known = story if story is not None else place["shown_story"]
                    options = [known] if known is not None else ([120] + stories)[:8]
                    for guess in options:
                        for start in starts or [(128, 160)]:
                            if result or tried >= a.tries:
                                break
                            tried += 1
                            result = attempt(place, (merged, guess), start, ids)
            for place in places:
                if place["scene"] not in scenes or result:
                    continue
                starts = (entrances.get(place["scene"], []) or [(128, 160)])[:1]
                for chain in battle_chains(rom, place["scene"]):
                    known = chain["story"] if chain["story"] is not None else place["shown_story"]
                    for guess in [known] if known is not None else [120] + place["stories"][-2:]:
                        if result:
                            break
                        tried += 1
                        merged = dict(place["shown"])
                        merged.update(dict(chain["flags"]))
                        merged = tuple(sorted(merged.items()))
                        if chain["fn"] == 0:
                            if chain["tile"]:
                                x, y = chain["tile"]
                                gx, gy = (
                                    place["where"]
                                    if place["where"] and place["where"][0] < 4000
                                    else starts[0]
                                )
                                spot = (
                                    x * 16 + 8 if x is not None else gx,
                                    y * 16 + 15 if y is not None else gy,
                                )
                                result = attempt(place, (merged, guess), spot, ids, still=True)
                        else:
                            near = []
                            if place["where"] and place["where"][0] < 4000:
                                gx, gy = place["where"]
                                near = [(gx, gy + 40), (gx, gy + 88)]
                            for spot in near + starts:
                                if not result:
                                    result = call_attempt(
                                        place,
                                        (chain["obj"], chain["fn"], merged, None),
                                        guess,
                                        spot,
                                        ids,
                                    )
            done[name] = result or dict(
                failed=True, tried=tried, places=[p["scene"] for p in places][:8]
            )
            print(name, done[name], flush=True)
            path.write_text(json.dumps(done, indent=1) + "\n")
    print(sum("failed" not in v for v in done.values()), "of", len(done))
    return 0


if __name__ == "__main__":
    sys.exit(main())
