"""Audit original Fair animation commands and record native actor timelines.

Default mode inventories the six original Leene Square programs, including
symbolically reachable command sites, and compares generated animation data
with the verified USA ROM. --case NAME executes an existing controller fixture
from a fresh shared checkpoint save, recording movement/action/PC transitions.
Source-table agreement, native execution and paired SNES traces are reported
separately; none implies that every story branch or animation is verified.
"""

from __future__ import annotations

import argparse
from collections import Counter, defaultdict, deque
from functools import lru_cache
import hashlib
import json
from pathlib import Path
import re
import struct

import toolpath  # noqa: F401
from cartridge import GAME_SYMBOLS
from roms import snes_rom
from extract_events import ROOT, read_rom, script, sprites
from leene_event_inventory import SCENES
from opening_content import NAMES

ANIMATION = {
    0xAA: "loop",
    0xAB: "once",
    0xAC: "held-assembly",
    0xAE: "automatic",
    0xB3: "loop-idle",
    0xB4: "loop-walk",
    0xB7: "repeat",
}
MOVEMENT = {
    0x7A,
    0x87,
    0x89,
    0x8A,
    0x8B,
    0x8C,
    0x8D,
    0x92,
    0x94,
    0x95,
    0x96,
    0x97,
    0x98,
    0x9C,
    0x9D,
    0xA0,
    0xA1,
    0xB5,
    0xB6,
    0xD9,
    0xDA,
}
FACING = {0x0F, 0x17, 0x1B, 0x1D, 0x1E, 0x1F, 0x25, 0x26, 0xA6, 0xA7, 0xA8, 0xA9}
WAIT = {0xAD, 0xB9, 0xBA, 0xBC, 0xBD, 0xF2, 0xF3}
PRESENTATION = {
    0x29,
    0x2A,
    0x2B,
    0x2C,
    0x2E,
    0x2F,
    0x32,
    0x88,
    0xE4,
    0xE5,
    0xE6,
    0xE7,
    0xE8,
    0xEA,
    0xEB,
    0xEC,
    0xED,
    0xEE,
    0xF0,
    0xF1,
    0xFF,
}
WATCH = set(ANIMATION) | MOVEMENT | FACING | WAIT | PRESENTATION
HOST_QUEUED = {
    0x29,
    0x2A,
    0x2B,
    0x2C,
    0x2E,
    0x2F,
    0x32,
    0xE4,
    0xE5,
    0xE6,
    0xE7,
    0xE8,
    0xEA,
    0xEB,
    0xEC,
    0xED,
    0xEE,
    0xFF,
}
HOST_HANDLED = {0xE4, 0xE5, 0xE6, 0xE7, 0xE8, 0xEA, 0xEB, 0xEC, 0xED, 0xEE, 0xFF}
PC_LOADS = {0x57: 0, 0x5C: 1, 0x62: 2, 0x6A: 3, 0x68: 4, 0x6C: 5, 0x6D: 6}
ACTOR_BYTES, THREAD_BYTES = 48, 34


def instructions(body):
    result, pc = {}, 0
    while pc < len(body):
        size = script.op_len(body, pc)
        if size < 1 or pc + size > len(body):
            raise ValueError(f"Instruction at {pc:04X} crosses its source program")
        result[pc] = bytes(body[pc : pc + size])
        pc += size
    return result


def successors(pc, data):
    """Conservative source control flow, with both conditional outcomes."""
    op, following = data[0], pc + len(data)
    if op in (0x00, 0xB0, 0xB2, 0xDF, 0xE0, 0xE1, 0xE2):
        return ()
    if op == 0xFF and 0x80 <= data[1] <= 0x8F:
        return ()
    if op == 0x10:
        return (pc + data[1] + 1,)
    if op == 0x11:
        return (pc - data[1] + 1,)
    branch = None
    if op in (0x12, 0x14, 0x15, 0x16):
        branch = pc + data[4] + 4
    elif op == 0x13:
        branch = pc + data[5] + 5
    elif op in (0x18, 0x1A, 0x27, 0xC9, 0xCF, 0xD2):
        branch = pc + data[2] + 2
    elif 0x34 <= op <= 0x39 or 0x3F <= op <= 0x44:
        branch = pc + data[1] + 1
    elif op == 0xCC:
        branch = pc + data[3] + 3
    return (following,) if branch is None else (following, branch)


def reachable_sites(ops, entries):
    reached, rejected, work = set(), set(), deque(entries)
    while work:
        pc = work.popleft()
        if pc in reached:
            continue
        if pc not in ops:
            rejected.add(pc)
            continue
        reached.add(pc)
        work.extend(successors(pc, ops[pc]))
    return reached, sorted(rejected)


