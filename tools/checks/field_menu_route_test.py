"""Actual mGBA purchase/equip/use/cast/formation/save cycle.

The one prepared FRAM fixture supplies a three-member roster, injuries, money
and two restorative stacks before boot. All later changes use normal buttons;
live RAM and video are only read, but for the byte of Spekkio's lesson. This is isolated
menu coverage.
"""

from __future__ import annotations
import argparse
import hashlib
import json
import struct
from contextlib import nullcontext
from pathlib import Path

import toolpath  # noqa: F401
from cartridge import GAME, GAME_SYMBOLS
from early_scene_test import (
    stand_on_save_point,
    edit_save_body,
    SHOP_GREETING,
    SceneFixture,
    SceneProbe,
    prepare_save,
    records,
)
from PIL import Image
from emulator_test import ROOT, emulator_lock, symbol
from gba_oracle import GbaOracle
from shop_route_test import inventory, gold
from stack_probe import stack_usage

A, B, START, UP, DOWN, R = 1, 2, 8, 64, 128, 256
MAGIC_TAUGHT = 0x4000 + 0x1E0  # global $7F01E0 in the event VM (DIV-047)
ROOT_BADGE = (156, 36, 204, 52)
PLAIN_COLOURS = 4


def prepared_menu_save(seed):
    battery, provenance = prepare_save(
        seed, SceneFixture("three-member-field-menus", 118, 896, 144, story=21, era=1)
    )
    battery = bytearray(battery)
    with edit_save_body(battery) as body:
        system = 32 + 512 + 64
        body[system + 0x980 : system + 0x989] = bytes([0, 2, 4] + [128] * 6)
        body[32 + 0x1DF] = 0x80  # Crono is locked by the source story mask.
        body[32 + 0x1CF] &= 0x7F  # The seed was saved on a save point; the market has none.
        body[system + 0x400 : system + 0x600] = bytes(512)
        for slot, item, count in ((0, 0xBD, 3), (1, 0xC0, 2)):
            body[system + 0x400 + slot] = item
            body[system + 0x500 + slot] = count
        body[system + 0xC53 : system + 0xC56] = (2000).to_bytes(3, "little")
        for pc in (0, 2):
            struct.pack_into("<H", body, system + 0x603 + pc * 80, 1)
    provenance["changed_spans"] += [
        "serialized Crono/Lucca/Frog roster and original Crono lock",
        "serialized 2000G, three Potions and two Ethers",
        "serialized injuries for Crono and Lucca (1HP)",
    ]
    provenance["fixture_battery_sha256"] = hashlib.sha256(battery).hexdigest()
    return bytes(battery), provenance


