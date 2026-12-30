"""Techs that move BG3 line by line must do so on every boss stage.

Ops 8F and E7 and HDMA mode 0A give the effect's layer a scroll for each line: water that
ripples, heat haze, the iceberg that Ice Sword II cuts in slices. Each stage streams its own
registers, so a check casts one tech of each kind and reads the scrolls that reach the
screen. Ice Sword II's slices must also part and never close again while they fade.
"""

import argparse
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path
import struct
import tempfile

import toolpath  # noqa: F401
import battle_field_regression as field
from cartridge import GAME
from emulator_test import symbol
from gba_oracle import GbaOracle
from stage_pacing import BATTLE_RUNNING, enter_checkpoint, poke

BG0_SCROLL_WORD, LINES = 4, 130
TECH, COMBO = 1, 3  # battle.h's menu cursor
FIRST_COMBO = 0x39
WATER, TAIL, ICE_SWORD_II = 0x26, 0x2F, 0x3B
WAVE_BG3, LINE_SCROLL = 4, 0x0A
CHARACTERS, RECORD_BYTES = 7, 80
SAVED_PARTY, SAVED_TECHS, SAVED_TECH_COUNTS, SAVED_RECORDS = 0x2980, 0x2837, 0x2830, 0x2600
CASTS = (
    ("boss-magus", None, WATER),
    ("boss-dream-devourer", None, ICE_SWORD_II),
    ("boss-dream-devourer", (5, 0, 1), TAIL),
    ("boss-lavos-shell", None, ICE_SWORD_II),
    ("boss-lavos-shell", (4, 0, 1), WATER),
    ("boss-lavos-inner", None, ICE_SWORD_II),
    ("boss-lavos-core", None, ICE_SWORD_II),
    ("boss-lavos-core", (5, 0, 1), TAIL),
)
PROGRAM = "(unsigned)&((WorldState*)0)->battle.script.program."
UNIT = "(unsigned)&((CtBattleUnit*)0)->stats."
OFFSETS = dict(
    system="(unsigned)&((WorldState*)0)->events.system",
    entries=PROGRAM + "wave_entries",
    layers=PROGRAM + "wave_layers",
    split=PROGRAM + "wave_split",
    mode=PROGRAM + "raster_mode",
    hp=UNIT + "hp",
    max_hp=UNIT + "max_hp",
    mp=UNIT + "mp",
    max_mp=UNIT + "max_mp",
)


class Cast:
    def __init__(self, oracle, rom, offsets):
        self.oracle, self.offsets = oracle, offsets
        self.symbols = rom.with_suffix(".sym")
        self.world = self.at("g_world")

    def at(self, name):
        return symbol(self.symbols, name)

    def number(self, address, size=1):
        return int.from_bytes(self.oracle.read(address, size), "little")

    def program(self, name):
        return self.number(self.world + self.offsets[name])

    def teach(self, party):
        """Every tech, and the wanted party, before the fight reads them."""
        system = self.world + self.offsets["system"]
        poke(self.oracle, system + SAVED_TECH_COUNTS, b"\x08" * CHARACTERS)
        poke(self.oracle, system + SAVED_TECHS, b"\xff" * 37)
        if party:
            rest = [one for one in range(CHARACTERS) if one not in party]
            poke(self.oracle, system + SAVED_PARTY, bytes([*party, *rest]))
        for one in range(CHARACTERS):
            record = system + SAVED_RECORDS + one * RECORD_BYTES
            poke(self.oracle, record + 3, struct.pack("<4H", 900, 900, 99, 99))

    def heal(self):
        for seat in range(3):
            unit = self.world + self.offsets["battle"] + seat * self.offsets["unit_size"]
            for name, value in (("hp", 900), ("max_hp", 900), ("mp", 99), ("max_mp", 99)):
                poke(self.oracle, unit + self.offsets[name], struct.pack("<H", value))

    def enter(self, checkpoint, party):
        enter_checkpoint(self.oracle, self.at("g_developer_debug"), checkpoint)
        for _ in range(16000):
            state = self.number(self.at("g_battle_debug") + 4, 4)
            if state == BATTLE_RUNNING:
                return
            if not state:
                self.teach(party)
            self.oracle.run(1)
        raise TimeoutError(checkpoint)

    def moves(self):
        """Whether the effect's program moves the layer the stage shows it on."""
        waves = self.program("entries") and self.program("layers") & WAVE_BG3
        return not self.number(self.at("fx_bg_host")) and (
            waves or self.program("mode") == LINE_SCROLL
        )

    def scrolls(self):
        """The scrolls BG0 takes down the screen, from the stream that carries them."""
        first = self.number(self.at("active_raster_first"))
        width = self.number(self.at("active_raster_width"))
        if first <= BG0_SCROLL_WORD < first + width:
            lines = self.number(self.at("active_raster_lines"), 4)
            lines += (BG0_SCROLL_WORD - first) * 4
        else:
            lines, width = self.number(self.at("active_window_lines"), 4), 1
            if not lines or self.number(self.at("active_window_lines_word")) != BG0_SCROLL_WORD:
                return []
        data = self.oracle.read(lines, width * 4 * LINES)
        return [struct.unpack_from("<I", data, line * width * 4)[0] for line in range(LINES)]


def cast(rom, offsets, checkpoint, party, tech):
    with (
        tempfile.TemporaryDirectory() as folder,
        GbaOracle(rom, directory=Path(folder) / "run") as oracle,
    ):
        run = Cast(oracle, rom, offsets)
        run.enter(checkpoint, party)
        command = TECH if tech < FIRST_COMBO else COMBO
        choice = run.at("g_battle_choice")
        started = asked = 0
        programmed = drawn = widest = 0
        for _ in range(4000):
            run.heal()
            battle = struct.unpack("<32I", oracle.read(run.at("g_battle_debug"), 128))
            party_state = [word for word in battle[16:19] if word & 0xFFFF]
            if not asked and not battle[8] and all(word >> 24 == 1 for word in party_state):
                poke(oracle, choice, bytes([1, 0, command, tech, 3, 0, 0, 0]))
                asked = 1
            assert not asked or run.number(choice) != 3, (checkpoint, hex(tech), "refused")
            seat = run.number(run.at("g_battle_anim_debug") + 16, 4)
            started |= asked and battle[8] and not seat
            if started and not battle[8]:
                break
            if started and run.moves():
                split = run.program("split")
                assert tech != ICE_SWORD_II or not split or split >= widest, (split, widest)
                widest = max(widest, split)
                programmed += tech != ICE_SWORD_II or split > 0
                drawn += len(set(run.scrolls())) > 1
            oracle.run(1)
        assert programmed > 60, (checkpoint, hex(tech), "the effect did not run", programmed)
        # The frame on show is one behind the program's.
        assert drawn >= programmed - 2, (checkpoint, hex(tech), drawn, programmed)
        return f"{checkpoint} tech {tech:02X}: {drawn} of {programmed} frames move by the line"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=GAME)
    args = parser.parse_args()
    field.LAYOUT.update(OFFSETS)
    offsets = field.layout(args.rom)
    with ProcessPoolExecutor(4) as pool:
        runs = [pool.submit(cast, args.rom, offsets, *one) for one in CASTS]
        for run in runs:
            print(run.result())


if __name__ == "__main__":
    main()
