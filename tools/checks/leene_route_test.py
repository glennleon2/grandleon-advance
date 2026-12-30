"""Controller-driven Millennial Fair checks on the actual GBA cartridge.

Fixtures edit only serialized scene-entry metadata, saved progression/roster,
points and character sheets before cold boot. All live WRAM and video reads
are read only; every activity is entered with ordinary controller input.
"""

from __future__ import annotations
import argparse
from dataclasses import dataclass
import hashlib
import json
from pathlib import Path
import struct

import toolpath  # noqa: F401
import battle_field_regression as field
from cartridge import GAME, GAME_SYMBOLS
from early_scene_test import (
    edit_save_body,
    SceneFixture,
    SceneProbe,
    prepare_save,
    make_real_seed,
)
from emulator_test import ROOT, emulator_lock, symbol
from gba_oracle import GbaOracle

A, B, SELECT, START, RIGHT, LEFT, UP, DOWN, R, L = (1 << n for n in range(10))
GLOBAL = 32
SYSTEM = 32 + 512 + 64


@dataclass(frozen=True)
class FairCase:
    name: str
    scene: int
    x: int
    y: int
    facing: int = 0  # Original U,D,L,R order, as serialized by the save codec.
    points: int = 100
    party: bool = False
    repeat: bool = False
    hurt: bool = False


CASES = (
    FairCase("bell", 5, 88, 580),
    FairCase("soda-failure", 439, 660, 240, 3),
    FairCase("soda-success", 439, 660, 240, 3),
    FairCase("exchange", 439, 320, 168),
    FairCase("exchange-poor", 439, 320, 168, points=9),
    FairCase("lunch", 439, 120, 292, hurt=True, party=True),
    FairCase("dance", 7, 128, 208, party=True),
    FairCase("tent10", 434, 136, 148),
    FairCase("tent10-repeat", 434, 136, 148, repeat=True),
    FairCase("tent40", 434, 136, 148),
    FairCase("tent40-repeat", 434, 136, 148, repeat=True),
    FairCase("tent80-solo", 434, 136, 148),
    FairCase("tent80-failure", 434, 136, 148, party=True),
    FairCase("tent80", 434, 136, 148, party=True),
    FairCase("tent80-repeat", 434, 136, 148, party=True, repeat=True),
    FairCase("race", 5, 512, 520),
    FairCase("cat", 439, 160, 192, 3, party=True),
    FairCase("cat-scare", 439, 160, 192, 3, party=True),
    FairCase("melchior", 5, 440, 484),
    FairCase("merchant-west", 5, 304, 520),
    FairCase("merchant-south", 5, 240, 616),
)


def fixture_save(seed, case):
    fixture = SceneFixture(
        case.name,
        case.scene,
        case.x,
        case.y,
        case.facing,
        story=8 if case.party else 3,
        previous_scene=5,
        era=0,
    )
    save, provenance = prepare_save(seed, fixture)
    save = bytearray(save)
    with edit_save_body(save) as body:
        body[GLOBAL + 0x52] = case.points
        body[GLOBAL + 0x5F] = 0
        if case.repeat:
            body[GLOBAL + 0x5D] |= 1
            body[GLOBAL + 0x5E] |= 1
            if case.name.startswith("tent80"):
                body[GLOBAL + 0x5D] |= 0x80
        if case.party:
            body[GLOBAL + 0x55] = 0x92
            body[SYSTEM + 0x981] = 1
            body[SYSTEM + 0x982] = 0x80
        if case.hurt:
            for member in (0, 1) if case.party else (0,):
                struct.pack_into("<H", body, SYSTEM + 0x603 + member * 80, 1)
                body[SYSTEM + 0x607 + member * 80] = 0
    provenance["changed_spans"].extend(
        [
            "saved Silver Points and cat food",
            "saved party/progression/repeat-prize flags when required",
            "saved low HP/MP for recovery fixture when required",
        ]
    )
    provenance["fixture_battery_sha256"] = hashlib.sha256(save).hexdigest()
    return bytes(save), provenance


