"""Exercise the real Fair collision and check Marle's scripted walk state."""

import struct

import toolpath  # noqa: F401
from cartridge import GAME, GAME_SYMBOLS
from checkpoints import SceneFixture, prepare_named_save
from early_scene_test import SceneProbe, prepare_save
from emulator_test import emulator_lock, symbol
from gba_oracle import GbaOracle


def main():
    seed, _ = prepare_named_save("fair")
    fixture = SceneFixture("bell-plaza", 439, 392, 216, story=3, previous_scene=5, era=0)
    battery, _ = prepare_save(seed, fixture)
    with emulator_lock(wait_seconds=60), GbaOracle(GAME) as oracle:
        oracle.load_battery_save(battery)
        probe = SceneProbe(oracle, symbol(GAME_SYMBOLS, "g_boot_debug"))
        probe.start_menu()
        oracle.tick(1)
        oracle.tick(0, 100)
        oracle.tick(16, 60)
        oracle.tick(0, 60)
        for _ in range(14):
            for _ in range(400):
                if not oracle.state()[28] & 512:
                    break
                oracle.tick(0)
            oracle.tick(1, 2)
            oracle.tick(0, 40)
        for i in range(4000):
            state = oracle.state()
            opening = oracle.opening(state)
            if opening[2] == 6 and not state[28] & 257:
                break
            oracle.tick(1 if state[28] & 256 and not state[28] & 512 and i % 10 == 0 else 0)
        else:
            raise AssertionError("Original collision event did not finish")
        samples = 0
        phases = set()
        previous = None
        for _ in range(400):
            state = oracle.tick(0)
            vm = oracle.opening(state)[31]
            raw = oracle.read(vm + 0x4400 + 3 * 48, 48)
            thread = oracle.read(vm + 0x5000 + 3 * 34, 34)
            pc = int.from_bytes(thread[:2], "little")
            position = struct.unpack_from("<hh", raw)
            if previous is not None and position != previous and pc in (0x275, 0x27B):
                if raw[29] != 1 or raw[30] != 0:
                    raise AssertionError(
                        f"Marle slides at {pc:04x}: action {raw[29]}, mode {raw[30]}"
                    )
                samples += 1
                phases.add(int.from_bytes(raw[36:38], "little"))
            previous = position
        if samples < 20 or len(phases) < 8:
            raise AssertionError(
                f"Insufficient pacing evidence: {samples} samples, {len(phases)} phases"
            )
        print(
            f"Marle: {samples} moving samples use the original walking action; {len(phases)} animation phases"
        )


if __name__ == "__main__":
    main()
