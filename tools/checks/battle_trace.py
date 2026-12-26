"""Compare a whole battle between the SNES and the port, frame by frame.

A scenario (data/battle_scenarios.json) names a SNES save and walk, and a port
developer checkpoint. Both are recorded into the same fields each frame, then
aligned on the same moment of the fight and compared:

  feet     each unit's arena foot            $1D0C+i, $1D23+i
  atb      ATB counter                       $AFAB+i
  latch    arrival latch                     $9826+i
  mode     movement mode                     $974A+e
  active   a mover leg is running            $98A7+e
  cadence  handler countdown                 $9897+e
  angle    leg heading                       $9786+e
  ptr      turn channel position             $B185
  rng      battle random index               $26
  order    turn order                        $B163
  action   the action span                   $A013, $AE91, $A3D1
  grid     arena collision cells (once)      $7BFD

The port also reports clipping: frames where a unit's opaque rectangle leaves
the LCD or the battle field rows.

Adding a fight is a catalog entry. `--enemy` runs other enemies in a scenario's
arena on both sides by poking the formation's enemy id before the fight; `--enemy
sweep` covers one enemy per distinct mover record and body size in the ROM.
See docs/battle-trace.md.

  python tools/checks/battle_trace.py                      compare every scenario
  python tools/checks/battle_trace.py --check              fail on a regression
  python tools/checks/battle_trace.py --require-parity     fail on measured movement/action differences
  python tools/checks/battle_trace.py --update-baseline    accept the current numbers

Writes build/re/battle-trace-<scenario>.json. The baseline is
data/battle_trace_baseline.json. Cartridge: the game.
"""

from __future__ import annotations

import argparse
import ctypes as C
import json
import pickle
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import toolpath  # noqa: F401
from cartridge import GAME
from roms import snes_rom
from checkpoints import load_catalog  # noqa: E402
from emulator_test import symbol  # noqa: E402
from gba_oracle import GbaOracle  # noqa: E402
from snes_oracle import ROOT, SnesOracle  # noqa: E402

CATALOG = ROOT / "data/battle_scenarios.json"
BASELINE = ROOT / "data/battle_trace_baseline.json"
A, B, SELECT, START, RIGHT, LEFT, UP, DOWN, R, L = (1 << i for i in range(10))
UNITS = 11
HP999 = bytes([0xE7, 3, 0xE7, 3])  # a sweep's Crono survives its length: sheet HP and max HP
ENEMIES = 8
SNES_START_DELAY = 25
PORT_START_DELAY = 22
SNES_BATTLE_WIDTH = 256
SNES_BATTLE_HEIGHT = 239


def snes_frame(r) -> dict:
    return dict(
        feet=[(r[0x1D0C + i], r[0x1D23 + i]) for i in range(UNITS)],
        atb=list(r[0xAFAB : 0xAFAB + UNITS]),
        latch=list(r[0x9826 : 0x9826 + UNITS]),
        mode=[0 if v == 255 else v for v in r[0x974A : 0x974A + ENEMIES]],
        active=[int(v != 0) for v in r[0x98A7 : 0x98A7 + ENEMIES]],
        cadence=list(r[0x9897 : 0x9897 + ENEMIES]),
        angle=list(r[0x9786 : 0x9786 + ENEMIES]),
        ptr=r[0xB185],
        order=list(r[0xB163 : 0xB163 + UNITS]),
        action=r[0xA013],
        actor=r[0xAE91],
        show=r[0xA3D1],
        rng=r[0x26],
        command=r[0xAE92],
        action_id=r[0xAE93],
        hp=[r[0x5E30 + i * 0x80] | r[0x5E31 + i * 0x80] << 8 for i in range(UNITS)],
    )


def full_order(r: dict) -> bool:
    order = r["order"]
    seats = [seat for seat in order if seat != 255]
    return (
        len(order) == UNITS
        and len(seats) >= 2
        and order[: len(seats)] == seats
        and all(seat < UNITS for seat in seats)
        and len(set(seats)) == len(seats)
    )