class FairProbe(SceneProbe):
    def __init__(self, o, boot, case):
        super().__init__(o, boot)
        self.case = case
        self.checks = []
        self.observations = []
        self.input_updates = 0
        symbols = GAME_SYMBOLS
        self.audio_address = symbol(symbols, "g_audio_debug")
        self.render_address = symbol(symbols, "g_render_profile")
        self.profile = dict(
            max_cycles=0,
            max_audio_cycles=0,
            max_frame_plus_audio_cycles=0,
            max_render_cycles=0,
            over_budget_updates=0,
            ppu_update_deltas={},
        )

    def vm(self):
        return self.o.opening(self.clean())[31]

    def g(self, index):
        return self.o.read(self.vm() + 0x4000 + index, 1)[0]

    def local(self, index, wide=False):
        raw = self.o.read(self.vm() + 0x4200 + index * 2, 2 if wide else 1)
        return int.from_bytes(raw, "little")

    def sys(self, index, length=1):
        return int.from_bytes(self.o.read(self.vm() + index, length), "little")

    def actor(self, index):
        value = self.o.opening(self.clean())[32 + index]
        return value & 65535, value >> 16

    def animation(self, index):
        # Original AB/B7 retain the underlying action at1680;1781 owns
        # the finite action currently displayed. AC owns assembly1301.
        mode = self.sys(0x1780 + index * 2)
        return self.sys((0x1781 if mode == 2 else 0x1301 if mode == 3 else 0x1680) + index * 2)

    def gold(self):
        return self.sys(0x2C53, 3)

    def step(self, keys=0, updates=1):
        """Exact held controller updates, without tick(nonzero)'s neutral flush."""
        for _ in range(updates):
            before = self.o.state()[11]
            self.o.keys = keys
            ppu_before = self.o.frame
            for _ in range(128):
                self.o._run_one()
                if self.o.state()[11] != before:
                    break
            else:
                raise AssertionError("No native game update")
            self.input_updates += 1
            state = self.clean()
            if state[25] == self.case.scene:
                audio = struct.unpack("<24I", self.o.read(self.audio_address, 96))
                render = struct.unpack("<8I", self.o.read(self.render_address, 32))
                self.profile["max_cycles"] = max(self.profile["max_cycles"], state[17])
                self.profile["max_audio_cycles"] = max(self.profile["max_audio_cycles"], audio[4])
                self.profile["max_render_cycles"] = max(
                    self.profile["max_render_cycles"], render[1]
                )
                self.profile["max_frame_plus_audio_cycles"] = max(
                    self.profile["max_frame_plus_audio_cycles"], state[17] + audio[4]
                )
                self.profile["over_budget_updates"] += int(state[17] + audio[4] > 280896)
                delta = str(self.o.frame - ppu_before)
                self.profile["ppu_update_deltas"][delta] = (
                    self.profile["ppu_update_deltas"].get(delta, 0) + 1
                )
        self.o.keys = 0

    def pulse(self, keys):
        self.step(keys)
        self.step(0)

    def until(self, predicate, limit=3000, keys=0):
        for _ in range(limit):
            if predicate():
                return
            self.step(keys)
        raise AssertionError(f"{self.case.name}: condition timed out, {self.describe()}")

    def check(self, value, label):
        if not value:
            raise AssertionError(f"{self.case.name}: {label}; {self.describe()}")
        self.checks.append(label)

    def describe(self):
        state = self.clean()
        return dict(
            scene=state[25],
            position=list(state[6:8]),
            dialogue=self.dialogue(),
            points=self.g(0x52),
            locals={
                f"{i:02X}": self.local(i)
                for i in (
                    8,
                    9,
                    0xA,
                    0xB,
                    0xC,
                    0xD,
                    0x10,
                    0x11,
                    0x12,
                    0x14,
                    0x16,
                    0x18,
                    0x19,
                    0x1B,
                    0x1D,
                )
            },
        )

    def say_until(self, needle, limit=6000):
        for _ in range(limit):
            if needle.lower() in self.dialogue().lower():
                return
            if self.dialogue():
                self.confirm_page()
            else:
                self.step()
        raise AssertionError(f"{self.case.name}: did not reach {needle!r}; {self.describe()}")

    def finish_dialogues(self, limit=5000):
        for _ in range(limit):
            state = self.clean()
            if not state[28] & 257:
                return
            if self.dialogue():
                self.confirm_page()
            else:
                self.step()
        raise AssertionError(f"Activity never returned control: {self.describe()}")

    def ready_page(self):
        self.until(lambda: not self.clean()[28] & 512, 1000)

    def choice(self, line):
        self.ready_page()
        self.until(lambda: bool(self.clean()[28] & 0x10000))
        current = self.o.opening(self.clean())[15]
        while current != line:
            self.pulse(DOWN if current < line else UP)
            current = self.o.opening(self.clean())[15]
        self.pulse(A)

    def move_to(self, x, y, limit=3000, run=False):
        """Ordinary walk, horizontal then vertical; no teleports or game writes."""
        for axis, target in ((0, x), (1, y)):
            stalled = 0
            previous = None
            for _ in range(limit):
                position = self.clean()[6:8]
                if abs(position[axis] - target) <= 2:
                    break
                keys = (
                    (RIGHT if position[0] < target else LEFT)
                    if axis == 0
                    else (DOWN if position[1] < target else UP)
                )
                if run and abs(position[axis] - target) >= 2:
                    keys |= B
                self.step(keys)
                now = tuple(self.clean()[6:8])
                stalled = stalled + 1 if now == previous else 0
                previous = now
                if stalled > 32:
                    raise AssertionError(f"Walk blocked to {(x, y)}: {self.describe()}")
            else:
                raise AssertionError(f"Walk timed out to {(x, y)}: {self.describe()}")

    def capture(self, label):
        if self.dialogue():
            self.ready_page()
        self.step(0, 2)
        path = ROOT / "build/previews" / f"emulator-leene-{self.case.name}-{label}.png"
        self.o.screenshot(path)
        self.observations.append(dict(label=label, path=str(path), **self.describe()))


