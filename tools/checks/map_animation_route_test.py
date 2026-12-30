"""Read-only mGBA checks for shared water/flame animation and Magus graphics.

Only battery entry fixtures are prepared. Continue, map loading, animation,
menus and display DMA run on ARM; live game/video memory is never patched.
"""

import argparse
import hashlib
import json
import struct
from pathlib import Path
import toolpath  # noqa: F401
from cartridge import GAME
from checkpoints import prepare_named_save, SceneFixture
from early_scene_test import prepare_save, SceneProbe
from emulator_test import ROOT, emulator_lock, symbol
from gba_oracle import GbaOracle
from field_palette import frame_at
from field_tiles import records as tile_records
from test_gba_video import NativeVideo
from stack_probe import stack_usage
import extract_opening_assets as opening


def phase(durations, tick):
    tick %= sum(durations)
    for i, d in enumerate(durations):
        if tick < d:
            return i
        tick -= d
    raise AssertionError("Invalid tile timeline")


def tile_phases(rom, sid, ticks):
    """FD:E022 selects the pre-increment frame for each four-tick slot."""
    programs = list(tile_records(rom, rom[0x360001 + sid * 14] & 63))
    clocks, shown = [0] * 12, [0] * 12
    history = [tuple(shown)]
    for tick in range(1, ticks + 1):
        for slot, _, rates, _ in programs:
            if tick % 4 != (2 if slot >= 6 else 0):
                continue
            shown[slot] = (clocks[slot] >> 9) & 7
            clocks[slot] += rates[shown[slot] % len(rates)]
        history.append(tuple(shown))
    return history


def patch_frame(phases, drivers, first_count, frames):
    index = phases[drivers[0] - 1] % first_count
    if drivers[1]:
        index += phases[drivers[1] - 1] * first_count
    return index % frames


def pixel(oracle, x, y):
    _, _, pitch, raw = oracle.video
    if oracle.pixel_format == 1:
        b, g, r = raw[y * pitch + x * 4 : y * pitch + x * 4 + 3]
        return (r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10)
    value = int.from_bytes(raw[y * pitch + x * 2 : y * pitch + x * 2 + 2], "little")
    if oracle.pixel_format == 2:
        return ((value >> 11) & 31) | ((value >> 6 & 31) << 5) | ((value & 31) << 10)
    return ((value >> 10) & 31) | (value & 0x3E0) | ((value & 31) << 10)


