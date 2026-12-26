"""Replay the battle effect lab with controller input and capture presentation evidence.

The default cases cover tint, layer effects, a triple, revival and an enemy tech.
--sweep selects all 116 player actions. It records unsupported presentations rather
than treating this synthetic arena as SNES timing or boss-AI parity evidence.
"""

from __future__ import annotations

import argparse
import gzip
import hashlib
import json
from pathlib import Path
import struct

import toolpath  # noqa: F401
from cartridge import GAME
from emulator_test import symbol
from gba_oracle import GbaOracle
from battle_route_test import committed_costs
from test_battle_layer_preservation import check_merge, visible_cells

ROOT = Path(__file__).resolve().parents[2]
A, B, SELECT, START, RIGHT, LEFT, UP, DOWN, R, L = (1 << i for i in range(10))
IO, OAM = 0x04000000, 0x07000000
# GBA display registers kept per traced frame: DISPCNT, BG0-3CNT, WIN0H..WINOUT, BLDCNT, BLDALPHA, BLDY.
IO_SPANS = ((0x00, 2), (0x08, 8), (0x40, 12), (0x50, 6))
RENDER_STATE = (
    "fx_tint_on",
    "fx_tint_targets",
    "fx_tint_layer",
    "fx_tint_layer_shown",
    "fx_bg_host",
    "fx_hidden_layers",
)
# FxLoan's leading bytes: host, receiver, valid, page, screen, composites, exact.
LOAN_BYTES = 7
TRACKS, UNITS, PROGRAMS = 16, 11, 2
FRAME_CYCLES = 280896
BATTLE_SOUND_REQUEST = 0xEC  # g_audio_trace entry kind, as tools/checks/tech_sweep_diff.py reads it
# The lab's BG tiles field (src/core/battle_lab.c lab_tile_levels): 0 is the room's own allocation.
TILE_LEVELS = (0, 1024, 960, 896, 832)


def oam_entries(raw):
    """Visible OAM entries as (tile, priority, palette, x, y, rotation/scaling flag)."""
    entries = []
    for at in range(0, 1024, 8):
        a0, a1, a2 = struct.unpack_from("<HHH", raw, at)
        if (a0 & 0x300) == 0x200:
            continue
        entries.append((a2 & 0x3FF, a2 >> 10 & 3, a2 >> 12, a1 & 0x1FF, a0 & 0xFF, a0 >> 8 & 1))
    return entries


def new_sounds(oracle, addresses, seen):
    """Battle sound requests (command, id, pan) logged since `seen` (g_audio_trace), and the new count."""
    trace = struct.unpack("<17I", oracle.read(addresses["g_audio_trace"], 68))
    out = []
    while seen < trace[0]:
        entry = trace[1 + (seen & 15)]
        seen += 1
        if entry & 255 == BATTLE_SOUND_REQUEST:
            out.append([(entry >> 8) & 255, (entry >> 16) & 255, (entry >> 24) & 255])
    return out, seen


def trace_frame(oracle, addresses, relative, sounds=()):
    """One frame of the action: script cursors, colour math intent, GBA registers, loans, OAM and sounds."""
    ips = struct.unpack(
        f"<{TRACKS + UNITS + PROGRAMS}I",
        oracle.read(addresses["g_battle_script_ip"], 4 * (TRACKS + UNITS + PROGRAMS)),
    )
    program = struct.unpack("<4I", oracle.read(addresses["g_battle_script_debug"], 16))
    io = b"".join(oracle.read(IO + start, size) for start, size in IO_SPANS)
    loans = oracle.read(addresses["fx_loans"], 2 * addresses["fx_loan_size"])
    video = oracle.video[3] if oracle.video else b""
    scene = struct.unpack("<I", oracle.read(addresses["video"], 4))[0]
    tile_count = struct.unpack("<H", oracle.read(scene + 52, 2))[0]
    return dict(
        t=relative,
        refresh=oracle.frame,
        tracks=list(ips[:TRACKS]),
        feet=list(ips[TRACKS : TRACKS + UNITS]),
        programs=list(ips[TRACKS + UNITS :]),
        program=list(program),
        render=[oracle.read(addresses[name], 1)[0] for name in RENDER_STATE],
        loans=[list(loans[k * addresses["fx_loan_size"] :][:LOAN_BYTES]) for k in range(2)],
        io=io.hex(),
        oam=oam_entries(oracle.read(OAM, 1024)),
        sounds=list(sounds),
        cycles=oracle.state()[17],
        palette=hashlib.sha1(oracle.read(addresses["faded"], 1024)).hexdigest(),
        hardware_palette=hashlib.sha1(oracle.read(0x05000000, 1024)).hexdigest(),
        field_tiles=hashlib.sha1(oracle.read(0x06000000, tile_count * 32)).hexdigest(),
        effect_tiles=hashlib.sha1(oracle.read(0x06008000, 16384)).hexdigest(),
        obj_tiles=hashlib.sha1(oracle.read(0x06010000, 32768)).hexdigest(),
        raw_oam=hashlib.sha1(oracle.read(OAM, 1024)).hexdigest(),
        present=list(struct.unpack("<4I", oracle.read(addresses["g_present_debug"], 16))),
        wave_state={
            name: struct.unpack("<I", oracle.read(addresses[name], 4))[0]
            for name in ("active_wave_raster", "active_palette_raster", "platform_hblank_palette")
        },
        screen=hashlib.sha1(video).hexdigest()[:16],
    )