# The strength game's marker, its bell's top row on the map, and the lead's usual screen row.
BELL_MARKER = 0x1A
BELL_TOP = 494
LEAD_ROW = 100


class BellView:
    """The view's row during the strength game: the bell and the lead stay inside it, and it
    moves a pixel or two a frame, one way only."""

    HEIGHT = 160
    FASTEST = 2

    def __init__(self, probe):
        self.p = probe
        field.LAYOUT["w_camera_y"] = "(unsigned)&((WorldState*)0)->camera_y"
        self.address = symbol(GAME_SYMBOLS, "g_world") + field.layout(GAME)["w_camera_y"]
        self.directions = set()

    def row(self):
        return int.from_bytes(self.p.o.read(self.address, 2), "little", signed=True)

    def run(self, done, keys=0, held=0, limit=600):
        """Play until `done`, with `keys` down for the first `held` updates."""
        for update in range(limit):
            if done():
                return
            before = self.row()
            self.p.step(keys if update < held else 0)
            row, feet = self.row(), self.p.clean()[7]
            moved = row - before
            self.directions |= {moved > 0} if moved else set()
            if abs(moved) > self.FASTEST or len(self.directions) > 1:
                raise AssertionError(f"Uneven view: {before} to {row}")
            if row > BELL_TOP or feet >= row + self.HEIGHT:
                raise AssertionError(f"View {row} cuts off the bell or the lead at {feet}")
        raise AssertionError(f"Strength game stalled; {self.p.describe()}")


def window_swaps(p, address):
    """Whether L, and then R, moves the open message window to the other edge."""
    p.ready_page()
    before = p.o.read(address, 1)[0]
    swaps = []
    for key in (L, R):
        p.pulse(key)
        after = p.o.read(address, 1)[0]
        swaps.append(after != before)
        before = after
    return swaps


def side_swap_address():
    field.LAYOUT["w_side_swap"] = "(unsigned)&((WorldState*)0)->dialogue_side_swap"
    return symbol(GAME_SYMBOLS, "g_world") + field.layout(GAME)["w_side_swap"]


def tent_menu(p, line):
    p.pulse(A)
    p.say_until("How many silver points")
    p.confirm_page()
    p.choice(line)