def record_snes(
    s: dict, frames: int, enemy: int | None = None, status: str | None = None
) -> tuple[list, dict]:
    o = SnesOracle(snes_rom())
    try:
        o.load(ROOT / "build/oracle" / f"{s['state']}.state")
        for addr, val in s.get("pokes", {}).items():
            C.memmove(o.lib.retro_get_memory_data(2) + int(addr, 16), bytes([val]), 1)
        for key, n in s.get("walk", []):
            o.run(n, (key,))
        if enemy is not None:
            wram = o.wram()
            C.memmove(o.lib.retro_get_memory_data(2) + 0x2603, HP999, 4)
            for obj in range(0x80):  # C0/4557: the field object's kind and enemy id
                if wram[0x1100 + obj * 2] in (5, 6):
                    C.memmove(o.lib.retro_get_memory_data(2) + 0x1101 + obj * 2, bytes([enemy]), 1)
        rows, once, started = [], {}, -1000
        for _ in range(frames + 700):
            o.run(1)
            r = o.wram()
            rows.append(snes_frame(r))
            if s.get("script_trace"):
                rows[-1]["script_ip"] = [
                    int.from_bytes(r[0x5DBD + 4 * i : 0x5DC0 + 4 * i], "little") for i in range(16)
                ]
                rows[-1]["arena_screens"] = list(r[0x2C66:0x2C68])
                rows[-1]["arena_feet"] = rows[-1]["feet"]
            if (
                status and len(rows) == started + 25
            ):  # C1/E03A: the status bit, its timer and its flag, on seat 0
                mem = o.lib.retro_get_memory_data(2)
                C.memmove(mem + 0x5E4B, bytes([r[0x5E4B] | 0x40]), 1)
                C.memmove(mem + 0xAF32, bytes([(r[0xB0DF] + r[0x5E64]) & 255]), 1)
                C.memmove(mem + 0xAFC1, bytes([1]), 1)
            if started == -1000 and full_order(rows[-1]):
                started = len(rows) - 1
            if not once and started >= 0 and len(rows) - 1 >= started + SNES_START_DELAY:
                once = dict(grid=list(r[0x7BFD : 0x7BFD + 256]), enemies=list(r[0xAF02:0xAF0A]))
        return rows, once
    finally:
        o.close()


def poke_gba(o, address, data):
    mapping, offset = o._resolve(address)
    C.memmove(mapping.pointer + offset, bytes(data), len(data))


def _s16(v):
    return v - 65536 if v & 0x8000 else v


