"""Exercise real non-Magus boss checkpoints with controller input and read-only probes.

Reports AI actions, movement, script faults and committed frame costs. This is
a bounded runtime regression, not a comparison with a matched SNES recording.
No combat resources, enemy programs or formation positions are patched.
"""

from __future__ import annotations

import argparse
import hashlib
import gzip
import json
from pathlib import Path
import struct

import toolpath  # noqa: F401
from cartridge import GAME
from boss_solver import BOSSES
from boss_checkpoints import slug
from battle_field_regression import combatants, layout
from battle_route_test import committed_costs
from battle_trace import avoidable_frame_clipping, SNES_BATTLE_WIDTH, SNES_BATTLE_HEIGHT
from checkpoints import load_catalog
from emulator_test import ROOT, emulator_lock, symbol
from gba_oracle import GbaOracle
from stage_pacing import A, FRAME_CYCLES, enter_checkpoint

# A pose can leave the view at once; the battle camera then pans after it.
CATCH_UP_FRAMES = 16


def camera_clipping(oracle, address, source_area):
    """Check the displayed camera against the source-visible combatant bounds."""
    view = struct.unpack("<24I", oracle.read(address, 96))
    camera = struct.unpack("<hh", struct.pack("<I", view[0]))
    frame = dict(
        camera=camera,
        field=(view[1] & 65535, view[1] >> 16),
        rect=[
            struct.unpack("<hhhh", struct.pack("<II", view[2 + i * 2], view[3 + i * 2]))
            for i in range(11)
        ],
    )
    return avoidable_frame_clipping(frame, range(11), source_area)


