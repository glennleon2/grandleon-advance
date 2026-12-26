"""Replay an SNES controller movie on the GBA port and report where they diverge.

The SNES oracle plays the movie from power-on with its library battery image,
so the original's own loader restores the save. At the first moment the player
has field control, that WRAM ($0100 location words, $7E:2000-2FFF and the 512
globals) becomes a native GBA save, which the port loads through its ordinary
Continue path. Nothing is written to either game's memory afterwards.

Every movie frame is given to both machines in lockstep. When the SNES regains
field control after a cutscene, dialogue or battle and the GBA has not, the GBA
alone continues, with A pulsed for dialogue and the battle menu, until it is
free in the same scene; those catch-up frames are reported. At every such boundary both
sides' scene, leader position, story counter, globals, inventory, gold and
party are compared. The report lists every difference and keeps screenshots of
both screens there.

    python tools/checks/movie_diff.py MOVIE.ctm [--out DIR] [--stop-on-divergence]

A difference is a lead, not a verdict: the port's battles, menus and dialogue
timing are its own, so a battle won differently or a choice answered by the
default can explain one. Read the first divergence first.
"""

from __future__ import annotations

import argparse
import ctypes as C
import json
from pathlib import Path
import struct

import toolpath  # noqa: F401
from cartridge import GAME_SYMBOLS
from checkpoints import DEFAULT_NAMES, PAYLOAD, load_catalog
from early_scene_test import records
from gba_oracle import GbaOracle
import snes_movie

ROOT = Path(__file__).resolve().parents[2]
WORLD_FIRST, WORLD_LAST = 0x1F0, 0x1F7
# SNES JOY1 bits -> GBA buttons. X opens the field menu, as L/Start do on GBA.
GBA_KEYS = {
    "A": 1,
    "B": 2,
    "SELECT": 4,
    "START": 8,
    "RIGHT": 16,
    "LEFT": 32,
    "UP": 64,
    "DOWN": 128,
    "R": 256,
    "L": 512,
    "X": 512,
    "Y": 2,
}
GBA_A = 1
POSITION_TOLERANCE = 16
STABLE_FRAMES = 8  # a fade can hand control back for a frame or two


def ct_text(raw):
    out = ""
    for byte in raw:
        if 0xA0 <= byte <= 0xB9:
            out += chr(65 + byte - 0xA0)
        elif 0xBA <= byte <= 0xD3:
            out += chr(97 + byte - 0xBA)
        elif 0xD4 <= byte <= 0xDD:
            out += chr(48 + byte - 0xD4)
        else:
            break
    return out


def word(ram, address):
    return ram[address] | ram[address + 1] << 8


def leader_position(low, scene, objects):
    """Field: the leader's 12.4 feet; world: the world leader object."""
    if WORLD_FIRST <= scene <= WORLD_LAST:
        for base in range(0, 0x500):
            if word(objects, base) == 0x3404:
                return word(objects, base + 0x14), word(objects, base + 0x18)
        return None
    lead = low[0x197]
    if lead >= 0x80:
        return None
    return word(objects, 0xB00 + lead) >> 4, (word(objects, 0xB80 + lead) + 1) >> 4


class SnesSide:
    def __init__(self, movie):
        self.movie = movie
        self.oracle = snes_movie.start_oracle(movie)
        self.base = self.oracle.lib.retro_get_memory_data(2)

    def ram(self, address, count):
        return C.string_at(self.base + address, count)

    def signature(self):
        low = self.ram(0, 0x200)
        return dict(
            scene=word(low, 0x100) & 0x3FF,
            control=low[0x11F],
            battle=low[0x117] & 1,
            dialogue=low[0x129],
        )

    def free(self, sig):
        return sig["control"] == 1 and not sig["battle"] and not sig["dialogue"] and self.visible()

    def visible(self):
        """A scene change hands control back on a black screen; that is no boundary."""
        video = self.oracle.video
        if not video:
            return False
        width, height, pitch, raw = video
        return any(
            raw[y * pitch : y * pitch + width * 2].strip(bytes(1)) for y in range(8, height - 8, 16)
        )

    def snapshot(self):
        low = self.ram(0, 0x200)
        scene = word(low, 0x100) & 0x3FF
        objects = self.ram(0xD00, 0xD00)
        return snapshot(
            scene,
            low,
            leader_position(low, scene, objects),
            self.ram(0x10000, 0x200),
            self.ram(0x2000, 0x1000),
        )

    def step(self):
        snes_movie.step(self.oracle, self.movie.buttons(self.oracle.frame))


