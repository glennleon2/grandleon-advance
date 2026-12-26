"""Compare all world leaders' standing poses with ROM tile data."""

import hashlib
import ctypes as C

import toolpath  # noqa: F401
from cartridge import GAME, GAME_SYMBOLS
from roms import snes_rom
from checkpoints import SceneFixture, prepare_named_save
from early_scene_test import edit_save_body, SceneProbe, prepare_save
from emulator_test import emulator_lock, symbol
from gba_oracle import GbaOracle
from world_movement_animation_route_test import actor, miniature_obj, raster_key
import extract_opening_assets as opening


def source_poses(rom, tiles, member, facing, walking=False):
    index = ((4, 1, 7, 10) if walking else (3, 0, 6, 9))[facing]
    ptr = 0x30000 + int.from_bytes(rom[0x3E000 + index * 2 : 0x3E002 + index * 2], "little")
    result = set()
    for _ in range(12):
        op = rom[ptr]
        if op in (0, 1):
            ptr += 2
            continue
        if op != 4:
            break
        descriptor = 0x30000 + int.from_bytes(rom[ptr + 1 : ptr + 3], "little")
        assert rom[descriptor] == 1
        chip = int.from_bytes(rom[descriptor + 3 : descriptor + 5], "little")
        pixels = {}
        for y in range(16):
            for x in range(16):
                sx = 15 - x if chip & 0x4000 else x
                sy = 15 - y if chip & 0x8000 else y
                tile = (chip & 255) + member * 32 + sx // 8 + (sy // 8) * 16
                color = tiles[tile][(sy % 8) * 8 + sx % 8]
                if color:
                    pixels[x, y] = color
        result.add(raster_key(pixels))
        duration = rom[ptr + 3]
        ptr += 4
        if not duration:
            break
    return result


def main():
    rom = snes_rom().read_bytes()
    tiles = list(opening.maps.decode_tiles(opening.packet(rom, 0x6FDF0, 0), 4))
    palettes = opening.packet(rom, 0x6FEA0, 0)
    seed, _ = prepare_named_save("600ad-world")
    boot = symbol(GAME_SYMBOLS, "g_boot_debug")
    with emulator_lock(wait_seconds=60):
        for member in range(7):
            long_idle = {}
            for facing in range(4):
                fixture = SceneFixture(
                    "world-leader", 497, 408, 288, facing=facing, previous_scene=114, era=1
                )
                prepared, _ = prepare_save(seed, fixture)
                prepared = bytearray(prepared)
                with edit_save_body(prepared) as body:
                    body[32 + 512 + 64 + 0x980 : 32 + 512 + 64 + 0x983] = bytes(
                        (member, 0x80, 0x80)
                    )
                with GbaOracle(GAME) as oracle:
                    oracle.load_battery_save(bytes(prepared))
                    probe = SceneProbe(oracle, boot)
                    probe.start_menu()
                    oracle.tick(1)
                    oracle.tick(0, 100)
                    lead = actor(oracle)
                    if lead["facing"] != facing:
                        raise AssertionError((member, facing, lead))
                    expected = source_poses(rom, tiles, member, facing)
                    actual, objects = miniature_obj(oracle)
                    if actual not in expected:
                        raise AssertionError((member, facing, expected, actual))
                    if len(objects) != 1:
                        raise AssertionError((member, facing, objects))
                    palette = oracle.read(0x05000200 + objects[0]["palette"] * 32, 16)
                    if palette != palettes[member * 32 : member * 32 + 16]:
                        raise AssertionError((member, facing, "palette mismatch"))
                    # C2:35CB starts A2 after 240 still frames whatever the
                    # facing, so every facing shows the same camera-facing frame.
                    oracle.tick(0, 160)
                    cycle = []
                    for _ in range(14):
                        cycle.append(miniature_obj(oracle)[0])
                        oracle.tick(0, 4)
                    long_idle[facing] = tuple(cycle)
                    direction = (64, 128, 32, 16)[facing]
                    oracle.tick(direction, 24)
                    actual, _ = miniature_obj(oracle)
                    expected = source_poses(rom, tiles, member, facing, True)
                    if actual not in expected:
                        raise AssertionError((member, facing, "walking", expected, actual))
                print(f"member {member}, facing {facing}: original standing tiles", flush=True)
            if len(set(long_idle.values())) != 1 or set(long_idle[1]) <= source_poses(
                rom, tiles, member, 1
            ):
                raise AssertionError((member, "long idle", long_idle))
        # Model the party menu's roster write in an isolated fixture, so the
        # world renderer must replace already cached leader tiles and palette.
        fixture = SceneFixture(
            "world-party-change", 497, 408, 288, facing=2, previous_scene=114, era=1
        )
        prepared, _ = prepare_save(seed, fixture)
        with GbaOracle(GAME) as oracle:
            oracle.load_battery_save(prepared)
            probe = SceneProbe(oracle, boot)
            probe.start_menu()
            oracle.tick(1)
            oracle.tick(0, 30)
            vm = oracle.opening()[31]
            mapping, offset = oracle._resolve(vm + 0x2980)
            C.memmove(mapping.pointer + offset, bytes((4,)), 1)
            oracle.tick(0, 12)
            actual, objects = miniature_obj(oracle)
            if actual not in source_poses(rom, tiles, 4, 2):
                raise AssertionError("party switch retained the previous leader tiles")
            palette = oracle.read(0x05000200 + objects[0]["palette"] * 32, 16)
            if palette != palettes[4 * 32 : 4 * 32 + 16]:
                raise AssertionError("party switch retained the previous leader palette")
            print("party switch: replaced the cached leader tiles and palette")
    print("ROM SHA-256", hashlib.sha256(rom).hexdigest())


if __name__ == "__main__":
    main()