def exercise(p):
    case = p.case
    p.step(0, 24)
    p.capture("entry")
    if case.name.startswith("merchant") or case.name == "melchior":
        p.pulse(A)
        if case.name == "melchior":
            p.say_until("Might I interest you")
            p.confirm_page()
            p.choice(0)
        p.until(lambda: p.clean()[28] >> 24 == 2)
        p.check(p.clean()[5] != 2, "Original C8 opens shop without opening field menu")
        p.capture("shop")
        p.step(0, 60)  # The page takes buttons once it has brightened.
        p.pulse(B)
        p.finish_dialogues()
        p.check(p.clean()[28] >> 24 == 0, "B returns from source shop")
    elif case.name.startswith("exchange"):
        initial = p.gold()
        p.pulse(A)
        p.say_until("Would you like to exchange")
        p.choice(2)
        p.say_until("Come again" if case.points >= 10 else "don't have enough points")
        p.capture("result")
        p.finish_dialogues()
        p.check(
            p.g(0x52) == case.points - (10 if case.points >= 10 else 0),
            "Exchange debits exactly ten points when affordable",
        )
        p.check(
            p.gold() == initial + (50 if case.points >= 10 else 0),
            "Exchange adds exactly fifty gold when affordable",
        )
    elif case.name == "lunch":
        p.pulse(A)
        p.say_until("Yum!")
        for member in (0, 1):
            p.check(
                p.sys(0x2603 + member * 80, 2) == p.sys(0x2605 + member * 80, 2),
                f"Lunch restores member{member} HP",
            )
            p.check(
                p.sys(0x2607 + member * 80) == p.sys(0x2609 + member * 80),
                f"Lunch restores member{member} MP",
            )
        p.capture("recovery")
        p.finish_dialogues()
        p.check(bool(p.g(0x54) & 4), "Eating lunch sets original trial theft flag")
    elif case.name == "dance":
        p.check(p.sys(0x110) == 1, "Original dance script disables field menu")
        for key, action in ((A, 0x1B), (B, 0x15), (L, 0x1A), (R, 0x09)):
            p.until(lambda: not p.clean()[28] & 257)
            p.pulse(key)
            p.until(lambda: p.animation(p.o.opening(p.clean())[12]) == action, 1500)
            p.check(p.clean()[5] != 2, f"Dance button{key} remains on field")
            p.check(
                p.animation(p.o.opening(p.clean())[12]) == action,
                f"Dance button{key} selects source action{action:02X}",
            )
            p.capture(f"action-{action:02X}")
            p.until(lambda: not p.clean()[28] & 1, 3000)
    elif case.name.startswith("soda"):
        p.pulse(A)
        p.say_until("Go!")
        p.confirm_page()
        p.until(lambda: p.local(0x1D) > 1 and p.local(0x24) == 1, 2000)
        taps = 0
        for frame in range(3000):
            if p.dialogue():
                break
            p.step(A if case.name.endswith("success") and frame % 2 == 0 else 0)
            taps = max(taps, p.local(0x1B))
        p.say_until("5 Silver Points" if case.name.endswith("success") else "best you can do")
        p.capture("result")
        p.finish_dialogues()
        p.check(
            (p.g(0x52) > case.points) == case.name.endswith("success"),
            "Soda awards five points only for eight cans",
        )
        if case.name.endswith("success"):
            p.check(p.g(0x52) == case.points + 5, "Soda payout is exactly five points")
            p.check(taps >= 64, "Soda success counts at least sixty-four distinct button edges")
    elif case.name == "bell":
        view = BellView(p)
        p.pulse(A)
        view.run(lambda: p.local(0x14) >= 20)
        p.capture("run-up")
        view.run(lambda: p.actor(BELL_MARKER)[1] < 520, A, 12)
        p.capture("marker")
        view.run(lambda: bool(p.dialogue()))
        p.say_until("1 Silver Point", 5000)
        p.capture("win")
        p.finish_dialogues()
        p.step(0, 24)
        p.check(
            view.row() == p.clean()[7] - LEAD_ROW, "The view returns to its place around the lead"
        )
        p.check(p.g(0x52) == case.points + 1, "Strength bell awards exactly one point")
    elif case.name.startswith("tent10"):
        tent_menu(p, 0)
        p.say_until("Which one is")
        p.check(p.g(0x52) == case.points - 10, "Guessing game debits exactly ten points")
        target = p.local(0xC)
        p.check(target in (1, 2, 3), "Original RNG chooses one of three named soldiers")
        p.capture("find")
        p.confirm_page()
        p.until(lambda: not p.clean()[28] & 257)
        x, y = p.actor(19 + target)
        p.move_to(x, y + 24)
        p.step(UP)
        p.pulse(A)
        p.say_until("Cat food" if case.repeat else "Poyozo")
        p.capture("prize")
        p.finish_dialogues()
        p.check(
            p.g(0x5F) == 2 if case.repeat else bool(p.g(0x5D) & 1),
            "Guessing prize uses original saved doll/food state",
        )
    elif case.name.startswith("tent40"):
        tent_menu(p, 1)
        swap = side_swap_address()
        still = [False, False]
        p.say_until("Mimic what")
        p.capture("instructions")
        p.check(window_swaps(p, swap) == still, "L and R leave the rules' window in place")
        p.confirm_page()
        p.say_until("action!")
        p.check(window_swaps(p, swap) == still, "L and R leave the signal's window in place")
        p.confirm_page()
        p.until(lambda: not p.clean()[28] & 256)
        responses = []
        armed = True
        p.observations.append(dict(mimic_responses=responses))
        for _ in range(18000):
            if p.dialogue() or p.clean()[25] != 434:
                break
            if p.local(0x11) == 0x80 and armed:
                prompt = p.local(0x10)
                p.check(prompt < 4, "Mimic prompt is one of four source poses")
                responses.append(dict(stage=p.local(8), prompt=prompt))
                p.until(lambda: p.local(0x11) != 0x80, 300, keys=(R, L, A, SELECT)[prompt])
                armed = False
            else:
                p.step()
                if p.local(0x11) != 0x80:
                    armed = True
        p.say_until("Excellent!", 10000)
        p.check(p.g(0x52) == case.points - 40, "Mimic debits exactly forty points")
        p.check(len(responses) == 22, "Mimic completes all twenty-two original prompts")
        p.confirm_page()
        p.say_until("Cat food" if case.repeat else "Doppel Doll", 10000)
        p.capture("prize")
        p.finish_dialogues()
        p.check(
            p.g(0x5F) == 10 if case.repeat else bool(p.g(0x5E) & 1),
            "Mimic prize uses original saved clone/food state",
        )
        p.until(lambda: p.clean()[25] == 5)
        p.step(0, 120)
        p.step(LEFT, 60)
        p.step(0, 4)
        p.pulse(A)
        p.say_until("Tent of Horrors")
        p.check(window_swaps(p, swap) == [True, True], "L and R move windows again outside")
    elif case.name == "tent80-solo":
        tent_menu(p, 2)
        p.say_until("can't play this game alone")
        p.check(
            p.g(0x52) == case.points, "Monster game refuses solo player without debiting points"
        )
        p.capture("refused")
        p.finish_dialogues()
    elif case.name.startswith("tent80"):
        tent_menu(p, 2)
        p.say_until("Monsters will close in")
        p.check(
            p.g(0x52) == case.points - 80, "Monster game debits exactly eighty points for a party"
        )
        p.confirm_page()
        p.say_until("goose is cooked")
        p.confirm_page()
        p.until(lambda: not p.clean()[28] & 257, 5000)
        p.capture("running")
        p.check(
            p.sys(0x110) == 1, "Source monster game disables field menu while controls are open"
        )
        if case.name == "tent80-failure":
            p.until(lambda: p.clean()[25] == 5, 16000)
            p.check(not p.g(0x5D) & 0x80, "Failure does not award a cat")
            p.capture("failure")
        else:
            throws = []
            monster_trace = []
            p.observations.append(dict(throws=throws, monster_trace=monster_trace))
            for frame in range(5000):
                if p.dialogue() or p.clean()[25] != 434:
                    break
                if p.local(0x19) == 7:
                    break
                if p.local(0x12, True) >= 240 and p.sys(0x0F00 + 8 * 2):
                    p.move_to(40, 175, run=True)
                    p.step(UP)
                    p.pulse(A)
                    p.until(lambda: p.local(0x12, True) < 180, 1000)
                live = [i for i in range(3) if not p.local(0x19) & (1 << i)]
                visible = [
                    i
                    for i in live
                    if p.sys(0x0F00 + (12 + i) * 2)
                    and abs(p.actor(12 + i)[1] - 146) < 3
                    and p.sys(0x1680 + (15 + i) * 2) not in (5, 6)
                ]
                if frame % 16 == 0:
                    monster_trace.append(
                        dict(
                            frame=frame,
                            player=list(p.clean()[6:8]),
                            monsters=[p.actor(15 + i) for i in range(3)],
                            visible=visible,
                            caught=p.local(0x19),
                            hostage=p.local(0x12, True),
                        )
                    )
                if not visible:
                    p.step()
                    continue
                which = max(visible, key=lambda i: p.actor(15 + i)[1])
                x, y = p.clean()[6:8]
                target = (114, 136, 158)[which]
                if abs(y - 168) > 1:
                    p.step((UP if y > 168 else DOWN) | (B if abs(y - 168) >= 2 else 0))
                elif abs(x - target) > 1:
                    p.step((RIGHT if x < target else LEFT) | (B if abs(x - target) >= 2 else 0))
                else:
                    p.step(UP)
                    p.pulse(A)
                    throws.append(which)
                    p.step(0, 4)
            p.say_until("Cat food" if case.repeat else "Take this cat", 10000)
            p.capture("prize")
            p.finish_dialogues()
            p.check(
                bool(p.g(0x5D) & 0x80), "Monster success awards the original persistent cat flag"
            )
            p.check(
                p.g(0x5F) == (25 if case.repeat else 0),
                "Monster repeat prize is exactly twenty-five cat food",
            )
    elif case.name == "race":
        before = [p.actor(i) for i in range(8, 12)]
        p.step(0, 180)
        p.check(
            all(a != p.actor(i) for i, a in zip(range(8, 12), before)),
            "All four racers actually move along original course",
        )
        # The announcer only takes a new guess between laps. Walk with him
        # if a race has finished while the fixture settled.
        p.until(lambda: p.local(0xE) == 0, 10000)
        p.pulse(A)
        p.say_until("guess the next winner", 10000)
        p.choice(1)
        p.say_until("No. 1 Steel Runner")
        p.choice(0)
        p.until(lambda: p.local(0x16) == 1, 1000)
        p.check(p.local(0x16) == 1, "Four-choice race selection stores chosen racer")
        p.capture("bet")
        p.until(lambda: p.local(0xE) == 1, 10000)
        p.until(lambda: p.local(0xE) == 0, 10000)
        p.step(0, 12)
        winner = p.local(6)
        pending = p.local(0x19)
        p.check(winner in (1, 2, 3, 4), "Original race produces one of four winners")
        p.check(
            bool(pending) == (winner == 1),
            "Race records correct-guess payout only for chosen winner",
        )
        if pending:
            p.pulse(A)
            p.say_until("20 Silver Points")
            p.capture("payout")
            p.finish_dialogues()
            p.check(p.g(0x52) == case.points + 20, "Winning race guess pays exactly twenty points")
        else:
            p.check(p.g(0x52) == case.points, "Losing race guess does not award points")
    elif case.name.startswith("cat"):
        p.pulse(A)
        p.step(0, 32)
        p.check(p.local(0x11) == 1, "First activation starts source cat follow state")
        before = p.actor(13)
        p.move_to(160, 160 if case.name == "cat" else 224)
        p.step(0, 160)
        p.check(p.actor(13) != before, "Following cat moves using original target script")
        p.capture("following")
        if case.name == "cat":
            # The lunch owner fills the narrow aisle between the booths.
            # Walk around their outer edge, then use the original stairs.
            for x, y in (
                (104, 160),
                (104, 312),
                (280, 312),
                (280, 216),
                (520, 216),
                (520, 312),
                (640, 312),
            ):
                p.move_to(x, y)
                p.until(
                    lambda: max(abs(a - b) for a, b in zip(p.actor(13), p.clean()[6:8])) < 32, 5000
                )
            p.step(0, 96)
            p.move_to(640, 248)
            p.move_to(616, 248)
            p.step(UP)
            p.pulse(A)
            p.say_until("brought back my kitty")
            p.capture("returned")
            p.finish_dialogues()
            p.check(
                bool(p.g(0x54) & 1),
                "Returning actual following cat sets original returned-cat flag",
            )
        else:
            x, y = p.actor(13)
            p.move_to(160, y)
            p.step(RIGHT)
            p.pulse(A)
            p.until(lambda: p.local(0x11) == 0)
            p.check(not p.g(0x54) & 1, "Scaring cat does not falsely mark it returned")
            p.capture("scared")
    else:
        raise ValueError(case.name)
    p.check(not p.clean()[26], "No original VM opcode faults")