def snapshot(scene, low, position, globals_, bank):
    return dict(
        scene=scene,
        position=position,
        story=globals_[0],
        globals=bytes(globals_),
        inventory=bytes(bank[0x400:0x600]),
        gold=bank[0xC53] | bank[0xC54] << 8 | bank[0xC55] << 16,
        party=list(bank[0x980:0x983]),
    )


def era_for(scene, previous):
    if WORLD_FIRST <= scene <= WORLD_LAST:
        return scene - WORLD_FIRST
    if WORLD_FIRST <= previous <= WORLD_LAST:
        return previous - WORLD_FIRST
    rows = [row for row in load_catalog() if row["scene"] == scene]
    return rows[0]["era"] if rows else 0


def native_battery(snes):
    """A native file1 save holding the SNES's restored state."""
    low = snes.ram(0, 0x200)
    scene = word(low, 0x100) & 0x3FF
    position = leader_position(low, scene, snes.ram(0xD00, 0xD00))
    lead = low[0x197]
    body = bytearray(PAYLOAD)
    struct.pack_into("<HHH", body, 0, scene, *position)
    body[6] = snes.ram(0x1600 + lead, 1)[0] & 3 if lead < 0x80 else 1
    body[24:26] = low[0x105:0x107]
    body[26:29] = low[0x107:0x10A]
    body[29] = low[0x155] or 1
    body[30] = low[0x1F8]
    body[31] = era_for(scene, word(low, 0x105) & 0x1FF)
    body[32:544] = snes.ram(0x10000, 0x200)
    names = snes.ram(0x2C23, 48)
    for index in range(8):
        text = ct_text(names[index * 6 : index * 6 + 6]) if index < 8 else ""
        body[544 + index * 8 : 552 + index * 8] = (
            (text or DEFAULT_NAMES[index]).encode("ascii")[:8].ljust(8, b"\0")
        )
    body[608:PAYLOAD] = snes.ram(0x2000, 0x1000)
    header = bytearray(24)
    header[:4] = b"CTAS"
    struct.pack_into("<HHI", header, 4, 2, PAYLOAD, 1)
    struct.pack_into("<I", header, 16, 0xFFFFFFFE)
    header[20] = 0xA5
    digest = 2166136261
    for part in (header[:12], body):
        for byte in part:
            digest = ((digest ^ byte) * 16777619) & 0xFFFFFFFF
    struct.pack_into("<I", header, 12, digest)
    battery = bytearray(b"\xff" * 32768)
    battery[:24] = header
    battery[24 : 24 + PAYLOAD] = body
    if len(records(bytes(battery))) != 1:
        raise AssertionError("Converted save failed the native journal codec")
    return bytes(battery)


class GbaSide:
    def __init__(self, battery, directory, symbols=GAME_SYMBOLS):
        from emulator_test import symbol

        self.oracle = GbaOracle(directory=directory)
        self.boot_address = symbol(symbols, "g_boot_debug")
        self.oracle.load_battery_save(battery)
        for _ in range(256):
            try:
                self.oracle.state()
                break
            except RuntimeError:
                self.oracle._run_one()
        for _ in range(180):
            if struct.unpack("<16I", self.oracle.read(self.boot_address, 64))[1] == 7:
                break
            self.oracle.tick(8, 8)
        else:
            raise AssertionError("GBA title did not reach Continue")
        self.oracle.tick(0)
        self.oracle.tick(GBA_A)
        self.oracle.tick(0, 16)
        self.vm = self.oracle.opening()[31]

    def step(self, keys):
        """One game update holding exactly these keys (no release frame)."""
        o = self.oracle
        o.keys = keys
        before = o.state()[11]
        try:
            for _ in range(4096):
                o._run_one()
                if o.state()[11] != before:
                    return
        finally:
            o.keys = 0
        raise TimeoutError("GBA stopped advancing game updates")

    def signature(self):
        state = self.oracle.state()
        low = self.oracle.read(self.vm, 0x200)
        return dict(
            scene=state[25],
            control=low[0x11F],
            battle=int(state[5] == 5),
            dialogue=int(bool(state[28] & 256)),
            fault=state[26],
        )

    def free(self, sig):
        return sig["control"] == 1 and not sig["battle"] and not sig["dialogue"]

    def snapshot(self):
        state = self.oracle.state()
        low = self.oracle.read(self.vm, 0x200)
        return snapshot(
            state[25],
            low,
            (state[6], state[7]),
            self.oracle.read(self.vm + 0x4000, 0x200),
            self.oracle.read(self.vm + 0x2000, 0x1000),
        )


