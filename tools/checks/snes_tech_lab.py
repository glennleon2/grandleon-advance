"""Record every player tech on the SNES, for tools/checks/tech_sweep_diff.py.

The battle lab (docs/battle-lab.md) casts each of the 116 single, double and
triple techs with a party derived from the ROM: the participants of the
tech's CC:1BEB record group (CC:249F), then the lowest other character ids.
This tool records the same techs on SNES9x against Spekkio. It plays the
second tech-sweep movie (all seven characters at the End of Time) to the
last frame before Spekkio's room loads, writes that party into $2980 (the
room load then builds the party's objects), plays the movie's own field
inputs until it speaks to Spekkio, and presses A through his text, which
differs with the party, until the fight opens. Those presses are written as
the sweep's "inputs" overlay so tech_sweep_diff.py replays the same field. In the fight, Spekkio's gauge is held so it never
acts, and each tech is cast through the Tech menu: whatever row the cursor
confirms, the confirmed id in $93F4 is replaced with the wanted tech before
the action record is built, so the SNES derives the partners, targets, MP
and script from that id itself. These are measurement writes, not fixtures.

Each party's fight is written as its own sweep file in the format of
tools/checks/snes_tech_sweep.py, with the party write recorded under "pokes" so
tech_sweep_diff.py applies it on its SNES side before the save is
converted for the port.

    python tools/checks/snes_tech_lab.py [--techs 1-116] [--out build/re/snes-tech-lab]
"""

from __future__ import annotations

import argparse
import ctypes as C
import json
from pathlib import Path

import toolpath  # noqa: F401
from roms import snes_rom
import snes_movie
from snes_tech_sweep import track_cursors

ROOT = Path(__file__).resolve().parents[2]
MOVIE = ROOT / "build/oracle/movies/battle-tech-sweep-spekkio.ctm"
ROOM_LOAD_FRAME = 3700  # after the End of Time exchange, before Spekkio's room loads
TALK_FRAME = 4166  # the movie has spoken to Spekkio; his text depends on the party
TEXT_PRESS_INTERVAL = 10
CC = 0x0C0000  # HiROM file offset of bank CC
ACTION_RECORDS, RECORD_BYTES = 0x1BEB, 11
PARTICIPANTS = 0x249F
CHARACTERS = 7
PARTY, RESERVE_EMPTY = 0x2980, 0x80
FROG_WEAPON, GRANDLEON = 0x2600 + 4 * 80 + 0x29, 0x42
ATB, PARTY_SEATS, UNIT_SEATS = 0xAFAB, 3, 11
HELD_GAUGE, WAITING_GAUGE = 200, 40
# C1/1710 stores each member's confirmed command at $93EE + CC:FAF0[member]:
# +3 the target seat ($A62D), +6 the tech id ($84).
COMMANDS, COMMAND_OFFSETS = 0x93EE, 0xFAF0
COMMAND_TARGET, COMMAND_TECH = 3, 6
TARGET_GROUPS = 0x1ACB  # CC:1ACB + 2 * tech: target group, bit 7 aside
ALLY_GROUPS = (0, 1, 3, 4)  # groups aimed at the party (src/core/battle_lab.c)
ALLY_TARGET, ENEMY_TARGET = 1, 3
TECH_COMMAND = 2  # $AE92: 1 attack, 2 tech, 3 item
REVIVAL_GROUP = 3  # needs a downed ally, which the port side cannot prepare
ACTION_FRAME_LIMIT = 3000
COMMAND_ROWS, TECH_ROW = 0x95DC, 1  # each member's command cursor: 0 Attack, 1 Tech, 2 Item
CAST_ATTEMPTS = 2
ACTION_OPEN = 0xA013
# Frames after an action opens at which --shots saves the screen; tech_sweep_diff.py
# --shots saves the port's screen at the same offsets for side-by-side review.
CAPTURE_FRAMES = (8, 24, 48, 80, 128, 192, 256, 352, 448, 576)
IN_BATTLE = 0x117


