"""Read-only Marle follow-to-cutscene animation checks for the full replay.

Only named normal movers from the original Fair/Telepod scripts are checked.
Deliberate held assemblies, non-animating vectors, jumps and the initial bump
are outside those windows. Actual hardware OBJ pixels are decoded separately
from actor state and matched to the original ROM's walk/run assemblies.
"""

from __future__ import annotations

import hashlib
import struct

import toolpath  # noqa: F401
from emulator_test import symbol
from extract_events import read_rom, script, sprites
from world_movement_animation_route_test import HEIGHTS, WIDTHS, raster_key


MOVES = {
    (439, 0x255): "marle-regroup",
    (439, 0x296): "candy-approach",
    (439, 0x28C): "candy-return",
    (8, 0x171): "telepod-approach",
    (8, 0x17B): "telepod-departure",
}
REQUIRED = ("candy-approach", "telepod-approach")
# ARM DWARF: EventActor is 48 bytes with 4-byte alignment; EventThread has
# only 16-bit/8-bit members, 2-byte alignment and 34 bytes including its pad.
# A 4-byte-rounded thread stride reads a different field as the source PC.
THREAD_BYTES = 34


class CutsceneAnimationProbe:
    def __init__(self, symbols):
        self.rom = read_rom()
        self.palette_address = symbol(symbols, "palette_sprite")
        self.programs = {}
        for scene in (439, 8):
            header = self.rom[0x360000 + scene * 14 : 0x360000 + scene * 14 + 14]
            _, body = script.load_script(self.rom, int.from_bytes(header[8:10], "little"))
            self.programs[scene] = body
        for scene, pc in MOVES:
            assert self.programs[scene][pc] == 0x96, (scene, pc)
        self.animations = {action: sprites.build_anim(self.rom, 1, action) for action in (1, 6)}
        self.source_keys = {}
        self.previous = None
        self.last_snapshot = None
        self.followed = False
        self.follow_samples = 0
        self.checks = 0
        self.windows = {}

    def check(self, condition, message, observation=None):
        self.checks += 1
        if not condition:
            raise AssertionError(dict(message=message, observation=observation))

    def source_key(self, assembly):
        if assembly not in self.source_keys:
            pixels, _, width, _ = sprites.compose_frame(self.rom, 1, assembly)
            self.source_keys[assembly] = raster_key(
                {(i % width, i // width): ink for i, ink in enumerate(pixels) if ink}
            )
        return self.source_keys[assembly]

    def expected(self, action, facing, tick):
        steps = self.animations[action]
        # C0:C98D starts an action with an expired timer, so step 1 shows first.
        started = tick + (steps[0][1] if len(steps) > 1 else 0)
        phase = started % sum(duration for _, duration in steps)
        for frames, duration in steps:
            if phase < duration:
                return self.source_key(frames[facing])
            phase -= duration
        raise AssertionError("Original Marle animation has no terminating duration")

    def actual(self, oracle, row):
        # Each active PC owns a separate virtual source palette. Find the
        # native hardware row, then decode only Marle's actual hardware OBJ.
        slots = struct.unpack("<14I", oracle.read(self.palette_address, 56))
        if 0x10000 | row not in slots:
            return None
        palette = slots.index(0x10000 | row)
        vram = oracle.read(0x06010000, 32768)
        pixels = {}
        for a0, a1, a2, _ in struct.iter_unpack("<4H", oracle.read(0x07000000, 1024)):
            if a2 >> 12 != palette or (not a0 & 0x100 and a0 & 0x200):
                continue
            if a0 & 0x2100:
                raise AssertionError("Unexpected affine/8bpp field actor")
            shape, size = a0 >> 14, a1 >> 14
            assert shape < 3
            width, height = WIDTHS[shape][size], HEIGHTS[shape][size]
            ox, oy, base = a1 & 511, a0 & 255, a2 & 1023
            if ox >= 256:
                ox -= 512
            if oy >= 160:
                oy -= 256
            for y in range(height):
                for x in range(width):
                    sx = width - 1 - x if a1 & 0x1000 else x
                    sy = height - 1 - y if a1 & 0x2000 else y
                    tile = base + (sy // 8) * (width // 8) + sx // 8
                    byte = vram[tile * 32 + (sy & 7) * 4 + (sx & 7) // 2]
                    ink = byte >> ((sx & 1) * 4) & 15
                    if ink:
                        pixels.setdefault((ox + x, oy + y), ink)
        return raster_key(pixels)

    def observe(self, oracle, state):
        scene, snapshot = state[25], state[11]
        if snapshot == self.last_snapshot:
            return
        self.last_snapshot = snapshot
        if scene not in self.programs or state[5] == 5:
            self.previous = None
            return
        vm = oracle.opening(state)[31]
        index = 3 if scene == 439 else 4
        raw = oracle.read(vm + 0x4400 + index * 48, 48)
        if (
            int.from_bytes(raw[22:24], "little") != 1
            or not all(raw[i] for i in (25, 26, 28))
            or raw[27]
        ):
            self.previous = None
            return
        pc = int.from_bytes(oracle.read(vm + 0x5000 + index * THREAD_BYTES, 2), "little")
        body = self.programs[scene]
        if pc >= len(body):
            self.previous = None
            return  # A source D9/DA builtin has separate ownership.
        current = dict(
            scene=scene,
            snapshot=snapshot,
            ppu_frame=oracle.frame,
            pc=pc,
            opcode=body[pc],
            foot=list(struct.unpack_from("<hh", raw)),
            action=raw[29],
            mode=raw[30],
            moving=raw[33],
            facing=raw[24],
            tick=int.from_bytes(raw[36:38], "little"),
        )
        prior = self.previous
        self.previous = current
        translated = prior and prior["scene"] == scene and prior["foot"] != current["foot"]
        if body[pc] in (0xAF, 0xB0) and translated and current["action"] in (1, 6):
            self.follow_samples += 1
            self.followed = True
        label = MOVES.get((scene, pc))
        if not label or not (translated or current["moving"] == 2):
            return
        self.check(current["moving"] != 3, label + ": check excludes jumping", current)
        self.check(
            current["action"] in (1, 6) and current["mode"] == 0,
            label + ": normal scripted movement selects automatic walk/run",
            current,
        )
        window = self.windows.setdefault(
            label,
            dict(
                scene=scene,
                pc=pc,
                follows_ordinary_trail=self.followed,
                samples=[],
                rasters=set(),
                ticks=set(),
                matched_samples=0,
                phase_matched_samples=0,
            ),
        )
        window["ticks"].add(current["tick"])
        actual = self.actual(oracle, raw[43])
        source = {
            self.source_key(frames[current["facing"]])
            for frames, _ in self.animations[current["action"]]
        }
        matches = actual in source
        if matches:
            window["matched_samples"] += 1
            window["rasters"].add(actual)
        # Live actors can lead the displayed callback by a prepared frame.
        # Retain phase evidence while allowing source overlap masks to clip
        # an actor near another person; final checks require complete poses.
        phases = {
            self.expected(current["action"], current["facing"], max(0, current["tick"] - lag))
            for lag in range(3)
        }
        window["phase_matched_samples"] += int(actual in phases)
        window["samples"].append(
            dict(
                current,
                obj_raster=actual,
                source_walk_run=matches,
                source_phase_match=actual in phases,
            )
        )

    def finish(self):
        self.check(
            self.follow_samples >= 8,
            "Marle actually follows ordinary controller movement before the cutscenes",
        )
        for label in REQUIRED:
            self.check(label in self.windows, label + ": original scripted move was reached")
            window = self.windows[label]
            self.check(
                window["follows_ordinary_trail"], label + ": movement occurs after normal following"
            )
            self.check(
                len(window["ticks"]) >= 4, label + ": animation clock advances while translating"
            )
            self.check(
                len(window["rasters"]) >= 2,
                label + ": actual hardware OBJ changes between original walking/running poses",
                window,
            )
            self.check(
                window["phase_matched_samples"] >= 4,
                label + ": displayed poses follow original duration phases",
                window,
            )
        return dict(
            check_count=self.checks,
            ordinary_follow_samples=self.follow_samples,
            windows={
                name: dict(window, rasters=sorted(window["rasters"]), ticks=sorted(window["ticks"]))
                for name, window in self.windows.items()
            },
            source_rom_sha256=hashlib.sha256(self.rom).hexdigest(),
            source="Original Marle action tables/assemblies, native actor state and actual hardware OAM/VRAM",
            writes="Uninterrupted New Game/controller route; all game and graphics memory reads are read only",
        )
