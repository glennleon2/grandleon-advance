"""Controller-only Cathedral rescue replay from an explicit native entry fixture.

Only the checksummed FRAM image mounted before boot prepares story/party state.
All subsequent navigation, combat, names and story writes belong to the ARM
runtime. FieldNavigator is shared with broader controller-route verifications.
"""

from __future__ import annotations

import argparse
import hashlib
import heapq
import json
import struct
from pathlib import Path

import toolpath  # noqa: F401
from cartridge import GAME_SYMBOLS
from emulator_test import ROOT, emulator_lock, symbol
from early_scene_test import edit_save_body, SceneProbe, records, stand_on_save_point
from checkpoints import prepare_named_save, load_catalog
from gba_oracle import GbaOracle
from battle_route_test import BattleProbe
from stack_probe import stack_usage
from native_layout import field_layout

A, B, START, RIGHT, LEFT, UP, DOWN, R, L = 1, 2, 8, 16, 32, 64, 128, 256, 512


class FieldNavigator:
    """Read live native collision/actors; steer with ordinary D-pad buttons.

    A* supplies a conservative four-pixel terrain path. Native collision owns
    the actual movement; blocked/dynamic edges are re-planned from observation.
    No coordinates or native memory are written by this helper.
    """

    SHIFT = (
        0x82,
        2,
        2,
        0x82,
        0x81,
        1,
        1,
        0x81,
        0x83,
        3,
        3,
        0x83,
        0x81,
        1,
        1,
        0x81,
        0x83,
        3,
        3,
        0x83,
        0x82,
        2,
    )
    ADD = (
        0x3D,
        3,
        3,
        0x3D,
        0x7D,
        3,
        0xC3,
        0x3D,
        0x3E,
        0x23,
        3,
        0x1D,
        0x3D,
        0xC3,
        3,
        0x7D,
        0x1E,
        3,
        0x23,
        0x3D,
        0x3D,
        3,
    )
    EOR = (0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0)
    DIRECTIONS = ((1, 0, RIGHT), (-1, 0, LEFT), (0, -1, UP), (0, 1, DOWN))

    def __init__(self, oracle, probe=None, symbols=None, interrupt=None):
        self.o = oracle
        self.symbols = symbols or GAME_SYMBOLS
        self.probe = probe or SceneProbe(oracle, symbol(self.symbols, "g_boot_debug"))
        self.world = symbol(self.symbols, "g_world")
        # Field services and combat both grow WorldState. Read the matching
        # ELF's actual DWARF offsets; linker padding is not a field boundary.
        # The helper validates every cartridge load byte and important symbol
        # addresses before letting those offsets inspect read-only live RAM.
        self.layout = field_layout(self.symbols.with_suffix(".elf"), self.symbols, oracle.rom_path)
        if self.layout["rom_sha256"] != oracle.system["rom_sha256"]:
            raise AssertionError("Native ELF layout does not match the running cartridge identity")
        fields = self.layout["world"]["fields"]
        self.WORLD_SCENE, self.WORLD_PROPERTIES = fields["scene"], fields["properties"]
        self.SCENE_PROPERTIES = self.layout["scene"]["fields"]["properties"]
        self.ACTORS, self.ACTOR_SIZE = (
            self.layout["actors"]["vm_offset"],
            self.layout["actors"]["size"],
        )
        self.collision_field = self.world + fields["collision_tiles"]
        self.interrupt = interrupt
        self.trace = []
        self._scene = None

    @classmethod
    def shape_solid(cls, shape, x, y):
        if not shape or shape >= 30:
            return False
        if shape == 1:
            return True
        if shape >= 24:
            return (
                not x & 128,
                not y & 128,
                not x & 128 and bool(y & 128),
                bool(x & 128) and bool(y & 128),
                bool(x & 128) and not y & 128,
                not x & 128 and not y & 128,
            )[shape - 24]
        index = shape - 2
        value = x >> (cls.SHIFT[index] & 127)
        if cls.SHIFT[index] & 128:
            value ^= 255
        return bool((((value + cls.ADD[index] - (y >> 2)) & 255) ^ cls.EOR[index]) & 128)

    def refresh(self):
        state = self.probe.clean()
        view = self.o.opening(state)
        scene = int.from_bytes(self.o.read(self.world + self.WORLD_SCENE, 4), "little")
        header = struct.unpack("<8H", self.o.read(scene, 16))
        if header[0] != state[25]:
            raise AssertionError(
                "Native replay layout does not match the current ELF: scene pointer"
            )
        collision = int.from_bytes(self.o.read(self.collision_field, 4), "little")
        original = int.from_bytes(self.o.read(scene + self.SCENE_PROPERTIES, 4), "little")
        if collision not in (original, self.world + self.WORLD_PROPERTIES):
            raise AssertionError(
                f"Native replay layout does not match collision pointer: {collision:08X}"
            )
        self.width, self.height = header[5:7]
        self.bounds = (header[1], header[2], header[1] + header[3], header[2] + header[4])
        self.properties = self.o.read(collision, self.width * self.height * 4)
        self._scene = state[25]
        self.plane = view[9]
        vm = view[31]
        slots = {byte // 2 for byte in self.o.read(vm + 0x197, 6)[::2] if byte < 128}
        raw = self.o.read(vm + self.ACTORS, view[17] * self.ACTOR_SIZE)
        self.obstacles = []
        for i in range(view[17]):
            actor = raw[i * self.ACTOR_SIZE : (i + 1) * self.ACTOR_SIZE]
            if (
                i not in slots
                and actor[25]
                and actor[26]
                and not actor[27]
                and actor[28]
                and actor[39]
            ):
                self.obstacles.append(struct.unpack_from("<hh", actor))
        return state

    def point(self, x, y, plane):
        fx, fy = x * 16, y * 16 - 1
        if fx < 0 or fy < 0 or fx >= self.width * 256 or fy >= self.height * 256:
            return True, plane
        at = ((fy >> 8) * self.width + (fx >> 8)) * 4
        shape, z, flags, mover = self.properties[at : at + 4]
        if self.shape_solid(shape, fx & 255, fy & 255):
            z, ignore = ((flags >> 1) & 1) | (mover & 2), (flags >> 2) & 1
        else:
            z, ignore = z & 3, flags & 1
        blocked = plane == 3 if ignore else z == 0 or (z != 3 and z != plane and plane != 3)
        return blocked, plane if ignore else z

    def edge(self, node, dx, dy, actors=True, pixels=4):
        x, y, plane = node
        for _ in range(pixels):
            x += dx
            y += dy
            if not self.bounds[0] <= x < self.bounds[2] or not self.bounds[1] <= y < self.bounds[3]:
                return None
            if dx:
                points = ((x + dx * 7, y - 7), (x + dx * 7, y))
            else:
                points = ((x - 7, y - (7 if dy < 0 else 0)), (x + 7, y - (7 if dy < 0 else 0)))
            if any(self.point(px, py, plane)[0] for px, py in points):
                return None
            blocked, new_plane = self.point(x, y, plane)
            if blocked:
                return None
            plane = new_plane
            if actors:
                px, py = x + dx * 7, y - (7 if dy < 0 else 4 if dx else 0)
                if any(abs(ax - px) < 14 and abs(ay - py) < 14 for ax, ay in self.obstacles):
                    return None
        return x, y, plane

    def path(self, goal, tolerance=4, actors=True, excluded=None, step=4):
        state = self.refresh()
        start = (state[6], state[7], self.plane)
        goal = tuple(goal)
        excluded = excluded or set()

        def estimate(n):
            return max(0, abs(n[0] - goal[0]) + abs(n[1] - goal[1]) - tolerance * 2)

        queue = [(estimate(start), 0, start)]
        costs, previous = {start: 0}, {}
        found = None
        while queue:
            _, cost, node = heapq.heappop(queue)
            if cost != costs[node]:
                continue
            if abs(node[0] - goal[0]) <= tolerance and abs(node[1] - goal[1]) <= tolerance:
                found = node
                break
            if len(costs) > 300000:
                break
            for dx, dy, key in self.DIRECTIONS:
                other = self.edge(node, dx, dy, actors, pixels=step)
                if other is None or (node[:2], other[:2]) in excluded:
                    continue
                score = cost + step
                if score < costs.get(other, 10**12):
                    costs[other] = score
                    previous[other] = (node, key)
                    heapq.heappush(queue, (score + estimate(other), score, other))
        if found is None:
            # A script can leave an odd-pixel foot. A four-pixel lattice then
            # misses the two-pixel-wide set of valid staircase body centres.
            # Resolve that bounded terrain question at native pixel precision.
            if step == 4:
                return self.path(goal, tolerance, actors, excluded, step=1)
            raise AssertionError(
                f"No conservative native terrain path in scene{self._scene}: {start}->{goal}; visited{len(costs)}"
            )
        path = []
        while found != start:
            parent, key = previous[found]
            path.append((key, found))
            found = parent
        return list(reversed(path))

    def goto(self, x, y, tolerance=4, updates=6000, actors=True, stop_scene=None):
        excluded = set()
        remaining = updates
        stalls = 0
        initial_scene = self.o.state()[25]
        while remaining > 0:
            state = self.probe.clean()
            if state[25] != initial_scene:
                if stop_scene is None or state[25] == stop_scene:
                    return state
                raise AssertionError(f"Unexpected scene transition{initial_scene}->{state[25]}")
            if abs(state[6] - x) <= tolerance and abs(state[7] - y) <= tolerance:
                return state
            if self.interrupt and self.interrupt():
                remaining -= 1
                continue
            if state[28] & 257:
                raise AssertionError(
                    f"Navigation interrupted by original event: {self.o.status()}; {self.probe.dialogue()!r}"
                )
            path = self.path((x, y), tolerance, actors, excluded)
            if not path:
                return state
            key = path[0][0]
            length = 0
            previous = state[6:8]
            for direction, node in path:
                if direction != key or length >= 16:
                    break
                length += abs(node[0] - previous[0]) + abs(node[1] - previous[1])
                previous = node[:2]
            before = state[6:8]
            self.o.tick(key, min(length, 8))
            remaining -= min(length, 8)
            after = self.probe.clean()
            self.trace.append(
                dict(
                    scene=state[25],
                    start=list(before),
                    keys=key,
                    updates=min(length, 8),
                    end=list(after[6:8]),
                )
            )
            if before == after[6:8]:
                stalls += 1
                if stalls >= 3:
                    excluded.add((before, path[0][1][:2]))
                    stalls = 0
            else:
                stalls = 0
        raise AssertionError(f"Native navigation timed out: {self.o.status()} ->{(x, y)}")


def rescue_fixture():
    battery, provenance = prepare_named_save("cathedral")
    raw = bytearray(battery)
    with edit_save_body(raw) as body:
        # Explicit scene-entry fixture: Lucca has returned from the castle.
        body[608 + 0x981] = 2
        body[608 + 0x982] = 0x80
    provenance["party"] = [0, 2]
    provenance["fixture_battery_sha256"] = hashlib.sha256(raw).hexdigest()
    provenance["scope"] = (
        "Prepared sanctuary story18 entry with Crono and Lucca; all subsequent changes earned with controller input"
    )
    return bytes(raw), provenance


class QuestRunner:
    def __init__(self, oracle, capture_prefix="cathedral", *, symbols=None):
        self.o = oracle
        self.capture_prefix = capture_prefix
        self.symbols = symbols or GAME_SYMBOLS
        self.probe = SceneProbe(oracle, symbol(self.symbols, "g_boot_debug"))
        self.battle_address = symbol(self.symbols, "g_battle_debug")
        self.battles = []
        self.checkpoints = []
        self.dialogues = []
        self.heals = []
        self.combos = []
        self.combo_wait = 0
        self.after_battle = False
        self.earned_stages = {}
        self.nav = FieldNavigator(
            oracle, self.probe, symbols=self.symbols, interrupt=self.interrupt
        )

    def capture(self, label):
        self.o.tick(0, 2)
        path = ROOT / "build/previews" / f"{self.capture_prefix}-{label}.png"
        self.o.screenshot(path)
        view = self.o.opening()
        vm = view[31]
        actors = []
        for i in range(view[17]):
            actor = self.o.read(vm + self.nav.ACTORS + i * self.nav.ACTOR_SIZE, self.nav.ACTOR_SIZE)
            if actor[25] and actor[26] and not actor[27] and actor[28]:
                actors.append(
                    dict(
                        actor=i,
                        sprite=int.from_bytes(actor[22:24], "little"),
                        position=list(struct.unpack_from("<hh", actor)),
                    )
                )
        self.checkpoints.append(dict(label=label, path=str(path), actors=actors, **self.o.status()))
        print("checkpoint", label, self.o.status(), flush=True)

    def battle(self):
        return struct.unpack("<32I", self.o.read(self.battle_address, 128))

    def roster(self):
        vm = self.o.opening()[31]
        return list(self.o.read(vm + 0x2980, 3))

    def sheet(self, pc):
        return self.o.read(self.o.opening()[31] + 0x2600 + pc * 80, 80)

    @staticmethod
    def hp(sheet):
        return int.from_bytes(sheet[3:5], "little")

    @staticmethod
    def max_hp(sheet):
        return int.from_bytes(sheet[5:7], "little")

    def heal_battle(self, p):
        b = p.battle
        if b[1] != 2 or b[6] != 0 or b[5] >= 3 or b[8]:
            return False
        roster = self.roster()
        living = [i for i, pc in enumerate(roster) if pc < 7 and b[16 + i] & 65535]
        if not living:
            return False
        victim = min(
            living, key=lambda i: (b[16 + i] & 65535) / max(1, self.max_hp(self.sheet(roster[i])))
        )
        hp = b[16 + victim] & 65535
        if hp >= self.max_hp(self.sheet(roster[victim])) * 0.55:
            return False
        vm = self.o.opening()[31]
        bag = self.o.read(vm + 0x2400, 512)
        tonic = any(item == 189 and qty for item, qty in zip(bag[:256], bag[256:]))
        healer = roster[b[5]]
        slurp = healer == 4 and int.from_bytes(self.sheet(4)[7:9], "little") > 0
        if not tonic and not slurp:
            return False
        p.edge(B)
        p.edge(A)
        p.edge(RIGHT if slurp else DOWN)
        p.edge(A)
        expected = 3 if slurp else 2
        if p.battle[6] != expected:
            raise AssertionError("Ordinary restorative command did not open its list")
        p.edge(A)
        if p.battle[6] != 1:
            raise AssertionError("Ordinary restorative selection did not open allied targets")
        for _ in range(4):
            if p.battle[7] == victim:
                break
            p.edge(RIGHT)
        else:
            raise AssertionError(
                "Ordinary restorative targeting could not select the wounded member"
            )
        p.edge(A)
        self.heals.append(
            dict(
                kind="battle Slurp" if slurp else "battle Potion",
                caster=healer,
                target=roster[victim],
                before_hp=hp,
                frame=self.o.frame,
            )
        )
        return True

    def combo_battle(self, p):
        b = p.battle
        if self.combos or b[1] != 2 or b[6] != 0 or b[5] >= 3 or b[8]:
            return False
        roster = self.roster()
        selected = roster[b[5]]
        vm = self.o.opening()[31]
        learned = self.o.read(vm + 0x283E, 15)
        bank = self.o.read(symbol(self.symbols, "ct_battle_bank_cc"), 65536)
        chosen = None
        for tech in range(0x39, 0x66):
            if not learned[(tech - 0x39) // 3] & (0x80 >> ((tech - 0x39) % 3)):
                continue
            action = bank[0x1BEB + tech * 11 : 0x1BEB + (tech + 1) * 11]
            group = action[0] & 127
            members = []
            for pc in bank[0x249F + group * 3 : 0x24A2 + group * 3]:
                if pc == 255:
                    break
                members.append(pc)
            if selected not in members or not all(pc in roster for pc in members):
                continue
            costs = [bank[0x253B + (action[5 + i] & 127)] for i in range(len(members))]
            if any(
                int.from_bytes(self.sheet(pc)[7:9], "little") < cost
                for pc, cost in zip(members, costs)
            ):
                continue
            chosen = (tech, members, costs)
            break
        if chosen is None:
            return False
        tech, members, costs = chosen
        if not all((b[16 + roster.index(pc)] >> 24) == 1 for pc in members):
            self.combo_wait += 1
            if self.combo_wait < 250:
                p.tick(0)
                return True
            return False
        before_hp = [value & 65535 for value in b[16:27]]
        before_mp = [int.from_bytes(self.sheet(pc)[7:9], "little") for pc in members]
        before_attacks = b[3]
        p.edge(B)
        p.edge(A)
        p.edge(RIGHT)
        p.edge(DOWN)
        p.edge(A)
        if p.battle[6] != 4:
            raise AssertionError("Earned combo did not open through the ordinary Combo command")
        p.edge(A)
        if p.battle[6] != 1:
            raise AssertionError("Ready earned combo did not open target selection")
        p.edge(A)
        phases = [p.battle[16 + roster.index(pc)] >> 24 for pc in members]
        if phases != [2] * len(members):
            raise AssertionError("Combo confirmation did not commit every participating ATB")
        for _ in range(1200):
            if p.battle[3] > before_attacks and not p.battle[8]:
                break
            p.tick(0)
        else:
            raise AssertionError("Ordinarily confirmed combo never executed")
        after_mp = [int.from_bytes(self.sheet(pc)[7:9], "little") for pc in members]
        if after_mp != [mp - cost for mp, cost in zip(before_mp, costs)]:
            raise AssertionError(
                "Executed combo did not consume each original participant MP cost once"
            )
        self.combos.append(
            dict(
                tech=tech,
                members=members,
                costs=costs,
                before_mp=before_mp,
                after_mp=after_mp,
                committed_atb=phases,
                before_hp=before_hp,
                after_hp=[v & 65535 for v in p.battle[16:27]],
                frame=self.o.frame,
            )
        )
        self.capture("earned-combo-executed")
        return True

    def heal_field(self):
        roster = self.roster()
        if 4 not in roster:
            return
        frog_seat = roster.index(4)
        for target, pc in enumerate(roster):
            if pc >= 7:
                continue
            sheet = self.sheet(pc)
            if not self.hp(sheet) or self.hp(sheet) >= self.max_hp(sheet) * 0.85:
                continue
            if not int.from_bytes(self.sheet(4)[7:9], "little"):
                return
            self.press(START)
            for _ in range(5):
                self.press(DOWN)
            self.press(A)
            for _ in range(frog_seat):
                self.press(R)
            self.press(A)
            for _ in range(target):
                self.press(DOWN)
            before = self.hp(sheet)
            for _ in range(8):
                self.press(A)
                sheet = self.sheet(pc)
                if self.hp(sheet) >= self.max_hp(sheet) * 0.9 or not int.from_bytes(
                    self.sheet(4)[7:9], "little"
                ):
                    break
            self.press(START)
            after = self.hp(self.sheet(pc))
            if after <= before:
                raise AssertionError("Ordinary field Tech/Slurp menu failed to restore HP")
            self.heals.append(
                dict(
                    kind="field Slurp",
                    target=pc,
                    before_hp=before,
                    after_hp=after,
                    frame=self.o.frame,
                )
            )

    def fight(self, limit=30000):
        def check(condition, message):
            if not condition:
                raise AssertionError(message)

        p = BattleProbe(self.o, check)
        started = self.o.status()
        altar_view = symbol(self.symbols, "g_battle_view") if started["scene"] == 198 else None
        altar_camera = []
        vm = self.o.opening()[31]
        seats = [raw // 2 if raw < 0x80 else None for raw in self.o.read(vm + 0x1A3, 8)]
        arena = [self.o.read(vm + at, 1)[0] // 2 for at in (0x1D0A, 0x1D0E)]
        if started["scene"] == 130 and arena == [42, 26]:
            check(
                seats[:3] == [25, 26, 27],
                f"Cathedral entrance ambush should stage actors 25, 26 and 27, found {seats}",
            )
        index = len(self.battles) + 1
        self.capture(f"battle-{index:02d}-start")
        for tick in range(limit):
            b = p.battle
            if altar_view is not None and b[1] in (1, 2, 3):
                x = struct.unpack("<h", self.o.read(altar_view, 2))[0]
                check(0 <= x <= 16, f"Yakra battle camera showed tiles outside the altar at X={x}")
                altar_camera.append(x)
            if b[1] == 0:
                self.battles.append(
                    dict(
                        start=started,
                        end=self.o.status(),
                        seats=seats,
                        arena=arena,
                        maxima=p.maxima,
                        altar_camera_range=[min(altar_camera), max(altar_camera)]
                        if altar_camera
                        else None,
                        samples=p.samples,
                        battle_samples=p.battle_samples,
                        max_render_profile=p.max_render,
                        max_boot=p.max_boot,
                        max_audio=p.max_audio,
                        cost_source=p.cost_source,
                        net_cost_samples=p.net_cost_samples,
                        peak_records=sorted(
                            p.records,
                            key=lambda r: r.get("net_plus_irq_cycles") or r["frame_cycles"],
                            reverse=True,
                        )[:8],
                        rewards=list(b[11:14]),
                    )
                )
                self.capture(f"battle-{index:02d}-won")
                self.after_battle = True
                return
            # Default Attack/menu/target selection, with a fresh edge every
            # six updates. Enemy turns and ATB advance on the native runtime.
            if not self.heal_battle(p) and not self.combo_battle(p):
                p.tick(A if tick % 6 == 0 else 0)
        raise AssertionError("Ordinary Attack controls did not finish the original encounter")

    def interrupt(self):
        state = self.probe.clean()
        b = self.battle()
        if b[0] == 0x4C544142 and b[1]:
            self.fight()
            return True
        if state[28] >> 24 == 1:
            self.o.tick(START)
            self.o.tick(0)
            return True
        if state[28] & 256:
            text = self.probe.dialogue()
            if not self.dialogues or self.dialogues[-1] != text:
                self.dialogues.append(text)
                print("dialogue", repr(text), flush=True)
            self.probe.confirm_page()
            return True
        if state[28] & 1:
            self.o.tick(0)
            return True
        if self.after_battle:
            self.after_battle = False
            self.heal_field()
            return True
        return False

    def settle(self, limit=6000):
        quiet = 0
        for _ in range(limit):
            if self.interrupt():
                quiet = 0
            else:
                self.o.tick(0)
                quiet += 1
                if quiet >= 24:
                    return self.o.state()
        raise AssertionError(f"Original event did not return control: {self.o.status()}")

    def press(self, key):
        self.o.tick(key)
        self.o.tick(0)

    def debug_load(self, ident):
        catalog = load_catalog()
        index = next(i for i, row in enumerate(catalog) if row["id"] == ident)
        self.probe.initialize()
        address = symbol(self.symbols, "g_developer_debug")

        def ui():
            return struct.unpack("<8I", self.o.read(address, 32))

        self.press(START | 4)
        if not ui()[1]:
            raise AssertionError("Ordinary Start+Select did not open developer checkpoints")
        for _ in range(len(catalog) + 1):
            current = ui()[2]
            if current == index:
                break
            self.press(DOWN if current < index else UP)
        else:
            raise AssertionError("D-pad did not select requested developer checkpoint")
        self.press(A)
        for _ in range(int(catalog[index].get("timeout", 1000)) + 100):
            state = self.probe.clean()
            developer = ui()
            if developer[4] == 3:
                raise AssertionError("Developer checkpoint reported failure")
            if not developer[1] and developer[4] == 2:
                if state[25] != catalog[index]["scene"]:
                    raise AssertionError("Developer checkpoint loaded the wrong original map")
                return
            self.o.tick(0)
        raise AssertionError("Developer checkpoint did not finish")

    def save(self, label):
        self.settle()
        generation = max((r["generation"] for r in records(self.o.battery_save())), default=0)
        stand_on_save_point(self.o)
        self.press(START)
        self.press(A)
        for _ in range(4):
            self.press(A)
            battery = self.o.battery_save()
            if max((r["generation"] for r in records(battery)), default=0) > generation:
                break
        else:
            raise AssertionError("Ordinary Save UI did not commit a new FRAM record")
        path = ROOT / "build/oracle" / ("cathedral-earned-" + label + ".sav")
        path.write_bytes(battery)
        self.press(B)
        self.press(B)
        return path

    def sanctuary(self):
        self.settle()
        self.capture("sanctuary-entry")
        self.nav.goto(56, 184, tolerance=4)
        self.press(UP)
        self.press(A)
        self.settle()
        self.nav.goto(136, 200, tolerance=4)
        self.press(UP)
        self.press(A)
        self.settle()
        self.capture("sanctuary-after-pendant")

    def organ(self):
        self.nav.goto(48, 152, tolerance=4)
        self.press(UP)
        self.press(A)
        self.settle()
        vm = self.o.opening()[31]
        if not self.o.read(vm + 0x4000 + 0xFF, 1)[0] & 16:
            raise AssertionError("Original organ event did not set its hidden-door flag")
        self.capture("organ-open")
        # Exit cells can be solid terrain: the native field checks its
        # original exit rectangle before collision. Guide to its approach,
        # then cross it with ordinary held Up rather than pathfinding inside.
        self.nav.goto(208, 144, tolerance=4)
        for _ in range(40):
            if self.o.state()[25] == 130:
                break
            self.o.tick(UP)
        self.settle()
        if self.o.state()[25] != 130:
            raise AssertionError("Source hidden-door exit did not enter Cathedral130")
        self.capture("dungeon-entrance")

    def exit_up(self, destination, x, y, limit=80, actors=True):
        self.nav.goto(x, y, tolerance=4, actors=actors)
        original = self.o.state()[25]
        for _ in range(limit):
            state = self.probe.clean()
            if state[25] != original:
                if state[25] != destination:
                    raise AssertionError(f"Expected source exit{destination}, reached{state[25]}")
                self.settle()
                return
            if not self.interrupt():
                self.o.tick(UP)
        raise AssertionError(
            f"Original Up exit{original}->{destination} did not trigger at{self.o.status()}"
        )

    def switch(self, actor, bit, label, player_x=None):
        vm = self.o.opening()[31]
        x, y = struct.unpack(
            "<hh", self.o.read(vm + self.nav.ACTORS + actor * self.nav.ACTOR_SIZE, 4)
        )
        # These source actors move after their init placements: both skull
        # volumes run92C020, and the organ runs92E020. Read the settled foot.
        self.nav.goto(x if player_x is None else player_x, y + 24, tolerance=2)
        self.press(UP)
        self.press(A)
        self.settle()
        vm = self.o.opening()[31]
        if not self.o.read(vm + 0x4000 + 0xFF, 1)[0] & bit:
            raise AssertionError(f"Original {label} event did not set globalFF bit{bit:02X}")
        self.capture(label)

    def talk_actor(self, index):
        vm = self.o.opening()[31]
        x, y = struct.unpack(
            "<hh", self.o.read(vm + self.nav.ACTORS + index * self.nav.ACTOR_SIZE, 4)
        )
        # Standing to the Queen's right avoids the altar's south exit.
        self.nav.goto(x + 24, y, tolerance=2)
        self.press(LEFT)
        self.press(A)
        self.settle()

    def dungeon(self):
        if self.o.state()[25] == 130:
            self.exit_up(131, 640, 96)
            self.capture("inner-hall-entry")
        if self.o.state()[25] == 131:
            vm = self.o.opening()[31]
            flags = self.o.read(vm + 0x4000 + 0xFF, 1)[0]
            if not flags & 8:
                self.switch(46, 8, "west-switch")
            flags = self.o.read(vm + 0x4000 + 0xFF, 1)[0]
            if not flags & 2:
                self.switch(24, 2, "east-switch")
            flags = self.o.read(vm + 0x4000 + 0xFF, 1)[0]
            if not flags & 4:
                # The original organ checks playerXtile17 after its startup
                # diagonal move. Stand below its live foot atX280, then A.
                self.switch(36, 4, "inner-organ", player_x=280)
                self.earned_stages["inner-organ"] = str(self.save("inner-organ"))
            self.exit_up(132, 352, 112)
            self.capture("rear-hall-entry")
        if self.o.state()[25] == 132:
            # The two remaining Mad Bats can fill the corridor. Walk into
            # their encounter trigger instead of treating them as walls.
            self.exit_up(198, 128, 640, actors=False)
            self.capture("altar-entry")
        if self.o.state()[25] == 198:
            # Original altar object8/function1 begins at0123: local07
            # (the player's tileY) must be<0E before its D8 battle request.
            self.nav.goto(128, 208, tolerance=4)
            self.settle()
            self.capture("altar-after-battle")
            if self.o.opening()[2] < 27:
                self.talk_actor(12)
            self.capture("queen-rescued")
        if self.o.state()[25] != 120 or self.o.opening()[2] < 27:
            raise AssertionError(
                f"Original rescue did not return to GuardiaCastle: {self.o.status()}"
            )
        self.settle()
        self.capture("castle-after-rescue")


def run(entry=None, sanctuary_only=False, checkpoint=None):
    report = dict(
        scope="Prepared native Cathedral entry; all later state earned with physical controller input",
        live_writes="none",
    )
    output = ROOT / "build/cathedral-dungeon-route-report.json"
    with emulator_lock(wait_seconds=240):
        with GbaOracle() as o:
            if checkpoint:
                provenance = dict(
                    checkpoint=checkpoint,
                    entry="Ordinary Start+Select developer UI, D-pad and A; isolated test state",
                )
            else:
                save, provenance = (
                    rescue_fixture()
                    if entry is None
                    else (Path(entry).read_bytes(), dict(earned_save=str(entry)))
                )
                o.load_battery_save(save)
            q = QuestRunner(o)
            try:
                if checkpoint:
                    q.debug_load(checkpoint)
                    q.settle()
                else:
                    q.probe.start_menu()
                    q.press(A)
                    q.settle()
                if o.state()[25] == 129 and o.opening()[2] < 21:
                    q.sanctuary()
                if o.state()[25] == 129:
                    report["earned_before_dungeon_save"] = str(q.save("frog-joined"))
                    q.organ()
                if sanctuary_only:
                    report["status"] = "dungeon-entry-observed"
                else:
                    q.dungeon()
                    report["earned_after_rescue_save"] = str(q.save("queen-rescued"))
                    stack = stack_usage(o)
                    if not stack["canary_present"]:
                        raise AssertionError(
                            "Application/audio stack reached the reserved stack boundary"
                        )
                    report["status"] = "rescue-observed"
            except Exception as error:
                report["status"] = "failed"
                report["error"] = str(error)
                q.capture("failure")
                raise
            finally:
                report.update(
                    provenance=provenance,
                    identity=o.system,
                    final=o.status(),
                    checkpoints=q.checkpoints,
                    dialogues=q.dialogues,
                    battles=q.battles,
                    heals=q.heals,
                    combos=q.combos,
                    earned_stages=q.earned_stages,
                    stack=stack_usage(o),
                    navigation=q.nav.trace,
                )
                output.write_text(json.dumps(report, indent=2) + "\n")
                print(
                    json.dumps(
                        dict(
                            report=str(output),
                            status=report["status"],
                            final=report["final"],
                            error=report.get("error"),
                        ),
                        indent=2,
                    )
                )
        if report["status"] == "rescue-observed":
            path = Path(report["earned_after_rescue_save"])
            earned = path.read_bytes()
            newest = max(records(earned), key=lambda record: record["generation"])
            body = newest["body"]
            expected_roster = body[608 + 0x980 : 608 + 0x983]
            expected_bag = body[608 + 0x400 : 608 + 0x600]
            try:
                with GbaOracle() as reloaded:
                    reloaded.load_battery_save(earned)
                    verify = QuestRunner(reloaded)
                    verify.probe.start_menu()
                    verify.press(A)
                    verify.settle()
                    vm = reloaded.opening()[31]
                    if reloaded.state()[25] != 120 or reloaded.opening()[2] != body[32]:
                        raise AssertionError(
                            "Cold Continue did not preserve the earned rescue scene/story"
                        )
                    if (
                        reloaded.read(vm + 0x2980, 3) != expected_roster
                        or reloaded.read(vm + 0x2400, 512) != expected_bag
                    ):
                        raise AssertionError(
                            "Cold Continue did not preserve the earned party/inventory"
                        )
                    verify.capture("earned-rescue-cold-continue")
                    report["cold_reload"] = dict(
                        save=str(path),
                        final=reloaded.status(),
                        stack=stack_usage(reloaded),
                        checks=[
                            "earned scene/story",
                            "party order",
                            "all inventory IDs/quantities",
                        ],
                    )
            except Exception as error:
                report["status"] = "failed"
                report["error"] = str(error)
                output.write_text(json.dumps(report, indent=2) + "\n")
                raise
            output.write_text(json.dumps(report, indent=2) + "\n")
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--prepare-only", action="store_true")
    parser.add_argument("--entry", type=Path)
    parser.add_argument("--sanctuary-only", action="store_true")
    parser.add_argument("--checkpoint", choices=[row["id"] for row in load_catalog()])
    args = parser.parse_args()
    if args.prepare_only:
        save, provenance = rescue_fixture()
        path = ROOT / "build/oracle/cathedral-rescue-entry.sav"
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(save)
        print(json.dumps(dict(path=str(path), **provenance), indent=2))
    else:
        run(args.entry, args.sanctuary_only, args.checkpoint)
