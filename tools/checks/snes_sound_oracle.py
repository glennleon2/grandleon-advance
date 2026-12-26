"""Original SNES sound driver as ground truth: play any song or effect on SNES9x.

The verified USA ROM is patched in memory only (never written to disk): the
reset stub at C0:FF00 jumps to a 70-byte sound-test loop placed in unused ROM
(CD:FA00, $FF filler). The loop runs the game's own driver upload (JSL C7:0000)
and then hands each command from the WRAM mailbox $0F00 to the game's own
command routine (JSL C7:0004, which reads $1E00-$1E03). Everything audible is
the original SPC700 program and samples, emulated by SNES9x.

    python tools/checks/snes_sound_oracle.py --song 0x1E --seconds 20
    python tools/checks/snes_sound_oracle.py --command 70,1 --command 18,0x0A,0x80@0.3

Writes 32,040 Hz stereo WAVs under build/audio/snes/.
"""

from __future__ import annotations

import argparse
import ctypes as C
import hashlib
import json
from pathlib import Path
import wave

import toolpath  # noqa: F401
import host
from roms import snes_rom
from snes_oracle import (
    ROOT,
    AUDIO,
    AUDIO_BATCH,
    ENV,
    GameInfo,
    INPUT_POLL,
    INPUT_STATE,
    SnesOracle,
    VIDEO,
)

USA_SHA256 = "06d1c2b06b716052c5596aaa0c2e5632a027fee1a9a28439e509f813c30829a9"
STUB = 0x0DFA00  # file offset of CD:FA00
MAILBOX = 0x0F00  # $0F00 = go flag, $0F01-$0F04 = $1E00-$1E03

# 65816, assembled by hand (A 8-bit, X/Y 16-bit after the REP/SEP pair).
LOOP = bytes(
    [
        0x78,  # sei
        0x18,
        0xFB,  # clc ; xce          native mode
        0xC2,
        0x30,  # rep #$30
        0xA2,
        0xFF,
        0x0F,  # ldx #$0FFF
        0x9A,  # txs
        0xA9,
        0x00,
        0x00,  # lda #$0000
        0x5B,  # tcd
        0xE2,
        0x20,  # sep #$20
        0x48,
        0xAB,  # pha ; plb          DB = 0
        0x9C,
        0x00,
        0x42,  # stz $4200          no NMI/IRQ
        0xA9,
        0x80,
        0x8D,
        0x00,
        0x21,  # lda #$80 ; sta $2100   forced blank
        0x9C,
        0x00,
        0x0F,  # stz $0F00
        0x22,
        0x00,
        0x00,
        0xC7,  # jsl $C70000        original driver upload
        # loop:
        0xAD,
        0x00,
        0x0F,  # lda $0F00
        0xF0,
        0xFB,  # beq loop
        0xAD,
        0x01,
        0x0F,
        0x8D,
        0x00,
        0x1E,
        0xAD,
        0x02,
        0x0F,
        0x8D,
        0x01,
        0x1E,
        0xAD,
        0x03,
        0x0F,
        0x8D,
        0x02,
        0x1E,
        0xAD,
        0x04,
        0x0F,
        0x8D,
        0x03,
        0x1E,
        0x22,
        0x04,
        0x00,
        0xC7,  # jsl $C70004        original command routine
        0x9C,
        0x00,
        0x0F,  # stz $0F00
        0x80,
        0xDA,  # bra loop
    ]
)
assert LOOP[-1] == (0x100 - (len(LOOP) - LOOP.index(0xAD, 30))) & 0xFF


def patched_rom() -> bytes:
    rom = snes_rom().read_bytes()
    if len(rom) == 4194304 + 512:
        rom = rom[512:]
    if hashlib.sha256(rom).hexdigest() != USA_SHA256:
        raise ValueError("Sound oracle requires the verified USA revision")
    if rom[STUB : STUB + len(LOOP)] != b"\xff" * len(LOOP):
        raise ValueError("Stub area CD:FA00 is not unused filler")
    rom = bytearray(rom)
    rom[STUB : STUB + len(LOOP)] = LOOP
    rom[0xFF00:0xFF04] = bytes([0x5C, 0x00, 0xFA, 0xCD])  # reset stub: jml $CDFA00
    return bytes(rom)


