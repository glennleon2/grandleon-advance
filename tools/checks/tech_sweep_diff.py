"""Cast the SNES movie's battle actions on the port and diff each one.

1. tools/checks/snes_tech_sweep.py records every action of a battle movie on the SNES
   (default build/re/snes-tech-sweep.json): its record ($AE91 actor, $AE92
   command, $AE93 id, $AE97 partner), script track cursors, unit feet and
   sound commands per frame.
2. This tool starts the port from the same save (tools/checks/movie_diff.py's
   conversion and Continue), replays the movie's field inputs in lockstep
   until the battle, and then chooses each party action the SNES took, in
   order, through the developer hook g_battle_choice (src/battle/battle_commands.inc), which
   commits it with the menu's own code. Enemy turns are the port's own.
3. Each port action is recorded the same way and compared with
   tools/checks/tech_diff.py: script path per track, unit motion and the sound
   command sequence.

    python tools/checks/tech_sweep_diff.py [--sweep build/re/snes-tech-sweep.json]

Output: build/re/tech-sweep-diff.json and a one-line summary per action.
"""

from __future__ import annotations

import argparse
import ctypes as C
import json
import struct
from pathlib import Path

import toolpath  # noqa: F401
from cartridge import GAME_SYMBOLS
import movie_diff
import snes_movie
import snes_tech_lab
import tech_diff
from emulator_test import symbol

ROOT = Path(__file__).resolve().parents[2]
BATTLE_ATTACK, BATTLE_TECH, BATTLE_ITEM, BATTLE_COMBO = 0, 1, 2, 3
SOUND_COMMANDS = (0x18, 0x19)
DEBUG = [None] if __import__("os").environ.get("SWEEP_DEBUG") else []


def choice(action):
    record = bytes.fromhex(action["record"])
    seat, command, ident, partner = record[0x11], record[0x12], record[0x13], record[0x17]
    if command == 1:
        return seat, BATTLE_ATTACK, 0
    if command == 3:
        return seat, BATTLE_ITEM, ident
    return seat, BATTLE_COMBO if partner != 0xFF else BATTLE_TECH, ident


def target(action):
    """The SNES action's primary target ($AECB count, $AECC.. seats)."""
    record = bytes.fromhex(action["record"])
    return record[0x4C] if record[0x4B] and record[0x4C] < 11 else 3


class PortRecorder:
    def __init__(self, gba):
        self.gba, self.o = gba, gba.oracle
        sym = GAME_SYMBOLS
        self.debug = symbol(sym, "g_battle_debug")
        self.ips = symbol(sym, "g_battle_script_ip")
        self.audio = symbol(sym, "g_audio_trace")
        self.choice = symbol(sym, "g_battle_choice")
        self.trace = symbol(sym, "g_battle_trace")
        self.audio_seen = struct.unpack("<17I", self.o.read(self.audio, 68))[0]

    def poke(self, address, data):
        import ctypes as C

        mapping, offset = self.o._resolve(address)
        C.memmove(mapping.pointer + offset, bytes(data), len(data))

    def battle(self):
        return struct.unpack("<32I", self.o.read(self.debug, 128))

    def actor(self):
        """The running action's unit and command (g_battle_trace[1] bits 8-15, [7] bits 0-7)."""
        return self.o.read(self.trace + 5, 1)[0], self.o.read(self.trace + 28, 1)[0]

    def sounds(self):
        trace = struct.unpack("<17I", self.o.read(self.audio, 68))
        out = []
        while self.audio_seen < trace[0]:
            entry = trace[1 + (self.audio_seen & 15)]
            self.audio_seen += 1
            if entry & 255 == 0xEC:  # a battle sound request: command, id, pan
                out.append([(entry >> 8) & 255, (entry >> 16) & 255, (entry >> 24) & 255, 0])
        return out

    def row(self, rel):
        words = struct.unpack("<29I", self.o.read(self.ips, 116))
        return (
            rel,
            list(words[:16]),
            [(w & 255, w >> 8 & 255) for w in words[16:27]],
            self.sounds(),
        )


def sound_ids(trace):
    # 19 00 is the menu cursor, which the SNES movie moves during the action.
    return [
        (s[0], s[1])
        for row in trace
        for s in row[3]
        if s[0] in SOUND_COMMANDS and s[1] != 0xFF and (s[0], s[1]) != (0x19, 0)
    ]


