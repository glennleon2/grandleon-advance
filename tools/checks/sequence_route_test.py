"""Native C3 hosts through the playable cartridge: FF request -> host -> return.

A prepared checkpoint supplies the field and the harness posts the same request
EventVm's FF handler posts. This covers host ownership, display and return; it
does not establish the earned story route to each selector.
"""

import argparse
import ctypes
import json
import struct
from pathlib import Path
import toolpath  # noqa: F401
from arm_program import constants
from cartridge import GAME
from roms import snes_rom
from checkpoints import load_catalog
from emulator_test import ROOT, emulator_lock, symbol
from gba_oracle import GbaOracle
from map_animation_route_test import pixel

HOST_PHASES = (11, 12)  # BOOT_SEQUENCE, BOOT_STREAM


def source_race(selector):
    from extract_sequence_streams import Capture

    capture = Capture(snes_rom(), {"selector": f"{selector:02X}"}, {})
    start = None
    initialized = False
    last = None
    first_visible = last_visible = None
    try:
        capture.begin()
        for _ in range(4000):
            w = capture.step().wram
            frame = capture.run.oracle.frame
            if start is None:
                if not capture.started(w):
                    continue
                start = frame
            if capture.finished(w, frame, start):
                if not last or first_visible is None:
                    raise AssertionError("No visible SNES race updates")
                return frame - start + 1, last, first_visible, last_visible
            ticks = struct.unpack_from("<H", w, 8)[0]
            initialized |= ticks == 0
            if initialized and ticks:
                last = (
                    ticks,
                    *(
                        struct.unpack_from("<H", w, at)[0]
                        for at in (0xA20, 0xB20, 0x380, 0x382, 0x53, 0x78)
                    ),
                )
                if w[0x38D] & 15:
                    last_visible = frame - start
                    if first_visible is None:
                        first_visible = last_visible
        raise AssertionError("Original Lab 32 race never returned to the field")
    finally:
        capture.close()


def special_active_offset():
    return constants(
        "offsetof(WorldState,events)+offsetof(EventVm,special_active)",
        "offsetof(WorldState,events)+offsetof(EventVm,transition_scene)",
        "offsetof(WorldState,events)+offsetof(EventVm,scene)",
    )