def source_pixel(scene, x, y, phases):
    main = sub = None
    owner = 0
    for bg, priority in [(2, 0), (1, 0), (0, 0), (1, 1), (0, 1), (2, 1)]:
        if not scene["layers"][bg]:
            continue
        g = scene["gba_group_of"][bg]
        chips, metas, _ = scene["gba_groups"][g]
        tile = scene["layers"][bg][
            (y // 16 % scene["heights"][bg]) * scene["widths"][bg] + x // 16 % scene["widths"][bg]
        ]
        ci, base, fx, fy, p = metas[tile][(y // 8 % 2) * 2 + x // 8 % 2]
        if ci == 65535 or int(p) != priority:
            continue
        animation = scene["tile_animations"].get((g, ci))
        art = (
            animation[0][phases[animation[2][0] - 1] % len(animation[0])]
            if animation
            else chips[ci]
        )
        if art is None:
            continue
        px = 7 - x % 8 if fx else x % 8
        py = 7 - y % 8 if fy else y % 8
        value = art[py * 8 + px]
        if not value:
            continue
        color = scene["cgram"][base + value]
        if scene["main_layers"] & (1 << bg):
            main = color
            owner = 1 << bg
        if scene["sub_layers"] & (1 << bg):
            sub = color
    if main is None:
        return sub or 0
    if sub is not None and owner & scene["effect_flags"] & 7:
        return opening.blend_color(main, sub, scene["effect_flags"])
    return main


def run(cartridge=GAME):
    checks = []
    cases = []

    def check(ok, label):
        if not ok:
            raise AssertionError(label)
        checks.append(label)

    NativeVideo.setUpClass()
    catalog = NativeVideo.data("ct_gba_scenes")
    manifests = json.loads((ROOT / "build/generated/opening-assets-manifest.json").read_text())[
        "scenes"
    ]
    palette_data = json.loads((ROOT / "build/generated/field-animation-manifest.json").read_text())
    rom = opening.read_rom()
    seed, _ = prepare_named_save("magus-lair")
    symbols = cartridge.with_suffix(".sym")
    definitions = [
        ("canyon-water", 112, 400, 176, 12),
        ("magus-candles", 166, 128, 160, 138),
        ("magus-chests", 169, 128, 560, 138),
        ("forest-shadow", 282, 200, 112, 115),
    ]
    with emulator_lock(wait_seconds=60):
        for label, sid, x, y, story in definitions:
            save, provenance = prepare_save(
                seed, SceneFixture(label, sid, x, y, story=story, era=1)
            )
            with GbaOracle(
                rom=cartridge, directory=ROOT / "build/oracle" / ("map-animation-" + label)
            ) as o:
                o.load_battery_save(save)
                probe = SceneProbe(o, symbol(symbols, "g_boot_debug"))
                probe.start_menu()
                o.tick(1)
                o.tick(0, 40)
                check(probe.clean()[25] == sid, label + ": original field initializer completes")
                index = next(i for i, s in enumerate(manifests) if s["id"] == sid)
                native = catalog[index]
                tracks = NativeVideo.data(native[15]) if native[16] else []
                program = palette_data["programs"][
                    manifests[index]["palette_animation"]["selector"]
                ]["tracks"]
                anim_at = symbol(symbols, "g_background_animation_debug")
                present_at = symbol(symbols, "g_present_debug")
                costs_at = symbol(symbols, "g_frame_costs")
                previous = {}
                changed = set()
                palette_seen = set()
                captures = []
                max_work = max_render = max_irq = max_total = max_gap = 0
                phases = tile_phases(rom, sid, 512)
                for visit in range(96):
                    o.tick(0)
                    probe.clean()
                    clock = struct.unpack("<4I", o.read(anim_at, 16))[0]
                    actual = struct.unpack("<128H", o.read(0x05000000, 256))
                    for ti, t in enumerate(program):
                        allowed = [
                            t["colors"][frame_at(t, max(0, clock - lag))] for lag in (0, 1, 2)
                        ]
                        colors = list(actual[t["first"] : t["first"] + t["count"]])
                        check(
                            colors in allowed,
                            f"{label}/{visit}/palette{ti}: source timeline matches actual CGRAM",
                        )
                    if program:
                        palette_seen.add(
                            tuple(
                                actual[i]
                                for t in program
                                for i in range(t["first"], t["first"] + t["count"])
                            )
                        )
                    for ti, (
                        data,
                        dest,
                        durations,
                        count,
                        frames,
                        drivers,
                        first_count,
                    ) in enumerate(tracks):
                        words = NativeVideo.data(data)
                        targets = NativeVideo.data(dest)
                        durations = NativeVideo.data(durations)
                        actual_tiles = b"".join(o.read(0x06000000 + d * 32, 32) for d in targets)
                        allowed = []
                        for lag in (0, 1, 2):
                            tick = max(0, clock - lag)
                            if drivers[0]:
                                frame = patch_frame(phases[tick], drivers, first_count, frames)
                            else:
                                frame = phase(durations, tick)
                            allowed.append(
                                b"".join(
                                    struct.pack("<I", w)
                                    for w in words[frame * count * 8 : (frame + 1) * count * 8]
                                )
                            )
                        check(
                            actual_tiles in allowed,
                            f"{label}/{visit}/tiles{ti}: source frame matches actual VRAM",
                        )
                        digest = hashlib.sha256(actual_tiles).hexdigest()
                        if ti in previous and previous[ti] != digest:
                            changed.add(ti)
                        previous[ti] = digest
                    if visit in (16, 20, 24, 28):
                        path = ROOT / "build/previews" / f"map-animation-{label}-{visit}.png"
                        o.screenshot(path)
                        captures.append(str(path))
                    serial, _, gap, _ = struct.unpack("<4I", o.read(present_at, 16))
                    work, logic, render, irq, context = struct.unpack(
                        "<5I", o.read(costs_at + (serial & 31) * 20, 20)
                    )
                    check(
                        context & 65535 == sid,
                        label + ": frame cost belongs to the displayed source map",
                    )
                    max_work = max(max_work, work)
                    max_render = max(max_render, render)
                    max_irq = max(max_irq, irq)
                    max_total = max(max_total, work + irq)
                    max_gap = max(max_gap, gap)
                if program and sid != 282:
                    check(
                        len(palette_seen) > 4,
                        label + ": water palette visibly advances through distinct phases",
                    )
                if tracks:
                    check(len(changed) == len(tracks), label + ": every flame/tile track advances")
                check(max_total <= 280896, label + ": animation and audio fit one GBA video frame")
                check(
                    max_gap == 1, label + ": every steady field display commits at the next VBlank"
                )
                if sid == 169:
                    reference = opening.field_data(rom, sid, False)
                    cx, cy = o.opening()[10:12]
                    matched = 0
                    # Both closed chests. Their source pixels were obscured by
                    # the secondary lighting layer before the shared fix.
                    for name, left, top, width, height in [
                        ("chest-left", 64, 544, 16, 16),
                        ("chest-right", 192, 544, 16, 16),
                        ("candlepost-left", 80, 512, 16, 24),
                        ("candlepost-right", 176, 512, 16, 24),
                    ]:
                        for wy in range(top, top + height):
                            for wx in range(left, left + width):
                                sx, sy = wx - cx, wy - cy
                                if not (0 <= sx < 240 and 0 <= sy < 160):
                                    continue
                                expected = [
                                    source_pixel(reference, wx, wy, phases[max(0, clock - lag)])
                                    for lag in (0, 1, 2)
                                ]
                                actual = pixel(o, sx, sy)
                                check(
                                    actual in expected,
                                    f"Magus {name} pixel{wx},{wy}: actual {actual:04X} matches original graphics {expected}",
                                )
                                matched += 1
                    check(
                        matched >= 1280,
                        "Magus: both original chests and candlepost bases are on screen",
                    )
                if sid == 282:
                    reference = opening.field_data(rom, sid, False)
                    cx, cy = o.opening()[10:12]
                    for visit in range(24):
                        o.tick(0)
                        clock = struct.unpack("<4I", o.read(anim_at, 16))[0]
                        for y in range(24, 152, 4):
                            for x in range(0, 48, 4):
                                expected = {
                                    source_pixel(
                                        reference, x + cx, y + cy, phases[max(0, clock - lag)]
                                    )
                                    for lag in (0, 1, 2)
                                }
                                check(
                                    pixel(o, x, y) in expected,
                                    f"forest shadow {visit}/{x}/{y} follows source pixels",
                                )
                if sid == 112:
                    o.tick(8)
                    o.tick(0, 4)
                    before = struct.unpack("<4I", o.read(anim_at, 16))[0]
                    o.tick(0, 32)
                    check(
                        struct.unpack("<4I", o.read(anim_at, 16))[0] == before,
                        "Menu pauses the shared map animation clock",
                    )
                    o.tick(2)
                    o.tick(0, 4)
                    check(
                        struct.unpack("<4I", o.read(anim_at, 16))[0] > before,
                        "Closing the menu resumes the retained water phase",
                    )
                check(o.battery_save() == save, label + ": every prepared FRAM byte is unchanged")
                cases.append(
                    dict(
                        label=label,
                        scene=sid,
                        tile_tracks=len(tracks),
                        palette_tracks=len(program),
                        palette_phases=len(palette_seen),
                        captures=captures,
                        fixture=provenance,
                        stack=stack_usage(o),
                        max_work_cycles=max_work,
                        max_render_cycles=max_render,
                        max_irq_cycles=max_irq,
                        max_total_cycles=max_total,
                        max_present_gap=max_gap,
                    )
                )
                identity = o.system
    result = dict(
        passed=True,
        checks=len(checks),
        cases=cases,
        identity=identity,
        scope="Prepared source map entries; actual ARM tile/palette DMA, menu pause/resume, Magus chest pixels and untouched FRAM; not an earned story route",
    )
    (ROOT / "build/map-animation-route-report.json").write_text(json.dumps(result, indent=2) + "\n")
    print(json.dumps(dict(passed=True, checks=len(checks), scenes=[c["scene"] for c in cases])))
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=GAME)
    run(parser.parse_args().rom)