def measure(rom, entry, frames, out, offsets, trace=False, require_framed=False):
    addresses = {
        name: symbol(rom.with_suffix(".sym"), name)
        for name in (
            "g_developer_debug",
            "g_battle_debug",
            "g_battle_script_debug",
            "g_present_debug",
            "g_present_history",
            "g_frame_costs",
            "g_world",
            "g_battle_feet",
            "g_render_profile",
        )
    }
    if trace:
        addresses.update(
            {
                name: symbol(rom.with_suffix(".sym"), name)
                for name in ("g_audio_debug", "g_battle_script_ip")
            }
        )
        try:
            addresses["g_actor_profile"] = symbol(rom.with_suffix(".sym"), "g_actor_profile")
        except ValueError:
            addresses["g_actor_profile"] = None
    if require_framed:
        addresses["g_battle_view"] = symbol(rom.with_suffix(".sym"), "g_battle_view")
    name = entry["id"]
    prelude = any(step["kind"] == "encounter" for step in entry["steps"])
    expected = next((set(ids) for boss, ids in BOSSES.items() if slug(boss) == name), set())
    with GbaOracle(rom) as oracle:
        enter_checkpoint(oracle, addresses["g_developer_debug"], name)
        for waited in range(entry["timeout"] + 200):
            battle = struct.unpack("<32I", oracle.read(addresses["g_battle_debug"], 128))
            state = oracle.state()
            if state[26] or battle[1] == 5:
                raise AssertionError((name, "entry fault", state[26], battle[14]))
            ready = (
                not prelude
                or struct.unpack("<8I", oracle.read(addresses["g_developer_debug"], 32))[4] == 2
            )
            if battle[:2] == (0x4C544142, 2) and ready:
                break
            oracle.tick(0)
        else:
            raise TimeoutError(f"{name}: no running battle")
        fighters = sorted(
            {unit["id"] for unit in combatants(oracle, addresses, offsets) if unit["seat"] >= 3}
        )
        assert not expected or expected.intersection(fighters), (name, expected, fighters)
        oracle.screenshot(out / f"{name}-entry.png")
        arena_address = addresses["g_world"] + offsets["battle"] + offsets["arena"]
        arena_x, arena_y = struct.unpack("<hh", oracle.read(arena_address, 4))
        source_area = (arena_x, arena_y, arena_x + SNES_BATTLE_WIDTH, arena_y + SNES_BATTLE_HEIGHT)
        serial = int.from_bytes(oracle.read(addresses["g_present_debug"], 4), "little")
        commits = late = over_budget = max_cycles = max_gap = peak_oam = 0
        faults, phases, positions = [], set(), set()
        slow_frames = []
        trace_rows = []
        camera_frames = avoidable_clipping = clipped_run = longest_clipping = 0
        clipping_samples = []
        for frame in range(frames):
            # A pulses confirm normal attacks and dialogue through the visible UI.
            oracle.run(1, A if frame % 20 < 2 else 0)
            battle = struct.unpack("<32I", oracle.read(addresses["g_battle_debug"], 128))
            script = struct.unpack("<4I", oracle.read(addresses["g_battle_script_debug"], 16))
            state = oracle.state()
            phases.add(battle[1])
            positions.add(oracle.read(addresses["g_battle_feet"], 44).hex())
            profile = struct.unpack("<8I", oracle.read(addresses["g_render_profile"], 32))
            peak_oam = max(peak_oam, profile[4])
            if require_framed:
                camera_frames += 1
                clipped = camera_clipping(oracle, addresses["g_battle_view"], source_area)
                avoidable_clipping += clipped
                clipped_run = clipped_run + 1 if clipped else 0
                longest_clipping = max(longest_clipping, clipped_run)
                if clipped and len(clipping_samples) < 8:
                    clipping_samples.append(dict(frame=frame, actor=battle[5], action=battle[8]))
                    if len(clipping_samples) == 1:
                        oracle.screenshot(out / f"{name}-clipping.png")
            current, costs = committed_costs(oracle, addresses, serial)
            for cost in costs:
                gap, cycles = cost["gap"], cost["net"] + cost["irq"]
                commits += 1
                late += gap > 1
                over_budget += cycles > FRAME_CYCLES
                max_cycles, max_gap = max(max_cycles, cycles), max(max_gap, gap)
                if gap > 1 or cycles > FRAME_CYCLES:
                    slow_frames.append(
                        dict(frame=frame, last_actor=battle[30] & 255, action=battle[8], **cost)
                    )
            serial = current
            if trace:
                trace_rows.append(
                    dict(
                        frame=frame,
                        refresh=oracle.frame,
                        snapshot=state[11],
                        serial=serial,
                        battle=list(battle),
                        render=list(profile),
                        detail=(
                            list(
                                struct.unpack(
                                    "<32I", oracle.read(addresses["g_actor_profile"], 128)
                                )
                            )
                            if addresses["g_actor_profile"] is not None
                            else None
                        ),
                        audio=list(
                            struct.unpack("<24I", oracle.read(addresses["g_audio_debug"], 96))
                        ),
                        tracks=list(
                            struct.unpack("<29I", oracle.read(addresses["g_battle_script_ip"], 116))
                        ),
                        screen=hashlib.sha256(oracle.video[3]).hexdigest(),
                        costs=costs,
                    )
                )
            if state[26] or battle[1] == 5 or script[0] >> 24:
                faults.append(
                    dict(frame=frame, vm=state[26], op=battle[14], script=script[0] >> 24)
                )
                oracle.screenshot(out / f"{name}-fault.png")
                break
            if battle[0] != 0x4C544142 or battle[1] in (0, 3, 4):
                break
        oracle.screenshot(out / f"{name}-end.png")
        if trace:
            with gzip.open(out / f"{name}-trace.json.gz", "wt") as handle:
                json.dump(trace_rows, handle)
        return dict(
            checkpoint=name,
            fighters=fighters,
            waited=waited,
            observed_frames=frame + 1,
            actions=battle[3],
            enemy_actions=battle[4],
            phases=sorted(phases),
            distinct_feet=len(positions),
            faults=faults,
            commits=commits,
            late_commits=late,
            over_budget=over_budget,
            max_net_irq_cycles=max_cycles,
            max_commit_gap=max_gap,
            peak_oam=peak_oam,
            slow_frames=slow_frames,
            camera_frames=camera_frames,
            avoidable_clipping_frames=avoidable_clipping,
            longest_clipping=longest_clipping,
            clipping_samples=clipping_samples,
        )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=GAME)
    parser.add_argument("--out", type=Path, default=ROOT / "build/boss-runtime")
    parser.add_argument("--frames", type=int, default=3600)
    parser.add_argument("--checkpoints", help="Comma-separated checkpoint IDs")
    parser.add_argument(
        "--require-smooth", action="store_true", help="Fail on late or over-budget commits"
    )
    parser.add_argument(
        "--require-framed",
        action="store_true",
        help="Fail when avoidable source-visible clipping outlasts the camera catching up",
    )
    parser.add_argument(
        "--trace", action="store_true", help="Retain per-refresh renderer and audio diagnostics"
    )
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    chosen = set(args.checkpoints.split(",")) if args.checkpoints else None
    if args.frames < 1:
        parser.error("--frames must be positive")
    entries = [
        entry
        for entry in load_catalog()
        if entry["id"].startswith("boss-")
        and "magus" not in entry["id"]
        and (chosen is None or entry["id"] in chosen)
    ]
    assert entries, "At least one non-Magus boss checkpoint must be selected"
    if chosen and chosen != {entry["id"] for entry in entries}:
        parser.error("Every requested checkpoint must name an existing non-Magus boss")
    identity = hashlib.sha256(args.rom.read_bytes()).hexdigest()
    offsets = layout(args.rom)
    report = dict(
        rom_sha256=identity,
        frames_per_checkpoint=args.frames,
        scope="Controller-driven checkpoint runtime; no matched SNES comparison",
        results=[],
    )
    with emulator_lock(wait_seconds=500):
        for entry in entries:
            try:
                row = measure(
                    args.rom, entry, args.frames, args.out, offsets, args.trace, args.require_framed
                )
            except (AssertionError, RuntimeError, TimeoutError) as error:
                row = dict(checkpoint=entry["id"], error=str(error))
            report["results"].append(row)
            print(json.dumps(row), flush=True)
            (args.out / "report.json").write_text(json.dumps(report, indent=2) + "\n")
        assert hashlib.sha256(args.rom.read_bytes()).hexdigest() == identity, "Cartridge changed"
    return int(
        any(
            row.get("error")
            or row.get("faults")
            or (args.require_smooth and (row["late_commits"] or row["over_budget"]))
            or (args.require_framed and row["longest_clipping"] > CATCH_UP_FRAMES)
            for row in report["results"]
        )
    )


if __name__ == "__main__":
    raise SystemExit(main())