def record_port(
    p: dict,
    frames: int,
    enemy: int | None = None,
    status: str | None = None,
    rom_path: Path | None = None,
) -> tuple[list, dict]:
    system_state = None
    if p.get("system_state"):
        system_state = (ROOT / p["system_state"]).read_bytes()
        if len(system_state) != 0x1000:
            raise ValueError("Matched system state must contain source $2000..$2FFF")
    cartridge = rom_path or GAME
    sym = cartridge.with_suffix(".sym")
    trace, feet, view, grid = (
        symbol(sym, n)
        for n in ("g_battle_trace", "g_battle_feet", "g_battle_view", "g_battle_grid")
    )
    dbg, ui, override = (
        symbol(sym, n) for n in ("g_battle_debug", "g_developer_debug", "g_battle_enemy_override")
    )
    script_ip = symbol(sym, "g_battle_script_ip") if p.get("script_trace") else None
    script_debug = symbol(sym, "g_battle_script_debug") if script_ip is not None else None
    catalog = load_catalog()
    index = [c["id"] for c in catalog].index(p["checkpoint"])
    prelude = any(step["kind"] == "encounter" for step in catalog[index]["steps"])
    system_applied = False
    o = GbaOracle(cartridge).__enter__()
    try:
        for _ in range(200):
            try:
                o.state()
                break
            except RuntimeError:
                o.run(1)
        o.tick(START | SELECT)
        for _ in range(60):
            if struct.unpack("<8I", o.read(ui, 32))[1] == 1:
                break
            o.tick(0)
        for _ in range(len(catalog) + 2):
            cur = struct.unpack("<8I", o.read(ui, 32))[2]
            if cur == index:
                break
            o.tick(DOWN if cur < index else UP)
        o.tick(A)
        for f in range(max(6000, catalog[index]["timeout"] + 200)):
            b = struct.unpack("<2I", o.read(dbg, 8))
            ready = not prelude or struct.unpack("<8I", o.read(ui, 32))[4] == 2
            if b[0] == 0x4C544142 and b[1] == 2 and ready:
                break
            vm = o.opening(o.state())[31]
            # A prelude runs ordinary combat. Prepare source persistent state
            # only in the field, including the handoff before the target fight.
            field_setup = not prelude or b[1] == 0
            if (
                vm >> 24 in (2, 3)
                and field_setup
                and (not p.get("system_state_once") or not system_applied)
            ):
                if system_state is not None:
                    poke_gba(o, vm + 0x2000, system_state)
                for addr, val in p.get("config", {}).items():
                    poke_gba(o, vm + int(addr, 16), [val])
                system_applied = True
            if enemy is not None and field_setup:
                poke_gba(o, override, struct.pack("<H", enemy + 1))
                if vm >> 24 in (2, 3):
                    poke_gba(o, vm + 0x2603, HP999)
            o.tick(LEFT if f < p.get("walk", 0) else 0)
        else:
            raise TimeoutError(f"No running battle at {p['checkpoint']}")
        once = dict(grid=list(o.read(grid, 256)))
        if p.get("formation_layout"):
            from battle_field_regression import combatants

            addresses = {"g_world": symbol(sym, "g_world")}
            fighters = combatants(o, addresses, p["formation_layout"])
            arena = (
                addresses["g_world"]
                + p["formation_layout"]["battle"]
                + p["formation_layout"]["arena"]
            )
            arena_x, arena_y = struct.unpack("<hh", o.read(arena, 4))
            once["source_area"] = (
                arena_x,
                arena_y,
                arena_x + SNES_BATTLE_WIDTH,
                arena_y + SNES_BATTLE_HEIGHT,
            )
            once["enemies"] = [255] * ENEMIES
            for fighter in fighters:
                if fighter["seat"] >= 3:
                    once["enemies"][fighter["seat"] - 3] = fighter["id"]
        rows = []
        words = 8 + UNITS + 16
        for k in range(frames):
            if status and k == 22:  # battle_start: the moment the SNES side pokes
                poke_gba(o, symbol(sym, "g_battle_status_poke"), [1])
            d0 = struct.unpack("<32I", o.read(dbg, 128))
            t = struct.unpack(f"<{words}I", o.read(trace, 4 * words))
            ft = struct.unpack(f"<{UNITS}I", o.read(feet, 4 * UNITS))
            vw = struct.unpack(f"<{2 + UNITS * 2}I", o.read(view, 4 * (2 + UNITS * 2)))
            units = t[8 : 8 + UNITS]
            mv = t[8 + UNITS :]
            order = []
            for w in t[3:6]:
                order += [w & 255, w >> 8 & 255, w >> 16 & 255, w >> 24 & 255]
            rows.append(
                dict(
                    feet=[(x & 0xFFFF, x >> 16) for x in ft],
                    atb=[u & 255 for u in units],
                    latch=[u >> 16 & 255 for u in units],
                    planned=[u >> 24 for u in units],
                    # $974A reads FF until the modes arm, 15 frames in.
                    mode=[(mv[e * 2] & 255) * (k >= 15) for e in range(ENEMIES)],
                    active=[mv[e * 2] >> 8 & 1 for e in range(ENEMIES)],
                    cadence=[mv[e * 2] >> 16 & 255 for e in range(ENEMIES)],
                    angle=[mv[e * 2 + 1] >> 8 & 255 for e in range(ENEMIES)],
                    hp=[d0[16 + i] & 0xFFFF for i in range(UNITS)],
                    ptr=t[1] >> 24,
                    order=order[:UNITS],
                    rng=t[6] & 255,
                    action=t[1] & 255,
                    actor=t[1] >> 8 & 255,
                    show=t[1] >> 16 & 255,
                    command=t[7] & 255,
                    action_id=t[7] >> 8 & 255,
                    field=(vw[1] & 0xFFFF, vw[1] >> 16),
                    camera=(_s16(vw[0] & 0xFFFF), _s16(vw[0] >> 16)),
                    rect=[
                        tuple(
                            _s16(v)
                            for v in (
                                vw[2 + i * 2] & 0xFFFF,
                                vw[2 + i * 2] >> 16,
                                vw[3 + i * 2] & 0xFFFF,
                                vw[3 + i * 2] >> 16,
                            )
                        )
                        for i in range(UNITS)
                    ],
                )
            )
            if script_ip is not None:
                rows[-1]["script_ip"] = list(struct.unpack("<16I", o.read(script_ip, 64)))
                script_on = int.from_bytes(o.read(script_debug, 4), "little") & 1
                unit_feet = struct.unpack("<11I", o.read(script_ip + 64, 44))
                # Script sprite offsets affect actors' displayed X, while
                # SNES $1D0C/$1D23 retain the underlying battle position.
                rows[-1]["arena_feet"] = (
                    [(v & 255, v >> 8 & 255) for v in unit_feet] if script_on else rows[-1]["feet"]
                )
                vm = o.opening()[31]
                # The native field masks remain intact during battle; the
                # original saves them at $2C66 before reusing field RAM.
                rows[-1]["arena_screens"] = list(o.read(vm + 0xBD7, 2))
            o.tick(0)
        d = struct.unpack("<32I", o.read(dbg, 128))
        once.update(phase=d[1], unsupported=d[14])
        return rows, once
    finally:
        o.__exit__(None, None, None)


