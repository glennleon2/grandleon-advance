"""Rest at Dorino Inn and leave by controller input without an upward camera reversal."""

import argparse
import json
import struct
from pathlib import Path

import toolpath  # noqa: F401
import battle_field_regression as field
from cartridge import GAME, ROOT
from checkpoints import prepare_named_save
from early_scene_test import SceneFixture, SceneProbe, prepare_save
from emulator_test import symbol
from gba_oracle import GbaOracle

A, LEFT, DOWN = 1, 32, 128
SCENE, REST_SONG, FIELD_SONG = 138, 0x2B, 2
FRAME_CYCLES = 280896


def run(rom, out):
    out.mkdir(parents=True, exist_ok=True)
    for member in ("camera_x", "camera_y", "camera_held", "camera_scripted", "exit_fading"):
        field.LAYOUT[member] = f"(unsigned)&((WorldState*)0)->{member}"
    offsets = field.layout(rom)
    symbols = rom.with_suffix(".sym")
    world, boot, audio = (
        symbol(symbols, name) for name in ("g_world", "g_boot_debug", "g_audio_debug")
    )
    seed = prepare_named_save("600ad-world")[0]
    save, provenance = prepare_save(seed, SceneFixture("dorino-rest", SCENE, 88, 256, 0, story=84))
    rest, departure = [], []
    max_audio_cycles = max_frame_cycles = max_frame_plus_audio_cycles = 0
    with GbaOracle(rom) as oracle:
        oracle.load_battery_save(save)
        probe = SceneProbe(oracle, boot)
        probe.start_menu()
        oracle.tick(A)
        oracle.tick(0, 80)
        oracle.tick(A)
        heard_rest = False
        for frame in range(2600):
            state = probe.clean()
            sound = struct.unpack("<24I", oracle.read(audio, 96))
            max_audio_cycles = max(max_audio_cycles, sound[4])
            max_frame_cycles = max(max_frame_cycles, state[17])
            max_frame_plus_audio_cycles = max(max_frame_plus_audio_cycles, state[17] + sound[4])
            text = probe.dialogue()
            heard_rest |= sound[1] == REST_SONG
            rest.append(dict(frame=frame, song=sound[1], position=list(state[6:8]), text=text))
            if (
                heard_rest
                and sound[1] == FIELD_SONG
                and not state[28] & 257
                and oracle.opening()[28]
            ):
                break
            oracle.run(1, A if text and not state[28] & 512 and frame % 40 == 0 else 0)
        else:
            raise AssertionError("The original rest script did not return control")
        oracle.screenshot(out / "awake.png")
        previous_y = None
        for frame in range(600):
            state = probe.clean()
            camera = struct.unpack("<hh", oracle.read(world + offsets["camera_x"], 4))
            row = dict(frame=frame, scene=state[25], position=list(state[6:8]), camera=camera)
            departure.append(row)
            if state[25] != SCENE:
                break
            if previous_y is not None:
                assert camera[1] >= previous_y, f"Camera rose during departure: {row}"
            previous_y = camera[1]
            oracle.run(1, LEFT if state[6] > 64 else DOWN)
        else:
            raise AssertionError("The party did not leave through the inn's original exit")
        assert state[25] == 497
        assert max_frame_plus_audio_cycles <= FRAME_CYCLES, max_frame_plus_audio_cycles
        oracle.screenshot(out / "outside.png")
        report = dict(
            rom_sha256=oracle.system["rom_sha256"],
            fixture=provenance,
            max_audio_cycles=max_audio_cycles,
            max_frame_cycles=max_frame_cycles,
            max_frame_plus_audio_cycles=max_frame_plus_audio_cycles,
            rest_updates=len(rest),
            departure_updates=len(departure),
            rest=rest,
            departure=departure,
        )
    (out / "report.json").write_text(json.dumps(report, indent=2) + "\n")
    print(
        json.dumps(
            {
                key: value
                for key, value in report.items()
                if key not in ("rest", "departure", "fixture")
            }
        )
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=GAME)
    parser.add_argument("--out", type=Path, default=ROOT / "build/inn-rest-route")
    args = parser.parse_args()
    run(args.rom, args.out)
