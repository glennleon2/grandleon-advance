"""Capture new locations with explicitly prepared native FRAM save fixtures.

The seed is a real bedroom save made with ordinary controller input. Fixtures
change serialized scene-entry metadata and the storyline byte, then recompute
the cartridge journal checksum. The frontend mounts each fixture before boot;
Continue and all subsequent events execute on the emulated ARM7. No game WRAM,
event PCs, actor positions or video memory are patched. This is isolated scene
verification, not a claim of an uninterrupted new-game-to-castle playthrough.
"""

from __future__ import annotations

import argparse
from contextlib import contextmanager
import hashlib
import json
from pathlib import Path
import struct

import toolpath  # noqa: F401
from cartridge import GAME_SYMBOLS
from emulator_test import ROOT, emulator_lock, symbol
from gba_oracle import GbaOracle
from checkpoints import SceneFixture, EARLY_FIXTURES  # noqa: F401 -- SceneFixture is re-exported to the route tests

A, B, START, UP, DOWN = 1, 2, 8, 64, 128
HEADER, PAYLOAD, GLOBAL_OFFSET = 24, 4704, 32
COMMIT_OFFSET, COMMIT = 20, 0xA5
# Payload bytes by bank version (src/core/save.h): version 3 appends the 19 vehicle
# bytes, version 4 then the 240 area-map exploration bytes. Each version keeps
# the earlier layout as its prefix, so body[:PAYLOAD] reads the same in all.
VEHICLE_BYTES, EXPLORED_BYTES = 19, 240
PAYLOAD_BY_VERSION = {
    1: PAYLOAD,
    2: PAYLOAD,
    3: PAYLOAD + VEHICLE_BYTES,
    4: PAYLOAD + VEHICLE_BYTES + EXPLORED_BYTES,
}


def checksum(parts):
    value = 2166136261
    for part in parts:
        for byte in part:
            value = ((value ^ byte) * 16777619) & 0xFFFFFFFF
    return value


def records(battery):
    """Read the real v1-v4 codec, retaining committed valid banks."""
    if len(battery) != 32768:
        raise ValueError("Expected the native cartridge's 32 KiB battery image")
    result = []
    for offset in (0, 5120, 10240, 15360, 16384, 20480, 25600):
        h = battery[offset : offset + HEADER]
        if len(h) != HEADER or h[:4] != b"CTAS" or h[COMMIT_OFFSET] != COMMIT:
            continue
        version, length = struct.unpack_from("<HH", h, 4)
        generation, digest, inverse = struct.unpack_from("<III", h, 8)
        slot = h[21] if version >= 2 else 0
        if version == 1 and offset not in (0, 16384):
            continue
        if version >= 2 and (slot >= 3 or offset not in (slot * 10240, slot * 10240 + 5120)):
            continue
        body = battery[offset + HEADER : offset + HEADER + length]
        if length != PAYLOAD_BY_VERSION.get(version) or inverse != generation ^ 0xFFFFFFFF:
            continue
        if len(body) != length or checksum((h[:12], body)) != digest:
            continue
        result.append(
            dict(
                offset=offset,
                version=version,
                slot=slot,
                generation=generation,
                header=h,
                body=body,
            )
        )
    return result


FIXTURES = EARLY_FIXTURES


@contextmanager
def edit_save_body(battery, at=0):
    """The stored body of the bank at `at`, for changes; its checksum is redone."""
    length = struct.unpack_from("<H", battery, at + 6)[0]
    start = at + HEADER
    body = bytearray(battery[start : start + length])
    yield body
    battery[start : start + length] = body
    struct.pack_into("<I", battery, at + 12, checksum((battery[at : at + 12], body)))
    if not any(record["offset"] == at for record in records(battery)):
        raise AssertionError("The edited save failed the journal codec")


def stand_on_save_point(oracle):
    """Set $7F01CF bit 7, as a save point's script does, so that the menu's Save opens."""
    address = oracle.opening()[31] + 0x4000 + 0x1CF
    oracle.write(address, [oracle.read(address, 1)[0] | 0x80])


