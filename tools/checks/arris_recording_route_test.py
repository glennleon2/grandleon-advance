"""Play both original Arris computer recordings from an explicit entry save.

Only a prepared FRAM image is mounted before boot. Native original events own
the search, world transitions, movie flags and story advancement afterwards.
"""

import hashlib
import json

import toolpath  # noqa: F401
from cartridge import GAME_SYMBOLS
from checkpoints import prepare_named_save
from early_scene_test import SceneProbe
from emulator_test import ROOT, emulator_lock, symbol
from gba_oracle import GbaOracle
from stack_probe import stack_usage


def run():
    battery, provenance = prepare_named_save("arris-recordings")
    with (
        emulator_lock(wait_seconds=60),
        GbaOracle(directory=ROOT / "build/oracle/arris-recordings") as oracle,
    ):
        oracle.load_battery_save(battery)
        probe = SceneProbe(oracle, symbol(GAME_SYMBOLS, "g_boot_debug"))
        probe.start_menu()
        oracle.tick(1)
        oracle.tick(0)
        visited, captures, dialogues = [], [], []
        scene_frames = 0
        report = dict(passed=False, provenance=provenance, identity=oracle.system)
        try:
            for tick in range(16000):
                state = probe.clean()
                view = oracle.opening(state)
                if not visited or visited[-1] != state[25]:
                    visited.append(state[25])
                    scene_frames = 0
                    print(json.dumps(dict(scene=state[25], story=view[2], tick=tick)), flush=True)
                if state[25] in (498, 503) and scene_frames == 200:
                    path = ROOT / "build/previews" / f"arris-recording-{state[25]}.png"
                    oracle.screenshot(path)
                    captures.append(str(path))
                if state[25] == 218 and view[2] == 0x36 and not state[28] & 257:
                    break
                if state[28] & 256:
                    text = probe.dialogue()
                    if text and (not dialogues or dialogues[-1] != text):
                        dialogues.append(text)
                    if not state[28] & 512:
                        oracle.tick(1)
                        oracle.tick(0)
                    else:
                        oracle.tick(0)
                elif state[25] == 218 and len(visited) == 1 and not state[28] & 1:
                    oracle.tick(64 if state[7] > 680 else 0)
                else:
                    oracle.tick(0)
                scene_frames += 1
            else:
                raise AssertionError("Arris recordings did not complete and return story control")
            assert visited == [218, 498, 218, 503, 218], visited
            vm = oracle.opening()[31]
            flags = oracle.read(vm + 0x4000, 512)
            report["final_recording_flags"] = dict(
                story=flags[0], A4=flags[0xA4], A5=flags[0xA5], F0=flags[0x1F0]
            )
            # The continuation consumes A4's temporary search flag (66/01/A4)
            # before the final5A36. The finished story byte is authoritative.
            assert flags[0] == 0x36
            assert not flags[0x1F0] & 0x30, "Each original recording clears its request flag"
            assert oracle.battery_save() == battery, (
                "Recording playback must not save automatically"
            )
            path = ROOT / "build/previews/arris-recordings-complete.png"
            oracle.screenshot(path)
            captures.append(str(path))
            report["passed"] = True
        finally:
            report.update(
                visited=visited,
                captures=captures,
                dialogues=dialogues,
                final=oracle.status(),
                stack=stack_usage(oracle),
                rom_matches_current_file=hashlib.sha256(oracle.rom_path.read_bytes()).hexdigest()
                == oracle.system["rom_sha256"],
                scope="Prepared Arris room entry; ordinary walk/confirm inputs and original movie/story scripts thereafter",
            )
            (ROOT / "build/arris-recording-route-report.json").write_text(
                json.dumps(report, indent=2) + "\n"
            )
        print(json.dumps(dict(passed=True, visited=visited, final=report["final"])), flush=True)
        return report


if __name__ == "__main__":
    run()