def battle_start(rows: list, snes: bool) -> int:
    """The same moment on both sides: the SNES fills the turn order 25 frames before the
    first step of a walking fight, the port's first recorded frame is 22 before it."""
    # Before the fight the SNES battle fields hold leftovers; a whole turn order marks its start.
    first = next(i for i, r in enumerate(rows) if full_order(r))
    return first + (SNES_START_DELAY if snes else PORT_START_DELAY)


def fight_end(rows: list, start: int, frames: int) -> int:
    """The compared window's end, or where the SNES clears the feet leaving the fight."""
    stop = min(len(rows), start + frames)
    return next(
        (i for i in range(start, stop) if not any(x or y for x, y in rows[i]["feet"][3:])), stop
    )


def first_step(rows: list, start: int, frames: int) -> int | None:
    base = rows[max(start - 22, 0)]["feet"][3:]
    end = fight_end(rows, start, frames)
    return next(
        (i - start for i in range(max(start - 22, 0), end) if rows[i]["feet"][3:] != base), None
    )


def spans(rows: list) -> list:
    """Each action: its identity and opening, damage and closing boundaries."""
    out, cur = [], None
    for k, r in enumerate(rows):
        if r["action"] and cur is None:
            cur = dict(open=k, actor=None, command=None, action_id=None, show=None, close=None)
        if cur is not None:
            cur["actor"] = r["actor"]
            if r["action"]:
                cur["command"] = r.get("command")
                cur["action_id"] = r.get("action_id")
            if r["show"] and cur["show"] is None:
                cur["show"] = k
            if not r["action"]:
                cur["close"] = k
                out.append(cur)
                cur = None
    if cur is not None:  # still running at the end of the window: it counts, with no close
        out.append(cur)
    return out


def legs(rows: list, enemy: int) -> list:
    return [
        k
        for k in range(1, len(rows))
        if rows[k]["active"][enemy] and not rows[k - 1]["active"][enemy]
    ]


def first_diff(a: list, b: list, field: str, n: int, key=None) -> dict:
    count, first = 0, None
    for k in range(n):
        x, y = a[k][field], b[k][field]
        if key:
            x, y = key(x), key(y)
        if x != y:
            count += 1
            if first is None:
                first = dict(frame=k, snes=x, port=y)
    return dict(frames_differ=count, first=first)


def visible_frame_boxes(frame, present, source_area=None):
    """Keep source-visible sprite pixels when evaluating camera feasibility."""
    boxes = [frame["rect"][i] for i in present if frame["rect"][i] != (0, 0, 0, 0)]
    if source_area is None:
        return boxes
    x, y = frame["camera"]
    left, top, right, bottom = source_area
    clipped = [
        (max(l, left - x), min(r, right - x), max(t, top - y), min(b, bottom - y))
        for l, r, t, b in boxes
    ]
    return [box for box in clipped if box[0] < box[1] and box[2] < box[3]]


def avoidable_frame_clipping(frame, present, source_area=None):
    """Detect source-visible pixels lost despite a fitting whole formation."""
    top, bottom = frame["field"]
    boxes = visible_frame_boxes(frame, present, source_area)
    fits = (
        bool(boxes)
        and max(b[1] for b in boxes) - min(b[0] for b in boxes) <= 240
        and max(b[3] for b in boxes) - min(b[2] for b in boxes) <= bottom - top
    )
    return fits and any(l < 0 or r > 240 or t < top or b > bottom for l, r, t, b in boxes)