def gba_state(oracle, path):
    """The emulator state, for inspecting this boundary on the same build."""
    lib = oracle.lib
    lib.retro_serialize_size.restype = C.c_size_t
    lib.retro_serialize.argtypes = [C.c_void_p, C.c_size_t]
    lib.retro_serialize.restype = C.c_bool
    size = lib.retro_serialize_size()
    buffer = C.create_string_buffer(size)
    if lib.retro_serialize(buffer, size):
        path.write_bytes(buffer.raw)


def gba_keys(snes_mask):
    keys = 0
    for name in snes_movie.names(snes_mask):
        keys |= GBA_KEYS.get(name, 0)
    return keys


def compare(snes, gba):
    differences = []
    for key in ("scene", "story", "gold", "party"):
        if snes[key] != gba[key]:
            differences.append(dict(field=key, snes=snes[key], gba=gba[key]))
    if snes["position"] and gba["position"]:
        dx, dy = (abs(a - b) for a, b in zip(snes["position"], gba["position"]))
        if snes["scene"] == gba["scene"] and max(dx, dy) > POSITION_TOLERANCE:
            differences.append(
                dict(field="position", snes=snes["position"], gba=list(gba["position"]))
            )
    flags = [
        dict(offset=f"0x{i:03X}", snes=a, gba=b)
        for i, (a, b) in enumerate(zip(snes["globals"], gba["globals"]))
        if a != b and i
    ]
    if flags:
        differences.append(dict(field="globals", bytes=flags))
    items = [
        dict(
            slot=i,
            snes=[snes["inventory"][i], snes["inventory"][i + 256]],
            gba=[gba["inventory"][i], gba["inventory"][i + 256]],
        )
        for i in range(256)
        if (snes["inventory"][i], snes["inventory"][i + 256])
        != (gba["inventory"][i], gba["inventory"][i + 256])
    ]
    if items:
        differences.append(dict(field="inventory", slots=items))
    return differences


def settle_gba(gba, target_scene, limit):
    """Let a cutscene, dialogue or battle finish: A for text and the battle menu.

    Stops at the first stretch of STABLE_FRAMES free frames, in any scene, so a
    port that skips or adds an event shows as a scene difference here instead
    of running on through later ones.
    """
    stable = 0
    for frame in range(limit):
        sig = gba.signature()
        if sig["fault"]:
            return sig, frame
        stable = stable + 1 if gba.free(sig) else 0
        if stable >= STABLE_FRAMES or (
            stable and sig["scene"] == target_scene and frame == stable - 1
        ):
            return sig, frame
        pulse = (sig["dialogue"] and frame % 8 == 0) or (sig["battle"] and frame % 15 == 0)
        gba.step(GBA_A if pulse else 0)
    return gba.signature(), limit