def run(
    selector,
    frames,
    keys,
    rom=GAME,
    checkpoint="bedroom",
    destination=None,
    compare_snes=False,
    positions=None,
):
    """`positions`, when given, collects (stream position, work + IRQ cycles of
    the update presented in that video frame, or 0) after each video frame."""
    if compare_snes and (selector not in (0, 9) or keys):
        raise ValueError("SNES comparison uses the idle Lab 32 replay")
    source = source_race(selector) if compare_snes else None
    catalog = load_catalog()
    index = next(i for i, c in enumerate(catalog) if c["id"] == checkpoint)
    out = ROOT / "build/previews"
    out.mkdir(parents=True, exist_ok=True)
    manifest = json.loads((ROOT / "build/generated/sequence-streams-manifest.json").read_text())
    stream = next((r for r in manifest["streams"] if int(r["selector"], 16) == selector), None)
    save = b"\xff" * 32768
    with (
        emulator_lock(wait_seconds=500),
        GbaOracle(rom=rom, directory=ROOT / f"build/oracle/sequence-{selector:02x}") as o,
    ):
        o.load_battery_save(save)
        sym = rom.with_suffix(".sym")
        ui_at, boot_at, world, debug = (
            symbol(sym, n)
            for n in ("g_developer_debug", "g_boot_debug", "g_world", "g_sequence_debug")
        )
        present = symbol(sym, "g_present_debug")
        costs = symbol(sym, "g_frame_costs")
        for _ in range(128):
            try:
                o.state()
                break
            except RuntimeError:
                o.run(1)

        def ui():
            return struct.unpack("<8I", o.read(ui_at, 32))

        def boot():
            return struct.unpack("<16I", o.read(boot_at, 64))

        def phase():
            return boot()[1]

        def words():
            return struct.unpack("<16I", o.read(debug, 64))

        o.tick(8 | 4)
        o.tick(0)
        for _ in catalog:
            if ui()[2] == index:
                break
            o.tick(128)
            o.tick(0)
        else:
            raise AssertionError(f"{checkpoint} checkpoint did not appear")
        o.tick(1)
        o.tick(0)
        if ui()[4] == 1:  # Keep the loaded room before any guided boss approach.
            o.tick(2)
            o.tick(0)
        for _ in range(240):
            o.tick(0)
        special, staged, scene = special_active_offset()
        # DD/DE stages a location before FF. Default to the caller's room.
        target = (
            struct.unpack("<H", o.read(world + scene, 2))[0] if destination is None else destination
        )
        mapping, offset = o._resolve(world + staged)
        ctypes.memmove(mapping.pointer + offset, struct.pack("<H", target), 2)
        mapping, offset = o._resolve(world + special)
        ctypes.memmove(mapping.pointer + offset, bytes((9, selector)), 2)
        for _ in range(60):
            if phase() in HOST_PHASES:
                break
            o.tick(0)
        else:
            raise AssertionError(f"no host: phase={phase()} debug={words()[:5]}")
        shots = 0
        last = words()
        position = 0
        last_serial = -1
        max_gap = max_work = max_logic = max_render = 0
        repeated = 0
        for frame in range(frames):
            o.run(1, keys if frame % 2 else 0)
            w = words()
            if w[0] == 0x46415554 or w[4] & 255:
                raise AssertionError(f"host fault at frame {frame}: {[hex(x) for x in w[:5]]}")
            if phase() not in HOST_PHASES:
                break
            last = w
            if stream:
                position = boot()[13]
            serial, _, gap, _ = struct.unpack("<4I", o.read(present, 16))
            presented = 0
            if serial != last_serial:
                work, logic, render, irq, _ = struct.unpack(
                    "<5I", o.read(costs + (serial & 31) * 20, 20)
                )
                presented = work + irq
                max_gap = max(max_gap, gap)
                max_work = max(max_work, work + irq)
                max_logic = max(max_logic, logic)
                max_render = max(max_render, render)
                if last_serial >= 0 and gap > 1:
                    repeated += gap - 1
                    if source and frame >= source[2] and frame - gap + 2 <= source[3]:
                        raise AssertionError(
                            f"Lab 32 repeated a visible race frame at refresh {frame + 1}"
                        )
                last_serial = serial
            if positions is not None:
                positions.append((position, presented))
            if frame in (30, 120, 300, 750, 900, 1800, 3600):
                o.screenshot(out / f"sequence-{selector:02x}-{frame}.png")
                shots += 1
            if stream and stream["hold"] and position == stream["frames"]:
                o.run(2)
                o.screenshot(out / f"sequence-{selector:02x}-held.png")
                if (
                    selector == 0x2A
                    and struct.unpack("<I", o.read(symbol(sym, "g_audio_debug") + 4, 4))[0] != 7
                ):
                    raise AssertionError("The full credits missed the SNES song 07 handoff")
                card = f"seq_card_{selector:02x}.bin"
                if card in manifest.get("files", {}):
                    colors = struct.unpack(
                        "<38400H", (ROOT / "build/generated" / card).read_bytes()
                    )
                    displayed = tuple(pixel(o, x, y) for y in range(160) for x in range(240))
                    if displayed != colors:
                        raise AssertionError("Ending card differs from the original 15-bit picture")
                o.run(3, 0x30C)
                if phase() != 0:
                    raise AssertionError("Ending card did not accept soft reset")
                break
        if stream:
            if stream["hold"]:
                if position != stream["frames"]:
                    raise AssertionError(f"Ending card was never reached ({position})")
            elif phase() != 5 or boot()[13] != stream["frames"]:
                raise AssertionError(
                    f"Stream did not finish in the staged field ({boot()[13]}/{stream['frames']}, phase={phase()})"
                )
            elif struct.unpack("<H", o.read(world + scene, 2))[0] != target:
                raise AssertionError(f"Stream resumed in the wrong scene (expected {target:#x})")
        if phase() not in HOST_PHASES:
            for after in range(120):
                o.tick(0)
                if selector != 7 and o.state()[26]:
                    raise AssertionError("field faulted after the host returned")
            o.screenshot(out / f"sequence-{selector:02x}-return.png")
        if o.battery_save() != save:
            raise AssertionError("Sequence changed the prepared save")
        if source:
            source_frames, source_end, _, _ = source
            native_end = (
                last[3] + 1,
                *last[5:11],
            )  # The prime NMI precedes the host update counter.
            if native_end != source_end:
                raise AssertionError(
                    f"Race end state differs from SNES ({native_end} versus {source_end})"
                )
            if abs(frame + 1 - source_frames) > 1:
                raise AssertionError(
                    f"Race cadence differs from SNES ({frame + 1} versus {source_frames} video frames)"
                )
        print(
            {
                "selector": selector,
                "frames": frame + 1,
                "phase": phase(),
                "host_frames": last[3],
                "shots": shots,
                "stream_position": boot()[13],
                "returned": phase() not in HOST_PHASES,
                "fault": last[4],
                "snes_frames": source[0] if source else None,
                "repeated_refreshes": repeated,
                "max_gap": max_gap,
                "max_work": max_work,
                "max_logic": max_logic,
                "max_render": max_render,
            }
        )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("selector", type=lambda s: int(s, 0))
    parser.add_argument("--frames", type=int, default=2000)
    parser.add_argument("--keys", type=lambda s: int(s, 0), default=0)
    parser.add_argument("--rom", type=Path, default=GAME)
    parser.add_argument("--checkpoint", default="bedroom")
    parser.add_argument("--destination", type=lambda s: int(s, 0))
    parser.add_argument(
        "--compare-snes", action="store_true", help="compare the idle race with the USA ROM"
    )
    args = parser.parse_args()
    run(
        args.selector,
        args.frames,
        args.keys,
        args.rom,
        args.checkpoint,
        args.destination,
        args.compare_snes,
    )