def compare(s_rows, s_once, p_rows, p_once, frames) -> dict:
    s0, p0 = battle_start(s_rows, True), battle_start(p_rows, False)
    steps = dict(snes=first_step(s_rows, s0, frames), port=first_step(p_rows, p0, frames))
    s, p = s_rows[s0:], p_rows[p0:]
    n = min(len(s), len(p), frames)
    present = [i for i in range(UNITS) if s[0]["feet"][i][0]]
    enemies = [i - 3 for i in present if i >= 3]

    def pick(v):
        return [v[i] for i in present]

    def pick_e(v):
        return [v[e] for e in enemies]

    out = dict(frames=n, present=present, first_step=steps)
    out["rng"] = first_diff(s, p, "rng", n)
    out["feet_off_by_over_1px"] = sum(
        any(
            max(
                abs(s[k]["feet"][i][0] - p[k]["feet"][i][0]),
                abs(s[k]["feet"][i][1] - p[k]["feet"][i][1]),
            )
            > 1
            for i in present
        )
        for k in range(n)
    )
    out["feet"] = first_diff(s, p, "feet", n, pick)
    if all("arena_feet" in row for rows in (s[:n], p[:n]) for row in rows):
        out["arena_feet"] = first_diff(s, p, "arena_feet", n, pick)
        out["arena_feet_off_by_over_1px"] = sum(
            any(
                max(
                    abs(s[k]["arena_feet"][i][axis] - p[k]["arena_feet"][i][axis])
                    for axis in (0, 1)
                )
                > 1
                for i in present
            )
            for k in range(n)
        )
    out["atb"] = first_diff(s, p, "atb", n, pick)
    for field in ("mode", "active", "cadence", "angle"):
        out[field] = first_diff(s, p, field, n, pick_e)
    out["ptr"] = first_diff(s, p, "ptr", n)
    out["order"] = dict(snes=s[0]["order"], port=p[0]["order"], same=s[0]["order"] == p[0]["order"])
    sa, pa = spans(s[:n]), spans(p[:n])
    # The port's action opens at the turn, three frames before $A013 rises on an enemy action.
    pairs = []
    for x, y in zip(sa, pa + [None] * len(sa)):

        def delta(f, extra=0):
            return None if y is None or x[f] is None or y[f] is None else y[f] + extra - x[f]

        pairs.append(
            dict(
                snes=x,
                port=y,
                open_delta=delta("open", 3),
                show_delta=delta("show"),
                close_delta=delta("close"),
                actor_same=None if y is None else x["actor"] == y["actor"],
                identity_same=None
                if y is None
                else all(
                    x[key] is not None and y[key] is not None and x[key] == y[key]
                    for key in ("command", "action_id")
                ),
            )
        )
    out["actions"] = pairs
    out["action_count"] = dict(snes=len(sa), port=len(pa))
    out["legs"] = {
        str(e): dict(snes=legs(s[:n], e)[:12], port=legs(p[:n], e)[:12]) for e in enemies
    }
    bad = (
        [
            (i, s_once["grid"][i], p_once["grid"][i])
            for i in range(256)
            if (s_once["grid"][i] & 0x40) != (p_once["grid"][i] & 0x40)
        ]
        if s_once
        else []
    )
    out["grid_cells_differ"] = len(bad)
    out["grid_first"] = bad[:6]
    clip, avoidable = {}, 0
    source_area = p_once.get("source_area")
    out["clipping_scope"] = "source-visible" if source_area is not None else "raw bounds"
    for k in range(n):
        top, bottom = p[k]["field"]
        if avoidable_frame_clipping(p[k], present, source_area):
            avoidable += 1
        for i in present:
            l, r, t, b = p[k]["rect"][i]
            if (l, r, t, b) == (0, 0, 0, 0):
                continue
            edge = (
                "left"
                if l < 0
                else "right"
                if r > 240
                else "top"
                if t < top
                else "bottom"
                if b > bottom
                else None
            )
            if edge:
                c = clip.setdefault(str(i), dict(frames=0, first=k, edges={}))
                c["frames"] += 1
                c["edges"][edge] = c["edges"].get(edge, 0) + 1
    out["clipped"] = clip
    out["clip_avoidable"] = avoidable  # the formation fits the field, yet the camera shows it cut
    return out


