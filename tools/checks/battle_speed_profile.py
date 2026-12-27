"""Measure one native battle action on either renderer using a controlled setup.

The optional preparation is a development fixture: it gives the character
sheets all techs and full MP before battle entry. Command selection uses the
existing g_battle_choice hook and the normal command validator. No timing,
script, effect, enemy or renderer state is patched. Normal controller replay
remains the functional verification; this fixture isolates expensive effects.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import struct

import toolpath  # noqa: F401
from cartridge import GAME
from emulator_test import emulator_lock, symbol
from gba_oracle import GbaOracle
from stage_pacing import (
    BATTLE_MAGIC,
    BATTLE_RUNNING,
    FRAME_CYCLES,
    FRAME_BANKS,
    bank_damage,
    enter_checkpoint,
    poke,
    stack_low_water,
    summarize,
)
from test_battle_layer_preservation import loan_size


def prepare_party(oracle):
    vm = oracle.opening(oracle.state())[31]
    if vm >> 24 not in (2, 3):
        return
    poke(oracle, vm + 0x2830, bytes([8] * 7))
    poke(oracle, vm + 0x283E, bytes([0xFF] * (0x285C - 0x283E)))
    for character in range(7):
        poke(oracle, vm + 0x2600 + character * 80 + 7, struct.pack("<2H", 99, 99))


def render_signature(oracle, address):
    """Fingerprint committed OAM and register rows, excluding pointers and hidden OBJs."""
    oam = struct.unpack("<512H", oracle.read(0x07000000, 1024))
    entries = []
    for offset in range(0, len(oam), 4):
        attr = oam[offset : offset + 3]
        if attr[0] & 0x300 == 0x200:
            entries.append((0x200, 0, 0))
        else:
            entries.append(attr)
            if attr[0] & 0x100:
                matrix = ((attr[1] >> 9) & 31) * 16
                entries.append(tuple(oam[matrix + part] for part in (3, 7, 11, 15)))
    raster = int.from_bytes(oracle.read(address["active_raster"], 4), "little")
    lines = int.from_bytes(oracle.read(address["active_raster_lines"], 4), "little")
    first = oracle.read(address["active_raster_first"], 1)[0]
    width = oracle.read(address["active_raster_width"], 1)[0]
    if raster:
        registers = oracle.read(raster, 88) + bytes((first, width))
        if width:
            registers += oracle.read(lines, 160 * width * 4)
    else:
        # g_video may already describe the next prepared frame. Read the
        # committed IO backing instead, excluding DISPSTAT and VCOUNT.
        registers = (
            oracle.read(0x04000000, 2)
            + oracle.read(0x04000008, 24)
            + oracle.read(0x04000040, 14)
            + oracle.read(0x04000050, 6)
        )
        win = int.from_bytes(oracle.read(address["active_win0h"], 4), "little")
        affine = int.from_bytes(oracle.read(address["active_affine_window"], 4), "little")
        if affine:
            registers += oracle.read(affine, 161 * 9 * 4)
        elif win:
            registers += oracle.read(win, 161 * 2)
    return hashlib.sha256(repr(entries).encode() + registers).hexdigest()


def video_signature(oracle):
    """Fingerprint visible pixels from the video callback, excluding row padding."""
    if oracle.video is None:
        raise RuntimeError("No rendered video frame")
    width, height, pitch, raw = oracle.video
    pixel_bytes = 4 if oracle.pixel_format == 1 else 2
    digest = hashlib.sha256()
    for row in range(height):
        digest.update(raw[row * pitch : row * pitch + width * pixel_bytes])
    return digest.hexdigest()


class EffectState:
    """Describe layer ownership and upload progress without changing emulated timing."""

    def __init__(self, symbols):
        names = (
            "layer_count",
            "stage_on",
            "fx_bg_key",
            "fx_bg_host",
            "fx_sheet_step",
            "fx_tint_layer",
            "fx_tint_index",
            "fx_loans",
        )
        self.address = {name: symbol(symbols, name) for name in names}
        self.loan_size = loan_size(symbols)

    def observe(self, oracle):
        values = {
            name: oracle.read(address, 2 if name == "fx_bg_key" else 1)[0]
            for name, address in self.address.items()
            if name != "fx_loans"
        }
        values["fx_bg_key"] = int.from_bytes(oracle.read(self.address["fx_bg_key"], 2), "little")
        loans = []
        for slot in range(2):
            data = oracle.read(self.address["fx_loans"] + slot * self.loan_size, 20)
            loans.append(
                dict(
                    host=data[0],
                    receiver=data[1],
                    valid=data[2],
                    composites=data[5],
                    exact=data[6],
                    revision=int.from_bytes(data[16:20], "little"),
                )
            )
        values["loans"] = loans
        return values


class OpacityCheck:
    """Check published cache rows against immutable cartridge pixels."""

    def __init__(self, symbols, rom):
        self.address = symbol(symbols, "obj_opacity_cache")
        self.stamp = symbol(symbols, "obj_stamp")
        self.pool = symbol(symbols, "ct_obj_tile_pool") - 0x08000000
        self.rom = rom
        self.checked = set()

    def observe(self, oracle):
        # ARM ABI: source; 64 pairs of words; two valid words; stamp; stride.
        entry_bytes, entries = 532, 8
        data = oracle.read(self.address, entry_bytes * entries)
        current = int.from_bytes(oracle.read(self.stamp, 4), "little")
        for slot in range(entries):
            entry = memoryview(data)[slot * entry_bytes : (slot + 1) * entry_bytes]
            source = int.from_bytes(entry[:4], "little") - 0x08000000
            valid = int.from_bytes(entry[516:524], "little")
            stamp = int.from_bytes(entry[524:528], "little")
            stride = entry[528]
            if stamp != current or not valid:
                continue
            if not 0 <= source < len(self.rom) or not 1 <= stride <= 8:
                raise AssertionError("Invalid published OBJ opacity cache key")
            for row in range(64):
                if not valid & (1 << row):
                    continue
                actual = int.from_bytes(entry[4 + row * 8 : 12 + row * 8], "little")
                key = (source, stride, row, actual)
                if key in self.checked:
                    continue
                expected = 0
                for column in range(stride):
                    tile = struct.unpack_from(
                        "<H", self.rom, source + ((row >> 3) * stride + column) * 2
                    )[0]
                    pixels = struct.unpack_from(
                        "<I", self.rom, self.pool + tile * 32 + (row & 7) * 4
                    )[0]
                    for pixel in range(8):
                        if pixels & (15 << (pixel * 4)):
                            expected |= 1 << (column * 8 + pixel)
                if actual != expected:
                    raise AssertionError(f"OBJ opacity row differs from cartridge pixels: {key}")
                self.checked.add(key)


def measure(args):
    symbols = args.rom.with_suffix(".sym")
    names = (
        "g_battle_debug",
        "g_developer_debug",
        "g_battle_choice",
        "g_battle_anim_debug",
        "g_battle_script_debug",
        "g_present_debug",
        "g_present_history",
        "g_frame_costs",
        "g_battle_script_ip",
        "g_battle_feet",
        "g_render_profile",
        "g_audio_debug",
        "g_video",
        "active_raster",
        "active_raster_lines",
        "active_raster_first",
        "active_raster_width",
        "active_win0h",
        "active_affine_window",
    )
    address = {name: symbol(symbols, name) for name in names}
    rom_bytes = args.rom.read_bytes()
    banks = []
    for loaded, destination, entries in (
        ("active_frame_bank", "_fast_code", tuple(f"{name}_code" for name in FRAME_BANKS)),
        (
            "active_work_bank",
            "_work_code",
            (
                "storage_code",
                "battle_code",
                "render_code",
                "wave_code",
                "epoch_work",
                "window_code",
                "mask_code",
            ),
        ),
    ):
        try:
            images = []
            for entry in entries:
                try:
                    images.append(
                        (
                            symbol(symbols, f"_{entry}_src"),
                            symbol(symbols, f"_{entry}_size"),
                        )
                    )
                except ValueError:
                    if entry != "render_code":
                        raise
            banks.append((symbol(symbols, loaded), symbol(symbols, destination), images))
        except ValueError:
            pass  # Older cartridges have only the renderer bank.
    verify_points = None
    try:
        verify_points = symbol(symbols, "g_stage_point_checks")
    except ValueError:
        pass
    actor_costs = None
    try:
        actor_costs = symbol(symbols, "g_battle_actor_costs")
    except ValueError:
        pass
    actor_cost_values = None
    point_checks = None
    render_detail = None
    try:
        render_detail = symbol(symbols, "g_battle_render_detail")
    except ValueError:
        pass
    effects = None
    try:
        effects = EffectState(symbols)
    except ValueError:
        pass
    opacity = None
    try:
        opacity = OpacityCheck(symbols, rom_bytes)
    except ValueError:
        pass
    damaged = 0
    rows = []
    with GbaOracle(args.rom, directory=args.out.parent / "frontend") as oracle:
        enter_checkpoint(oracle, address["g_developer_debug"], args.checkpoint)
        for _ in range(8000):
            battle = struct.unpack("<32I", oracle.read(address["g_battle_debug"], 128))
            if battle[:2] == (BATTLE_MAGIC, BATTLE_RUNNING):
                break
            if args.prepare and battle[1] == 0:
                prepare_party(oracle)
            oracle.run(1)
        else:
            raise TimeoutError("Checkpoint did not reach a running battle")
        started = False
        submitted = False
        stack_low = 0x03007E00
        serial = int.from_bytes(oracle.read(address["g_present_debug"], 4), "little")
        seat, command, tech, target = args.command
        for update in range(args.updates):
            battle = struct.unpack("<32I", oracle.read(address["g_battle_debug"], 128))
            actor = struct.unpack("<16I", oracle.read(address["g_battle_anim_debug"], 64))[4]
            script = struct.unpack("<4I", oracle.read(address["g_battle_script_debug"], 16))
            if not submitted and not battle[8]:
                party = [word for word in battle[16:19] if word & 0xFFFF]
                if party and all(word >> 24 == 1 for word in party):
                    poke(
                        oracle,
                        address["g_battle_choice"],
                        bytes([1, seat, command, tech, target, 0, 0, 0]),
                    )
                    submitted = True
            if oracle.read(address["g_battle_choice"], 1)[0] == 3:
                raise AssertionError(f"Command refused: battle message {(battle[31] >> 16) & 255}")
            if submitted and battle[8] and actor == seat:
                started = True
            elif started and not battle[8]:
                break
            stack_low = min(stack_low, stack_low_water(oracle))
            for loaded, destination, entries in banks:
                damaged = max(damaged, bank_damage(oracle, rom_bytes, destination, loaded, entries))
            if started:
                if opacity is not None:
                    opacity.observe(oracle)
                current = int.from_bytes(oracle.read(address["g_present_debug"], 4), "little")
                history = struct.unpack("<32I", oracle.read(address["g_present_history"], 128))
                costs = []
                for offset in range((current - serial) & 0xFFFFFFFF):
                    commit = (serial + offset + 1) & 0xFFFFFFFF
                    vector = struct.unpack(
                        "<5I", oracle.read(address["g_frame_costs"] + (commit & 31) * 20, 20)
                    )
                    costs.append(
                        dict(
                            gap=history[commit & 31],
                            net=vector[0],
                            logic=vector[1],
                            render=vector[2],
                            irq=vector[3],
                        )
                    )
                    if render_detail is not None:
                        costs[-1]["render_detail"] = list(
                            struct.unpack(
                                "<16I", oracle.read(render_detail + (commit & 31) * 64, 64)
                            )
                        )
                rows.append(
                    dict(
                        update=update,
                        action=battle[8],
                        script=list(script),
                        render_parts=list(
                            struct.unpack("<8I", oracle.read(address["g_render_profile"], 32))
                        ),
                        audio_parts=list(
                            struct.unpack("<24I", oracle.read(address["g_audio_debug"], 96))
                        ),
                        feet=oracle.read(address["g_battle_feet"], 44).hex(),
                        tracks=oracle.read(address["g_battle_script_ip"], 116).hex(),
                        palette=hashlib.sha256(oracle.read(0x05000000, 1024)).hexdigest(),
                        render_signature=render_signature(oracle, address),
                        costs=costs,
                    )
                )
                if effects is not None:
                    rows[-1]["effects"] = effects.observe(oracle)
                if args.capture_pixels:
                    rows[-1]["pixels"] = video_signature(oracle)
                serial = current
            else:
                serial = int.from_bytes(oracle.read(address["g_present_debug"], 4), "little")
            oracle.tick(0)
        else:
            raise TimeoutError(
                f"Command did not complete: submitted={submitted}, started={started}, battle={battle}, status={oracle.status()}"
            )
        if actor_costs is not None:
            actor_cost_values = list(struct.unpack("<8I", oracle.read(actor_costs, 32)))
        if verify_points is not None:
            point_checks = list(struct.unpack("<2I", oracle.read(verify_points, 8)))
        if not started or not rows:
            raise AssertionError("Requested action was not observed")
    costs = [cost for row in rows for cost in row["costs"]]
    if args.rom.read_bytes() != rom_bytes:
        raise RuntimeError("Cartridge changed during the measurement")
    summary = dict(
        rom_sha256=hashlib.sha256(rom_bytes).hexdigest(),
        checkpoint=args.checkpoint,
        command=args.command,
        prepared=args.prepare,
        action_updates=len(rows),
        commits=len(costs),
        late=sum(cost["gap"] > 1 for cost in costs),
        lost_vblanks=sum(max(0, cost["gap"] - 1) for cost in costs),
        over_budget=sum(cost["net"] + cost["irq"] > FRAME_CYCLES for cost in costs),
        stack_margin=stack_low - 0x03007800,
        bank_damaged_bytes=damaged,
        cycles={
            name: summarize([cost[name] for cost in costs])
            for name in ("net", "logic", "render", "irq")
        },
    )
    if opacity is not None:
        summary["opacity_rows_checked"] = len(opacity.checked)
    if effects is not None:
        summary["layer_loans"] = dict(
            four_layer_updates=sum(row["effects"]["layer_count"] == 4 for row in rows),
            bg_updates=sum(row["effects"]["loans"][0]["valid"] != 0 for row in rows),
            tint_updates=sum(row["effects"]["loans"][1]["valid"] != 0 for row in rows),
        )
    if actor_cost_values is not None:
        summary["actor_costs"] = actor_cost_values
    if point_checks is not None:
        summary["stage_point_checks"] = point_checks
        if point_checks[1]:
            raise AssertionError(f"Stage point mismatch: {point_checks}")
    if damaged:
        raise AssertionError(f"IWRAM bank damage: {damaged} bytes")
    return dict(summary=summary, rows=rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=GAME)
    parser.add_argument("--checkpoint", default="boss-magus")
    parser.add_argument(
        "--command", required=True, help="seat:command:tech:target, decimal or 0x-prefixed"
    )
    parser.add_argument(
        "--prepare", action="store_true", help="All techs and full MP before battle entry"
    )
    parser.add_argument("--updates", type=int, default=2400)
    parser.add_argument(
        "--capture-pixels",
        action="store_true",
        help="Fingerprint visible video pixels per native update",
    )
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    args.command = [int(part, 0) for part in args.command.split(":")]
    if len(args.command) != 4 or any(not 0 <= part <= 255 for part in args.command):
        parser.error("Command must contain four byte values")
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with emulator_lock(wait_seconds=30):
        result = measure(args)
    args.out.write_text(json.dumps(result, indent=2) + "\n")
    print(json.dumps(result["summary"], indent=2))


if __name__ == "__main__":
    main()