def prepare_save(battery, fixture):
    candidates = records(battery)
    if not candidates:
        raise ValueError("The seed must contain a real committed native save")
    seed = max(candidates, key=lambda r: r["generation"])
    header, body = bytearray(seed["header"]), bytearray(seed["body"])
    struct.pack_into("<HHH", body, 0, fixture.scene, fixture.x, fixture.y)
    body[6] = fixture.facing
    struct.pack_into("<H", body, 24, fixture.previous_scene)
    body[26:32] = bytes(
        (fixture.previous_x, fixture.previous_y, fixture.facing, 1, body[30], fixture.era)
    )
    body[GLOBAL_OFFSET] = fixture.story
    # One fixture occupies only file1/bank0. A second old generation must
    # never win selection, and the cart-global completion profile stays blank.
    prepared = bytearray(b"\xff" * 32768)
    header[21] = 0
    struct.pack_into("<I", header, 8, 1)
    struct.pack_into("<I", header, 16, 0xFFFFFFFE)
    struct.pack_into("<I", header, 12, checksum((header[:12], body)))
    prepared[:HEADER] = header
    prepared[HEADER : HEADER + len(body)] = body
    if len(records(prepared)) != 1:
        raise AssertionError("Prepared fixture failed the original journal codec")
    return bytes(prepared), dict(
        seed_version=seed["version"],
        metadata=fixture.__dict__,
        seed_battery_sha256=hashlib.sha256(battery).hexdigest(),
        fixture_battery_sha256=hashlib.sha256(prepared).hexdigest(),
        changed_spans=[
            "serialized scene-entry metadata",
            "storyline byte",
            "journal generation/checksum; other records cleared",
        ],
    )


# The 600 A.D. market merchant's DS lines before and after the shop.
SHOP_GREETING = "something you'd like to buy!"
SHOP_FAREWELL = "Do come again!"


class SceneProbe:
    def __init__(self, oracle, boot_address):
        self.o, self.boot_address = oracle, boot_address

    def boot(self):
        return struct.unpack("<16I", self.o.read(self.boot_address, 64))

    def initialize(self):
        for _ in range(128):
            try:
                self.o.state()
                return
            except RuntimeError:
                self.o._run_one()
        raise AssertionError("Cartridge did not initialize")

    def start_menu(self):
        self.initialize()
        # A press on the file menu would choose New Game, so every update is looked at.
        for update in range(180 * 9):
            if self.boot()[1] == 7:
                self.o.tick(0)
                return
            self.o.tick(START if update % 8 == 0 else 0)
        raise AssertionError("Ordinary Start input did not reach the file menu")

    def clean(self):
        state = self.o.state()
        if state[26]:
            raise AssertionError(f"Original event VM fault: {self.o.status()}")
        if state[25] != 0xFFFF and self.o.opening(state)[30]:
            raise AssertionError(f"Unimplemented scene frontier: {self.o.status()}")
        return state

    def confirm_page(self, limit=400):
        """Press A once the dialogue page has finished opening and typing.

        The window ignores A until then, as on the SNES (mailbox word 28,
        bit 9)."""
        for _ in range(limit):
            if not self.clean()[28] & 512:
                break
            self.o.tick(0)
        self.o.tick(A)
        self.o.tick(0)

    def dialogue(self):
        state = self.clean()
        if not state[28] & 256:
            return ""
        view = self.o.opening(state)
        return self.o.read(view[26], min(view[27], 2047)).decode("latin-1")

    def wait_for(self, predicate, updates=1000, advance=False):
        for i in range(updates):
            state = self.clean()
            if predicate(state):
                return state
            keys = A if advance and i % 24 == 0 and state[28] & 256 else 0
            self.o.tick(keys)
        raise AssertionError(
            f"Scene condition timed out: {self.o.status()}; dialogue={self.dialogue()!r}"
        )

    def capture(self, label):
        # The video callback finishes one prepared frame after the logic
        # snapshot; two neutral updates present the actual composed frame.
        self.o.tick(0, 2)
        state = self.clean()
        path = ROOT / "build/previews" / f"emulator-early-{label}.png"
        self.o.screenshot(path)
        opening = self.o.opening(state)
        return dict(
            label=label,
            path=str(path),
            scene=state[25],
            position=list(state[6:8]),
            story=opening[2],
            actors=opening[17],
            dialogue=self.dialogue(),
            frame=self.o.frame,
            snapshot=state[11],
        )


