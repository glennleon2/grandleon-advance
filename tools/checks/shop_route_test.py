"""Exercise native shops with controller input and all eight saved window designs.

Cold-boot fixtures change only serialized scene/party/configuration metadata,
then recompute the real FRAM journal checksum. Live state and video are read only.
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
from early_scene_test import (
    edit_save_body,
    SHOP_FAREWELL,
    SHOP_GREETING,
    SceneFixture,
    SceneProbe,
    A,
    B,
)
from field_animation_route_test import fixture_save
from emulator_test import ROOT, emulator_lock, symbol
from gba_oracle import GbaOracle
import gba_video

SELECT, UP, R = 4, 64, 256


def themed_save(seed, theme):
    battery, provenance = fixture_save(
        seed, SceneFixture("shop-design-" + str(theme + 1), 118, 896, 144), True
    )
    battery = bytearray(battery)
    with edit_save_body(battery) as body:
        system = 32 + 512 + 64
        body[system + 0x991] = (body[system + 0x991] & 248) | theme
        body[system + 0x992] |= 1
        if theme == 7:
            body[system + 0x982] = 2
            provenance["changed_spans"].append(
                "serialized third active member for full-party shop coverage"
            )
    provenance["changed_spans"].append("serialized window design configuration")
    provenance["fixture_battery_sha256"] = hashlib.sha256(battery).hexdigest()
    return bytes(battery), provenance


def inventory(o):
    vm = o.opening()[31]
    bag = o.read(vm + 0x2400, 512)
    return {item: bag[256 + i] for i, item in enumerate(bag[:256]) if item and bag[256 + i]}


def gold(o):
    return int.from_bytes(o.read(o.opening()[31] + 0x2C53, 3), "little")


def open_shop(o, probe):
    probe.start_menu()
    o.tick(A)
    o.tick(0, 4)
    assert probe.clean()[25] == 118
    o.tick(A)
    o.tick(0)
    probe.wait_for(lambda _: SHOP_GREETING in probe.dialogue(), 500)
    for _ in range(8):
        if not probe.dialogue():
            break
        probe.confirm_page()
        o.tick(0, 15)
    probe.wait_for(lambda s: s[28] >> 24 == 2, 500)
    o.tick(0, 4)


def shop_entry_frames(o, probe):
    probe.initialize()
    run = o._run_one
    last_update, last_frame = o.state()[11], o.frame
    entry = None

    def observe():
        nonlocal last_update, last_frame, entry
        run()
        state = o.state()
        if state[11] != last_update:
            if entry is None and state[28] >> 24 == 2:
                entry = o.frame - last_frame
            last_update, last_frame = state[11], o.frame

    o._run_one = observe
    try:
        open_shop(o, probe)
    finally:
        o._run_one = run
    return entry


# SHOP_BAR_PALETTE's fifteen colours (src/render/render_menu_art.inc).
BAR_INKS = range(129, 144)
# SHOP_BAR_FRAMES (src/world/world.h).
BAR_FRAMES = 42


def item_record(rom, item):
    starts = (0, 0x5A, 0x7B, 0x94, 0xBC)
    cls = sum(item >= limit for limit in starts[1:])
    base = int.from_bytes(rom[0x3FCF0E + cls * 2 : 0x3FCF10 + cls * 2], "little")
    stride = rom[0x3FCF18 + cls]
    at = 0xC0000 + ((base + (item - starts[cls]) * stride) & 65535)
    return rom[at : at + stride]


def run(base_save):
    seed = Path(base_save).read_bytes()
    rom = snes_rom().read_bytes()
    art = gba_video.menu_art(rom)
    checks, cases, images = [], [], []

    def check(condition, label):
        if not condition:
            raise AssertionError(label)
        checks.append(label)

    with emulator_lock(wait_seconds=60):
        boot_address = symbol(GAME_SYMBOLS, "g_boot_debug")
        cache = symbol(GAME_SYMBOLS, "menu_cache")
        for theme in range(8):
            prepared, provenance = themed_save(seed, theme)
            with GbaOracle() as o:
                o.load_battery_save(prepared)
                probe = SceneProbe(o, boot_address)
                opening_frames = shop_entry_frames(o, probe)
                opening_budget = 4 if theme == 7 else 3
                check(
                    opening_frames is not None and opening_frames <= opening_budget,
                    f"Design{theme + 1}: shop opens within {opening_budget} PPU frames ({opening_frames})",
                )
                check(
                    o.read(o.opening()[31] + 0x2991, 1)[0] & 7 == theme,
                    f"Design{theme + 1}: Continue retains selected window design",
                )
                ramp = [
                    colour
                    for row in gba_video.window_ramp(art["window_colors"][theme])
                    for colour in row
                ]
                actual = struct.unpack(f"<{len(ramp)}H", o.read(0x05000002, len(ramp) * 2))
                check(
                    actual == tuple(ramp),
                    f"Design{theme + 1}: palette matches the dialogue RGB5 ramp",
                )
                header = gba_video.shaded_window(art, theme, 240, 24)
                bitmap = o.read(cache, 240 * 24)
                # Inks from 225 are the text; the bar of item types is not up yet.
                check(
                    all(
                        ink >= 225 or (actual[ink - 1] if ink else None) == header[y][x]
                        for y in range(24)
                        for x, ink in enumerate(bitmap[y * 240 : (y + 1) * 240])
                    ),
                    f"Design{theme + 1}: description window matches the cropped and shaded dialogue art",
                )
                path = ROOT / "build/previews" / f"emulator-shop-design-{theme + 1}.png"
                # Capture the readable page after the opening brightness ramp.
                o.tick(0, 24)
                o.screenshot(path)
                image_hash = hashlib.sha256(path.read_bytes()).hexdigest()
                images.append(image_hash)
                case = dict(
                    theme=theme + 1,
                    fixture=provenance,
                    screenshot=str(path),
                    image_sha256=image_hash,
                    opening_ppu_frames=opening_frames,
                )
                timings = []
                cadence = []
                for _ in range(24):
                    frame = o.frame
                    o.tick(0)
                    timings.append(o.state()[17])
                    cadence.append(o.frame - frame)
                check(
                    max(timings) < 280896 and max(cadence) == 1,
                    f"Design{theme + 1}: animated shop remains within one native GBA frame ({max(timings)}cycles, cadence{sorted(set(cadence))})",
                )
                case["peak_update_render_cycles"] = max(timings)
                case["ppu_frames_per_update"] = sorted(set(cadence))
                original_run = o._run_one
                last = [o.state()[11], o.frame]
                navigation = []

                def observe_navigation():
                    original_run()
                    state = o.state()
                    if state[11] != last[0]:
                        navigation.append(o.frame - last[1])
                        last[:] = [state[11], o.frame]

                o._run_one = observe_navigation
                try:
                    # Every row and back: one-line and two-line descriptions.
                    for key in [128] * 7 + [64] * 7:
                        o.tick(key)
                        o.tick(0, 2)
                finally:
                    o._run_one = original_run
                check(
                    max(navigation) <= 1,
                    f"Design{theme + 1}: cursor movement presents each update in one PPU frame (cadence{sorted(set(navigation))})",
                )
                case["navigation_ppu_frames_per_update"] = sorted(set(navigation))
                if theme == 0:
                    before, money = inventory(o), gold(o)

                    def bar_shown():
                        return any(ink in BAR_INKS for ink in o.read(cache, 240 * 24))

                    check(not bar_shown(), "The shop opens without the bar of item types")
                    o.tick(R)
                    o.tick(0, 2)
                    check(bar_shown(), "R brings up the bar of item types")
                    o.tick(0, BAR_FRAMES)
                    check(not bar_shown(), "The bar leaves by itself")
                    # Weapons: the Bronze Blade, one of the one the file can pay for.
                    o.tick(R)
                    o.tick(0, 2)
                    o.tick(A)
                    o.tick(0, 2)
                    check(
                        (gold(o), inventory(o)) == (money, before),
                        "A opens the quantity without trading",
                    )
                    o.tick(B)
                    o.tick(0, 2)
                    check((gold(o), inventory(o)) == (money, before), "B cancels the quantity")
                    o.tick(A)
                    o.tick(0, 2)
                    o.tick(UP)
                    o.tick(0, 2)
                    o.tick(A)
                    o.tick(0, 4)
                    after = inventory(o)
                    changed = [item for item in after if after[item] != before.get(item, 0)]
                    check(len(changed) == 1, "Buy one changes exactly one inventory stack")
                    item = changed[0]
                    record = item_record(rom, item)
                    price = int.from_bytes(record[1:3], "little")
                    check(
                        after[item] == before.get(item, 0) + 1,
                        "Buy one increments the selected item once",
                    )
                    check(gold(o) == money - price, "Buy one deducts the original ROM price")
                    o.screenshot(ROOT / "build/previews/emulator-shop-purchased.png")
                    # An early file can buy the first Iron Blade, then fail
                    # the same purchase without changing its inventory.
                    o.tick(A)
                    o.tick(0, 2)  # Dismiss the thanks.
                    if gold(o) < price:
                        before_failure = (gold(o), inventory(o))
                        o.tick(A)
                        o.tick(0, 4)
                        check(
                            (gold(o), inventory(o)) == before_failure,
                            "Insufficient gold leaves inventory and money unchanged",
                        )
                        o.tick(A)
                        o.tick(0, 2)
                    o.tick(SELECT)
                    o.tick(0, 4)
                    vm = o.opening()[31]
                    bag = o.read(vm + 0x2400, 512)
                    sellable = [
                        value
                        for i, value in enumerate(bag[:256])
                        if value
                        and value < 0xF2
                        and bag[256 + i]
                        and not (item_record(rom, value)[0] & 4)
                    ]
                    for _ in range(sellable.index(item)):
                        o.tick(128)
                        o.tick(0)
                    before_sale, money_sale = inventory(o), gold(o)
                    o.screenshot(ROOT / "build/previews/emulator-shop-sell.png")
                    o.tick(A)
                    o.tick(0, 2)
                    o.tick(A)
                    o.tick(0, 4)
                    check(
                        inventory(o).get(item, 0) == before_sale[item] - 1,
                        "Sell one decrements the selected item once",
                    )
                    check(
                        gold(o) == money_sale + (price + 1) // 2,
                        "Sell one adds the original half-price value",
                    )
                    case["trade"] = dict(
                        item=item, price=price, gold_before=money, gold_after=gold(o)
                    )
                    o.tick(A)
                    o.tick(0, 2)
                o.tick(B)
                o.tick(0)
                probe.wait_for(lambda _: SHOP_FAREWELL in probe.dialogue(), 500)
                check(
                    probe.clean()[28] >> 24 == 0,
                    f"Design{theme + 1}: B resumes the original shopkeeper event",
                )
                cases.append(case)
                identity = o.system
        check(
            len(set(images)) == 8, "All eight settings produce visibly distinct actual shop frames"
        )
    report = dict(
        check_count=len(checks),
        checks=checks,
        cases=cases,
        rom_sha256=identity["rom_sha256"],
        scope="Eight prepared-FRAM shop entries; native controller Buy/Sell/farewell, read-only live memory and video",
    )
    path = ROOT / "build/shop-test-report.json"
    path.write_text(json.dumps(report, indent=2) + "\n")
    print(
        json.dumps(
            dict(
                passed=True, checks=len(checks), report=str(path), rom_sha256=identity["rom_sha256"]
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