def run(base_save, rom=None, symbol_file=None, isolated=False):
    rom = Path(rom) if rom else GAME
    if isolated and not symbol_file:
        raise ValueError("Isolated replay requires explicit matching symbols")
    before_rom = hashlib.sha256(rom.read_bytes()).hexdigest()
    oracle_options = {"directory": ROOT / "build/oracle/extras-field"} if isolated else {}
    checks, captures, timings, stacks = [], [], [], []

    def check(value, message):
        if not value:
            raise AssertionError(message)
        checks.append(message)

    with nullcontext() if isolated else emulator_lock(wait_seconds=240):
        symbols = Path(symbol_file) if symbol_file else GAME_SYMBOLS
        boot_address = symbol(symbols, "g_boot_debug")
        menu_address = symbol(symbols, "g_field_menu")
        prepared, provenance = prepared_menu_save(Path(base_save).read_bytes())

        def menu(o):
            values = struct.unpack("<I10B2x", o.read(menu_address, 16))
            return dict(
                zip(
                    (
                        "revision",
                        "page",
                        "root",
                        "cursor",
                        "character",
                        "gear",
                        "target",
                        "picked",
                        "message",
                        "item",
                        "tech",
                    ),
                    values,
                )
            )

        def sheet(o, pc):
            return o.read(o.opening()[31] + 0x2600 + pc * 80, 80)

        def hp(o, pc):
            return int.from_bytes(sheet(o, pc)[3:5], "little")

        def mp(o, pc):
            return int.from_bytes(sheet(o, pc)[7:9], "little")

        def press(o, keys):
            o.tick(keys)
            o.tick(0, 2)

        def page(o, root):
            check(
                menu(o)["page"] == 0, "Root field menu is ready before selecting page" + str(root)
            )
            for _ in range(8):  # The cursor passes over Save where it is barred.
                if menu(o)["root"] == root:
                    break
                press(o, DOWN)
            press(o, A)

        def capture(o, label):
            o.tick(0, 2)
            path = ROOT / "build/previews" / ("emulator-field-menu-" + label + ".png")
            o.screenshot(path)
            captures.append(
                dict(
                    label=label,
                    path=str(path),
                    sha256=hashlib.sha256(path.read_bytes()).hexdigest(),
                )
            )

        def badge_drawn():
            """Whether the last capture holds more than the window beside the lead."""
            picture = Image.open(captures[-1]["path"]).convert("RGB")
            return len(picture.crop(ROOT_BADGE).getcolors()) > PLAIN_COLOURS

        def close_dialogue(o, probe):
            for _ in range(20):
                if not probe.dialogue():
                    o.tick(0, 12)
                    if not probe.dialogue():
                        return
                probe.confirm_page()
            raise AssertionError("Original shop dialogue did not release field control")

        with GbaOracle(rom=rom, **oracle_options) as o:
            o.load_battery_save(prepared)
            probe = SceneProbe(o, boot_address)
            probe.start_menu()
            press(o, A)
            check(
                probe.clean()[25] == 118,
                "Continue executes original600AD market entry with prepared party",
            )
            check(
                o.opening()[8] & 0xFFFFFF == 0x040200,
                "Crono/Lucca/Frog are active source roster members",
            )
            press(o, A)
            probe.wait_for(lambda _: SHOP_GREETING in probe.dialogue(), 500)
            close_dialogue(o, probe)
            probe.wait_for(lambda s: s[28] >> 24 == 2, 500)
            # The room fades out and the shop page in before it takes input.
            o.tick(0, 24)
            before, money = inventory(o), gold(o)
            # The blade heads the list: its quantity, then the purchase.
            press(o, A)
            press(o, A)
            check(
                inventory(o).get(2, 0) == before.get(2, 0) + 1,
                "Ordinary shop purchase adds a Bronze Blade",
            )
            check(gold(o) < money, "Shop purchase deducts gold")
            press(o, B)
            press(o, B)  # The first B clears the shop's thanks.
            probe.wait_for(lambda _: probe.dialogue(), 200)
            close_dialogue(o, probe)
            o.tick(0, 30)
            press(o, START)
            o.tick(0, 8)
            check(o.state()[5] == 2 and menu(o)["page"] == 0, "START opens complete field menu")
            capture(o, "root-three-members")
            check(not badge_drawn(), "No element shows before Spekkio's first lesson")
            taught = o.opening()[31] + MAGIC_TAUGHT
            o.write(taught, bytes([1]))
            press(o, B)
            o.tick(0, 30)
            press(o, START)
            o.tick(0, 8)
            capture(o, "root-elements-known")
            check(badge_drawn(), "Elements show for everyone after the lesson")
            o.write(taught, bytes([0]))
            page(o, 3)
            check(menu(o)["page"] == 3, "Equipment page opens from ordinary root selection")
            press(o, A)
            check(menu(o)["page"] == 4, "A on Weapon opens eligible equipment candidates")
            capture(o, "weapon-preview")
            press(o, A)
            check(
                sheet(o, 0)[41] == 2 and inventory(o).get(1) == 1 and not inventory(o).get(2),
                "Equipping purchased Bronze Blade moves it out of bag and returns Wooden Sword",
            )
            capture(o, "equipped")
            press(o, B)
            page(o, 2)
            check(menu(o)["page"] == 1, "Items page opens")
            press(o, A)
            check(
                menu(o)["page"] == 2 and menu(o)["item"] == 0xBD,
                "Potion selection opens party target picker",
            )
            capture(o, "item-targets")
            press(o, A)
            check(
                hp(o, 0) == 51 and inventory(o)[0xBD] == 2,
                "Potion restores original fixed50HP and consumes one",
            )
            press(o, A)
            check(hp(o, 0) == 70 and inventory(o)[0xBD] == 1, "Second Potion clamps to maximumHP")
            press(o, A)
            check(
                hp(o, 0) == 70 and inventory(o)[0xBD] == 1 and menu(o)["message"] == 1,
                "A full target refuses without consuming the final Potion",
            )
            press(o, B)
            press(o, B)
            page(o, 5)
            press(o, R)
            press(o, R)
            check(
                menu(o)["character"] == 2 and menu(o)["page"] == 6,
                "L/R tech navigation reaches Frog",
            )
            check(menu(o)["cursor"] == 0, "Frog begins on his actual learned Slurp")
            capture(o, "frog-techs")
            press(o, A)
            press(o, DOWN)
            check(
                menu(o)["page"] == 7 and menu(o)["target"] == 1,
                "Slurp target selector reaches Lucca",
            )
            before_hp, before_mp = hp(o, 2), mp(o, 4)
            press(o, A)
            check(
                hp(o, 2) > before_hp and mp(o, 4) == before_mp - 1,
                "Ordinary field Slurp heals Lucca and pays Frog1MP",
            )
            capture(o, "slurp-target")
            press(o, B)
            press(o, B)
            page(o, 4)
            capture(o, "status")
            press(o, B)
            page(o, 6)
            press(o, A)
            check(
                menu(o)["message"] == 6 and menu(o)["picked"] == 255,
                "Source story lock prevents selecting Crono for exchange",
            )
            press(o, DOWN)
            press(o, A)
            press(o, DOWN)
            press(o, A)
            check(
                o.opening()[8] & 0xFFFFFF == 0x020400,
                "Ordinary party controls exchange Lucca and Frog",
            )
            check(menu(o)["message"] == 4, "Formation transaction reports success")
            capture(o, "party-reordered")
            press(o, B)
            audio_address = symbol(symbols, "g_audio_debug")

            def music(o):
                debug = struct.unpack("<24I", o.read(audio_address, 96))
                return debug[1], debug[2] & 0xFF, debug[3]

            field_song, _, field_ticks = music(o)
            page(o, 7)
            extra_address = symbol(symbols, "g_extras")
            check(
                o.read(extra_address + 12, 2) == b"\x03\x04"
                and o.read(extra_address + 15, 1) == b"\x01",
                "Field Bestiary opens directly without title Extras navigation",
            )
            capture(o, "field-bestiary")
            o.tick(0, 120)
            song, playing, _ = music(o)
            check(song == 81 and playing, "Battle 2 plays while the field Bestiary is open")
            check(
                o.read(o.opening()[31] + 0x2FF0 + 4, 1)[0] & 2,
                "The first viewing records Battle 2 as heard",
            )
            press(o, B)
            o.tick(0, 8)
            song, playing, ticks = music(o)
            check(song == field_song and playing, "Closing the Bestiary brings the field song back")
            check(
                field_ticks <= ticks < field_ticks + 100, "The field song resumes where it stopped"
            )
            check(
                menu(o)["page"] == 0 and menu(o)["root"] == 7,
                "B from field Bestiary restores its calling field menu",
            )
            # The cursor passes over a barred Save, which a save point opens.
            press(o, DOWN)
            check(menu(o)["root"] == 1, "The cursor passes over Save away from a save point")
            stand_on_save_point(o)
            page(o, 0)
            # File1 already contains the prepared seed: A requests overwrite,
            # then another A confirms the real FRAM transaction.
            press(o, A)
            press(o, A)
            check(probe.boot()[14] & 1, "Save through root field controls retains file1")
            capture(o, "saved")
            persisted = dict(
                party=o.opening()[8] & 0xFFFFFF,
                bag=inventory(o),
                sheets={str(pc): sheet(o, pc).hex() for pc in (0, 2, 4)},
                gold=gold(o),
            )
            saved = o.battery_save()
            check(
                max(records(saved), key=lambda x: x["generation"])["generation"] > 1,
                "Save commits a new journal generation after all transactions",
            )
            identity = o.system
            press(o, B)
            press(o, B)
            # Final menu navigation and field rendering retain ordinary input.
            for _ in range(20):
                o.tick(0)
                timings.append(o.state()[17])
            check(
                o.state()[5] == 0,
                "B returns from Save and the field menu to ordinary field control",
            )
            stacks.append(
                dict(phase="purchase/equipment/item/tech/party/save route", **stack_usage(o))
            )
        with GbaOracle(rom=rom, **oracle_options) as o:
            o.load_battery_save(saved)
            probe = SceneProbe(o, boot_address)
            probe.start_menu()
            press(o, A)
            check(
                o.opening()[8] & 0xFFFFFF == persisted["party"],
                "Cold Continue preserves changed party order",
            )
            check(
                inventory(o) == persisted["bag"] and gold(o) == persisted["gold"],
                "Cold Continue preserves inventory and gold",
            )
            check(
                all(sheet(o, pc).hex() == persisted["sheets"][str(pc)] for pc in (0, 2, 4)),
                "Cold Continue preserves equipment, injuries, healing, MP and derived sheet data",
            )
            press(o, START)
            capture(o, "cold-reloaded")
            stacks.append(dict(phase="cold Continue and field menu", **stack_usage(o)))
        for stack in stacks:
            check(stack["canary_present"], f"The stack holds: {stack['phase']}")
        check(
            hashlib.sha256(rom.read_bytes()).hexdigest() == before_rom,
            "Isolated cartridge remained unchanged during replay",
        )
        report = dict(
            passed=True,
            check_count=len(checks),
            checks=checks,
            captures=captures,
            fixture=provenance,
            rom_sha256=identity["rom_sha256"],
            scope="Prepared three-member market entry; all subsequent transactions use ordinary controller input; read-only live RAM/video",
            final_field_peak_cycles=max(timings),
            stack_usage=stacks,
        )
        path = ROOT / "build/field-menu-test-report.json"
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
    parser.add_argument("--rom", type=Path)
    parser.add_argument("--symbols", type=Path)
    parser.add_argument(
        "--isolated",
        action="store_true",
        help="Use a unique local libretro session on an immutable cartridge; no shared GDB port",
    )
    args = parser.parse_args()
    run(args.base_save, args.rom, args.symbols, args.isolated)
