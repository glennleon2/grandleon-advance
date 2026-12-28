"""Record the cartridge's actual DirectSound output from mGBA into a WAV file.

The ARM mixes every sample; this tool only copies the frame that the
VBlank handler gave to DMA (224 samples), once per frame, through the GDB remote protocol.
Optionally requests a song through the audio debug mailbox (a sound test).
"""

from __future__ import annotations
import argparse
import hashlib
import json
import os
from pathlib import Path
import socket
import struct
import subprocess
import time
import wave

import toolpath  # noqa: F401
import host
from cartridge import GAME, GAME_SYMBOLS
from emulator_test import ROOT, Remote, symbol, emulator_lock, _symbol_snapshots

RATE = 16777216 / 1254
FRAME = 224
FULL_VOLUME, HALF_VOLUME = 256, 128  # a DMA byte in the recording, by the page's volume
FAST_PAGES = 3


def capture(
    seconds: float,
    song: int | None,
    out: Path,
    keys: int = 0,
    effects=(),
    battle: bool = False,
    commands=(),
) -> dict:
    with emulator_lock(wait_seconds=3600):  # wait for running replays
        return _capture(seconds, song, out, keys, effects, battle, commands)


def _capture(
    seconds: float,
    song: int | None,
    out: Path,
    keys: int = 0,
    effects=(),
    battle: bool = False,
    commands=(),
) -> dict:
    exe = host.emulator()
    rom = GAME
    sym = GAME_SYMBOLS
    _symbol_snapshots[sym] = sym.read_text()
    launched_hash = hashlib.sha256(rom.read_bytes()).hexdigest()
    with socket.socket() as probe:
        try:
            probe.bind(("127.0.0.1", 2345))
        except OSError:
            raise RuntimeError(
                "GDB port 2345 is already in use; close the other debug emulator"
            ) from None
    startup = None
    if os.name == "nt":
        startup = subprocess.STARTUPINFO()
        startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
        startup.wShowWindow = 0
    log = ROOT / "build/audio-capture-emulator.log"
    with log.open("w") as output:
        process = subprocess.Popen(
            [str(exe), "-g", "-C", "videoRenderer=0", "-l", "0", str(rom)],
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
                        raise RuntimeError(f"mGBA debugger did not start: {log.read_text()}")
                    time.sleep(0.1)
            with sock:
                remote = Remote(sock)
                remote.command("qSupported")
                remote.command("?")
                if remote.command(f"Z0,{symbol(sym, 'debug_frame') & ~1:x},2") != b"OK":
                    raise RuntimeError("mGBA rejected frame breakpoint")
                remote.command("c")
                debug = symbol(sym, "g_audio_debug")
                reserve_pages = symbol(sym, "reserve_pages")
                words = struct.unpack("<16I", remote.read(debug, 64))
                if words[0] != 0x4F445541:
                    raise AssertionError("Missing audio debug mailbox")
                if song is not None:
                    remote.write32(debug + 13 * 4, song + 1)
                # Break on the audio interrupt itself, every VBlank: a slow game frame spans several
                # VBlanks, and sampling once per game frame would splice audio together (sounding sped up).
                remote.command(f"z0,{symbol(sym, 'debug_frame') & ~1:x},2")
                if remote.command(f"Z0,{symbol(sym, 'audio_vblank') & ~1:x},4") != b"OK":
                    raise RuntimeError("mGBA rejected the audio VBlank breakpoint")
                scales = []
                left, right, gaps, last, peaks, costs, frame_costs = (
                    bytearray(),
                    bytearray(),
                    0,
                    None,
                    [0, 0, 0, 0, 0],
                    [],
                    [],
                )
                # Debugger commands (word 22), one per VBlank: the battle effect set, then effects at their times.
                pending = ([(0, 0x70, 1, 0)] if battle else []) + [
                    (round(t * RATE / FRAME), 0x18, e, 0x80) for e, t in effects
                ]
                pending = sorted(
                    pending + [(round(t * RATE / FRAME), c, a, b) for t, c, a, b in commands]
                )
                for frame in range(round(seconds * RATE / FRAME)):
                    if pending and pending[0][0] <= frame:
                        _, command, value, b = pending.pop(0)
                        remote.write32(debug + 22 * 4, 0xEF << 24 | command << 16 | b << 8 | value)
                    stopped = remote.command("c")
                    if not stopped.startswith((b"S", b"T")):
                        raise RuntimeError(f"Audio interrupt breakpoint not reached: {stopped!r}")
                    frame_costs.append(remote.state()[17])
                    words = struct.unpack("<24I", remote.read(debug, 96))
                    peaks = [
                        max(a, b)
                        for a, b in zip(
                            peaks, (words[16], words[17], words[18], words[7], words[23])
                        )
                    ]
                    costs.append(words[4])
                    if last is not None and words[11] != last + 1:
                        gaps += 1
                    last = words[11]
                    # At the handler's entry the frame mixed last VBlank (the other buffer) is about to play.
                    dma_page = words[10]
                    if dma_page & (1 << 16):
                        index = (dma_page >> 8) & 0xFF
                    else:
                        index = (dma_page & 1) ^ 1
                    at = (words[8] + index * FRAME, words[9] + index * FRAME)
                    if index >= FAST_PAGES:
                        # The reserve's pages hold both channels together.
                        page = (
                            struct.unpack("<I", remote.read(reserve_pages, 4))[0]
                            + (index - FAST_PAGES) * 2 * FRAME
                        )
                        at = (page, page + FRAME)
                    left += remote.read(at[0], FRAME)
                    right += remote.read(at[1], FRAME)
                    scales += [HALF_VOLUME if dma_page & (1 << 17) else FULL_VOLUME] * FRAME
        finally:
            if process.poll() is None:
                process.terminate()
            try:
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()

    def signed(b):
        return b - 256 if b > 127 else b

    frames = b"".join(
        struct.pack("<hh", signed(l) * scale, signed(r) * scale)
        for l, r, scale in zip(left, right, scales)
    )
    out.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(out), "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(round(RATE))
        w.writeframes(frames)
    samples = [signed(b) for b in left + right]
    costs.sort()
    over = sum(1 for f in frame_costs if f >= 280896)
    frame_costs.sort()
    report = dict(
        frame_cycles_median=frame_costs[len(frame_costs) // 2],
        frame_cycles_max=frame_costs[-1],
        frames_over_budget=over,
        mix_cycles_median=costs[len(costs) // 2],
        mix_cycles_p95=costs[len(costs) * 95 // 100],
        wav=str(out.resolve().relative_to(ROOT)),
        seconds=len(left) / RATE,
        song=words[1],
        playing_tracks=words[2],
        sequencer_ticks=words[3],
        mix_cycles_last=words[4],
        mix_cycles_peak=words[5],
        peak_tick_cycles=peaks[0],
        peak_voice_mix_cycles=peaks[1],
        peak_output_cycles=peaks[2],
        peak_active_voices=peaks[3],
        peak_sequencer_step_cycles=peaks[4],
        clipped_samples=words[12],
        frame_gaps=gaps,
        peak=max(abs(s) for s in samples),
        rms=(sum(s * s for s in samples) / len(samples)) ** 0.5,
        track_end_debug=[hex(w) for w in words[19:23]],
        silent_frames=sum(
            1
            for i in range(0, len(left), FRAME)
            if not any(left[i : i + FRAME]) and not any(right[i : i + FRAME])
        ),
    )
    report.update(
        rom_sha256=launched_hash,
        rom_matches_current_file=launched_hash == hashlib.sha256(rom.read_bytes()).hexdigest(),
    )
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--seconds", type=float, default=20)
    parser.add_argument(
        "--song",
        type=lambda s: int(s, 0),
        help="song id to request, e.g. 0x1E; default: whatever the game plays",
    )
    parser.add_argument("--out", type=Path)
    parser.add_argument(
        "--sfx",
        action="append",
        default=[],
        help="effect id, optionally @seconds, e.g. 0x10@2.5 (repeatable)",
    )
    parser.add_argument(
        "--battle", action="store_true", help="use the battle effect set (command $70)"
    )
    args = parser.parse_args()
    out = args.out or ROOT / "build/audio" / (
        f"song-{args.song:02X}.wav" if args.song is not None else "boot.wav"
    )
    effects = [
        (int(e.split("@")[0], 0), float(e.split("@")[1]) if "@" in e else 0.0) for e in args.sfx
    ]
    print(
        json.dumps(
            capture(args.seconds, args.song, out, effects=effects, battle=args.battle), indent=2
        )
    )


if __name__ == "__main__":
    main()