def party_for(rom: bytes, tech: int) -> list[int]:
    """The lab's party for a tech (src/core/battle_lab.c lab_party)."""
    group = rom[CC + ACTION_RECORDS + tech * RECORD_BYTES] & 0x7F
    party = []
    for seat in range(3):
        ident = rom[CC + PARTICIPANTS + group * 3 + seat]
        if ident >= CHARACTERS:
            break
        party.append(ident)
    for ident in range(CHARACTERS):
        if len(party) < 3 and ident not in party:
            party.append(ident)
    return party


def party_list(party: list[int]) -> list[int]:
    rest = [ident for ident in range(CHARACTERS) if ident not in party]
    return party + rest + [RESERVE_EMPTY] * (9 - CHARACTERS)


class Recorder:
    def __init__(self, movie: snes_movie.Movie):
        self.movie = movie
        self.oracle = snes_movie.start_oracle(movie, sound_trace=True)
        self.memory = self.oracle.lib.retro_get_memory_data(2)
        _, self.since = snes_movie.sound_requests(self.oracle, 0x10000)

    def poke(self, address: int, data) -> None:
        C.memmove(self.memory + address, bytes(data), len(data))

    def frame(self, keys=0, gauges=None, command=None, row=None):
        """One SNES frame; holds the enemy gauges, the party's (all waiting unless
        given) and, if given, writes a member's command record."""
        self.poke(ATB + PARTY_SEATS, [HELD_GAUGE] * (UNIT_SEATS - PARTY_SEATS))
        self.poke(ATB, gauges if gauges is not None else [WAITING_GAUGE] * PARTY_SEATS)
        if row is not None:
            self.poke(COMMAND_ROWS + row, [TECH_ROW])
        if command is not None:
            record, target, tech = command
            self.poke(record + COMMAND_TARGET, [target])
            self.poke(record + COMMAND_TECH, [tech])
        snes_movie.step(self.oracle, keys)
        ram = self.oracle.wram()
        sounds, self.since = snes_movie.sound_requests(self.oracle, self.since)
        return ram, sounds

    def enter_fight(self, party: list[int]) -> tuple[list, dict]:
        pokes = [
            [ROOM_LOAD_FRAME, PARTY, party_list(party)],
            [ROOM_LOAD_FRAME, FROG_WEAPON, [GRANDLEON]],
        ]
        snes_movie.play(self.oracle, self.movie, ROOM_LOAD_FRAME - self.oracle.frame)
        for _, address, data in pokes:
            self.poke(address, data)
        snes_movie.play(self.oracle, self.movie, TALK_FRAME - self.oracle.frame)
        pressed = []
        a = snes_movie.BUTTON_BITS["A"]
        while not self.oracle.wram()[IN_BATTLE] & 1:
            if self.oracle.frame - TALK_FRAME > 3000:
                raise AssertionError("Spekkio did not start the fight")
            keys = a if (self.oracle.frame - TALK_FRAME) % TEXT_PRESS_INTERVAL == 0 else 0
            if keys:
                pressed.append([self.oracle.frame, keys])
            snes_movie.step(self.oracle, keys)
        inputs = dict(start=TALK_FRAME, end=self.oracle.frame, pressed=pressed)
        for _ in range(240):
            self.frame()
        return pokes, inputs

    def cast(self, tech: int, actor_seat: int, all_ready: bool, rom: bytes):
        """Open actor_seat's Tech menu, confirm any row and cast `tech` in its place."""
        group = rom[CC + TARGET_GROUPS + tech * 2] & 0x7F
        target = ALLY_TARGET if group in ALLY_GROUPS else ENEMY_TARGET
        command = (COMMANDS + rom[CC + COMMAND_OFFSETS + actor_seat], target, tech)
        waiting = [WAITING_GAUGE] * PARTY_SEATS
        waiting[actor_seat] = 0
        ready = [0] * PARTY_SEATS
        a = snes_movie.BUTTON_BITS["A"]
        script = [(0, 30), (a, 1), (0, 20), (a, 1)]
        for keys, count in script:
            for _ in range(count):
                self.frame(keys, waiting, row=actor_seat)
        for attempt in range(600):
            keys = a if attempt % 16 == 0 else 0
            ram, sounds = self.frame(keys, ready if all_ready else waiting, command)
            if ram[ACTION_OPEN]:
                return ram, sounds
        return None, []

    def record(self, ram, sounds, battle: int, shots: Path | None = None) -> dict:
        current = dict(
            battle=battle,
            open=self.oracle.frame,
            selector=ram[0x9877],
            tech=ram[0xAE93],
            actor=ram[0xAE91],
            record=ram[0xAE80:0xAED0].hex(),
            trace=[],
        )
        while True:
            offset = self.oracle.frame - current["open"]
            if shots and offset in CAPTURE_FRAMES:
                self.oracle.screenshot(shots / f"t{current['tech']:03d}-{offset:04d}.png")
            current["trace"].append(
                (
                    self.oracle.frame - current["open"],
                    track_cursors(ram),
                    [(ram[0x1D0C + i], ram[0x1D23 + i]) for i in range(11)],
                    [list(s) for s in sounds],
                )
            )
            if not ram[ACTION_OPEN]:
                current["close"] = self.oracle.frame - current["open"]
                return current
            if self.oracle.frame - current["open"] >= ACTION_FRAME_LIMIT:
                current["stalled"] = True
                return current
            ram, sounds = self.frame()

    def close(self):
        self.oracle.close()


