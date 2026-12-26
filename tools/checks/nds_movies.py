"""Bounded offline DS movie decoding, preserving every source frame and PCM sample.

Requires the explicitly fetched Gericom/MobiclipDecoder checkout in build/tools.
It never downloads tools, modifies source movies, or installs a runtime.
"""

from __future__ import annotations
import argparse
import json
import struct
import subprocess
import uuid
import wave
from pathlib import Path
import toolpath  # noqa: F401
import host
from movie_decoder import build_decoder, sha

ROOT = Path(__file__).resolve().parents[2]


def header(path):
    data = path.read_bytes()
    if len(data) < 48:
        raise ValueError("Truncated MODS header")
    (
        magic,
        tag,
        size,
        frames,
        width,
        height,
        fps,
        codec,
        channels,
        rate,
        biggest,
        audio,
        keys,
        count,
    ) = struct.unpack_from("<4sHHIIIIHHIIIII", data)
    if (magic, tag, width, height, codec, channels, rate) != (
        b"MODS",
        0x334E,
        256,
        192,
        1,
        2,
        32000,
    ):
        raise ValueError("Unexpected source movie format")
    if not (
        0 < frames <= 10000
        and 14.9 < fps / 2**24 <= 15.1
        and 0 < count < 100
        and keys + count * 8 == len(data)
    ):
        raise ValueError("Unexpected MODS bounds")
    if not (48 <= audio < audio + channels * 0xC34 <= keys):
        raise ValueError("Invalid codebook range")
    keyframes = [struct.unpack_from("<II", data, keys + i * 8) for i in range(count)]
    if keyframes[0][0] != 0 or any(
        f >= frames or not 48 <= offset < audio for f, offset in keyframes
    ):
        raise ValueError("Invalid keyframe index")
    cursor = keyframes[0][1]
    packets = 0
    offsets = {}
    for frame in range(frames):
        offsets[frame] = cursor
        if cursor + 4 > audio:
            raise ValueError("Truncated packet header")
        info = struct.unpack_from("<I", data, cursor)[0]
        length = info >> 14
        packets += info & 0x3FFF
        if not 0 < length <= biggest or cursor + 4 + length > audio:
            raise ValueError("Invalid packet bounds")
        cursor += 4 + length
    if cursor != audio:
        raise ValueError("Video packets do not exactly reach audio codebooks")
    if any(offsets[f] != offset for f, offset in keyframes):
        raise ValueError("Keyframe does not point to a packet")
    return dict(
        frames=frames,
        width=width,
        height=height,
        fps_q24=fps,
        source_audio_packets=packets,
        channels=channels,
        sample_rate=rate,
        source_bytes=len(data),
    )


def decode(selected=None):
    executable, decoder = build_decoder()
    base = ROOT / "build/generated/nds"
    inventory = {r["path"]: r for r in json.loads((base / "filesystem.json").read_text())}
    movies = sorted((base / "nitrofs/movie").glob("*.mods"))
    if len(movies) != 10:
        raise ValueError("Expected ten DS movie sources")
    out = base / "movies-decoded"
    out.mkdir(parents=True, exist_ok=True)
    records = []
    for movie in movies:
        source = inventory["movie/" + movie.name]
        if sha(movie) != source["sha256"]:
            raise ValueError("Movie source identity mismatch")
        h = header(movie)
        if selected and movie.stem not in selected:
            continue
        final = out / movie.stem
        spec = dict(source=source, header=h, decoder=decoder)
        record_path = final / "provenance.json"
        if record_path.exists() and json.loads(record_path.read_text())["spec"] != spec:
            # Preserve the old generated export; never accept a stale decoder
            # or silently overwrite a previously verified cache.
            final.rename(final.with_name(final.name + ".superseded-" + uuid.uuid4().hex))
        if record_path.exists():
            record = json.loads(record_path.read_text())
            if record["spec"] != spec:
                raise ValueError("Decode cache differs; archive the old directory")
            for name, digest in record["outputs"].items():
                if sha(final / name) != digest:
                    raise ValueError("Decode cache identity mismatch: " + name)
        else:
            if final.exists():
                raise ValueError("Incomplete existing decode directory: " + str(final))
            temporary = out / (movie.stem + ".partial-" + uuid.uuid4().hex)
            subprocess.run(
                [*host.csharp_command(executable), str(movie), str(temporary)], check=True
            )
            decoded = json.loads((temporary / "decoded.json").read_text())
            if (
                decoded["frames"] != h["frames"]
                or decoded["fps_q24"] != h["fps_q24"]
                or decoded["audio_packets"] != h["source_audio_packets"] * h["channels"]
            ):
                raise ValueError("Decoded source count mismatch")
            if (temporary / "frames.rgb").stat().st_size != h["frames"] * h["width"] * h[
                "height"
            ] * 3:
                raise ValueError("RGB size mismatch")
            with wave.open(str(temporary / "audio.wav")) as audio:
                if (
                    audio.getnchannels(),
                    audio.getframerate(),
                    audio.getsampwidth(),
                    audio.getnframes(),
                ) != (2, 32000, 2, decoded["samples_per_channel"]):
                    raise ValueError("PCM output format mismatch")
                # The final audio packet is allowed to straddle the last picture.
                if abs(audio.getnframes() / 32000 - h["frames"] / (h["fps_q24"] / 2**24)) > 0.1:
                    raise ValueError("Audio/video duration mismatch")
            record = dict(
                spec=spec,
                decoded=decoded,
                outputs={p.name: sha(p) for p in sorted(temporary.iterdir())},
            )
            (temporary / "provenance.json").write_text(json.dumps(record, indent=2) + "\n")
            temporary.rename(final)
        records.append(dict(name=movie.stem, directory=str(final.relative_to(ROOT)), record=record))
    manifest = dict(
        schema_version=1,
        movies=records,
        limitations=[
            "Offline decoder output is not native GBA movie playback.",
            "RGB export preserves every source frame at source timing and size.",
            "Mobiclip reverse-engineered decoder output has not been compared pixel-for-pixel with DS hardware.",
        ],
    )
    (out / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    return manifest


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--movie", action="append")
    args = parser.parse_args()
    result = decode(args.movie)
    print(
        json.dumps(
            dict(
                movies=len(result["movies"]),
                frames=sum(r["record"]["decoded"]["frames"] for r in result["movies"]),
            )
        )
    )