def run(labels=None, base_save=None, keep_going=False):
    chosen = [c for c in CASES if labels is None or c.name in labels]
    if labels is not None and set(labels) != {c.name for c in chosen}:
        raise ValueError("Unknown case; choose " + ", ".join(c.name for c in CASES))
    report = dict(
        scope="Prepared FRAM entry/progression fixtures; actual controller-driven native execution",
        writes="Battery-save fixture before cold boot only; live memory and graphics read only",
        cases=[],
    )
    target = ROOT / "build/leene-route-test-report.json"
    identity = hashlib.sha256(GAME.read_bytes()).hexdigest()
    report["rom_sha256"] = identity
    if target.exists():
        previous = json.loads(target.read_text())
        if previous.get("rom_sha256") == identity:
            report["cases"] = previous["cases"]
        else:
            archive = (
                ROOT
                / "build/re"
                / f"leene-route-report-{previous.get('rom_sha256', 'partial')[:12]}.json"
            )
            archive.parent.mkdir(parents=True, exist_ok=True)
            archive.write_text(json.dumps(previous, indent=2) + "\n")

    def retain(row):
        report["cases"] = [c for c in report["cases"] if c["name"] != row["name"]] + [row]
        order = {case.name: i for i, case in enumerate(CASES)}
        report["cases"].sort(key=lambda c: order[c["name"]])
        report["passed_cases"] = [c["name"] for c in report["cases"] if "error" not in c]
        report["failed_cases"] = [c["name"] for c in report["cases"] if "error" in c]
        target.write_text(json.dumps(report, indent=2) + "\n")

    with emulator_lock(wait_seconds=60):
        boot = symbol(GAME_SYMBOLS, "g_boot_debug")
        seed, seed_info = (
            (Path(base_save).read_bytes(), dict(path=str(Path(base_save).resolve())))
            if base_save
            else make_real_seed(boot)
        )
        report["seed"] = seed_info
        for case in chosen:
            prepared, provenance = fixture_save(seed, case)
            fixture = ROOT / "build/test-fixtures" / f"leene-{case.name}.fram"
            fixture.parent.mkdir(parents=True, exist_ok=True)
            fixture.write_bytes(prepared)
            with GbaOracle() as o:
                o.load_battery_save(prepared)
                p = FairProbe(o, boot, case)
                p.start_menu()
                p.pulse(A)
                p.until(lambda: p.clean()[25] == case.scene)
                row = dict(name=case.name, fixture=provenance)
                try:
                    exercise(p)
                    row.update(
                        checks=p.checks,
                        observations=p.observations,
                        result=p.describe(),
                        input_updates=p.input_updates,
                        profile=p.profile,
                    )
                    retain(row)
                except Exception as error:
                    try:
                        p.capture("failure-debug")
                        failure = p.describe()
                    except Exception:
                        # Preserve the original failure even when a source VM
                        # fault intentionally makes SceneProbe.clean reject it.
                        o.screenshot(
                            ROOT / "build/previews" / f"emulator-leene-{case.name}-fault.png"
                        )
                        failure = o.status()
                    row.update(
                        error=str(error),
                        checks=p.checks,
                        observations=p.observations,
                        result=failure,
                        profile=p.profile,
                    )
                    retain(row)
                    if keep_going:
                        print(case.name, "FAILED:", str(error), flush=True)
                        continue
                    raise
                report.update(rom_sha256=o.system["rom_sha256"], emulator=o.system["name"])
                target.write_text(json.dumps(report, indent=2) + "\n")
                print(case.name, "passed", len(p.checks), "checks", flush=True)
    print("Passed", sum(len(c["checks"]) for c in report["cases"]), "native controller checks")
    requested = {c.name for c in chosen}
    failures = [c["name"] for c in report["cases"] if "error" in c and c["name"] in requested]
    if failures:
        raise AssertionError("Failed cases: " + ", ".join(failures))
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--case", action="append", dest="cases")
    parser.add_argument("--base-save", type=Path)
    parser.add_argument("--keep-going", action="store_true")
    args = parser.parse_args()
    run(args.cases, args.base_save, args.keep_going)
