"""Replay the Arena shop and title journal using ordinary controller input."""

import argparse
import hashlib
import json
from pathlib import Path
import statistics
import struct

import toolpath  # noqa: F401
from cartridge import GAME_SYMBOLS
from early_scene_test import A, B, DOWN, UP, SceneProbe, checksum, records
from emulator_test import ROOT, emulator_lock, symbol
from gba_oracle import GbaOracle

SELECT = 4
RIGHT = 16
KEY_R = 256
SUPPLIES = 0x2E92
GOLD = 0x2C53


def run(seed_path):
    seed = seed_path.read_bytes()
    checks = []
    captures = []
    symbols = GAME_SYMBOLS

    def check(value, label):
        if not value:
            raise AssertionError(label)
        checks.append(label)

    with emulator_lock(wait_seconds=60), GbaOracle() as oracle:
        oracle.load_battery_save(seed)
        probe = SceneProbe(oracle, symbol(symbols, "g_boot_debug"))

        def tap(key):
            oracle.tick(key)
            oracle.tick(0)

        def current():
            state = probe.clean()
            return state, oracle.opening(state), probe.dialogue()

        def wait(predicate, walk=None, limit=4000):
            for frame in range(limit):
                state, view, dialogue = current()
                if predicate(state, view, dialogue):
                    return state, view
                if dialogue:
                    oracle.tick(A if frame % 8 == 1 else 0)
                elif state[25] == 667 and not state[28] & 0xFF000101 and walk:
                    walk(state)
                else:
                    oracle.tick(0)
            oracle.screenshot(ROOT / "build/previews/arena-shop-route-failure.png")
            raise AssertionError((oracle.status(), probe.dialogue(), view[32:59]))

        def shop_walk(state):
            x, y = state[6:8]
            if x < 208:
                oracle.tick(UP if y > 199 else RIGHT)
            elif y > 200:
                oracle.tick(UP)
            else:
                tap(UP)
                tap(A)

        def save_walk(state):
            x, y = state[6:8]
            if x < 481:
                oracle.tick(DOWN if y < 273 else RIGHT)
            elif y > 249:
                oracle.tick(UP)
            else:
                oracle.tick(A, 12)
                oracle.tick(0)

        def capture(label):
            oracle.tick(0, 2)
            path = ROOT / "build/previews" / f"arena-shop-{label}.png"
            path.parent.mkdir(parents=True, exist_ok=True)
            oracle.screenshot(path)
            captures.append(str(path))

        probe.start_menu()
        for key in (UP, RIGHT, A, A):
            tap(key)
        _, view = wait(lambda state, _view, _text: state[28] >> 24 == 2, shop_walk)
        oracle.tick(0, 40)
        system = view[31]

        def gold():
            return int.from_bytes(oracle.read(system + GOLD, 3), "little")

        supplies = oracle.read(system + SUPPLIES, 8)
        initial_gold = gold()
        check(initial_gold == 400, "Source fixture enters the shop with 400 G")
        check(supplies == bytes([1] * 8), "Source fixture retains all eight adoption supplies")
        capture("buy")
        profile_address = symbol(symbols, "g_render_profile")
        render_cycles = []
        for _ in range(120):
            oracle.tick(0)
            render_cycles.append(struct.unpack("<I", oracle.read(profile_address + 4, 4))[0])
        tap(KEY_R)
        capture("monster")
        tap(A)
        tap(A)
        check(gold() == 400, "The monster page takes no trade")
        tap(KEY_R)
        capture("buy-again")
        tap(A)
        check(gold() == 400, "A opens the quantity without trading")
        capture("quantity")
        tap(A)
        check(
            gold() == 300 and oracle.read(system + SUPPLIES, 1) == b"\x02",
            "A buys one Slops at the recovered 100 G price",
        )
        capture("thanks")
        tap(A)
        check(gold() == 300, "A dismisses the message without trading")
        tap(UP)
        tap(A)
        check(
            gold() == 300 and oracle.read(system + SUPPLIES + 7, 1) == b"\x01",
            "Unaffordable 500 G supply leaves gold and inventory unchanged",
        )
        capture("insufficient-gold")
        tap(A)
        tap(SELECT)
        tap(A)
        tap(A)
        check(
            gold() == 350 and oracle.read(system + SUPPLIES, 1) == b"\x01",
            "Select switches to Sell and A twice sells one Slops for 50 G",
        )
        capture("sell")
        tap(A)
        tap(B)
        wait(lambda state, _view, _text: state[25] == 667 and not state[28] & 0xFF000101)
        check(True, "B closes the shop and the Arena field script resumes without a fault")
        wait(lambda state, _view, _text: state[28] >> 24 == 3, save_walk)
        tap(A)
        tap(A)
        capture("saved")
        tap(B)
        wait(lambda state, _view, _text: state[25] == 667 and not state[28] & 0xFF000101)
        saved = oracle.battery_save()
        committed = max(records(saved), key=lambda row: row["generation"])
        original = max(records(seed), key=lambda row: row["generation"])
        check(
            committed["body"][:32] == original["body"][:32],
            "Title Arena saving preserves the committed story location and clock",
        )
        check(
            committed["body"][32:544] == original["body"][32:544],
            "Title Arena saving preserves every story flag",
        )
        saved_path = ROOT / "build/arena-shop-earned.fram"
        saved_path.write_bytes(saved)
        identity = hashlib.sha256(oracle.rom_path.read_bytes()).hexdigest()

    with emulator_lock(wait_seconds=60), GbaOracle() as oracle:
        oracle.load_battery_save(saved)
        probe = SceneProbe(oracle, symbol(symbols, "g_boot_debug"))
        probe.start_menu()
        oracle.tick(A)
        oracle.tick(0, 4)
        view = oracle.opening(probe.clean())
        check(
            int.from_bytes(oracle.read(view[31] + GOLD, 3), "little") == 350,
            "Cold Continue restores the settled shop gold",
        )
        check(
            oracle.read(view[31] + SUPPLIES, 8) == supplies,
            "Cold Continue restores all eight settled supply counts",
        )

    # The isolated journal fixture exercises a source price of 1 G, whose
    # Arena sale value is zero, alongside excluded accessories and equipment.
    prepared = bytearray(seed)
    record = max(records(seed), key=lambda row: row["generation"])
    header = record["offset"]
    body_start = header + 24
    system_start = body_start + 32 + 512 + 64
    prepared[system_start + 0x400 : system_start + 0x600] = bytes(512)
    prepared[system_start + 0x400 : system_start + 0x403] = bytes((73, 149, 242))
    prepared[system_start + 0x500 : system_start + 0x503] = bytes((1, 1, 1))
    prepared[system_start + SUPPLIES - 0x2000 : system_start + SUPPLIES - 0x2000 + 8] = bytes(8)
    digest = checksum(
        (prepared[header : header + 12], prepared[body_start : body_start + len(record["body"])])
    )
    struct.pack_into("<I", prepared, header + 12, digest)
    with emulator_lock(wait_seconds=60), GbaOracle() as oracle:
        oracle.load_battery_save(bytes(prepared))
        probe = SceneProbe(oracle, symbol(symbols, "g_boot_debug"))
        probe.start_menu()
        for key in (UP, RIGHT, A, A):
            tap(key)
        _, view = wait(lambda state, _view, _text: state[28] >> 24 == 2, shop_walk)
        oracle.tick(0, 40)
        system = view[31]
        initial_gold = gold()
        tap(SELECT)
        capture("zero-price")
        tap(A)
        tap(A)
        check(
            gold() == initial_gold and oracle.read(system + 0x2500, 1) == b"\x00",
            "The source 1 G weapon sells once for zero gold",
        )
        tap(A)
        capture("empty-sell-list")
        tap(A)
        check(
            gold() == initial_gold and oracle.read(system + 0x2501, 2) == b"\x01\x01",
            "The empty sell list preserves excluded accessories and protected equipment",
        )

    report = dict(
        passed=len(checks),
        checks=checks,
        captures=captures,
        rom_sha256=identity,
        seed_sha256=hashlib.sha256(seed).hexdigest(),
        cached_shop_render_cycles=dict(
            samples=len(render_cycles),
            median=statistics.median(render_cycles),
            peak=max(render_cycles),
        ),
        saved_battery=str(saved_path),
        input="Ordinary controller buttons; live memory read only",
        zero_price_fixture="Serialized bag and supplies changed before cold boot; journal checksum recomputed",
    )
    path = ROOT / "build/arena-shop-route-report.json"
    path.write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(dict(passed=len(checks), report=str(path))))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--seed", type=Path, default=ROOT / "build/arena-title-earned.fram")
    run(parser.parse_args().seed)