def make_real_seed(boot_address):
    """Reach the bedroom and commit file1 through the real controller UI."""
    with GbaOracle() as oracle:
        probe = SceneProbe(oracle, boot_address)
        probe.start_menu()
        if probe.boot()[15]:
            raise AssertionError("Fresh cartridge unexpectedly has a Continue selection")
        oracle.tick(A)
        oracle.tick(0)
        for _ in range(20):
            phase = probe.boot()[1]
            if phase == 5:
                break
            oracle.tick(START if phase == 4 else A)
            oracle.tick(0)
        else:
            raise AssertionError("New Game did not start the original opening")
        for i in range(5000):
            state = probe.clean()
            view = oracle.opening(state)
            if state[25] == 2 and view[2] == 3 and not state[28] & 257:
                break
            oracle.tick(A if i % 16 == 0 else 0)
        else:
            raise AssertionError("Opening did not reach the awake bedroom")
        oracle.tick(0, 16)
        stand_on_save_point(oracle)
        oracle.tick(START)
        oracle.tick(0)
        oracle.tick(A)
        oracle.tick(0)
        # Version2 adds the three-file destination picker after the field menu.
        if not records(oracle.battery_save()):
            oracle.tick(A)
            oracle.tick(0)
        battery = oracle.battery_save()
        if not records(battery):
            raise AssertionError("Ordinary field menu input did not commit file1")
        seed_path = ROOT / "build/oracle/early-scene-bedroom-seed.sav"
        seed_path.parent.mkdir(parents=True, exist_ok=True)
        seed_path.write_bytes(battery)
        return battery, dict(
            path=str(seed_path),
            scene=state[25],
            position=list(state[6:8]),
            input="ordinary New Game and field-save buttons",
        )


def exercise(probe, fixture):
    o = probe.o
    captures = [probe.capture(fixture.label)]
    if fixture.scene == 114:
        o.tick(A)
        o.tick(0)
        probe.wait_for(lambda _: "600" in probe.dialogue(), 500)
        captures.append(probe.capture("600ad-residence-dialogue"))
    elif fixture.scene == 118:
        o.tick(A)
        o.tick(0)
        probe.wait_for(lambda _: SHOP_GREETING in probe.dialogue(), 500)
        captures.append(probe.capture("600ad-market-dialogue"))
        # Closing the welcome box lets the unchanged C8 shop instruction run.
        for _ in range(8):
            if not probe.dialogue():
                break
            probe.confirm_page()
            o.tick(0, 15)
        o.tick(0, 32)
        captures.append(probe.capture("600ad-market-shop"))
        o.tick(B)
        o.tick(0)
        probe.wait_for(lambda _: SHOP_FAREWELL in probe.dialogue(), 500)
        captures.append(probe.capture("600ad-market-farewell"))
    elif fixture.scene == 120:
        probe.wait_for(lambda _: "Halt" in probe.dialogue(), 1000)
        captures.append(probe.capture("guardia-castle-halt"))
        probe.wait_for(lambda _: "That man is my friend" in probe.dialogue(), 5000, advance=True)
        captures.append(probe.capture("guardia-castle-queen"))
        probe.wait_for(lambda s: o.opening(s)[2] == 15 and not s[28] & 257, 5000, advance=True)
        captures.append(probe.capture("guardia-castle-welcomed"))
    # The source east-tower entrance to scene122 lands on its separate
    # stair landing, not inside the queen's bedroom. That fixture verifies
    # this landing's rendering only; it cannot promise an automatic greeting.
    return captures