def sweep_party(party: list[int], techs: list[int], rom: bytes, shots: Path | None = None) -> dict:
    movie = snes_movie.Movie(MOVIE)
    recorder = Recorder(movie)
    try:
        pokes, inputs = recorder.enter_fight(party)
        battle_frame = recorder.oracle.frame
        actions, refused = [], []
        for tech in techs:
            single = tech < 0x39
            if rom[CC + TARGET_GROUPS + tech * 2] & 0x7F == REVIVAL_GROUP:
                refused.append(dict(tech=tech, opened=None, reason="revival"))
                continue
            for _ in range(CAST_ATTEMPTS):
                ram, sounds = recorder.cast(tech, 0, not single, rom)
                if ram is not None and ram[0xAE93] == tech and ram[0xAE92] == TECH_COMMAND:
                    break
                if ram is not None:
                    recorder.record(ram, sounds, 0)
                    for _ in range(40):
                        recorder.frame()
            else:
                refused.append(dict(tech=tech, opened=None if ram is None else ram[0xAE93]))
                print(f"tech {tech:3d} not cast (opened {refused[-1]['opened']})", flush=True)
                continue
            action = recorder.record(ram, sounds, 0, shots)
            if action.get("stalled"):
                refused.append(dict(tech=tech, opened=tech, reason="stalled"))
                print(f"tech {tech:3d} stalled", flush=True)
                break
            actions.append(action)
            print(
                f"tech {tech:3d} party {party} actor {action['actor']} close {action['close']}",
                flush=True,
            )
            for _ in range(40):
                recorder.frame()
        return dict(
            movie=str(MOVIE),
            party=party,
            pokes=pokes,
            inputs=inputs,
            battles=[dict(frame=battle_frame, scene=465)],
            actions=actions,
            refused=refused,
        )
    finally:
        recorder.close()


def parse_range(text: str) -> list[int]:
    out = []
    for part in text.split(","):
        first, _, last = part.partition("-")
        out += list(range(int(first, 0), int(last or first, 0) + 1))
    return out


def main():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("--techs", type=parse_range, default=list(range(1, 117)))
    parser.add_argument("--out", type=Path, default=ROOT / "build/re/snes-tech-lab")
    parser.add_argument(
        "--shots", type=Path, help="save the screen at CAPTURE_FRAMES of each action here"
    )
    args = parser.parse_args()
    rom = snes_rom().read_bytes()
    groups: dict[tuple, list[int]] = {}
    for tech in args.techs:
        groups.setdefault(tuple(party_for(rom, tech)), []).append(tech)
    args.out.mkdir(parents=True, exist_ok=True)
    for party, techs in groups.items():
        name = "party-" + "-".join(map(str, party))
        if args.shots:
            args.shots.mkdir(parents=True, exist_ok=True)
        result = sweep_party(list(party), techs, rom, args.shots)
        (args.out / f"{name}.json").write_text(json.dumps(result))
        print(
            json.dumps(
                dict(party=party, cast=len(result["actions"]), refused=len(result["refused"]))
            ),
            flush=True,
        )


if __name__ == "__main__":
    main()