class SoundOracle(SnesOracle):
    """SnesOracle's libretro host, loading the in-memory sound-test image."""

    def __init__(self, core: Path = host.emulator_core("snes9x")):
        self.core_path = Path(core).resolve()
        self.lib = C.CDLL(str(self.core_path))
        self.frame = 0
        self.pixel_format = 0
        self.keys = 0
        self.video = None
        self.pcm = bytearray()
        self._directory = str(ROOT / "build/oracle").encode()
        Path(self._directory.decode()).mkdir(parents=True, exist_ok=True)

        def batch(data, frames):
            self.pcm.extend(C.string_at(data, frames * 4))
            return frames

        self._callbacks = [
            ENV(self._environment),
            VIDEO(self._video),
            AUDIO(lambda l, r: None),
            AUDIO_BATCH(batch),
            INPUT_POLL(lambda: None),
            INPUT_STATE(self._input),
        ]
        for name, callback in zip(
            (
                "environment",
                "video_refresh",
                "audio_sample",
                "audio_sample_batch",
                "input_poll",
                "input_state",
            ),
            self._callbacks,
        ):
            fn = getattr(self.lib, "retro_set_" + name)
            fn.argtypes = [type(callback)]
            fn(callback)
        self.lib.retro_get_memory_data.argtypes = [C.c_uint]
        self.lib.retro_get_memory_data.restype = C.c_void_p
        self.lib.retro_get_memory_size.argtypes = [C.c_uint]
        self.lib.retro_get_memory_size.restype = C.c_size_t
        self.lib.retro_load_game.argtypes = [C.POINTER(GameInfo)]
        self.lib.retro_load_game.restype = C.c_bool
        self.lib.retro_init()
        self._rom_data = C.create_string_buffer(patched_rom())
        self._rom_name = b"ct-sound-oracle.sfc"
        game = GameInfo(
            self._rom_name, C.cast(self._rom_data, C.c_void_p), len(self._rom_data) - 1, None
        )
        if not self.lib.retro_load_game(C.byref(game)):
            raise RuntimeError("SNES9x rejected the sound-test image")
        self.lib.retro_set_controller_port_device(0, 1)

    def poke(self, address: int, data: bytes):
        C.memmove(self.lib.retro_get_memory_data(2) + address, data, len(data))

    def command(self, b0: int, b1: int = 0, b2: int = 0, b3: int = 0, limit: int = 120):
        """Hand one command to C7:0004 and wait until the routine has returned."""
        self.poke(MAILBOX + 1, bytes([b0, b1, b2, b3]))
        self.poke(MAILBOX, b"\x01")
        for _ in range(limit):
            self.lib.retro_run()
            self.frame += 1
            if not self.wram()[MAILBOX]:
                return
        raise RuntimeError(f"Sound command {b0:02X} not taken within {limit} frames")


FPS = 60.0988
RATE = 32040


def record(commands, seconds: float, out: Path | None = None) -> bytes:
    """commands: [(time_s, (b0, b1, b2, b3))]. Returns interleaved int16 stereo PCM."""
    oracle = SoundOracle()
    for _ in range(600):  # driver upload, then the idle loop
        oracle.lib.retro_run()
        if oracle.wram()[0x1E05] & 0x80:
            break
    else:
        raise RuntimeError("Driver upload did not finish ($1E05 bit 7 never set)")
    oracle.pcm.clear()
    pending = sorted(commands)
    frames = round(seconds * FPS)
    frame = 0
    while frame < frames:
        while pending and pending[0][0] * FPS <= frame:
            oracle.command(*pending.pop(0)[1])
            frame = round(len(oracle.pcm) / 4 / RATE * FPS)
        oracle.lib.retro_run()
        frame += 1
    pcm = bytes(oracle.pcm)
    if out:
        out.parent.mkdir(parents=True, exist_ok=True)
        with wave.open(str(out), "wb") as w:
            w.setnchannels(2)
            w.setsampwidth(2)
            w.setframerate(RATE)
            w.writeframes(pcm)
    return pcm


def main():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("--song", type=lambda s: int(s, 0))
    parser.add_argument(
        "--command",
        action="append",
        default=[],
        help="raw command bytes b0,b1,b2,b3 (hex), optionally @seconds",
    )
    parser.add_argument("--seconds", type=float, default=20)
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    commands = []
    if args.song is not None:
        commands.append((0.0, (0x10, args.song, 0, 0)))
    for text in args.command:
        when = float(text.split("@")[1]) if "@" in text else 0.0
        values = [int(v, 16) for v in text.split("@")[0].split(",")] + [0, 0, 0]
        commands.append((when, tuple(values[:4])))
    out = args.out or ROOT / "build/audio/snes" / (
        f"song-{args.song:02X}.wav" if args.song is not None else "commands.wav"
    )
    pcm = record(commands, args.seconds, out)
    samples = memoryview(pcm).cast("h")
    print(
        json.dumps(
            dict(
                wav=str(out),
                seconds=len(samples) / 2 / RATE,
                peak=max(map(abs, samples)) if len(samples) else 0,
            ),
            indent=1,
        )
    )


if __name__ == "__main__":
    main()