SCORE = {
    "feet_off_by_over_1px": lambda c: c["feet_off_by_over_1px"],
    "atb_frames": lambda c: c["atb"]["frames_differ"],
    "ptr_frames": lambda c: c["ptr"]["frames_differ"],
    "cadence_frames": lambda c: c["cadence"]["frames_differ"],
    "grid_cells": lambda c: c["grid_cells_differ"],
    "order_wrong": lambda c: int(not c["order"]["same"]),
    "clip_avoidable": lambda c: c["clip_avoidable"],
    "clipped_frames": lambda c: sum(v["frames"] for v in c["clipped"].values()),
    "action_delta_sum": lambda c: sum(
        abs(a[d] or 0) for a in c["actions"] for d in ("open_delta", "show_delta", "close_delta")
    ),
    "actions_missing": lambda c: abs(c["action_count"]["snes"] - c["action_count"]["port"]),
}


def summary(c: dict) -> dict:
    return {k: f(c) for k, f in SCORE.items()}


def parity_differences(c: dict) -> list:
    """Report observable encounter differences; this does not prove global parity."""
    differences = []
    if not c["frames"]:
        differences.append("no aligned frames")
    for field in (
        "feet_off_by_over_1px",
        "action_delta_sum",
        "actions_missing",
        "grid_cells",
        "order_wrong",
    ):
        value = summary(c)[field]
        if value:
            differences.append(f"{field}: {value}")
    if any(a["actor_same"] is False for a in c["actions"]):
        differences.append("action actors differ")
    if any(a.get("identity_same") is False for a in c["actions"]):
        differences.append("action commands or tech identities differ")
    if c.get("clipping_scope") == "source-visible" and c["clip_avoidable"]:
        differences.append(f"avoidable camera clipping: {c['clip_avoidable']}")
    if any(
        a["port"] is not None
        and any(
            (a["snes"][marker] is None) != (a["port"][marker] is None)
            for marker in ("show", "close")
        )
        for a in c["actions"]
    ):
        differences.append("action markers differ within the observation window")
    return differences


def report(ident: str, c: dict):
    print(
        f"== {ident}: {c['frames']} frames, units {c['present']}, first step snes {c['first_step']['snes']} port {c['first_step']['port']}"
    )
    for k, v in summary(c).items():
        print(f"   {k}: {v}")
    print(
        "   turn order",
        "matches" if c["order"]["same"] else f"snes {c['order']['snes']} port {c['order']['port']}",
    )
    for field in ("feet", "atb", "mode", "cadence", "angle", "ptr"):
        if c[field]["first"]:
            print(f"   {field}: {c[field]['frames_differ']} frames, first {c[field]['first']}")
    for a in c["actions"]:
        print(
            f"   action actor {a['snes']['actor']}: snes {a['snes']['open']}/{a['snes']['show']}/{a['snes']['close']}"
            f" deltas open {a['open_delta']} show {a['show_delta']} close {a['close_delta']}"
        )
    for e, l in c["legs"].items():
        print(f"   enemy {e} legs snes {l['snes']}\n{'':14}port {l['port']}")
    if c["grid_first"]:
        print("   grid", c["grid_first"])
    if c["clipped"]:
        print("   clipped", c["clipped"])


def status_report(s_rows: list, p_rows: list, frames: int):
    """Seat 0's HP changes on each side, with the actor and whether an action is open."""
    for name, rows, start in (
        ("snes", s_rows, battle_start(s_rows, True)),
        ("port", p_rows, battle_start(p_rows, False)),
    ):
        w = rows[start:][:frames]
        hits = [
            (k, w[k - 1]["hp"][0], w[k]["hp"][0], w[k]["action"], w[k]["actor"])
            for k in range(1, len(w))
            if w[k]["hp"][0] != w[k - 1]["hp"][0]
        ]
        print(f"   {name} hp changes (frame, from, to, action, actor):", hits[:16])
        print(
            f"   {name} actions (actor, open, show, close):",
            [(a["actor"], a["open"], a["show"], a["close"]) for a in spans(w)][:12],
        )


def sweep_ids() -> list:
    """One enemy for each distinct mover record and body size in the ROM's E4 table."""
    rom = snes_rom().read_bytes()
    seen, out = set(), []
    for e in range(0, 0x100):
        rec = rom[0x240000 + 0xF600 + e * 10 : 0x240000 + 0xF600 + e * 10 + 10]
        key = (rec[9], rec[7], rec[8], rec[4] & 128)
        if key not in seen:
            seen.add(key)
            out.append(e)
    return out