def run(
    rom,
    out,
    sweep=False,
    enemies=False,
    enemy_techs=False,
    tile_level=1,
    trace=False,
    actions=None,
    settle_frames=0,
    capture_frames=None,
    verify_layers=False,
):
    sym = rom.with_suffix(".sym")
    addresses = {
        name: symbol(sym, name)
        for name in (
            "g_battle_lab",
            "g_developer_debug",
            "g_battle_debug",
            "g_battle_script_debug",
            "g_battle_script_ip",
            "fx_loans",
            "g_render_profile",
            "g_audio_trace",
            "g_present_debug",
            "g_present_history",
            "g_frame_costs",
            "faded",
            "video",
            "active_wave_raster",
            "active_palette_raster",
            "platform_hblank_palette",
            *RENDER_STATE,
        )
    }
    # Two FxLoan records; the symbol after fx_loans bounds their size.
    addresses["fx_loan_size"] = loan_size(sym)
    out.mkdir(parents=True, exist_ok=True)
    identity = dict(
        rom=str(rom),
        rom_sha256=hashlib.sha256(rom.read_bytes()).hexdigest(),
        symbols_sha256=hashlib.sha256(sym.read_bytes()).hexdigest(),
        input="ordinary GBA controller input",
        tile_level=tile_level,
    )
    (out / "identity.json").write_text(json.dumps(identity, indent=2) + "\n")
    results = []
    with GbaOracle(rom) as oracle:

        def lab():
            return struct.unpack("<HH8BI", oracle.read(addresses["g_battle_lab"], 16))

        def battle():
            return struct.unpack("<32I", oracle.read(addresses["g_battle_debug"], 128))

        def menu():
            oracle.tick(START | SELECT)
            for _ in range(120):
                if struct.unpack("<8I", oracle.read(addresses["g_developer_debug"], 32))[1]:
                    break
                oracle.tick(0)
            else:
                raise AssertionError("Developer menu did not open")
            if not lab()[2]:
                oracle.tick(SELECT)
            assert lab()[2], "Lab panel opens with Select"

        def edit(row, desired, index, minimum, count):
            for _ in range(6):
                if lab()[3] == row:
                    break
                oracle.tick(DOWN)
            assert lab()[3] == row
            for _ in range(count + 1):
                value = lab()[index]
                if value == desired:
                    return
                forward = (desired - value) % count
                backward = (value - desired) % count
                if row in (1, 2) and min(forward, backward) >= 16:
                    oracle.tick(R if forward <= backward else L)
                else:
                    oracle.tick(RIGHT if forward <= backward else LEFT)
            raise AssertionError(f"Cannot set lab field {row} to {desired} (minimum {minimum})")

        for _ in range(240):
            try:
                oracle.state()
                break
            except RuntimeError:
                oracle.run(1)
        if actions is not None:
            cases = list(actions)
        else:
            cases = [
                (0, action, 0)
                for action in (range(1, 117) if sweep else (1, 3, 0x3C, 0x63, 0x74, 0x10))
            ]
            cases += [(1, 0x10, 0x92)]
        if enemies:
            cases += [(2, 0, enemy) for enemy in range(256)]
        if enemy_techs:
            cases += [(1, action, 0x92) for action in range(256)]
        for mode, action, enemy in cases:
            menu()
            edit(0, mode, 4, 0, 3)
            edit(1, action, 0, 1 if mode == 0 else 0, 116 if mode == 0 else 2 if mode == 2 else 256)
            edit(2, enemy, 1, 0, 256)
            edit(5, tile_level, 7, 0, len(TILE_LEVELS))
            config = lab()
            assert config[5] == 3 and config[7] == tile_level, (
                "Selected BG allocation and three enemies"
            )
            stem = f"m{mode}-a{action:02x}-e{enemy:02x}"
            oracle.screenshot(out / f"{stem}-menu.png")
            oracle.tick(A)
            started = None
            tint_frames = layer_frames = peak_oam = colour_frames = 0
            captures = []
            frames = []
            loan_states = [None, None]
            loan_ages = [0, 0]
            checked_loans = set()
            layer_checks = preserved_cells = approximated_cells = 0
            sounds_seen = struct.unpack("<I", oracle.read(addresses["g_audio_trace"], 4))[0]
            unsupported = 0
            serial = int.from_bytes(oracle.read(addresses["g_present_debug"], 4), "little")
            commits = late_commits = over_budget = max_cycles = max_gap = 0
            slow_frames = []
            for frame in range(3000):
                state = battle()
                current, costs = committed_costs(oracle, addresses, serial)
                if started is not None or state[8]:
                    for cost in costs:
                        gap = cost["gap"]
                        cycles = cost["net"] + cost["irq"]
                        commits += 1
                        late_commits += gap > 1
                        over_budget += cycles > FRAME_CYCLES
                        max_cycles = max(max_cycles, cycles)
                        max_gap = max(max_gap, gap)
                        if gap > 1 or cycles > FRAME_CYCLES:
                            slow_frames.append(
                                dict(
                                    frame=frame,
                                    **cost,
                                    observed_render_parts=list(
                                        struct.unpack(
                                            "<8I", oracle.read(addresses["g_render_profile"], 32)
                                        )
                                    ),
                                )
                            )
                serial = current
                if state[0] == 0x4C544142:
                    if state[1] == 5:
                        unsupported = state[14]
                        break
                    if state[8] and started is None:
                        started = frame
                    if started is not None:
                        tint = oracle.read(addresses["fx_tint_on"], 1)[0]
                        layer = oracle.read(addresses["fx_tint_layer"], 1)[0]
                        tint_frames += bool(tint)
                        layer_frames += bool(layer)
                        profile = struct.unpack(
                            "<8I", oracle.read(addresses["g_render_profile"], 32)
                        )
                        peak_oam = max(peak_oam, profile[4])
                        relative = frame - started
                        program = struct.unpack(
                            "<4I", oracle.read(addresses["g_battle_script_debug"], 16)
                        )
                        if verify_layers:
                            controls = struct.unpack("<4H", oracle.read(IO + 8, 8))
                            for loan_index in range(2):
                                loan_at = (
                                    addresses["fx_loans"] + loan_index * addresses["fx_loan_size"]
                                )
                                loan = oracle.read(loan_at, 52)
                                loan_ages[loan_index] = (
                                    loan_ages[loan_index] + 1
                                    if loan == loan_states[loan_index]
                                    else 1
                                )
                                loan_states[loan_index] = loan
                                host, receiver, valid, _, screen = loan[:5]
                                key = (loan_index, loan)
                                if (
                                    valid
                                    and host < 4
                                    and receiver < 4
                                    and loan_ages[loan_index] >= 3
                                    and key not in checked_loans
                                    and (controls[receiver] >> 8) & 31 == screen
                                ):
                                    kept, approximate = check_merge(
                                        oracle,
                                        sym,
                                        addresses["video"],
                                        host,
                                        receiver,
                                        screen,
                                        (mode, action, enemy, relative),
                                        visible_cells(oracle, sym, receiver),
                                    )
                                    checked_loans.add(key)
                                    layer_checks += 1
                                    preserved_cells += kept
                                    approximated_cells += approximate
                        colour_frames += bool(program[3] & 0xFFFFFF)
                        if trace:
                            sounds, sounds_seen = new_sounds(oracle, addresses, sounds_seen)
                            frames.append(trace_frame(oracle, addresses, relative, sounds))
                        wanted_frames = (
                            capture_frames
                            if capture_frames is not None
                            else (24, 64, 128, 192, 224, 225, 236, 237, 256, 293, 294, 295, 384)
                        )
                        if relative in wanted_frames or ((tint or layer) and not captures):
                            path = out / f"{stem}-{relative:04d}.png"
                            oracle.screenshot(path)
                            captures.append(path.name)
                        if not state[8]:
                            break
                oracle.tick(0)
            script = struct.unpack("<4I", oracle.read(addresses["g_battle_script_debug"], 16))
            if trace and started is not None and not state[8] and state[1] == 2:
                for offset in range(settle_frames):
                    oracle.tick(0)
                    sounds, sounds_seen = new_sounds(oracle, addresses, sounds_seen)
                    frames.append(
                        trace_frame(oracle, addresses, frame - started + 1 + offset, sounds)
                    )
            results.append(
                dict(
                    mode=mode,
                    action=action,
                    enemy=enemy,
                    config=list(config),
                    started=started,
                    frames=frame - started if started is not None else None,
                    phase=state[1],
                    unsupported=unsupported,
                    script_fault=script[0] >> 24,
                    tint_frames=tint_frames,
                    layer_frames=layer_frames,
                    colour_frames=colour_frames,
                    peak_oam=peak_oam,
                    captures=captures,
                    settle_frames=settle_frames,
                    layer_checks=layer_checks,
                    preserved_cells=preserved_cells,
                    approximated_cells=approximated_cells,
                    commits=commits,
                    late_commits=late_commits,
                    over_budget=over_budget,
                    max_net_irq_cycles=max_cycles,
                    max_commit_gap=max_gap,
                    slow_frames=slow_frames,
                    completed=started is not None and not state[8] and state[1] == 2,
                )
            )
            if trace:
                (out / "traces").mkdir(exist_ok=True)
                with gzip.open(out / "traces" / f"{stem}.json.gz", "wt") as handle:
                    json.dump(dict(case=results[-1], frames=frames), handle)
            print(json.dumps(results[-1]), flush=True)
            (out / "report.json").write_text(json.dumps(results, indent=2) + "\n")
            assert lab()[8], "Lab remains active after the presentation"
            if len(results) == 1 and results[-1]["completed"]:
                oracle.tick(SELECT)
                assert battle()[8], "Select repeats the completed presentation"
                for _ in range(3000):
                    if not battle()[8]:
                        break
                    oracle.tick(0)
                assert battle()[1] == 2 and not battle()[8], "Repeated action completes in the lab"
    return results


