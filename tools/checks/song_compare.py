"""Compare songs or effects on the GBA cartridge against the original SNES driver.

For each id, records the original on SNES9x (tools/checks/snes_sound_oracle.py) and the
cartridge on mGBA (tools/checks/audio_capture.py), then measures, after aligning the
starts:
  envelope  correlation of the 20 ms log-energy envelopes (timing, dynamics)
  chroma    correlation of 12-bin pitch-class profiles over time (notes)
  spectrum  correlation of the long-term log spectra up to 6.5 kHz (timbre)
  level_db  GBA loudness minus SNES loudness, each relative to its own song set
  sound_s   seconds with sound on each machine (an early end or silence shows here)
Writes build/audio/compare/<kind>.json; WAVs stay under build/audio/.

    python tools/checks/song_compare.py --songs 0x1E,0x06 --seconds 30
    python tools/checks/song_compare.py --songs all
    python tools/checks/song_compare.py --effects all --set A   (one batch: an effect every 3 s)
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path
import wave

import numpy as np

import toolpath  # noqa: F401
from emulator_test import ROOT
from audio_capture import capture
from snes_sound_oracle import record
from extract_music import read_rom, r16, SFX_SETS, SONG_COUNT_AT

RATE = 8000
HOP = 160  # 20 ms


def load(path: Path) -> np.ndarray:
    with wave.open(str(path)) as w:
        rate = w.getframerate()
        data = (
            np.frombuffer(w.readframes(w.getnframes()), np.int16)
            .reshape(-1, 2)
            .astype(np.float64)
            .mean(1)
        )
    n = int(len(data) * RATE / rate)
    return np.interp(np.arange(n) * rate / RATE, np.arange(len(data)), data) / 32768.0


def frames(x: np.ndarray) -> np.ndarray:
    n = len(x) // HOP
    return x[: n * HOP].reshape(n, HOP)


def envelope(x: np.ndarray) -> np.ndarray:
    return 10 * np.log10((frames(x) ** 2).mean(1) + 1e-9)


def stft(x: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    win = 1024
    if len(x) < win:
        return np.zeros((0, win // 2 + 1)), np.fft.rfftfreq(win, 1 / RATE)
    idx = np.arange(0, len(x) - win, HOP)
    spec = np.abs(np.fft.rfft(np.stack([x[i : i + win] for i in idx]) * np.hanning(win), axis=1))
    return spec, np.fft.rfftfreq(win, 1 / RATE)


def chroma(spec: np.ndarray, freqs: np.ndarray) -> np.ndarray:
    keep = (freqs > 60) & (freqs < 4000)
    pc = np.round(12 * np.log2(freqs[keep] / 440.0)).astype(int) % 12
    out = np.zeros((len(spec), 12))
    for c in range(12):
        out[:, c] = (spec[:, keep][:, pc == c] ** 2).sum(1)
    return out / (out.sum(1, keepdims=True) + 1e-12)


def corr(a: np.ndarray, b: np.ndarray) -> float:
    a, b = a.ravel() - a.mean(), b.ravel() - b.mean()
    d = np.sqrt((a * a).sum() * (b * b).sum())
    return float((a * b).sum() / d) if d else 0.0


def align(ea: np.ndarray, eb: np.ndarray, max_shift: int = 150) -> int:
    """Frames by which b lags a: the best match of the clipped envelopes within +-3 s."""
    ea, eb = np.maximum(ea, -60), np.maximum(eb, -60)
    best, shift = -2.0, 0
    for k in range(-max_shift, max_shift + 1):
        x, y = (ea, eb[k:]) if k >= 0 else (ea[-k:], eb)
        n = min(len(x), len(y))
        if n < 100:
            continue
        c = corr(x[:n], y[:n])
        if c > best:
            best, shift = c, k
    return shift


def compare(snes: Path, gba: Path) -> dict:
    a, b = load(snes), load(gba)
    ea, eb = envelope(a), envelope(b)
    shift = align(ea, eb)
    if shift > 0:
        b = b[shift * HOP :]
    elif shift < 0:
        a = a[-shift * HOP :]
    n = min(len(a), len(b))
    a, b = a[:n], b[:n]
    ea, eb = envelope(a), envelope(b)
    sa, fr = stft(a)
    sb, _ = stft(b)
    sound_a, sound_b = ea > -60, eb > -60
    both = sound_a & sound_b
    ca, cb = chroma(sa, fr), chroma(sb, fr)
    m = min(len(ca), len(both))
    voiced = both[:m]
    band = fr < 6500
    return dict(
        shift_ms=shift * HOP * 1000 // RATE,
        envelope=round(corr(np.maximum(ea, -60), np.maximum(eb, -60)), 3),
        chroma=round(corr(ca[:m][voiced], cb[:m][voiced]), 3) if voiced.sum() > 10 else None,
        spectrum=round(
            corr(np.log10(sa.mean(0)[band] + 1e-9), np.log10(sb.mean(0)[band] + 1e-9)), 3
        )
        if len(sa)
        else None,
        rms_snes_db=round(float(10 * np.log10((a**2).mean() + 1e-12)), 1),
        rms_gba_db=round(float(10 * np.log10((b**2).mean() + 1e-12)), 1),
        sound_s=[
            round(float(sound_a.sum()) * HOP / RATE, 1),
            round(float(sound_b.sum()) * HOP / RATE, 1),
        ],
    )


def song_ids(text: str) -> list[int]:
    if text == "all":
        return list(range(1, read_rom()[SONG_COUNT_AT]))
    return [int(t, 0) for t in text.split(",")]


def effect_ids(text: str, set_index: int) -> list[int]:
    if text != "all":
        return [int(t, 0) for t in text.split(",")]
    rom = read_rom()
    block = SFX_SETS[set_index]
    data = rom[block + 2 : block + 2 + r16(rom, block)]
    return [i for i in range(256) if data[i * 4 + 1] or data[i * 4 + 3]]


SLOT = 3.0  # seconds per effect in a batch recording
STOP = 2.6  # group stop ($F2) after this long, so looping effects end


def segment_compare(snes: Path, gba: Path, ids: list[int]) -> dict:
    """Align two batch recordings once, then compare each effect's slot."""
    a, b = load(snes), load(gba)
    shift = align(envelope(a), envelope(b), max_shift=250)
    b = b[shift * HOP :] if shift > 0 else b
    a = a[-shift * HOP :] if shift < 0 else a
    out = {}
    for k, i in enumerate(ids):
        lo, hi = int((0.5 + k * SLOT) * RATE), int((0.5 + (k + 1) * SLOT) * RATE)
        sa, sb = a[lo:hi], b[lo:hi]
        if len(sa) < 1000 or len(sb) < 1000:
            break
        ea, eb = envelope(sa), envelope(sb)
        fa, fr = stft(sa)
        fb, _ = stft(sb)
        band = fr < 6500
        loud_a, loud_b = ea > -60, eb > -60
        both = (loud_a & loud_b)[: min(len(fa), len(fb))]
        ca, cb = chroma(fa, fr), chroma(fb, fr)
        out[f"{i:02X}"] = dict(
            envelope=round(corr(np.maximum(ea, -60), np.maximum(eb, -60)), 3),
            spectrum=round(
                corr(np.log10(fa.mean(0)[band] + 1e-9), np.log10(fb.mean(0)[band] + 1e-9)), 3
            ),
            chroma=round(corr(ca[: len(both)][both], cb[: len(both)][both]), 3)
            if both.sum() > 10
            else None,
            rms_snes_db=round(float(10 * np.log10((sa**2).mean() + 1e-12)), 1),
            rms_gba_db=round(float(10 * np.log10((sb**2).mean() + 1e-12)), 1),
            sound_s=[
                round(float(loud_a.sum()) * HOP / RATE, 2),
                round(float(loud_b.sum()) * HOP / RATE, 2),
            ],
        )
    return dict(shift_ms=shift * HOP * 1000 // RATE, effects=out)


def main():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("--songs")
    parser.add_argument("--effects")
    parser.add_argument("--set", choices="AB", default="A")
    parser.add_argument("--seconds", type=float)
    parser.add_argument("--reuse", action="store_true", help="skip recordings that already exist")
    args = parser.parse_args()
    if args.effects:
        battle = args.set == "B"
        ids = effect_ids(args.effects, "AB".index(args.set))
        snes = ROOT / "build/audio/snes" / f"sfx{args.set}-batch.wav"
        gba = ROOT / "build/audio/gba" / f"sfx{args.set}-batch.wav"
        seconds = 1.0 + len(ids) * SLOT
        times = [(0.5 + k * SLOT, i) for k, i in enumerate(ids)]
        if not (args.reuse and snes.exists()):
            record(
                [(0.0, (0x70, int(battle), 0, 0))]
                + [(t, (0x18, i, 0x80, 0)) for t, i in times]
                + [(t + STOP, (0xF2, 0, 0, 0)) for t, _ in times],
                seconds,
                snes,
            )
        if not (args.reuse and gba.exists()):
            capture(
                seconds,
                0,
                gba,
                battle=battle,
                commands=[(t, 0x18, i, 0x80) for t, i in times]
                + [(t + STOP, 0xF2, 0, 0) for t, _ in times],
            )
        result = segment_compare(snes, gba, ids)
        out = ROOT / "build/audio/compare" / f"effects-{args.set}.json"
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_text(json.dumps(result, indent=1) + "\n")
        print(json.dumps(dict(shift_ms=result["shift_ms"], effects=len(result["effects"]))))
        return
    out = ROOT / "build/audio/compare/songs.json"
    results = json.loads(out.read_text()) if out.exists() else {}
    seconds = args.seconds or 30
    for i in song_ids(args.songs):
        key = f"{i:02X}"
        snes = ROOT / "build/audio/snes" / f"song-{key}.wav"
        gba = ROOT / "build/audio/gba" / f"song-{key}.wav"
        if not (args.reuse and snes.exists()):
            record([(0.0, (0x10, i, 0, 0))], seconds, snes)
        cost = results.get(key, {}).get("cost")
        if not (args.reuse and gba.exists()):
            report = capture(seconds, i, gba)
            cost = dict(mix_median=report["mix_cycles_median"], mix_peak=report["mix_cycles_peak"])
        results[key] = dict(compare(snes, gba), cost=cost)
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_text(json.dumps(results, indent=1) + "\n")
        print(key, json.dumps(results[key]), flush=True)


if __name__ == "__main__":
    main()
