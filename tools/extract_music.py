"""Build the cartridge's music data from the local ROM.

The original Chrono Trigger song sequences, percussion tables, instrument samples,
tuning and envelopes, sound-effect sets and scene->song records are read unchanged
from the verified USA ROM; samples are converted to 8-bit. data/music-instrument-map.json
names each instrument and marks hiss-like percussion (played without interpolation).
Table locations follow BelthasarProject's audio notes (disasm/notes/audio_song_data.md,
audio_spc_driver.md at the pinned commit), checked against the ROM. Outputs stay in
ignored build/generated/.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path

from extract_assets import ROOT, read_rom, c_array
from roms import snes_rom

OUTPUT_RATE = 16777216 / 1254  # Timer0 reload 1254: exactly 224 samples per frame.
DRIVER = 0x724C5  # Boot block 0 payload, uploaded to ARAM $0200.
SONG_COUNT_AT, SAMPLE_PTRS, LOOP_OFFSETS = 0x70AE9, 0x70AEA, 0x70BA4
TUNING, ADSR, SEQUENCES, INSTRUMENT_SETS = 0x70C20, 0x70C9C, 0x70D18, 0x70E11
PERCUSSION, SONG_VOLUME, SCENE_HEADERS = 0x71871, 0x7241D, 0x360000
SFX_SETS = (
    0x074309,
    0x075B0B,
)  # Effect sets A (field) and B (battle), each uploaded to ARAM $2F00.
BOOT_BLOCKS = (
    (0x0724C3, 0x0200),
    (0x0740B4, 0x4700),
    (0x0742B7, 0x1E00),
    (0x0742DD, 0x1F80),
    (0x0742F3, 0x1F00),
)
INSTRUMENTS = 62
FIRST_SLOT = 0x20  # the first instrument number of a song's own set
BOOT_VOICE, PULSE_VOICE = INSTRUMENTS, INSTRUMENTS + 9
SPP_SHIFT = 30  # step(Q14 samples) = pitch * spp >> 16
# The S-DSP steps its noise LFSR every NOISE_PERIOD[clock] 32 kHz samples (the ADSR rate table).
NOISE_PERIOD = (
    0,
    2048,
    1536,
    1280,
    1024,
    768,
    640,
    512,
    384,
    320,
    256,
    192,
    160,
    128,
    96,
    80,
    64,
    48,
    40,
    32,
    24,
    20,
    16,
    12,
    10,
    8,
    6,
    5,
    4,
    3,
    2,
    1,
)
NOISE_TABLE_FIRST = 0x19  # 4 kHz and up: band-limited tables (see noise_tables)
NOISE_TABLE_LENGTH = 32768  # output samples per table loop, at most


def r16(rom, o):
    return rom[o] | rom[o + 1] << 8


def r24(rom, o):
    return rom[o] | rom[o + 1] << 8 | rom[o + 2] << 16


def flat(pointer):
    return ((pointer >> 16) - 0xC0) << 16 | (pointer & 0xFFFF)


def driver(rom, aram):
    return DRIVER + aram - 0x200


def brr_block(data: bytes, b: int, out: list[int], p1: int, p2: int) -> tuple[int, int]:
    """Decode BRR block b onto out (blargg's reference arithmetic); returns the filter state."""
    header = data[b * 9]
    shift, filt = header >> 4, (header >> 2) & 3
    for i in range(16):
        byte = data[b * 9 + 1 + i // 2]
        nibble = byte >> 4 if i % 2 == 0 else byte & 15
        nibble = nibble - 16 if nibble >= 8 else nibble
        s = (nibble << shift) >> 1 if shift <= 12 else (-2048 if nibble < 0 else 0)
        if filt == 1:
            s += (p1 >> 1) + ((-p1) >> 5)
        elif filt == 2:
            s += p1 - p2 + (p2 >> 4) + ((p1 * -3) >> 6)
        elif filt == 3:
            s += p1 - p2 + ((p1 * -13) >> 7) + ((p2 * 3) >> 4)
        s = max(-32768, min(32767, s))
        s = ((s * 2 + 0x8000) & 0xFFFF) - 0x8000
        p2, p1 = p1 >> 1, s
        out.append(s)
    return p1, p2


def brr_decode(data: bytes, limit: int | None = None) -> tuple[list[int], int | None]:
    """S-DSP BRR decode. Returns samples and loop flag block end."""
    out, p1, p2 = [], 0, 0
    blocks = len(data) // 9 if limit is None else limit
    for b in range(blocks):
        p1, p2 = brr_block(data, b, out, p1, p2)
        if data[b * 9] & 1:
            return out, bool(data[b * 9] & 2)
    return out, False


BRR_UNROLL_LIMIT = 65536  # samples


def brr_unroll(data: bytes, samples: list[int], loop: int) -> tuple[list[int], int]:
    """The loop as the S-DSP plays it. Its filter history crosses the jump, so a loop
    whose blocks use filters 1-3 decodes differently on each pass until the state at
    the loop start repeats (driver sample 6, effect $84's: 59 passes, then a 15-pass
    cycle; 28 instruments differ after their first pass). Decoding one pass and
    repeating it plays the wrong waveform. Appends passes until the state recurs and
    returns the samples with the loop at the start of that cycle."""
    first, blocks = loop // 16, len(samples) // 16
    if blocks <= first:
        return samples, loop
    out, starts, seen = list(samples), [], {}
    p1, p2 = out[-1], out[-2] >> 1
    while (p1, p2) not in seen:
        seen[(p1, p2)] = len(starts)
        starts.append(len(out))
        if len(out) > BRR_UNROLL_LIMIT:
            raise ValueError("BRR loop does not settle within BRR_UNROLL_LIMIT samples")
        for b in range(first, blocks):
            p1, p2 = brr_block(data, b, out, p1, p2)
    cycle_start = starts[seen[(p1, p2)]]
    if out[cycle_start:] == samples[loop:]:
        return samples, loop  # already periodic: the first pass repeats exactly
    return out, cycle_start


def to_s8(values, scale=1.0):
    return bytes((max(-128, min(127, round(v * scale / 256))) & 0xFF) for v in values)


def normalised(samples) -> tuple[bytes, int]:
    """Samples scaled to the full 8-bit range, and the zone volume that undoes it."""
    peak = max(1, max(abs(s) for s in samples))
    return to_s8(samples, 32767 / peak), min(255, round(128 * peak / 32767))


MIP_LEVELS = 3
COPIES = ROOT / "data/music-sample-copies.json"  # written by tools/checks/sample_copies.py
CHANGES = ROOT / "data/music-song-changes.json"


def filter_pcm(samples, loop, taps):
    """Filter a sample with symmetric taps, treating its loop as a periodic signal."""
    import numpy as np

    x = np.asarray(samples, dtype=float)
    if loop < len(x):
        period = x[loop:]
        ext = np.concatenate([x] + [period] * (3 + 64 // len(period)))
        y = np.convolve(ext, taps, mode="same")
        return np.concatenate([y[:loop], y[loop + len(period) : loop + 2 * len(period)]])
    return np.convolve(np.concatenate([x, np.zeros(len(taps))]), taps, mode="same")[: len(x)]


STEADY_WINDOW = 256  # samples; a tick lasts 100 to 300
STEADY_CEILING = 1.25  # times a band's middle level


def middle_level(samples) -> float:
    """The level of a noise between its ticks: the median of its short-time RMS."""
    import numpy as np

    pieces = samples[: len(samples) // STEADY_WINDOW * STEADY_WINDOW].reshape(-1, STEADY_WINDOW)
    return float(np.median(np.sqrt((pieces**2).mean(axis=1))))


def steady_loop(samples, loop):
    """A noise sample's loop with its ticks evened out: no moment of any frequency band is
    louder than STEADY_CEILING times the band's middle level. The noise between the ticks
    keeps its level. The result loops as a whole."""
    import numpy as np

    x = np.asarray(samples[loop:], dtype=float)
    hop = STEADY_WINDOW // 4
    frames = len(x) // hop
    at = (np.arange(frames)[:, None] * hop + np.arange(STEADY_WINDOW)) % len(x)
    window = np.hanning(STEADY_WINDOW + 1)[:-1]
    bands = np.fft.rfft(x[at] * window, axis=1)
    level = np.abs(bands)
    ceiling = STEADY_CEILING * np.median(level, axis=0)
    bands *= np.minimum(1, ceiling / np.maximum(level, 1))
    pieces = np.fft.irfft(bands, STEADY_WINDOW, axis=1) * window
    steady = np.bincount(at.ravel(), pieces.ravel(), len(x))
    weight = np.bincount(at.ravel(), np.tile(window**2, frames), len(x))
    steady /= weight
    return steady * middle_level(x) / middle_level(steady)


def half_rate_taps():
    """The shared 47-tap Blackman low-pass at half the sample's bandwidth."""
    import numpy as np

    n = np.arange(-23, 24)
    taps = 0.45 * np.sinc(0.45 * n) * np.blackman(len(n))
    return taps / taps.sum()


def half_rate_pcm(samples, loop):
    """The sample low-passed and decimated by two, preserving periodic sample loops."""
    y = filter_pcm(samples, loop, half_rate_taps())
    return y[::2], (loop + 1) // 2 if loop < len(y) else (len(y) + 1) // 2


GAUSS_PHASES = 256  # positions between two samples in the S-DSP's table
VOICING_TAPS = 31
VOICING_MAX_BOOST = 1.6  # 4 dB: more would raise the mixer's own images


def gauss_kernel():
    """The S-DSP's four-point interpolation kernel (its 512-entry Gaussian table,
    from the closed form that reproduces it), as an impulse response."""
    import numpy as np

    k = np.arange(512) + 0.5
    window = (
        1 + (np.cos(2 * np.pi * k / 1023) - 1) * 0.5 + (np.cos(4 * np.pi * k / 1023) - 1) * 0.08
    )
    half = (np.sin(np.pi * k * 1.28 / 1024) * window / k)[::-1]
    for phase in range(GAUSS_PHASES // 2):
        taps = [phase, phase + 256, 511 - phase, 255 - phase]
        half[taps] *= 1 / half[taps].sum()
    return np.concatenate([half, half[::-1]])


def voicing_taps(level: int, interpolated: bool):
    """The filter that gives a stored copy the S-DSP's tone. The S-DSP reads every
    sample through its Gaussian kernel, 17 dB down at half the sample's rate; the
    mixer's linear or nearest read falls only 8 or 4 dB there, and at a decimated
    copy's lower rate it cuts too early. The taps make up the difference."""
    import numpy as np

    kernel = gauss_kernel()
    at = (np.arange(len(kernel)) - (len(kernel) - 1) / 2) / GAUSS_PHASES
    f = np.arange(257) / 512
    wanted = (
        np.array([(kernel * np.cos(2 * np.pi * x / 2**level * at)).sum() for x in f]) / GAUSS_PHASES
    )
    read = np.sinc(f) ** (2 if interpolated else 1)
    gain = np.minimum(wanted / read, VOICING_MAX_BOOST)
    taps = (
        np.fft.fftshift(np.fft.irfft(gain))[256 - VOICING_TAPS // 2 : 257 + VOICING_TAPS // 2]
        * np.hanning(VOICING_TAPS + 2)[1:-1]
    )
    return taps / taps.sum()


# Driver samples stored with the folding that the S-DSP adds: it reads high notes without a
# filter, and for this hiss (song $43) that is most of their energy. Sample 6 is not one of
# them: the canyon's rustle (field effect $84) plays its filtered copies.
HISS_SAMPLES = (7,)
# Source samples the S-DSP steps per output sample in a folded copy, by level: the two notes
# of song $43. The copy covers the octave that ends at 1.05 or 2.09 times as many.
FOLDED_STEPS = {2: 2.0, 3: 3.02}
FOLDED_SOURCE_SAMPLES = 20000  # at least this much of the loop, so its folds do not repeat soon


def folded_copy(samples, loop, level: int):
    """The loop of a hiss sample as the S-DSP plays it at FOLDED_STEPS, at 1/2**level of the
    sample's rate. It loops as a whole."""
    import numpy as np

    cycle = np.asarray(samples[loop:], dtype=float)
    source = len(cycle) * -(-FOLDED_SOURCE_SAMPLES // len(cycle))
    played = round(source / FOLDED_STEPS[level])
    at = np.arange(played) * source / played
    whole = at.astype(int)
    phase = ((at - whole) * GAUSS_PHASES).astype(int)
    kernel = gauss_kernel()
    output = sum(
        cycle[(whole + tap) % len(cycle)] * kernel[(3 - tap) * GAUSS_PHASES + phase]
        for tap in range(4)
    )
    length = source // 2**level
    bands = np.fft.rfft(output)[: length // 2 + 1]
    bands = np.pad(bands, (0, length // 2 + 1 - len(bands)))
    frequency = np.arange(len(bands)) / length
    bands *= np.minimum(1 / np.sinc(frequency) ** 2, VOICING_MAX_BOOST)
    output_hz = np.arange(len(bands)) * 32000 / played
    bands[output_hz > OUTPUT_RATE / 2] = 0
    return np.fft.irfft(bands, length) * length / played


# Driver samples short enough to store their filtered copies finely. Their notes are single
# tones of few samples a cycle: the eighth-rate copy of sample 2 gives the save point's chime
# (field effect $0B) four, and a straight line between them adds tones 17 to 20 dB below it.
FINE_SAMPLE_LIMIT = 1000
# Rate levels a fine copy keeps above the one its filter needs: four times the samples.
FINE_LEVELS = 2


def fine_copy(samples, loop, level: int):
    """A looped sample with the bandwidth of its copy at 1/2**level of the rate, stored at
    up to four times that copy's rate. Returns the samples, their loop and their own level."""
    import numpy as np

    period = len(samples) - loop
    half_rate = half_rate_taps()
    # Several turns of the loop, so the widest filter stays inside it.
    pcm = list(samples) + list(samples[loop:]) * (len(half_rate) * 2**level // period)
    for halving in range(level):
        taps = np.zeros((len(half_rate) - 1) * 2**halving + 1)
        taps[:: 2**halving] = half_rate
        pcm = filter_pcm(pcm, loop, taps)
    rate = max(0, level - FINE_LEVELS)
    start = loop // 2**rate
    pcm = filter_pcm(pcm[:: 2**rate], start, voicing_taps(rate, True))
    return pcm[: start + period // 2**rate], start, rate


def add_mip_levels(waves, zones, keep, copies) -> int:
    """Append zone copies at half, quarter and eighth rate. The GBA resamples to
    13.4 kHz without a filter, so a voice read faster than one sample per output
    sample folds everything above 6.7 kHz down (the S-DSP runs at 32 kHz). A
    key-on picks the level whose step stays within 1.25 samples. Loops are
    filtered as periodic signals, and the lowest copies of hiss are folded_copy's; `keep`
    waves (noise, the swept pulse) stay single-rate. Every copy gets its voicing_taps. `copies` lists the levels the
    game plays of each zone (tools/checks/sample_copies.py): the others are not
    stored. A key-on counts levels from the rate of the zone's first entry, so
    the entries start at the finest stored level, and one that is not stored
    names the closest one that is. Returns the base zone count."""
    base = len(zones)
    sources = {z["wave"]: z for z in zones if z["wave"] not in keep}
    stored = {}
    for z, played in zip(zones, copies, strict=True):
        stored.setdefault(z["wave"], set()).update(played or [0])
    derived, finished, rates = {}, {}, {}
    for w, z in sources.items():
        pcm, loop = z["source"], waves[w]["loop"]
        looped = loop < len(pcm)
        fine = z.get("driver") and looped and len(pcm) <= FINE_SAMPLE_LIMIT
        for level in range(max(stored[w]) + 1):
            if level:
                pcm, loop = half_rate_pcm(pcm, loop)
            if level not in stored[w]:
                continue
            if z.get("hiss") and level in FOLDED_STEPS:
                pcm8, volume = normalised(folded_copy(z["source"], waves[w]["loop"], level))
                wave = dict(pcm=pcm8, loop=0)
            elif fine and level:
                voiced, start, rates[(w, level)] = fine_copy(z["source"], waves[w]["loop"], level)
                pcm8, volume = normalised(voiced)
                wave = dict(pcm=pcm8, loop=start)
            else:
                voiced = filter_pcm(pcm, loop, voicing_taps(level, bool(z["interp"])))
                pcm8, volume = normalised(voiced)
                wave = dict(pcm=pcm8, loop=loop if looped else len(pcm8))
            if level == min(stored[w]):
                copy = w
            else:
                copy = len(waves)
                waves.append(None)
            derived[(w, level)] = (copy, volume)
            finished[copy] = wave
    for copy, wave in finished.items():
        waves[copy] = wave
    originals = [dict(z) for z in zones]
    for level in range(MIP_LEVELS + 1):
        for at, z in enumerate(originals):
            if z["wave"] in keep:
                copy = dict(z)
            else:
                kept = stored[z["wave"]]
                wanted = min(kept) + level
                rate = min(
                    kept, key=lambda stored_level: (abs(stored_level - wanted), stored_level)
                )
                wave, volume = derived[(z["wave"], rate)]
                stored_rate = rates.get((z["wave"], rate), rate)
                copy = dict(z, wave=wave, volume=volume, spp=round(z["spp"] / 2**stored_rate))
            if level:
                zones.append(copy)
            else:
                zones[at] = copy
    return base


def lfsr_noise() -> list[int]:
    """One period (32767 steps) of the S-DSP noise: the 15-bit LFSR shifted left as int16."""
    noise, lfsr = [], 0x4000
    for _ in range(32767):
        lfsr = (lfsr >> 1) | (((lfsr << 14) ^ (lfsr << 13)) & 0x4000)
        noise.append(((lfsr * 2 + 0x8000) & 0xFFFF) - 0x8000)
    return noise


def noise_tables(noise: list[int]) -> dict[int, list[float]]:
    """The S-DSP noise at each fast clock, as heard at the GBA rate. Each output is the newest LFSR
    bit as the sign plus older bits at halving weights, which is high-pass: no DC, most energy
    near half the clock. Stepping the LFSR table at 13.4 kHz instead folds what lies above 6.7 kHz
    back down, up to +14 dB under 250 Hz at 16 kHz (the canyon rustle, field effect $84) and
    +29 dB at 32 kHz. So each fast clock gets the 32 kHz noise band-limited and resampled once, as
    a periodic signal (FFT, raised-cosine edge 6.2-6.6 kHz): a whole LFSR period where it fits in
    NOISE_TABLE_LENGTH samples (16 and 32 kHz), else that many samples."""
    import numpy as np

    source = np.array(noise, dtype=float)
    tables = {}
    for clock in range(NOISE_TABLE_FIRST, 32):
        period = NOISE_PERIOD[clock]
        n32 = 32767 * period
        if n32 * OUTPUT_RATE / 32000 > NOISE_TABLE_LENGTH:
            n32 = round(NOISE_TABLE_LENGTH * 32000 / OUTPUT_RATE)
        m = round(n32 * OUTPUT_RATE / 32000)
        x = source[(np.arange(n32) // period) % 32767]
        spectrum = np.fft.rfft(x)
        y = np.zeros(m // 2 + 1, complex)
        k = min(len(spectrum), len(y))
        y[:k] = spectrum[:k]
        edge = np.clip((6600 - np.arange(len(y)) * OUTPUT_RATE / m) / 400, 0, 1)
        y *= 0.5 - 0.5 * np.cos(np.pi * edge)
        tables[clock] = list(np.fft.irfft(y, m) * m / n32)
    return tables


def changed_volumes(data: bytes, changes: dict) -> bytes:
    """A sequence with the volume values that data/music-song-changes.json replaces."""
    data = bytearray(data)
    for at, original, value in changes.get("volumes", ()):
        if data[at] != original:
            raise ValueError(f"Sequence offset {at} holds {data[at]}, not {original}")
        data[at] = value
    return bytes(data)


def extract(
    rom: bytes, mapping: dict, copies: list[list[int]], changes: dict, output: Path
) -> dict:
    opcount = list(rom[driver(rom, 0x15CC) : driver(rom, 0x15CC) + 60])
    lengths = list(rom[driver(rom, 0x1DB3) : driver(rom, 0x1DB3) + 14])
    vibscale = list(rom[driver(rom, 0x1D87) : driver(rom, 0x1D87) + 11])
    semitone = [r16(rom, driver(rom, 0x1D6D) + 2 * i) for i in range(13)]
    song_count = rom[SONG_COUNT_AT]
    if song_count != 0x53 or semitone[11] != 0x1000 or lengths[0] != 192:
        raise ValueError("Audio driver tables do not match the verified USA layout")

    songs = []
    for sid in range(song_count):
        pointer = flat(r24(rom, SEQUENCES + sid * 3))
        length = r16(rom, pointer)
        data = rom[pointer + 2 : pointer + 2 + length]
        base = (r16(data, 0) - 0x24) & 0xFFFF
        if r16(data, 2) != (base + length) & 0xFFFF:
            raise ValueError(f"Song {sid:02X} header end pointer mismatch")
        empty = r16(data, 2)
        # Two track tables: $2004 for commands $10/$14, $2014 for $11/$15 (driver $0BDB/$0BE3).
        tracks, tracks_b = (
            [
                0xFFFF
                if r16(data, at + 2 * k) == empty
                else (r16(data, at + 2 * k) - base) & 0xFFFF
                for k in range(8)
            ]
            for at in (4, 0x14)
        )
        if any(t != 0xFFFF and not 0x24 <= t < length for t in tracks + tracks_b):
            raise ValueError(f"Song {sid:02X} track pointer outside its sequence")
        slots = []
        for k in range(16):
            word = r16(rom, INSTRUMENT_SETS + sid * 32 + 2 * k)
            if not word:
                break
            if not 1 <= word <= INSTRUMENTS:
                raise ValueError(f"Song {sid:02X} names instrument {word:#x}")
            slots.append(word)
        songs.append(
            dict(
                id=sid,
                data=changed_volumes(data, changes.get(f"0x{sid:02X}", {})),
                base=base,
                tracks=tracks,
                tracks_b=tracks_b,
                instruments=slots,
                percussion=rom[PERCUSSION + sid * 36 : PERCUSSION + sid * 36 + 36],
                volume=rom[SONG_VOLUME + sid * 2 + 1],
                echo_delay=rom[SONG_VOLUME + sid * 2] & 15,
            )
        )

    aram = bytearray(0x10000)
    for block, dest in BOOT_BLOCKS:
        size = r16(rom, block)
        aram[dest : dest + size] = rom[block + 2 : block + 2 + size]
    aram[0x1E40:0x1E44] = bytes((0xC2, 0x1D, 0xCB, 0x1D))  # driver boot $0262: the built-in pulse
    aram[0x1FA0:0x1FA2] = bytes((0xFF, 0xE0))
    aram[0x1F20:0x1F22] = bytes((0xE1, 0x00))

    waves, wave_index, zones, voices = [], {}, [], []
    ct_spp = round(32000 / OUTPUT_RATE / 4096 * (1 << SPP_SHIFT))

    def add_wave(key, pcm8: bytes, loop_start: int | None):
        if key not in wave_index:
            wave_index[key] = len(waves)
            waves.append(dict(pcm=pcm8, loop=len(pcm8) if loop_start is None else loop_start))
        return wave_index[key]

    def ct_zone(key, samples, looped_at):
        pcm8, volume = normalised(samples)
        wave = add_wave(key, pcm8, looped_at)
        return dict(wave=wave, spp=ct_spp, volume=volume, interp=1, source=samples)

    instruments = mapping["instruments"]
    smooth_low = []
    for iid in range(1, INSTRUMENTS + 1):
        entry = instruments.get(f"0x{iid:02X}")
        if entry is None:
            raise ValueError(f"music_instrument_map.json has no entry for instrument 0x{iid:02X}")
        pointer = flat(r24(rom, SAMPLE_PTRS + (iid - 1) * 3))
        brr = rom[pointer + 2 : pointer + 2 + r16(rom, pointer)]
        samples, looped = brr_decode(brr)
        loop = r16(rom, LOOP_OFFSETS + (iid - 1) * 2) // 9 * 16 if looped else None
        if loop is not None:
            samples, loop = brr_unroll(brr, samples, loop)
        zone = ct_zone(("ct", iid), samples, loop)
        if entry.get("percussion"):
            zone["interp"] = 0  # hiss-like percussion: interpolation dulls it and costs ROM
        if entry.get("smooth_when_low"):
            smooth_low.append((iid, samples, loop))
        voices.append(
            dict(
                zone=len(zones),
                tune=r16(rom, TUNING + (iid - 1) * 2),
                adsr=r16(rom, ADSR + (iid - 1) * 2),
            )
        )
        zones.append(zone)

    for srcn in list(range(9)) + [0x10]:
        start, loop = r16(aram, 0x1E00 + srcn * 4), r16(aram, 0x1E02 + srcn * 4)
        blocks = 0
        while start + blocks * 9 + 9 <= 0x10000 and not aram[start + blocks * 9] & 1:
            blocks += 1
        brr = bytes(aram[start : start + (blocks + 1) * 9])
        samples, looped = brr_decode(brr)
        loop_at = (loop - start) // 9 * 16 if looped and loop >= start else None
        if loop_at is not None and srcn != 0x10:  # the pulse keeps its 80 samples, swept in RAM
            samples, loop_at = brr_unroll(brr, samples, loop_at)
        voices.append(
            dict(
                zone=len(zones),
                tune=r16(aram, 0x1F00 + srcn * 2),
                adsr=r16(aram, 0x1F80 + srcn * 2),
            )
        )
        zones.append(
            dict(ct_zone(("boot", srcn), samples, loop_at), hiss=srcn in HISS_SAMPLES, driver=True)
        )

    noise = lfsr_noise()
    noise_wave = add_wave(("noise",), to_s8(noise), 0)
    pulse_wave = zones[voices[PULSE_VOICE]["zone"]]["wave"]
    base_zones = add_mip_levels(waves, zones, (noise_wave, pulse_wave), copies)
    # Noise zones, after the mip levels: slow clocks step the LFSR table, fast ones play their
    # band-limited table one sample per output sample. The S-DSP's noise is full scale.
    noise_zone, noise_step = [len(zones)] * 32, []
    zones.append(dict(wave=noise_wave, spp=0, volume=128, interp=0))
    for clock, table in noise_tables(noise).items():
        noise_zone[clock] = len(zones)
        zones.append(ct_zone(("noise", clock), table, 0))
        zones[-1]["interp"] = 0

    def voiced_zone(key, samples, loop):
        """A full-rate zone of its own, read with interpolation."""
        end = len(samples)
        return ct_zone(key, filter_pcm(samples, end if loop is None else loop, taps), loop)

    # Zones that only single notes or songs use, so without copies at lower rates.
    taps = voicing_taps(0, True)
    for iid, samples, loop in smooth_low:
        voices[iid - 1]["low_zone"] = len(zones)
        zones.append(voiced_zone(("low", iid), samples, loop))
    for sid, change in changes.items():
        for slot in change.get("steady", ()):
            song_instruments = songs[int(sid, 16)]["instruments"]  # voice numbers from 1
            at = int(slot, 16) - FIRST_SLOT
            voice = voices[song_instruments[at] - 1]
            wave = zones[voice["zone"]]["source"]
            samples = steady_loop(wave, waves[zones[voice["zone"]]["wave"]]["loop"])
            voices.append(dict(voice, zone=len(zones)))
            song_instruments[at] = len(voices)
            zones.append(voiced_zone(("steady", sid, slot), samples, 0))
    for clock, period in enumerate(NOISE_PERIOD):
        noise_step.append(
            1 << 14
            if clock >= NOISE_TABLE_FIRST
            else round(32000 / period / OUTPUT_RATE * (1 << 14))
            if period
            else 0
        )

    def paired(w):
        """Each entry holds a sample (low byte) and the next one played (high byte), so the
        mixer interpolates from one aligned ROM read: next*256 + (sample & 0xFF)."""
        pcm, n = w["pcm"], len(w["pcm"])

        def signed(b):
            return b - 256 if b > 127 else b

        for i in range(n):
            nxt = pcm[i + 1] if i + 1 < n else (pcm[w["loop"]] if w["loop"] < n else 0)
            yield signed(nxt) * 256 + pcm[i]

    nearest = {z["wave"] for z in zones if not z["interp"]}
    interpolated = {z["wave"] for z in zones if z["interp"]}
    if (nearest & interpolated) or pulse_wave in nearest:
        raise ValueError("Nearest and interpolated zones must use distinct sample layouts")

    wave_bytes = 0
    wave_layouts = []
    lines = [
        "/* Generated by tools/extract_music.py from the verified local USA ROM; local use only. */",
        '#include "music.h"',
        "",
    ]
    for i, w in enumerate(waves):
        pcm = w["pcm"]
        if i in nearest:
            stored = pcm
            samples = [sample - 256 if sample >= 128 else sample for sample in pcm]
            sample_type = "int8_t"
        else:
            samples = list(paired(w))
            stored = b"".join(sample.to_bytes(2, "little", signed=True) for sample in samples)
            sample_type = "int16_t"
        wave_bytes += len(stored)
        wave_layouts.append(
            dict(
                length=len(pcm),
                loop=w["loop"],
                stored_bytes=len(stored),
                sample_sha256=hashlib.sha256(pcm).hexdigest(),
                stored_sha256=hashlib.sha256(stored).hexdigest(),
            )
        )
        if i == pulse_wave:
            # Writable: the driver sweeps the pulse's width a nibble per tick ($0B5C).
            lines.append(
                c_array("ct_music_pulse_pcm", sample_type, f"[{len(pcm)}]", samples, 32).replace(
                    "const int16_t", "int16_t"
                )
            )
            continue
        lines.append(
            c_array(f"wave_{i}", sample_type, f"[{len(pcm)}]", samples, 32).replace(
                f"const {sample_type}", f"static const {sample_type}"
            )
        )
    lines.append("const CtMusicWave ct_music_waves[CT_MUSIC_WAVE_COUNT] = {")
    lines += [
        f"    {{{'ct_music_pulse_pcm' if i == pulse_wave else f'wave_{i}'},{len(w['pcm'])},{w['loop']}}},"
        for i, w in enumerate(waves)
    ]
    lines.append("};")
    lines.append("const CtMusicZone ct_music_zones[CT_MUSIC_ZONE_COUNT] = {")
    lines += [f"    {{{z['wave']},{z['volume']},{z['spp']}u,{z['interp']}}}," for z in zones]
    lines.append("};")
    lines.append("const CtMusicVoice ct_music_voices[CT_MUSIC_VOICE_COUNT] = {")
    lines += [
        f"    {{{v['zone']},{v['tune']},{v['adsr']},{v.get('low_zone', 0)}}}," for v in voices
    ]
    lines.append("};")
    for s in songs:
        lines.append(
            c_array(
                f"song_{s['id']:02X}", "uint8_t", f"[{max(1, len(s['data']))}]", s["data"] or b"\0"
            ).replace("const uint8_t", "static const uint8_t")
        )
    lines.append("const CtMusicSong ct_music_songs[CT_MUSIC_SONG_COUNT] = {")
    for s in songs:
        slots = s["instruments"] + [0] * (16 - len(s["instruments"]))
        lines.append(
            f"    {{song_{s['id']:02X},{len(s['data'])},{s['base']},{{{','.join(map(str, s['tracks']))}}},"
            f"{{{','.join(map(str, s['tracks_b']))}}},{{{','.join(map(str, slots))}}},{{{','.join(map(str, s['percussion']))}}},{len(s['instruments'])},{s['volume']},{s['echo_delay']}}},"
        )
    lines.append("};")
    lines.append(c_array("ct_music_opcount", "uint8_t", "[60]", opcount))
    lines.append(c_array("ct_music_lengths", "uint8_t", "[14]", lengths))
    lines.append(c_array("ct_music_vibscale", "uint8_t", "[11]", vibscale))
    lines.append(c_array("ct_music_semitone", "uint16_t", "[13]", semitone))
    lines.append(
        c_array(
            "ct_music_scene_song",
            "uint8_t",
            "[512]",
            (rom[SCENE_HEADERS + loc * 14] for loc in range(512)),
        )
    )
    lines.append(c_array("ct_music_noise_step", "uint32_t", "[32]", noise_step))
    lines.append(c_array("ct_music_noise_zone", "uint16_t", "[32]", noise_zone))
    for k, block in enumerate(SFX_SETS):
        size = r16(rom, block)
        if size != 0x1800:
            raise ValueError("Sound-effect set size does not match the verified USA layout")
        lines.append(
            c_array(
                f"ct_music_sfx_set_{'ab'[k]}",
                "uint8_t",
                "[6144]",
                rom[block + 2 : block + 2 + size],
            )
        )
    source = "\n".join(lines) + "\n"

    header = f"""/* Generated by tools/extract_music.py; local use only. */
#ifndef CT_MUSIC_H
#define CT_MUSIC_H
#include <stdint.h>
#define CT_MUSIC_SONG_COUNT {song_count}
#define CT_MUSIC_WAVE_COUNT {len(waves)}
#define CT_MUSIC_NEAREST_SAMPLE_BYTES 1
#define CT_MUSIC_ZONE_COUNT {len(zones)}
/* Zones z + L*CT_MUSIC_ZONE_LEVEL play a copy low-passed and decimated to 1/2^L
   rate (L = 1..CT_MUSIC_MIP_LEVELS), with spp scaled to match. */
#define CT_MUSIC_ZONE_LEVEL {base_zones}
#define CT_MUSIC_MIP_LEVELS {MIP_LEVELS}
#define CT_MUSIC_VOICE_COUNT {len(voices)}
#define CT_MUSIC_BOOT_VOICE {BOOT_VOICE}
#define CT_MUSIC_PULSE_VOICE {PULSE_VOICE}
#define CT_MUSIC_SPP_SHIFT 16
/* Nearest waves use signed bytes. Interpolated waves pair each sample
   with its neighbour: next*256 + (sample & 0xFF). */
typedef struct {{ const void *pcm; uint32_t length,loop; }} CtMusicWave;
/* A sample as played: output step in Q14 samples = pitch * spp >> 16; volume Q7
   restores the level the 8-bit conversion normalised away. */
typedef struct {{ uint16_t wave,volume; uint32_t spp; uint8_t interp; }} CtMusicZone;
/* An original instrument (or built-in sample): its zone, tuning and ADSR, and the
   interpolated zone that takes its low notes, or 0. */
typedef struct {{ uint16_t zone,tune,adsr,low_zone; }} CtMusicVoice;
typedef struct {{
    const uint8_t *data; uint16_t length,base; uint16_t tracks[8],tracks_b[8]; /* $2004 / $2014 */
    uint8_t instruments[16],percussion[36],instrument_count,volume,echo_delay;
}} CtMusicSong;
extern const CtMusicWave ct_music_waves[CT_MUSIC_WAVE_COUNT];
extern int16_t ct_music_pulse_pcm[80]; /* built-in sample $10, paired; swept at run time */
extern const CtMusicZone ct_music_zones[CT_MUSIC_ZONE_COUNT];
extern const CtMusicVoice ct_music_voices[CT_MUSIC_VOICE_COUNT];
extern const CtMusicSong ct_music_songs[CT_MUSIC_SONG_COUNT];
extern const uint8_t ct_music_opcount[60],ct_music_lengths[14],ct_music_vibscale[11],ct_music_scene_song[512];
extern const uint16_t ct_music_semitone[13];
/* S-DSP noise by clock (CF): the zone that plays it and its Q14 step. Clocks of
   4 kHz and up play band-limited tables at step 1; slower ones step the LFSR. */
extern const uint32_t ct_music_noise_step[32];
extern const uint16_t ct_music_noise_zone[32];
/* Sound-effect sets A (field) and B (battle): the driver's ARAM $2F00 image.
   Effect n's two track pointers (ARAM addresses) are words at n*4 and n*4+2. */
#define CT_MUSIC_SFX_BASE 0x2F00
extern const uint8_t ct_music_sfx_set_a[6144],ct_music_sfx_set_b[6144];
#endif
"""
    output.mkdir(parents=True, exist_ok=True)
    (output / "music.h").write_text(header, encoding="utf-8")
    (output / "music.c").write_text(source, encoding="utf-8")
    manifest = dict(
        rom_sha256=hashlib.sha256(rom).hexdigest(),
        source_commit="9dcdf6261fa1b85ad282bfa82222350008633032",
        output_rate=OUTPUT_RATE,
        songs=song_count,
        waves=len(waves),
        wave_bytes=wave_bytes,
        zones=len(zones),
        sequence_bytes=sum(len(s["data"]) for s in songs),
        nearest_waves=len(nearest),
        wave_layouts=wave_layouts,
    )
    (output / "music-manifest.json").write_text(
        json.dumps(manifest, indent=2) + "\n", encoding="utf-8"
    )
    return manifest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=snes_rom())
    parser.add_argument("--map", type=Path, default=ROOT / "data/music-instrument-map.json")
    parser.add_argument("--out", type=Path, default=ROOT / "build" / "generated")
    args = parser.parse_args()
    mapping = json.loads(args.map.read_text(encoding="utf-8"))
    copies = json.loads(COPIES.read_text(encoding="utf-8"))["copies"]
    changes = json.loads(CHANGES.read_text(encoding="utf-8"))
    del changes["about"]
    manifest = extract(read_rom(args.rom), mapping, copies, changes, args.out)
    print(
        f"Extracted {manifest['songs']} original songs; {manifest['zones']} zones, "
        f"{manifest['waves']} waves ({manifest['wave_bytes']} bytes)"
    )


if __name__ == "__main__":
    main()
