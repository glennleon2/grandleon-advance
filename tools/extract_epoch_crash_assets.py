"""Extract Epoch's immutable art once from the original ROM packets.

The backdrop and sprites share the same packed tile array. No recording is an
input to extraction. --verify-source checks the written VRAM regions against
every live original frame; inherited, unwritten palette entries are not assets.
"""

import argparse
import gzip
import hashlib
import json
import struct
from extract_assets import ROOT, c_array, read_rom
from gba_video import pack4
from gfx import decode_tiles
from lz import lz_decompress

ROM_SHA = "06d1c2b06b716052c5596aaa0c2e5632a027fee1a9a28439e509f813c30829a9"


def resources(rom):
    if hashlib.sha256(rom).hexdigest() != ROM_SHA:
        raise ValueError("Epoch extraction requires the verified original USA ROM")
    packets = {}

    def packet(slot, n=None):
        at = 0x3E0000 + slot
        address = (
            0x3E0000 + int.from_bytes(rom[at : at + 2], "little")
            if n
            else int.from_bytes(rom[at : at + 3], "little") & 0x3FFFFF
        )
        data = rom[address : address + n] if n else bytes(lz_decompress(rom, address))
        packets[slot] = dict(
            address=address, bytes=len(data), sha256=hashlib.sha256(data).hexdigest()
        )
        return data

    tiles = packet(0x66)
    original_map = packet(0x69)
    assert len(tiles) == 8192 and len(original_map) == 4096
    assert min(original_map) >= 128
    # The source repeats each 64-byte row and then repeats the 64 rows.
    rows = [original_map[y * 64 : y * 64 + 64] * 2 for y in range(64)]
    mode7_map = bytes(v - 128 for v in original_map)
    palette = packet(0x6C)
    tail = packet(0x6F, 32)
    first = packet(0x72)
    second = packet(0x7B)
    attributes = packet(0x75)
    ship = packet(0x78)
    assert (len(palette), len(first), len(second), len(attributes), len(ship)) == (
        288,
        6144,
        3072,
        224,
        1024,
    )
    planar = first + second
    packed = b"".join(pack4(tile) for tile in decode_tiles(planar, 4))
    backdrop = []
    for row in range(7):
        ids = list(range(0x90 + row * 16, 0xA0 + row * 16))
        for column, tile in enumerate(ids + ids[::-1]):
            backdrop.append(tile | attributes[row * 32 + column] << 8)
    for start, tile in ((0x56, 0xB7), (0x76, 0xC7)):
        for i in range(3):
            backdrop[start + i] = (backdrop[start + i] & 0xFF00) | (tile + i)
    # C3/0307 can read beyond the 1 KiB ship into the preceding packet's
    # retained scratch bytes. Preserve the whole reachable static source.
    high = bytearray(65536)
    for data in (tiles, original_map, first, second, attributes):
        high[0x200 : 0x200 + len(data)] = data
    high[0x200:0xA00] = bytes(0x800)
    high[0xA00:0xE00] = ship
    assets = dict(
        ct_epoch_mode7_tiles=("uint8_t", tiles),
        ct_epoch_mode7_map=("uint8_t", mode7_map),
        ct_epoch_static_tiles=("uint8_t", packed),
        ct_epoch_backdrop_map=("uint16_t", backdrop),
        ct_epoch_palette_packet=("uint8_t", palette),
        ct_epoch_palette_tail=("uint8_t", tail),
        ct_epoch_ship_pixels=("uint8_t", bytes(high[0xA00:0x1A00])),
    )
    proof = dict(
        mode7_tiles=tiles,
        mode7_map=b"".join(rows) * 2,
        planar=planar,
        backdrop=struct.pack("<224H", *backdrop),
        ship=assets["ct_epoch_ship_pixels"][1],
    )
    return assets, packets, proof


def verify(proof):
    source = ROOT / "build/re/native-epoch-source"
    trace = json.loads((source / "trace.json").read_text())
    assert trace["source_rom_sha256"] == ROM_SHA
    vram = gzip.decompress((source / "vram.bin.gz").read_bytes())
    wram = gzip.decompress((source / "wram.bin.gz").read_bytes())
    for frame in range(31, 1744):
        v = memoryview(vram)[frame * 65536 : (frame + 1) * 65536]
        w = memoryview(wram)[frame * 131072 : (frame + 1) * 131072]
        assert v[:0x8000:2] == proof["mode7_map"], ("map", frame)
        assert v[0x4001:0x8000:2] == proof["mode7_tiles"], ("mode7 tiles", frame)
        assert v[0x8800:0xAC00] == proof["planar"], ("shared tiles", frame)
        assert v[0xC000:0xC1C0] == proof["backdrop"], ("backdrop", frame)
        assert w[0x10A00:0x11A00] == proof["ship"], ("ship source", frame)
        assert w[0x101E0:0x10200] == bytes(32), ("scaler guard row", frame)
    return dict(frames=1713, first_frame=31, last_frame=1743)


def extract(out, verify_source=False):
    assets, packets, proof = resources(read_rom())
    out.mkdir(parents=True, exist_ok=True)
    source = [
        '/* Immutable Epoch resources from the local original USA ROM. */\n#include "epoch_crash_assets.h"\n'
    ]
    sizes = {}
    for name, (kind, data) in assets.items():
        source.append(c_array(name, kind, f"[{len(data)}]", data))
        sizes[name] = len(data) * (2 if kind == "uint16_t" else 1)
    path = out / "epoch_crash_assets.c"
    text = "".join(source)
    if not path.exists() or path.read_text() != text:
        path.write_text(text)
    manifest = dict(
        source_rom_sha256=ROM_SHA,
        packets={f"{k:02X}": v for k, v in packets.items()},
        asset_bytes=sizes,
        total_bytes=sum(sizes.values()),
        output_sha256=hashlib.sha256(path.read_bytes()).hexdigest(),
        source_verification=verify(proof) if verify_source else None,
        linked_to_playable_build=True,
    )
    (out / "epoch-crash-assets-manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    print(
        "Epoch immutable asset bytes:",
        manifest["total_bytes"],
        "source verification:",
        manifest["source_verification"],
        flush=True,
    )
    return manifest


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--verify-source", action="store_true")
    parser.add_argument("--out", type=lambda s: ROOT / s, default=ROOT / "build/generated")
    args = parser.parse_args()
    extract(args.out, args.verify_source)