def load_programs(rom):
    programs = {}
    for scene in SCENES:
        header = rom[0x360000 + scene * 14 : 0x360000 + (scene + 1) * 14]
        index = int.from_bytes(header[8:10], "little")
        objects, body = script.load_script(rom, index)
        ops = instructions(body)
        entries = defaultdict(list)
        for actor, functions in enumerate(objects):
            for function, entry in enumerate(functions):
                entries[entry].append([actor, function])
        reachable, rejected = reachable_sites(ops, entries)
        programs[scene] = dict(
            scene=scene,
            script=index,
            objects=objects,
            body=body,
            ops=ops,
            entries=dict(entries),
            reachable=reachable,
            rejected_targets=rejected,
        )
    return programs


def source_inventory(rom, programs):
    result = []
    supported = {
        int(value, 16)
        for value in re.findall(
            r"case 0x([0-9A-Fa-f]{2}):", (ROOT / "src/event/event_opcodes.inc").read_text()
        )
    }
    for scene, program in programs.items():
        entries = sorted(program["entries"])
        rows, counts = [], Counter()
        for pc, data in program["ops"].items():
            op = data[0]
            if op not in WATCH:
                continue
            owner = max((entry for entry in entries if entry <= pc), default=None)
            groups = [
                name
                for name, members in (
                    ("animation", ANIMATION),
                    ("movement", MOVEMENT),
                    ("facing", FACING),
                    ("wait", WAIT),
                    ("presentation", PRESENTATION),
                )
                if op in members
            ]
            counts.update(groups)
            row = dict(
                pc=pc,
                opcode=f"{op:02X}",
                hex=data.hex(" ").upper(),
                groups=groups,
                symbolic_reachable=pc in program["reachable"],
                nearest_entry=owner,
                entry_uses=program["entries"].get(owner, []),
                vm_dispatch_present=op in supported,
            )
            if op in ANIMATION:
                row["animation_kind"] = ANIMATION[op]
                if op in (0xAA, 0xAB, 0xAC, 0xB7):
                    row["operand"] = data[1]
                if op == 0xB7:
                    row["repeat_operand"] = data[2]
            if op in HOST_QUEUED:
                row["host_effect"] = (
                    "handled-family" if op in HOST_HANDLED else "queued-with-no-current-consumer"
                )
            rows.append(row)
        result.append(
            dict(
                scene=scene,
                name=NAMES[scene],
                script=program["script"],
                source_sha256=hashlib.sha256(program["body"]).hexdigest(),
                actor_count=len(program["objects"]),
                instruction_count=len(program["ops"]),
                symbolic_reachable_instructions=len(program["reachable"]),
                rejected_control_targets=program["rejected_targets"],
                group_counts=dict(counts),
                sites=rows,
            )
        )
    return result


class AnimationTables:
    def __init__(self, rom):
        from test_gba_video import NativeVideo

        NativeVideo.setUpClass()
        self.native = NativeVideo
        self.rom = rom
        self.sprites = {row[0]: row for row in NativeVideo.data("ct_opening_sprites")}
        self.checked, self.failures = {}, []

    @lru_cache(maxsize=None)
    def compare(self, sprite, action):
        if sprite not in self.sprites or not 0 <= action < 128:
            return dict(
                sprite=sprite, action=action, equal=False, reason="native action/sprite absent"
            )
        record = self.sprites[sprite]
        animations = self.native.data(record[7])
        count, frames_ref, ticks_ref = animations[action]
        native_ticks = self.native.data(ticks_ref) if ticks_ref else []
        native_frames = self.native.data(frames_ref) if frames_ref else []
        assembly_map = self.native.data(record[8])
        original = sprites.build_anim(self.rom, sprite, action)
        original_ticks = [duration for _, duration in original]
        original_frames = [assembly_map[assembly] for frames, _ in original for assembly in frames]
        row = dict(
            sprite=sprite,
            action=action,
            source_durations=original_ticks,
            source_total_ticks=sum(original_ticks),
            native_durations=native_ticks,
            native_count=count,
            equal=(
                count == len(original)
                and native_ticks == original_ticks
                and native_frames == original_frames
            ),
        )
        self.checked[sprite, action] = row
        if not row["equal"]:
            self.failures.append(row)
        return row

    def static_candidates(self, programs):
        candidates = set()
        for program in programs.values():
            # A shared function can be entered on several objects. Sprite
            # loaders in that object's declared init region are candidates,
            # not proof that a particular story branch uses each pairing.
            starts = sorted(program["entries"]) + [len(program["body"])]
            for pc, data in program["ops"].items():
                if data[0] not in ANIMATION or data[0] in (0xAC, 0xAE):
                    continue
                action = 0 if data[0] == 0xB3 else 1 if data[0] == 0xB4 else data[1]
                owner = max(entry for entry in starts if entry <= pc)
                for actor, _ in program["entries"].get(owner, []):
                    init = program["objects"][actor][0]
                    end = next(entry for entry in starts if entry > init)
                    for at, load in program["ops"].items():
                        if not init <= at < end:
                            continue
                        sprite = (
                            PC_LOADS[load[0]]
                            if load[0] in PC_LOADS
                            else load[1]
                            if load[0] in (0x80, 0x81)
                            else load[1] + 7
                            if load[0] == 0x82
                            else load[1] + 256
                            if load[0] == 0x83
                            else None
                        )
                        if sprite is not None:
                            candidates.add((sprite, action))
        for sprite, action in sorted(candidates):
            self.compare(sprite, action)
        return len(candidates)