def sweep_table(table: dict):
    print("enemy step s/p  feet>1  atb  ptr  acts s/p  delta  clip/avoid  rng  phase")
    for ident, c in table.items():
        v = summary(c)
        print(
            f"{ident[-2:]:5} {str(c['first_step']['snes']):>4}/{str(c['first_step']['port']):<4} {v['feet_off_by_over_1px']:5} {v['atb_frames']:4} {v['ptr_frames']:4} "
            f"{c['action_count']['snes']:4}/{c['action_count']['port']:<3} {v['action_delta_sum']:5} {v['clipped_frames']:6}/{v['clip_avoidable']:<4} "
            f"{(c['rng']['first'] or dict(frame='-'))['frame']:>4} {c['port_phase']}"
        )


def main():
    ap = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    ap.add_argument("--scenario", action="append", help="scenario id (default all)")
    ap.add_argument(
        "--check", action="store_true", help="fail if any score is worse than the baseline"
    )
    ap.add_argument(
        "--require-parity",
        action="store_true",
        help="fail if measured positions or action timing differ from the SNES",
    )
    ap.add_argument("--update-baseline", action="store_true")
    ap.add_argument("--reuse-snes", action="store_true", help="reuse the cached SNES recording")
    ap.add_argument(
        "--playable",
        action="store_true",
        help="compare the playable cartridge and its matching symbols",
    )
    ap.add_argument(
        "--enemy", help='comma-separated enemy ids (0x..) to run in the scenario arena, or "sweep"'
    )
    ap.add_argument("--frames", type=int, help="override the scenario length")
    ap.add_argument(
        "--status",
        choices=["poison"],
        help="inflict this on seat 0 as the fight starts, on both sides, and report its ticks",
    )
    args = ap.parse_args()
    scenarios = json.loads(CATALOG.read_text())["scenarios"]
    baseline = json.loads(BASELINE.read_text()) if BASELINE.exists() else {}
    failed = []
    runs, table = [], {}
    for sc in scenarios:
        if args.scenario and sc["id"] not in args.scenario:
            continue
        if args.frames:
            sc = dict(sc, frames=args.frames)
        ids = (
            sweep_ids()
            if args.enemy == "sweep"
            else [int(x, 0) for x in args.enemy.split(",")]
            if args.enemy
            else [None]
        )
        runs += [
            (
                dict(
                    sc,
                    id=(sc["id"] if e is None else f"{sc['id']}@{e:02X}")
                    + (f"+{args.status}" if args.status else ""),
                ),
                e,
            )
            for e in ids
        ]
    if not runs:
        ap.error("no matching scenarios")
    for sc, enemy in runs:
        cache = ROOT / f"build/re/battle-trace-{sc['id']}.snes.pkl"
        if args.reuse_snes and cache.exists():
            s_rows, s_once = pickle.loads(cache.read_bytes())
        else:
            s_rows, s_once = record_snes(sc["snes"], sc["frames"], enemy, args.status)
            cache.write_bytes(pickle.dumps((s_rows, s_once)))
        p_rows, p_once = record_port(sc["port"], sc["frames"], enemy, args.status)
        (ROOT / f"build/re/battle-trace-{sc['id']}.port.pkl").write_bytes(
            pickle.dumps((p_rows, p_once))
        )
        c = compare(s_rows, s_once, p_rows, p_once, sc["frames"])
        if args.status:
            status_report(s_rows, p_rows, sc["frames"])
        c["port_phase"], c["port_unsupported"] = p_once.get("phase"), p_once.get("unsupported")
        (ROOT / f"build/re/battle-trace-{sc['id']}.json").write_text(json.dumps(c, indent=1))
        if enemy is None or len(runs) == 1:
            report(sc["id"], c)
        else:
            table[sc["id"]] = c
        now = summary(c)
        if args.require_parity:
            failed += [f"{sc['id']}: {d}" for d in parity_differences(c)]
        if args.update_baseline:
            baseline[sc["id"]] = now
        elif args.check:
            old = baseline.get(sc["id"])
            if old is None:
                failed.append(f"{sc['id']}: no baseline")
            else:
                failed += [
                    f"{sc['id']}: {k} {old.get(k, 0)} -> {now[k]}"
                    for k in now
                    if now[k] > old.get(k, 0)
                ]
    if table:
        (ROOT / "build/re/battle-sweep.json").write_text(json.dumps(table, indent=1))
        sweep_table(table)
    if args.update_baseline:
        BASELINE.write_text(json.dumps(baseline, indent=1) + "\n")
    if failed:
        print("COMPARISON FAILURES:\n  " + "\n  ".join(failed))
        raise SystemExit(1)


if __name__ == "__main__":
    main()