def run(labels=None, base_save=None):
    chosen = [f for f in FIXTURES if labels is None or f.label in labels]
    if labels is not None and set(labels) != {f.label for f in chosen}:
        raise ValueError("Unknown fixture name; choose: " + ", ".join(f.label for f in FIXTURES))
    with emulator_lock(wait_seconds=60):
        boot_address = symbol(GAME_SYMBOLS, "g_boot_debug")
        if base_save:
            battery = Path(base_save).read_bytes()
            seed = dict(
                path=str(Path(base_save).resolve()),
                input="explicit existing native battery-save seed",
            )
        else:
            battery, seed = make_real_seed(boot_address)
        cases, captures = [], []
        for fixture in chosen:
            prepared, provenance = prepare_save(battery, fixture)
            path = ROOT / "build/oracle" / f"early-fixture-{fixture.label}.sav"
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(prepared)
            with GbaOracle() as oracle:
                oracle.load_battery_save(prepared)
                probe = SceneProbe(oracle, boot_address)
                probe.start_menu()
                if probe.boot()[14:16] != (1, 1):
                    raise AssertionError(
                        "Prepared file1 was not validated and selected by cold-boot Continue"
                    )
                oracle.tick(A)
                oracle.tick(0)
                state = probe.clean()
                if state[25] != fixture.scene:
                    raise AssertionError(f"Continue loaded a different scene: {oracle.status()}")
                captures.extend(exercise(probe, fixture))
                cases.append(dict(**provenance, path=str(path), result=oracle.status()))
                identity = oracle.system
        report = dict(
            seed=seed,
            fixtures=cases,
            captures=captures,
            rom_sha256=identity["rom_sha256"],
            emulator=identity["name"],
            video_source=identity["capture_source"],
            verification_scope="Prepared save scene-entry fixtures and ordinary controller interactions; no uninterrupted travel claim",
            interaction_scope="Residence conversation, market welcome/shop/farewell and castle welcome; other fixtures check scene rendering only",
            limitations=[
                "The queen chamber fixture uses the original east-tower arrival landing; the bedroom greeting and the interior walk from that landing are not exercised"
            ],
            writes="libretro battery-save mount before boot only; no game WRAM/VRAM/actor/event writes",
        )
        (ROOT / "build/early-scene-test-report.json").write_text(
            json.dumps(report, indent=2) + "\n"
        )
        print(json.dumps(report, indent=2))
        return report


def codec_selftest():
    """A malformed or superseded record cannot silently seed a fixture."""
    for version in (1, 2):
        battery = bytearray(b"\xff" * 32768)
        h = bytearray(HEADER)
        h[:4] = b"CTAS"
        struct.pack_into("<HHIII", h, 4, version, PAYLOAD, 1, 0, 0xFFFFFFFE)
        h[20] = COMMIT
        body = bytearray(PAYLOAD)
        struct.pack_into("<I", h, 12, checksum((h[:12], body)))
        battery[:HEADER] = h
        battery[HEADER : HEADER + PAYLOAD] = body
        assert len(records(battery)) == 1
        prepared, _ = prepare_save(battery, FIXTURES[0])
        rec = records(prepared)[0]
        assert struct.unpack_from("<H", rec["body"], 0)[0] == 497
        assert rec["body"][GLOBAL_OFFSET] == 12 and rec["body"][31] == 1
        corrupt = bytearray(prepared)
        corrupt[HEADER + 100] ^= 1
        assert not records(corrupt)
    print(
        "Prepared FRAM fixture codec: versions1/2, scene/story metadata and checksum rejection pass"
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--scenes", help="Comma-separated fixture labels")
    parser.add_argument(
        "--base-save", type=Path, help="Use an explicit existing native FRAM save as the seed"
    )
    parser.add_argument(
        "--codec-selftest",
        action="store_true",
        help="Check the fixture codec without starting an emulator",
    )
    args = parser.parse_args()
    if args.codec_selftest:
        codec_selftest()
    else:
        run(set(args.scenes.split(",")) if args.scenes else None, args.base_save)
