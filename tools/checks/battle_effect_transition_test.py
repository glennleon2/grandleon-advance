"""Check effect ownership across Napalm and subsequent Magus casts.

A CTA_BOSS_PROBE cartridge permits --force-lightning to select the original
enemy Lightning II record through the existing AI probe. Party commands still
use the normal command validator. The fixture prepares techs/MP before entry;
it never edits graphics, effect state, timing or renderer memory.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import struct

import toolpath  # noqa: F401
from cartridge import GAME
from gfx import decode_tiles
from battle_speed_profile import prepare_party, render_signature, video_signature
from emulator_test import emulator_lock, symbol
from gba_oracle import GbaOracle
from stage_pacing import BATTLE_MAGIC, BATTLE_RUNNING, enter_checkpoint, poke

NAPALM_TECH = 20
LIGHTNING_II_TECH = 0x9F
MAGUS_ID = 0xF9
FX_TILE_COUNT = 512
FX_TILE_BYTES = 32
FX_SHEET_STEPS = 16


def effect_sheet(effect, bank_cf, bank_d1):
    """CD/0FB3's two 4bpp copies of the ROM's planar sheet, including flips."""
    layout = bank_d1[0xA233 + effect * 6 : 0xA239 + effect * 6]
    base = layout[1] | ((layout[0] >> 6) & 1) << 8
    output = bytearray(FX_TILE_COUNT * FX_TILE_BYTES)
    for sheet in range(4):
        for tile in range(64):
            address = ((((base + 2 * sheet) & 511) << 6) + 0x8000 + tile * 2) & 0xFFFF
            word = bank_cf[address] | bank_cf[(address + 1) & 0xFFFF] << 8
            source = ((word & 0x1FFF) << 3) & 0xFFFF
            kind = word >> 14
            if sheet == 3 and tile in (46, 47, 62, 63):
                continue
            planar = bytes(bank_cf[(source + offset) & 0xFFFF] for offset in range(16))
            pixels = next(decode_tiles(planar, 2))
            for row in range(8):
                for column in range(8):
                    source_row = 7 - row if kind & 2 else row
                    source_column = 7 - column if kind & 1 else column
                    pixel = pixels[source_row * 8 + source_column]
                    for copy, ink in enumerate((8, 12)):
                        value = pixel | ink if pixel else 0
                        offset = (
                            (sheet * 64 + tile + copy * 256) * FX_TILE_BYTES + row * 4 + column // 2
                        )
                        output[offset] |= value << ((column & 1) * 4)
    return output


def measure(args):
    image = args.rom.read_bytes()
    symbols = args.rom.with_suffix(".sym")
    names = (
        "g_developer_debug",
        "g_battle_debug",
        "g_battle_anim_debug",
        "g_battle_script_debug",
        "g_battle_choice",
        "g_present_debug",
        "g_present_history",
        "g_frame_costs",
        "g_video",
        "active_raster",
        "active_raster_lines",
        "active_raster_first",
        "active_raster_width",
        "active_win0h",
        "active_affine_window",
        "fx_bg_key",
        "fx_bg_host",
        "fx_sheet_step",
        "fx_tint_layer",
    )
    at = {name: symbol(symbols, name) for name in names}
    if args.force_lightning:
        at["g_force_tech"] = symbol(symbols, "g_force_tech")
    banks = {}
    for bank in ("cf", "d1"):
        address = symbol(symbols, f"ct_battle_bank_{bank}") - 0x08000000
        banks[bank] = image[address : address + 65536]
        if len(banks[bank]) != 65536:
            raise ValueError(f"Incomplete {bank.upper()} bank in cartridge")
    rows, transitions, sheets = [], [], {}
    submitted = sheet_checks = 0
    napalm_seen = lightning_seen = False
    previous_identity = stable_sheet = None
    stable_frames = 0
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with (
        emulator_lock(wait_seconds=30),
        GbaOracle(args.rom, directory=args.out.parent / "transition-frontend") as oracle,
    ):
        enter_checkpoint(oracle, at["g_developer_debug"], "boss-magus")
        for _ in range(8000):
            battle = struct.unpack("<32I", oracle.read(at["g_battle_debug"], 128))
            if battle[:2] == (BATTLE_MAGIC, BATTLE_RUNNING):
                break
            if battle[1] == 0:
                prepare_party(oracle)
            oracle.run(1)
        else:
            raise TimeoutError("Magus checkpoint did not reach battle")
        if args.force_lightning:
            poke(oracle, at["g_force_tech"], struct.pack("<I", MAGUS_ID << 16 | LIGHTNING_II_TECH))
        previous_serial = int.from_bytes(oracle.read(at["g_present_debug"], 4), "little")
        for update in range(args.updates):
            battle = struct.unpack("<32I", oracle.read(at["g_battle_debug"], 128))
            actor = struct.unpack("<16I", oracle.read(at["g_battle_anim_debug"], 64))[4]
            script = struct.unpack("<4I", oracle.read(at["g_battle_script_debug"], 16))
            if submitted < args.repeat and not battle[8]:
                party = [word for word in battle[16:19] if word & 0xFFFF]
                if party and all(word >> 24 == 1 for word in party):
                    poke(oracle, at["g_battle_choice"], bytes([1, 1, 1, NAPALM_TECH, 3, 0, 0, 0]))
                    submitted += 1
            if oracle.read(at["g_battle_choice"], 1)[0] == 3:
                raise AssertionError("Normal command validator refused Napalm")
            effect = int.from_bytes(oracle.read(at["fx_bg_key"], 2), "little")
            host = oracle.read(at["fx_bg_host"], 1)[0]
            step = oracle.read(at["fx_sheet_step"], 1)[0]
            tint = oracle.read(at["fx_tint_layer"], 1)[0]
            identity = (battle[8], actor, script[0] >> 16, effect)
            if identity != previous_identity:
                transitions.append(dict(update=update, identity=identity))
                previous_identity = identity
            if battle[8] and actor == 1 and script[0] >> 16 == NAPALM_TECH:
                napalm_seen = True
            if napalm_seen and battle[8] and actor >= 3 and script[0] >> 16 == LIGHTNING_II_TECH:
                lightning_seen = True
            ready = effect if host != 255 and step == FX_SHEET_STEPS and not tint else None
            stable_frames = stable_frames + 1 if ready is not None and ready == stable_sheet else 0
            stable_sheet = ready
            # The live step counter increments before its final conversion finishes.
            # A second completed update guarantees that the whole sheet is available.
            if stable_frames >= 2:
                if effect not in sheets:
                    sheets[effect] = effect_sheet(effect, banks["cf"], banks["d1"])
                actual = oracle.read(0x06008000, FX_TILE_COUNT * FX_TILE_BYTES)
                expected = sheets[effect]
                if actual != expected:
                    bad = [
                        tile
                        for tile in range(FX_TILE_COUNT)
                        if actual[tile * FX_TILE_BYTES : (tile + 1) * FX_TILE_BYTES]
                        != expected[tile * FX_TILE_BYTES : (tile + 1) * FX_TILE_BYTES]
                    ]
                    raise AssertionError(
                        f"Effect {effect:02X} has stale or corrupt sheet tiles: {bad}"
                    )
                sheet_checks += 1
            serial = int.from_bytes(oracle.read(at["g_present_debug"], 4), "little")
            history = struct.unpack("<32I", oracle.read(at["g_present_history"], 128))
            costs = []
            for commit in range(previous_serial + 1, serial + 1):
                cost = struct.unpack(
                    "<5I", oracle.read(at["g_frame_costs"] + (commit & 31) * 20, 20)
                )
                costs.append(dict(gap=history[commit & 31], net=cost[0], irq=cost[3]))
            previous_serial = serial
            rows.append(
                dict(
                    action=battle[8],
                    actor=actor,
                    script=list(script),
                    effect=effect,
                    costs=costs,
                    pixels=video_signature(oracle),
                    render=render_signature(oracle, at),
                    palette=hashlib.sha256(oracle.read(0x05000000, 1024)).hexdigest(),
                )
            )
            if args.ppu_frames:
                oracle.run(1)
            else:
                oracle.tick(0)
    if args.rom.read_bytes() != image:
        raise RuntimeError("Cartridge changed during transition replay")
    if not napalm_seen or not lightning_seen or not sheet_checks:
        raise AssertionError(
            "Napalm followed by Lightning II with a complete effect sheet was not observed"
        )
    costs = [cost for row in rows for cost in row["costs"]]
    return dict(
        rom_sha256=hashlib.sha256(image).hexdigest(),
        updates=len(rows),
        sheet_checks=sheet_checks,
        sheet_effects=sorted(sheets),
        late=sum(cost["gap"] > 1 for cost in costs),
        lost_refreshes=sum(max(0, cost["gap"] - 1) for cost in costs),
        transitions=transitions,
        rows=rows,
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=GAME)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument(
        "--force-lightning", action="store_true", help="Requires a CTA_BOSS_PROBE cartridge"
    )
    parser.add_argument("--repeat", type=int, default=1)
    parser.add_argument("--updates", type=int, default=3200)
    parser.add_argument(
        "--ppu-frames", action="store_true", help="Capture every refresh instead of native updates"
    )
    args = parser.parse_args()
    if not 1 <= args.repeat <= 3 or args.updates < 1:
        parser.error("repeat must be 1..3 and updates must be positive")
    result = measure(args)
    args.out.write_text(json.dumps(result, indent=2) + "\n")
    print(json.dumps({key: value for key, value in result.items() if key != "rows"}, indent=2))


if __name__ == "__main__":
    main()
