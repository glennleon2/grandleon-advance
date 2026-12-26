"""Verify restored world walking on the actual ARM cartridge and native OBJ.

A checksummed FRAM entry fixture cold-boots in the original600AD property
grid. Thereafter only controller input is supplied. Actor state, OAM and VRAM
are read only; each displayed miniature raster is compared to the twelve
original SNES assemblies extracted directly from the verified ROM.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import struct

import toolpath  # noqa: F401
from cartridge import GAME_SYMBOLS
from roms import snes_rom
from early_scene_test import A, SceneFixture, SceneProbe, prepare_save
from emulator_test import ROOT, emulator_lock, symbol
import extract_opening_assets as opening
from gba_oracle import GbaOracle


WIDTHS = ((8, 16, 32, 64), (16, 32, 32, 64), (8, 8, 16, 32))
HEIGHTS = ((8, 16, 32, 64), (8, 8, 16, 32), (16, 32, 32, 64))
DIRECTIONS = ((64, "up"), (128, "down"), (32, "left"), (16, "right"))


def raster_key(pixels):
    """Ignore transparent outer padding, preserving every opaque source pixel."""
    if not pixels:
        return None
    x0, y0 = min(x for x, _ in pixels), min(y for _, y in pixels)
    x1, y1 = max(x for x, _ in pixels), max(y for _, y in pixels)
    body = bytes(pixels.get((x, y), 0) for y in range(y0, y1 + 1) for x in range(x0, x1 + 1))
    return (x1 - x0 + 1, y1 - y0 + 1, hashlib.sha256(body).hexdigest())


def miniature_obj(oracle):
    """Decode actual non-window world OBJ pixels from hardware OAM/VRAM."""
    vram = oracle.read(0x06010000, 32768)
    pixels, objects = {}, []
    for index, (a0, a1, a2, _) in enumerate(
        struct.iter_unpack("<4H", oracle.read(0x07000000, 1024))
    ):
        if (not a0 & 0x100 and a0 & 0x200) or a2 >> 12 >= 14:
            continue
        if a0 & 0x100 or a0 & 0x2000:
            raise AssertionError("Unexpected affine or8bpp world miniature")
        shape, size = a0 >> 14, a1 >> 14
        if shape >= 3:
            raise AssertionError("Invalid native OBJ shape")
        width, height = WIDTHS[shape][size], HEIGHTS[shape][size]
        ox, oy = a1 & 511, a0 & 255
        if ox >= 256:
            ox -= 512
        if oy >= 160:
            oy -= 256
        base = a2 & 1023
        objects.append(
            dict(index=index, x=ox, y=oy, width=width, height=height, tile=base, palette=a2 >> 12)
        )
        for y in range(height):
            for x in range(width):
                sx = width - 1 - x if a1 & 0x1000 else x
                sy = height - 1 - y if a1 & 0x2000 else y
                tile = base + (sy // 8) * (width // 8) + sx // 8
                byte = vram[tile * 32 + (sy & 7) * 4 + (sx & 7) // 2]
                ink = byte >> ((sx & 1) * 4) & 15
                if ink:
                    pixels.setdefault((ox + x, oy + y), ink)
    return raster_key(pixels), objects


def actor(oracle):
    vm = oracle.opening()[31]
    raw = oracle.read(vm + 0x4400, 48)
    x, y = struct.unpack_from("<hh", raw)
    return dict(
        foot=[x, y],
        sprite=int.from_bytes(raw[22:24], "little"),
        facing=raw[24],
        visible=raw[25],
        defined=raw[26],
        animation=raw[29],
        mode=raw[30],
        leg=raw[31],
        tick=int.from_bytes(raw[36:38], "little"),
    )


def step(oracle, keys):
    """Supply exactly one snapshot-counted controller update, without flush."""
    before = oracle.state()[11]
    oracle.keys = keys
    for _ in range(128):
        oracle._run_one()
        if oracle.state()[11] != before:
            return oracle.state()
    raise AssertionError("No native update while walking on the world map")


def run(base_save):
    seed = Path(base_save).read_bytes()
    original = opening.miniature_crono(opening.read_rom())
    source_keys = []
    for frame in original["frames"]:
        pixels = {
            (x, y): frame[y * original["width"] + x]
            for y in range(original["height"])
            for x in range(original["width"])
            if frame[y * original["width"] + x]
        }
        source_keys.append(raster_key(pixels))
    checks, cases, captures = [], [], []

    def check(condition, message):
        if not condition:
            raise AssertionError(message)
        checks.append(message)

    with emulator_lock(wait_seconds=60):
        symbols = GAME_SYMBOLS
        boot = symbol(symbols, "g_boot_debug")
        for facing, (keys, name) in enumerate(DIRECTIONS):
            fixture = SceneFixture(
                "world-walk-" + name, 497, 408, 288, facing=1, previous_scene=114, era=1
            )
            prepared, provenance = prepare_save(seed, fixture)
            with GbaOracle() as oracle:
                oracle.load_battery_save(prepared)
                probe = SceneProbe(oracle, boot)
                probe.start_menu()
                oracle.tick(A)
                oracle.tick(0, 3)
                check(
                    probe.clean()[25] == 497, name + ": ordinary Continue enters the original world"
                )
                before = probe.clean()[6:8]
                allowed_frames = {frames[facing] for frames, _ in original["animations"][1]}
                allowed = {source_keys[frame] for frame in allowed_frames}
                seen, trace, action_ticks = set(), [], 0
                for update in range(32):
                    state = step(oracle, keys)
                    probe.clean()
                    lead = actor(oracle)
                    actual, objects = miniature_obj(oracle)
                    action_ticks += lead["animation"] == 1
                    if update >= 3:
                        check(
                            lead["animation"] == 1 and lead["mode"] == 0,
                            name
                            + f"/update{update}: world actor selects the actual walking action",
                        )
                        check(
                            lead["facing"] == facing,
                            name + f"/update{update}: miniature faces the controller direction",
                        )
                        check(
                            actual in allowed,
                            name
                            + f"/update{update}: actual OBJ pixels match an original walk assembly",
                        )
                    if actual in allowed and actual not in seen:
                        path = (
                            ROOT / "build/previews" / f"emulator-world-walk-{name}-{len(seen)}.png"
                        )
                        oracle.screenshot(path)
                        captures.append(
                            dict(
                                direction=name,
                                update=update,
                                path=str(path),
                                source_frames=[
                                    i for i, key in enumerate(source_keys) if key == actual
                                ],
                            )
                        )
                        seen.add(actual)
                    trace.append(
                        dict(
                            update=update,
                            snapshot=state[11],
                            position=list(state[6:8]),
                            actor=lead,
                            obj_raster=actual,
                            objects=objects,
                        )
                    )
                oracle.keys = 0
                check(
                    action_ticks >= 29,
                    name + ": walking stays active throughout the movement cycle",
                )
                check(
                    seen == allowed,
                    name + ": both original leg poses and the center pose appear in native VRAM",
                )
                check(
                    oracle.state()[6:8] != before,
                    name + ": ordinary controller input changes world position",
                )
                for _ in range(12):
                    step(oracle, 0)
                lead = actor(oracle)
                check(
                    lead["animation"] == 0 and lead["tick"] == 0 and lead["facing"] == facing,
                    name
                    + ": releasing direction finishes the current tile and restores directional idle",
                )
                idle, _ = miniature_obj(oracle)
                expected_idle = source_keys[original["animations"][0][0][0][facing]]
                check(
                    idle == expected_idle,
                    name + ": stopped OBJ pixels match the original directional standing assembly",
                )
                for _ in range(16):
                    step(oracle, 0)
                check(
                    miniature_obj(oracle)[0] == idle,
                    name + ": standing remains still rather than cycling walking legs",
                )
                cases.append(
                    dict(
                        direction=name,
                        fixture=provenance,
                        trace=trace,
                        unique_walk_rasters=len(seen),
                        stopped_actor=lead,
                    )
                )
                identity = oracle.system

        prepared, provenance = prepare_save(
            seed,
            SceneFixture("world-blocked-right", 497, 336, 160, facing=1, previous_scene=114, era=1),
        )
        with GbaOracle() as oracle:
            oracle.load_battery_save(prepared)
            probe = SceneProbe(oracle, boot)
            probe.start_menu()
            oracle.tick(A)
            oracle.tick(0, 3)
            before = probe.clean()[6:8]
            for _ in range(32):
                step(oracle, 16)
            oracle.keys = 0
            lead = actor(oracle)
            check(
                oracle.state()[6:8] == before,
                "Original world terrain refuses the blocked rightward8px step",
            )
            check(
                lead["animation"] == 0 and lead["tick"] == 0 and lead["facing"] == 3,
                "A blocked world step faces the obstacle while retaining the original standing pose",
            )
            check(
                miniature_obj(oracle)[0] == source_keys[original["animations"][0][0][0][3]],
                "Blocked world OBJ pixels match the original right-facing idle assembly",
            )
            cases.append(dict(direction="blocked-right", fixture=provenance, actor=lead))
        report = dict(
            passed=True,
            checks=checks,
            check_count=len(checks),
            cases=cases,
            captures=captures,
            rom_sha256=identity["rom_sha256"],
            source_rom_sha256=hashlib.sha256(snes_rom().read_bytes()).hexdigest(),
            source_files={
                name: dict(
                    sha256=hashlib.sha256((ROOT / name).read_bytes()).hexdigest(),
                    modified_ns=(ROOT / name).stat().st_mtime_ns,
                )
                for name in ("src/world/world.c", "src/render/render.c", "tests/test_world.c")
            },
            source="Direct source C3:E000 miniature descriptors, original graphics, actual ARM state and hardware OAM/VRAM",
            writes="Checksummed frontend FRAM mounts before boot and ordinary controller input only; no live memory writes",
        )
        path = ROOT / "build/world-movement-animation-test-report.json"
        path.write_text(json.dumps(report, indent=2) + "\n")
        print(
            json.dumps(
                dict(
                    passed=True,
                    checks=len(checks),
                    report=str(path),
                    rom_sha256=identity["rom_sha256"],
                )
            )
        )
        return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--base-save", type=Path, default=ROOT / "build/test-fixtures/three-files.fram"
    )
    run(parser.parse_args().base_save)
