"""Capture an original encounter from a separately prepared pre-boot SRAM fixture."""

import ctypes as C
import hashlib
import json

import toolpath  # noqa: F401
from roms import snes_rom
from boss_checkpoints import ROUTE
from extract_assets import read_rom
from snes_movie import Movie, find_sram, step
from snes_oracle import SnesOracle

BOOT_INPUT_END = 2520
FIELD_CAPTURE_FRAME = 2800
WAIT_FRAMES = 12000
PRESS_PERIOD = 20
BUTTONS = {1: "A", 16: "RIGHT", 32: "LEFT", 64: "UP", 128: "DOWN"}


def record_prepared(directory, movie_path, prepare_battery, boss, enemy, settle, scope):
    """Boot a checksum-valid fixture, then drive the original events with inputs only."""
    directory.mkdir(parents=True, exist_ok=True)
    movie = Movie(movie_path)
    seed = find_sram(movie).read_bytes()
    battery = prepare_battery(seed, read_rom())
    (directory / "prepared-source.srm").write_bytes(battery)
    oracle = SnesOracle(snes_rom())
    try:
        C.memmove(oracle.lib.retro_get_memory_data(0), battery, len(battery))
        for frame in range(FIELD_CAPTURE_FRAME):
            step(oracle, movie.buttons(frame) if frame < BOOT_INPUT_END else 0)
        field = oracle.status()
        if field["scene"] != ROUTE[boss]["scene"] or oracle.wram()[0x117] & 1:
            raise ValueError("Prepared source did not boot into the intended field entry")
        oracle.save(directory / "prepared-source-room")
        oracle.run(settle)
        for command in ROUTE[boss]["steps"][1:-1]:
            buttons = [name for bit, name in BUTTONS.items() if command.get("keys", 0) & bit]
            oracle.run(command["frames"], buttons)
        for frame in range(WAIT_FRAMES):
            oracle.run(1, ["A"] if frame % PRESS_PERIOD == 0 else [])
            memory = oracle.wram()
            if memory[0x117] & 1 and enemy in memory[0xAF02:0xAF0A]:
                oracle.save(directory / "prepared-source-encounter")
                report = dict(
                    prepared_reference=True,
                    boss=boss,
                    scope=scope,
                    seed_sha256=hashlib.sha256(seed).hexdigest(),
                    battery_sha256=hashlib.sha256(battery).hexdigest(),
                    input_movie_sha256=hashlib.sha256(movie_path.read_bytes()).hexdigest(),
                    boot_input_end=BOOT_INPUT_END,
                    field_capture_frame=FIELD_CAPTURE_FRAME,
                    field_settle_frames=settle,
                    dialogue_press_period=PRESS_PERIOD,
                    post_boot_memory_writes=False,
                    source=oracle.system,
                    enemies=list(memory[0xAF02:0xAF0A]),
                    final=oracle.status(),
                )
                (directory / "prepared-reference.json").write_text(
                    json.dumps(report, indent=2) + "\n"
                )
                return report
        raise TimeoutError(f"Original field script did not reach {boss}")
    finally:
        oracle.close()