class Timeline:
    def __init__(self, programs, tables):
        self.programs, self.tables = programs, tables
        self.previous, self.runs, self.windows = {}, [], {}
        self.sampled_sites, self.actor_actions = set(), set()
        self.automatic_motion_issues, self.samples = [], 0

    def observe(self, oracle):
        state = oracle.state()
        if state[25] not in self.programs or state[5] in (2, 5, 10):
            return
        view = oracle.opening(state)
        vm, count = view[31], view[17]
        actors = oracle.read(vm + 0x4400, count * ACTOR_BYTES)
        threads = oracle.read(vm + 0x5000, count * THREAD_BYTES)
        program = self.programs[state[25]]
        self.samples += 1
        for actor in range(count):
            raw = actors[actor * ACTOR_BYTES : (actor + 1) * ACTOR_BYTES]
            thread = threads[actor * THREAD_BYTES : (actor + 1) * THREAD_BYTES]
            if not raw[26] or raw[27] or not raw[28]:
                continue
            sprite, pc = struct.unpack_from("<H", raw, 22)[0], struct.unpack_from("<H", thread)[0]
            action, mode, moving, facing = raw[29], raw[30], raw[33], raw[24]
            foot = list(struct.unpack_from("<hh", raw))
            fixed = list(struct.unpack_from("<ii", raw, 8))
            tick = struct.unpack_from("<H", raw, 36)[0]
            source_op = program["ops"].get(pc, b"\xff")[0]
            self.sampled_sites.add((state[25], pc))
            self.actor_actions.add((sprite, action, mode))
            if mode != 3:
                self.tables.compare(sprite, action)
            key = (state[25], actor)
            current = dict(
                scene=state[25],
                actor=actor,
                sprite=sprite,
                pc=pc,
                opcode=f"{source_op:02X}",
                action=action,
                mode=mode,
                moving=moving,
                facing=facing,
                foot=foot,
                fixed=fixed,
                tick=tick,
                snapshot=state[11],
                video_frame=oracle.frame,
            )
            prior = self.previous.get(key)
            signature = (pc, action, mode, moving, facing)
            if prior is None or signature != prior["signature"]:
                self.runs.append(current)
            if prior and prior["fixed"] != fixed and moving == 2:
                window_key = (state[25], actor, pc, action, mode)
                window = self.windows.setdefault(
                    window_key,
                    dict(
                        scene=state[25],
                        actor=actor,
                        sprite=sprite,
                        pc=pc,
                        opcode=f"{source_op:02X}",
                        action=action,
                        mode=mode,
                        samples=0,
                        first_tick=tick,
                        last_tick=tick,
                        start_fixed=prior["fixed"],
                        end_fixed=fixed,
                    ),
                )
                window["samples"] += 1
                window["last_tick"], window["end_fixed"] = tick, fixed
                if (
                    mode == 0
                    and source_op in (0x92, 0x94, 0x95, 0x96, 0x97, 0x98)
                    and action not in (1, 6)
                ):
                    self.automatic_motion_issues.append(current)
            self.previous[key] = dict(current, signature=signature)

    def result(self):
        return dict(
            sampled_updates=self.samples,
            sampled_instruction_sites=[
                dict(scene=scene, pc=pc) for scene, pc in sorted(self.sampled_sites)
            ],
            actor_action_modes=[list(value) for value in sorted(self.actor_actions)],
            transitions=self.runs,
            movement_windows=list(self.windows.values()),
            automatic_motion_issues=self.automatic_motion_issues,
            limitation="End-of-update PCs can miss nonblocking instructions; inferred pose phases are not observed SNES timing or actual OBJ pixels",
        )