def run(movie_path, out, stop_on_divergence=False, trace=None):
    movie = snes_movie.Movie(movie_path)
    out.mkdir(parents=True, exist_ok=True)
    snes = SnesSide(movie)
    # The movie's own title inputs load the save; wait for field control.
    while snes.oracle.frame < movie.length:
        sig = snes.signature()
        if (
            snes.free(sig)
            and sig["scene"] not in (0, 0x1B1)
            and snes.oracle.frame > 1600
            and snes.snapshot()["position"]
        ):
            break
        snes.step()
    for _ in range(30):
        snes.step()
    anchor = snes.snapshot()
    gba = GbaSide(native_battery(snes), out / "gba-frontend")
    report = dict(
        movie=str(movie_path),
        header=movie.header[:3],
        anchor_frame=snes.oracle.frame,
        boundaries=[],
    )

    def record(label, snes_snap, gba_snap, frames):
        differences = compare(snes_snap, gba_snap)
        index = len(report["boundaries"])
        if differences:
            snes.oracle.save(out / f"{index:03d}-snes")
            gba.oracle.screenshot(out / f"{index:03d}-gba.png")
            gba_state(gba.oracle, out / f"{index:03d}-gba.state")
        report["boundaries"].append(
            dict(
                label=label,
                snes_frame=snes.oracle.frame,
                gba_frames=frames,
                scene=snes_snap["scene"],
                story=snes_snap["story"],
                differences=differences,
            )
        )
        print(
            f"{index:03d} {label:<9} frame {snes.oracle.frame:6d} scene {snes_snap['scene']:3d} "
            f"story {snes_snap['story']:3d} differences {len(differences)}",
            flush=True,
        )
        return differences

    def trace_frame(keys):
        # --trace FROM:TO: both machines' leader, scene and state each frame.
        if trace and trace[0] <= snes.oracle.frame < trace[1]:
            s, g = snes.snapshot(), gba.snapshot()
            ss, gs = snes.signature(), gba.signature()
            print(
                f"{snes.oracle.frame:6d} keys {'+'.join(snes_movie.names(keys)) or '-':9s} "
                f"snes {s['scene']:3d} {s['position']} c{ss['control']} d{ss['dialogue']} | "
                f"gba {g['scene']:3d} {g['position']} c{gs['control']} d{gs['dialogue']}",
                flush=True,
            )

    differences = record("continue", anchor, gba.snapshot(), 0)
    while snes.oracle.frame < movie.length and not (differences and stop_on_divergence):
        # Free stretch: the same pads on both, frame for frame.
        while snes.oracle.frame < movie.length and snes.free(snes.signature()):
            trace_frame(movie.buttons(snes.oracle.frame))
            gba.step(gba_keys(movie.buttons(snes.oracle.frame)))
            snes.step()
        if snes.oracle.frame >= movie.length:
            break
        # Controlled stretch: the SNES plays its inputs to the next free frame.
        start, stable, gba_stable, gba_free_at = snes.oracle.frame, 0, 0, None
        while snes.oracle.frame < movie.length and stable < STABLE_FRAMES:
            stable = stable + 1 if snes.free(snes.signature()) else 0
            gba_stable = gba_stable + 1 if gba.free(gba.signature()) else 0
            if gba_free_at is None and gba_stable >= STABLE_FRAMES:
                gba_free_at = snes.oracle.frame
            # Once the GBA is free it waits for the SNES, as a player would:
            # the movie's presses here belong to the SNES's cutscene.
            trace_frame(movie.buttons(snes.oracle.frame))
            gba.step(0 if gba_free_at is not None else gba_keys(movie.buttons(snes.oracle.frame)))
            snes.step()
        early = snes.oracle.frame - gba_free_at if gba_free_at is not None else None
        target = snes.signature()["scene"]
        sig, frames = settle_gba(gba, target, max(3000, 3 * (snes.oracle.frame - start)))
        if sig["fault"]:
            state = gba.oracle.state()
            report["fault"] = dict(
                gba.oracle.status(),
                opcode=f"{(state[26] >> 8) & 255:02X}",
                actor=(state[26] >> 16) & 255,
                pc=f"{state[29]:04X}",
            )
            gba.oracle.screenshot(out / "fault-gba.png")
            gba_state(gba.oracle, out / "fault-gba.state")
            snes.oracle.save(out / "fault-snes")
            print("GBA event VM fault", report["fault"], flush=True)
            break
        label = "free" if gba.free(sig) else "timeout"
        differences = record(label, snes.snapshot(), gba.snapshot(), frames)
        # Pacing: positive = the GBA regained control this many frames before
        # the SNES; the catch-up frames above measure the opposite.
        report["boundaries"][-1]["gba_free_early"] = early
        if label == "timeout" and stop_on_divergence:
            break
    report["divergent_boundaries"] = sum(1 for b in report["boundaries"] if b["differences"])
    (out / "report.json").write_text(json.dumps(report, indent=1))
    snes.oracle.close()
    gba.oracle.close()
    return report


def main():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("movie", type=Path)
    parser.add_argument("--out", type=Path)
    parser.add_argument("--stop-on-divergence", action="store_true")
    parser.add_argument("--trace", help="FROM:TO SNES frames to log both machines frame by frame")
    args = parser.parse_args()
    out = args.out or ROOT / "build/movie-diff" / args.movie.stem
    trace = tuple(int(v) for v in args.trace.split(":")) if args.trace else None
    report = run(args.movie, out, args.stop_on_divergence, trace)
    print(
        json.dumps(
            dict(
                boundaries=len(report["boundaries"]),
                divergent=report["divergent_boundaries"],
                report=str(out / "report.json"),
            )
        )
    )


if __name__ == "__main__":
    main()