def loan_size(sym):
    """Byte size of one FxLoan, from the distance to the next data symbol."""
    start = symbol(sym, "fx_loans")
    following = []
    for line in Path(sym).read_text().splitlines():
        fields = line.split()
        if len(fields) >= 3 and fields[1] in "bBdD":
            address = int(fields[0], 16)
            if address > start:
                following.append(address)
    return (min(following) - start) // 2


def parse_cases(text):
    """mode:action:enemy triples, comma-separated, numbers in any base."""
    return [tuple(int(part, 0) for part in case.split(":")) for case in text.split(",")]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=GAME)
    parser.add_argument("--out", type=Path, default=ROOT / "build/previews/battle-lab")
    parser.add_argument("--sweep", action="store_true")
    parser.add_argument(
        "--enemies", action="store_true", help="Exercise all original enemy/boss IDs"
    )
    parser.add_argument(
        "--enemy-techs", action="store_true", help="Exercise all original enemy-tech IDs"
    )
    parser.add_argument(
        "--native", action="store_true", help="Control captures with native BG allocation"
    )
    parser.add_argument(
        "--tiles",
        type=int,
        choices=TILE_LEVELS[1:],
        default=1024,
        help="Background tiles reserved (default 1024)",
    )
    parser.add_argument(
        "--trace", action="store_true", help="Keep a per-frame trace of each action in traces/"
    )
    parser.add_argument(
        "--settle",
        type=int,
        choices=range(33),
        default=0,
        help="Additional idle updates to trace after each presentation",
    )
    parser.add_argument(
        "--cases", type=parse_cases, help="mode:action:enemy triples in place of the defaults"
    )
    parser.add_argument(
        "--capture-frames",
        type=lambda value: [int(frame) for frame in value.split(",")],
        help="Action-relative update numbers to capture",
    )
    parser.add_argument(
        "--verify-layers", action="store_true", help="Check stable field loans cell by cell"
    )
    parser.add_argument(
        "--require-smooth", action="store_true", help="Fail on late or over-budget action commits"
    )
    args = parser.parse_args()
    tile_level = 0 if args.native else TILE_LEVELS.index(args.tiles)
    results = run(
        args.rom,
        args.out,
        args.sweep,
        args.enemies,
        args.enemy_techs,
        tile_level,
        args.trace,
        args.cases,
        args.settle,
        args.capture_frames,
        args.verify_layers,
    )
    return int(
        any(
            not row["completed"]
            or row["script_fault"]
            or (args.require_smooth and (row["late_commits"] or row["over_budget"]))
            for row in results
        )
    )


if __name__ == "__main__":
    raise SystemExit(main())