def run_native(labels, rom, programs, tables):
    from checkpoints import prepare_named_save
    from emulator_test import emulator_lock, symbol
    from gba_oracle import GbaOracle
    from leene_route_test import CASES, FairProbe, exercise, fixture_save

    selected = [case for case in CASES if case.name in labels]
    if set(labels) != {case.name for case in selected}:
        raise ValueError("Unknown Fair case; select from " + ", ".join(case.name for case in CASES))
    results = []
    with emulator_lock(wait_seconds=60):
        boot = symbol(GAME_SYMBOLS, "g_boot_debug")
        seed, seed_provenance = prepare_named_save("bedroom")
        for case in selected:
            timeline = Timeline(programs, tables)

            class AuditProbe(FairProbe):
                def step(self, keys=0, updates=1):
                    for _ in range(updates):
                        super().step(keys, 1)
                        timeline.observe(self.o)

                def confirm_page(self, limit=400):
                    self.until(lambda: not self.clean()[28] & 512, limit)
                    self.pulse(1)

                def capture(self, label):
                    if self.dialogue():
                        self.ready_page()
                    self.step(0, 2)
                    path = ROOT / "build/previews" / f"leene-animation-{case.name}-{label}.png"
                    self.o.screenshot(path)
                    self.observations.append(dict(label=label, path=str(path), **self.describe()))

            battery, provenance = fixture_save(seed, case)
            with GbaOracle() as oracle:
                oracle.load_battery_save(battery)
                probe = AuditProbe(oracle, boot, case)
                probe.start_menu()
                probe.pulse(1)
                probe.until(lambda: probe.clean()[25] == case.scene)
                result = dict(
                    case=case.name,
                    fixture=provenance,
                    baseline=seed_provenance,
                    rom_sha256=oracle.system["rom_sha256"],
                )
                try:
                    exercise(probe)
                    result.update(passed=True, checks=probe.checks, observations=probe.observations)
                except Exception as error:
                    result.update(
                        passed=False,
                        error=str(error),
                        checks=probe.checks,
                        observations=probe.observations,
                    )
                result["timeline"] = timeline.result()
                results.append(result)
                print(
                    json.dumps(
                        dict(
                            case=case.name,
                            passed=result["passed"],
                            samples=timeline.samples,
                            transitions=len(timeline.runs),
                        )
                    ),
                    flush=True,
                )
    return results


def audit(rom_path, labels=()):
    rom = read_rom(rom_path)
    programs = load_programs(rom)
    tables = AnimationTables(rom)
    static_pairs = tables.static_candidates(programs)
    inventory = source_inventory(rom, programs)
    native = run_native(labels, rom, programs, tables) if labels else []
    unhandled = [
        dict(scene=scene["scene"], **site)
        for scene in inventory
        for site in scene["sites"]
        if site.get("host_effect") == "queued-with-no-current-consumer"
    ]
    return dict(
        source_rom_sha256=hashlib.sha256(rom).hexdigest(),
        native_source_sha256={
            str(path): hashlib.sha256((ROOT / path).read_bytes()).hexdigest()
            for path in ("src/event/event_opcodes.inc", "src/world/world.c", "src/render/render.c")
        },
        reachability="All declared object/function entries, both conditional outcomes, original branch boundaries; does not prove a default-story route reaches every site",
        scenes=inventory,
        unhandled_host_requests=unhandled,
        static_animation_candidates=static_pairs,
        animation_tables=list(tables.checked.values()),
        animation_table_failures=tables.failures,
        native_cases=native,
        coverage_limits=[
            "Static source commands and matching asset tables do not establish animation timing",
            "Native timelines sample completed updates; straight-through instructions can be missed",
            "No paired SNES runtime timeline is implied; matching original event/animation bytes alone is insufficient",
            "21 existing fixture recipes omit candy/Telepod/Gato; their dedicated tests remain separate",
        ],
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=snes_rom())
    parser.add_argument("--case", action="append", default=[], dest="cases")
    parser.add_argument(
        "--all-cases", action="store_true", help="Run every existing Fair controller fixture"
    )
    parser.add_argument("--out", type=Path, default=ROOT / "build/re/leene-animation-audit.json")
    args = parser.parse_args()
    if args.all_cases:
        from leene_route_test import CASES

        args.cases = [case.name for case in CASES]
    result = audit(args.rom, args.cases)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(result, indent=2) + "\n")
    print(
        json.dumps(
            dict(
                scenes=len(result["scenes"]),
                source_sites=sum(len(scene["sites"]) for scene in result["scenes"]),
                animation_pairs=len(result["animation_tables"]),
                table_failures=len(result["animation_table_failures"]),
                unhandled_host_requests=len(result["unhandled_host_requests"]),
                native_cases=len(result["native_cases"]),
                report=str(args.out),
            )
        )
    )
    if result["animation_table_failures"] or any(
        not case["passed"] or case["timeline"]["automatic_motion_issues"]
        for case in result["native_cases"]
    ):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