def run(sweep_path, out_path, frame_limit=60000, shots=None):
    sweep = json.loads(Path(sweep_path).read_text())
    movie = snes_movie.Movie(sweep["movie"])
    # Sweeps from tools/checks/snes_tech_lab.py replace the party before a room load
    # and press through the fight's opening dialogue themselves.
    if "inputs" in sweep:
        movie = snes_movie.Overlay(movie, sweep["inputs"])
    snes = movie_diff.SnesSide(movie)
    lib = snes.oracle.lib
    lib.retro_serialize_size.restype = C.c_size_t
    lib.retro_serialize.argtypes = [C.c_void_p, C.c_size_t]
    lib.retro_unserialize.argtypes = [C.c_void_p, C.c_size_t]
    size = lib.retro_serialize_size()
    saved, saved_frame = C.create_string_buffer(size), None
    # Anchor at the last free field moment before the battle, so field-menu
    # steps the port's controls do not mirror (the party exchange) are
    # already done in the converted save.
    stable = 0
    while snes.oracle.frame < movie.length and not (saved_frame and snes.signature()["battle"]):
        sig = snes.signature()
        free = (
            snes.free(sig)
            and sig["scene"] not in (0, 0x1B1)
            and snes.oracle.frame > 1600
            and snes.snapshot()["position"]
        )
        stable = stable + 1 if free else 0
        # A minute of free frames: not a gap between an event's text pages.
        if stable == 60:
            lib.retro_serialize(saved, size)
            saved_frame = snes.oracle.frame
        for frame, address, data in sweep.get("pokes", []):
            if frame == snes.oracle.frame:
                C.memmove(snes.base + address, bytes(data), len(data))
        snes.step()
    if saved_frame is None:
        raise AssertionError("The movie has no free field frame before its battle")
    lib.retro_unserialize(saved, size)
    snes.oracle.frame = saved_frame
    snes.step()
    print(
        "anchor frame",
        saved_frame,
        snes.snapshot()["scene"],
        snes.snapshot()["position"],
        flush=True,
    )
    out_dir = out_path.parent / "tech-sweep"
    out_dir.mkdir(parents=True, exist_ok=True)
    gba = movie_diff.GbaSide(movie_diff.native_battery(snes), out_dir / "gba-frontend")
    port = PortRecorder(gba)
    movie_diff.settle_gba(gba, snes.signature()["scene"], 600)
    # Field: lockstep until the SNES battle opens, then let the port's open.
    while snes.oracle.frame < movie.length and not snes.signature()["battle"]:
        stable = gba.free(gba.signature())
        gba.step(
            movie_diff.gba_keys(movie.buttons(snes.oracle.frame))
            if stable or gba.signature()["dialogue"]
            else 0
        )
        snes.step()
    print("SNES battle at", snes.oracle.frame, "GBA", gba.oracle.status(), flush=True)
    snes.oracle.close()
    for frame in range(3000):
        if port.battle()[1]:
            break
        sig = gba.signature()
        gba.step(movie_diff.GBA_A if sig["dialogue"] and frame % 8 == 0 else 0)
    print("GBA battle phase", port.battle()[1], gba.oracle.status(), flush=True)
    grid = port.o.read(symbol(GAME_SYMBOLS, "g_battle_grid"), 256)
    rows = [grid[r * 16 : r * 16 + 16].hex(" ") for r in range(16)]
    (out_dir / "gba-grid.txt").write_text(chr(10).join(rows))
    pending = [(i, a) for i, a in enumerate(sweep["actions"]) if a["actor"] < 3]
    results, current, queued, frames = [], None, None, 0
    while (pending or current) and frames < frame_limit:
        frames += 1
        battle = port.battle()
        if gba.signature()["fault"] or not battle[1]:
            break
        if DEBUG:
            state = (
                port.o.read(port.choice, 5).hex(),
                battle[8],
                battle[30] & 255,
                (battle[31] >> 16) & 255,
                current is not None,
                [(w & 0xFFFF, w >> 24) for w in battle[16:19]],
            )
            if state != DEBUG[-1]:
                DEBUG.append(state)
                print("  frame", frames, state, flush=True)
        if current is None and queued is None and pending:
            index, action = pending[0]
            seat, cursor, arg = choice(action)
            port.poke(port.choice, [1, seat, cursor, arg, target(action), 0, 0, 0])
            queued = [index, action, seat, 0]
        if queued and port.o.read(port.choice, 1)[0] == 3:
            index, action, seat, attempt = queued
            message = (battle[31] >> 16) & 255
            if message == 4 and attempt < 1200:  # a partner's gauge is not full yet
                port.poke(
                    port.choice,
                    [
                        1,
                        seat,
                        choice(action)[1],
                        choice(action)[2],
                        target(action) if attempt < 600 else seat,
                        0,
                        0,
                        0,
                    ],
                )
                queued[3] = attempt + 1
            elif attempt == 0:  # an ally-side tech: aim it at the actor instead
                port.poke(
                    port.choice, [1, seat, choice(action)[1], choice(action)[2], seat, 0, 0, 0]
                )
                queued[3] = 1
            else:
                results.append(
                    dict(
                        index=index, tech=action["tech"], actor=seat, refused=True, message=message
                    )
                )
                print(
                    f"action {index:3d} actor {seat} tech {action['tech']:3d} refused by the port (message {message})",
                    flush=True,
                )
                pending.pop(0)
                queued = None
        # g_battle_debug[30] names the actor only at a hit, so an enemy action
        # or a status tick that hits nobody would keep the last PC's seat there:
        # the running unit and command in g_battle_trace decide whose action opened.
        if (
            current is None
            and battle[8]
            and queued
            and port.o.read(port.choice, 1)[0] == 2
            and port.actor() == (queued[2], bytes.fromhex(queued[1]["record"])[0x12])
        ):
            current = dict(index=queued[0], action=queued[1], seat=queued[2], trace=[])
        if current is None:
            port.sounds()  # another unit's turn: not this action's sounds
        else:
            if shots and len(current["trace"]) in snes_tech_lab.CAPTURE_FRAMES:
                gba.oracle.screenshot(
                    shots / f"t{current['action']['tech']:03d}-{len(current['trace']):04d}.png"
                )
            current["trace"].append(port.row(len(current["trace"])))
            if not battle[8] and (battle[30] & 255) != current["seat"]:
                current = None  # an enemy turn opened first
            elif not battle[8]:
                pending.pop(0)
                queued = None
                snes_row = dict(
                    member=current["seat"],
                    entry=current["action"]["tech"],
                    trace=current["action"]["trace"],
                    close=current["action"].get("close"),
                )
                port_row = dict(trace=current["trace"], close=len(current["trace"]) - 1)
                current["missed"], current["damage"] = (battle[30] >> 16) & 255, battle[9]
                diff = tech_diff.compare(snes_row, port_row)
                diff.update(
                    port_trace=current["trace"],
                    index=current["index"],
                    tech=current["action"]["tech"],
                    actor=current["seat"],
                    command=choice(current["action"])[1],
                    missed=current["missed"],
                    damage=current["damage"],
                    sounds=dict(
                        snes=sound_ids(current["action"]["trace"]), port=sound_ids(current["trace"])
                    ),
                )
                results.append(diff)
                print(summary(diff), flush=True)
                current = None
        gba.step(0)
    battle = port.battle()
    print(
        "stopped:",
        dict(
            frames=frames,
            pending=len(pending),
            battle=battle[1],
            unsupported=battle[14],
            last=hex(battle[30]),
            status=gba.oracle.status(),
        ),
        flush=True,
    )
    movie_diff.gba_state(gba.oracle, out_dir / "end-gba.state")
    gba.oracle.screenshot(out_dir / "end-gba.png")
    gba.oracle.close()
    out_path.write_text(json.dumps(results, indent=1, default=str))
    return results


