"""Native mixer output-port, pause and fade tests on the playable ARM ROM.

Only the existing sound-test command mailbox is written. No story, save,
sequencer, port or VM state is patched. Source waits have separate fixtures.
"""

import hashlib
import json
import socket
import subprocess
import time
import toolpath  # noqa: F401
import host
from cartridge import GAME, GAME_SYMBOLS
from emulator_test import ROOT, Remote, emulator_lock, symbol


def run():
    checks = []

    def check(condition, label):
        if not condition:
            raise AssertionError(label)
        checks.append(label)

    sym = GAME_SYMBOLS
    rom = GAME
    digest = hashlib.sha256(rom.read_bytes()).hexdigest()
    with emulator_lock(wait_seconds=60):
        startup = subprocess.STARTUPINFO()
        startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
        startup.wShowWindow = 0
        with (ROOT / "build/audio-sync-emulator.log").open("w") as output:
            process = subprocess.Popen(
                [
                    str(host.emulator()),
                    "-g",
                    "-C",
                    "videoRenderer=0",
                    "-l",
                    "0",
                    str(rom),
                ],
                cwd=ROOT,
                stdout=output,
                stderr=subprocess.STDOUT,
                startupinfo=startup,
                creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
            )
            try:
                deadline = time.monotonic() + 20
                while True:
                    try:
                        sock = socket.create_connection(("127.0.0.1", 2345), timeout=1)
                        break
                    except OSError:
                        if process.poll() is not None or time.monotonic() > deadline:
                            raise RuntimeError("mGBA did not start") from None
                        time.sleep(0.1)
                with sock:
                    r = Remote(sock)
                    r.command("qSupported")
                    r.command("?")
                    r.command(f"Z0,{symbol(sym, 'debug_frame') & ~1:x},2")
                    r.command("c")
                    debug = symbol(sym, "g_audio_debug")
                    status = symbol(sym, "sound_status")
                    music_tracks = symbol(sym, "track_storage")

                    def port():
                        return int.from_bytes(r.read(status, 2), "little")

                    def command(op, a=0, b=0):
                        r.write32(debug + 88, 0xEF000000 | op << 16 | b << 8 | a)
                        r.tick(0, 2)

                    r.write32(debug + 52, 0x1F)
                    r.tick(0, 8)
                    check(
                        bool(port() & 0x0F00), "music voices publish the EE low-nibble busy status"
                    )
                    command(0x81, 12, 0)
                    check(0 < (port() & 255) <= 12, "ED sees the actual active music fade count")
                    command(0xF5, 1)
                    count = port() & 255
                    before = r.read(music_tracks, 256)
                    r.tick(0, 18)
                    check((port() & 255) == count, "pause holds the source fade counter")
                    check(r.read(music_tracks, 256) == before, "pause holds the source track state")
                    command(0xF5, 0)
                    observed = []
                    for _ in range(100):
                        observed.append(port() & 255)
                        if not port() & 0x0FFF:
                            break
                        r.tick(0)
                    check(
                        not (port() & 0x0FFF), "fade completion clears both ED and EE busy status"
                    )
                    check(
                        all(a >= b for a, b in zip(observed, observed[1:])),
                        "published fade counts decrease monotonically",
                    )
                    command(0x18, 0x41, 0x80)
                    check(bool(port() & 0xF000), "sound-effect voices publish the high nibble")
                    check(not (port() & 0x0F00), "effects alone do not block EE music completion")
                    command(0xF0)
                    check(
                        not (port() & 0xFF00), "stop releases all published music and effect voices"
                    )
                    check(
                        digest == hashlib.sha256(rom.read_bytes()).hexdigest(),
                        "tested cartridge identity stays unchanged",
                    )
            finally:
                if process.poll() is None:
                    process.terminate()
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()
    result = dict(
        passed=True,
        checks=checks,
        rom_sha256=digest,
        executed_on="mGBA0.10.5 ARM7TDMI",
        scope="prepared sound-test requests; native fade/pause/output-port lifecycle, no earned story claim",
    )
    (ROOT / "build/audio-sync-test-report.json").write_text(json.dumps(result, indent=2) + "\n")
    return result


if __name__ == "__main__":
    print(json.dumps(run(), indent=2))