def rediff(sweep_path, out_path):
    sweep = json.loads(Path(sweep_path).read_text())
    results = []
    for old in json.loads(out_path.read_text()):
        if old.get("refused"):
            results.append(old)
            continue
        action = sweep["actions"][old["index"]]
        diff = tech_diff.compare(
            dict(
                member=old["actor"],
                entry=action["tech"],
                trace=action["trace"],
                close=action.get("close"),
            ),
            dict(trace=old["port_trace"], close=len(old["port_trace"]) - 1),
        )
        diff.update(
            port_trace=old["port_trace"],
            index=old["index"],
            tech=action["tech"],
            actor=old["actor"],
            command=old.get("command"),
            sounds=dict(snes=sound_ids(action["trace"]), port=sound_ids(old["port_trace"])),
        )
        results.append(diff)
        print(summary(diff))
    out_path.write_text(json.dumps(results, indent=1, default=str))
    return results


def summary(d):
    paths = ", ".join(f"t{t}@{p['step']}" for t, p in d["path"].items()) or "same"
    sounds = (
        "same"
        if d["sounds"]["snes"] == d["sounds"]["port"]
        else f"snes {[f'{c:02X}:{i:02X}' for c, i in d['sounds']['snes']]} port {[f'{c:02X}:{i:02X}' for c, i in d['sounds']['port']]}"
    )
    return (
        f"action {d['index']:3d} actor {d['actor']} tech {d['tech']:3d} close {d['close'].get('snes_aligned')}/{d['close']['port']} "
        f"lag {d['lag']} miss {d.get('missed')} dmg {d.get('damage')} | path {paths} | motion {list(d['motion']) or 'same'} | sounds {sounds}"
    )


def main():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("--sweep", type=Path, default=ROOT / "build/re/snes-tech-sweep.json")
    parser.add_argument("--out", type=Path, default=ROOT / "build/re/tech-sweep-diff.json")
    parser.add_argument(
        "--rediff", action="store_true", help="recompare the saved port traces only"
    )
    parser.add_argument(
        "--shots",
        type=Path,
        help="save the port's screen at snes_tech_lab.CAPTURE_FRAMES of each action here",
    )
    args = parser.parse_args()
    if args.rediff:
        results = rediff(args.sweep, args.out)
    else:
        if args.shots:
            args.shots.mkdir(parents=True, exist_ok=True)
        results = run(args.sweep, args.out, shots=args.shots)
    print(json.dumps(dict(actions=len(results), out=str(args.out))))


if __name__ == "__main__":
    main()
