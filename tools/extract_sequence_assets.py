"""Extract native race/entry7 graphics and original C3 sequence data.

Static road/maps, sprites and palettes come from the original FE packet table.
The race's immutable mirrored bike sheets are constructed by the original
setup's forward copies, not captured video. Native code receives read-only
graphics and original tables; no SNES CPU/PPU implementation is emitted.
"""

from __future__ import annotations
import argparse
import ctypes as C
import hashlib
import json
from pathlib import Path

from extract_assets import ROOT, ROM_SHA256, c_array, read_rom
from gfx import decode_tiles
from gba_video import TileBank, pack4, screen_entry
from lz import lz_decompress
from snes_oracle import SnesOracle
from snes_state import SnesState
from roms import snes_rom

TABLE = 0x3E0000
# The 4 KiB ROM pages the race and FF07 hosts read, measured over complete runs:
# C0:F000 (sine, RNG), D2:0000 (race HUD digits), FE:0000 (packet table). A read
# outside them faults; the whole image stays available to the bounded test ROMs.
ROM_PAGES = (0x00F, 0x120, 0x3E0)
COMPRESSED = (
    0x06,
    0x09,
    0x0C,
    0x0F,
    0x12,
    0x15,
    0x18,
    0x1B,
    0x1E,
    0x21,
    0x24,
    0x27,
    0x2A,
    0x33,
    0x54,
    0x57,
    0x5A,
    0x5D,
    0x60,
    0x63,
    0x7E,
    0x81,
    0x84,
    0x87,
    0x8A,
    0x8D,
    0xAE,
    0xB1,
    0xB4,
    0xB7,
    0xBA,
    0xBD,
    0xC0,
    0xC6,
    0xC9,
    0xCC,
    0xCF,
    0xD2,
    0xD8,
)
# Entry 7's setup copies these two into the source arena. The cartridge carries no
# other packet: the displays above hold the race's and entry 7's pictures.
RUNTIME_PACKETS = (0x57, 0x5A)
RAW = {0x39: 32, 0x90: 64, 0x93: 96, 0x96: 256, 0x99: 256, 0x9C: 256, 0x9F: 256, 0xA5: 32}


def packets(rom):
    result = {}
    for selector in sorted(set(COMPRESSED) | set(RAW)):
        at = TABLE + selector
        if selector in RAW:
            source = TABLE + int.from_bytes(rom[at : at + 2], "little")
            data = rom[source : source + RAW[selector]]
        else:
            source = int.from_bytes(rom[at : at + 3], "little") & 0x3FFFFF
            data = lz_decompress(rom, source)
        if not data:
            raise ValueError("Empty sequence packet " + hex(selector))
        result[selector] = dict(
            data=data,
            selector=selector,
            compressed=selector not in RAW,
            table_file_offset=at,
            source_file_offset=source,
            decoded_bytes=len(data),
            sha256=hashlib.sha256(data).hexdigest(),
        )
    return result


def words(data):
    return [int.from_bytes(data[i : i + 2], "little") for i in range(0, len(data), 2)]


def words32(data):
    return [int.from_bytes(data[i : i + 4], "little") for i in range(0, len(data), 4)]


def race_data(all_packets):
    def get(selector):
        return all_packets[selector]["data"]

    vram = bytearray(65536)
    bank = bytearray(65536)
    palette = words(get(0x0F))
    if len(palette) != 256 or len(get(0x15)) != 8192:
        raise ValueError("Race palette/road tile bounds changed")
    vram[1:0x4000:2] = get(0x15)
    for half, selector in enumerate((0x18, 0x1B)):
        packet = get(selector)
        if len(packet) != 4096:
            raise ValueError("Race road map is not64x64")
        for row in range(64):
            line = packet[row * 64 : row * 64 + 64] * 2
            for x, value in enumerate(line):
                vram[(half * 8192 + row * 128 + x) * 2] = value
    for selector, dest in ((0x27, 0xE000), (0x2A, 0xE200), (0x12, 0xA000)):
        data = get(selector)
        vram[dest : dest + len(data)] = data
        bank[0x200 : 0x200 + len(data)] = data
    bank[0x300:0xA00] = bytes(0x700)
    for selector, dest in ((0x1E, 0xC000), (0x24, 0xD000), (0x21, 0xC800)):
        data = get(selector)
        bank[0x200 : 0x200 + len(data)] = data
        vram[dest : dest + 2048] = bank[0x200:0xA00]
    # $3B60..3C08: initialize every byte the live scaler can sample.
    bank[0xA00:0x3800] = get(0x06)
    bank[0x8A00:0x8B00] = get(0x09)
    for i in range(0x2E00):
        bank[0x3800 + i] = bank[0xA00 + i]

    def rows(source, dest):
        for _ in range(8):
            for i in range(8):
                bank[dest + i] = bank[source + i]
            source += 8
            dest += 64
        return source

    x = 0x8A00
    x = rows(x, 0x3808)
    keep = x
    x = rows(x, 0x3E08)
    x = keep
    x = rows(x, 0x4408)
    x = rows(x, 0x4C0C)
    rows(x, 0x520C)

    def stream(source, dest, blocks, mirror_offset=0x20):
        for _ in range(blocks * 8):
            x = source + mirror_offset
            for i in range(32):
                bank[dest + i] = bank[x - i]
            bank[dest + 32 : dest + 64] = bytes(32)
            source += 64
            dest += 64
        return source, dest

    _, dest = stream(0x0A00, 0x5A00, 9)
    _, dest = stream(0x2C00, dest, 6)
    if dest != 0x7800:
        raise ValueError("Original bike mirror bank did not tile")
    _, dest = stream(0x3800, 0x7800, 9)
    if dest != 0x8A00:
        raise ValueError("Original bike alternate bank did not tile")
    bank[0x8A00:0xAE00] = get(0x0C)
    _, dest = stream(0x8A00, 0xAE00, 12, 0x18)
    if dest != 0xC600:
        raise ValueError("Original Johnny mirror bank did not tile")
    if max(bank[0xA00:0xC600]) > 15:
        raise ValueError("The native bike scaler requires 4-bit source pixels")
    # The horizon is Mode1: BG1/BG2 use4bpp; BG3 uses2bpp. The road's
    # separate Mode7 band shares that same256-color background palette.
    chars4 = list(decode_tiles(vram[0xE000:0xF200], 4))
    chars2 = list(decode_tiles(vram[0xE000:0xF200], 2))
    tiles = TileBank()
    native_maps = []
    priority_cells = []
    for bg, base in enumerate((0xC000, 0xC800, 0xD000)):
        entries = []
        high = 0
        for cell, entry in enumerate(words(vram[base : base + 2048])):
            tile = entry & 1023
            pal = entry >> 10 & 7
            # BG1's row3 is a filler beneath the horizon. Its tile A0 reads
            # stale VRAM, but $141E=23-reg6 and the Mode7 switch at reg6
            # guarantee that the visible sky never reaches source row24.
            if bg == 0 and tile == 0xA0 and cell // 32 == 3:
                entries.append(0)
                continue
            chars = chars2 if bg == 2 else chars4
            if tile >= len(chars):
                raise ValueError("Race sky map references absent source tile")
            if (bg < 2 and 9 <= tile < 16) or (bg == 2 and 17 <= tile < 32):
                raise ValueError(
                    "Race sky reads an unspecified gap between source character packets"
                )
            pixels = (
                [v + (pal & 3) * 4 if v else 0 for v in chars[tile]] if bg == 2 else chars[tile]
            )
            entries.append(
                screen_entry(
                    tiles,
                    pixels,
                    bool(entry & 0x4000),
                    bool(entry & 0x8000),
                    pal >> 2 if bg == 2 else pal,
                )
            )
            high += bool(entry & 0x2000 and any(pixels))
        native_maps.append(entries)
        priority_cells.append(high)
    if len(tiles.tiles) > 1024:
        raise ValueError("Native race sky exceeds one32KiB char block")
    hud = b"".join(pack4(tile) for tile in decode_tiles(get(0x12), 4))
    return dict(
        road_tiles=get(0x15),
        road_map=bytes(vram[:0x8000:2]),
        sky_tiles=b"".join(tiles.tiles),
        sky_maps=native_maps,
        sky_tile_count=len(tiles.tiles),
        palette=[v & 32767 for v in palette],
        hud_obj_tiles=hud,
        bike_pixels=bytes(bank[0xA00:0xC600]),
        vram=bytes(vram),
        sky_priority_cells=priority_cells,
    )


def entry7_data(all_packets):
    def get(selector):
        return all_packets[selector]["data"]

    planet = b"".join(bytes(tile) for tile in decode_tiles(get(0xCF), 8))
    tmap = []
    for entry in words(get(0xB1)):
        tile = entry & 1023
        if tile >= len(planet) // 64:
            raise ValueError("Entry7 planet map references absent tile")
        tmap.append(tile | ((entry & 0xC000) >> 4))
    if len(tmap) != 1024:
        raise ValueError("Entry7 map is not32x32")
    font = b"".join(pack4(tile) for tile in decode_tiles(get(0x63), 2))
    sparkle = b"".join(pack4(tile) for tile in decode_tiles(get(0x5D), 4))
    palette = bytearray(512)
    palette[0x20 : 0x20 + len(get(0x54))] = get(0x54)
    palette[0x1C0:0x1E0] = get(0x60)
    palette[0x1E2:0x1E8] = bytes.fromhex("bd 77 31 46 e7 1c")
    if any(0 < value < 16 for value in planet):
        raise ValueError("Entry7 reads unspecified initial palette slots")
    return dict(
        planet_tiles=planet,
        planet_map=tmap,
        obj_tiles=font + sparkle,
        palette=[v & 32767 for v in words(palette)],
    )


def original_race_capture(path, race):
    oracle = SnesOracle(path)
    try:
        oracle.run(8200)
        for _ in range(500):
            oracle.run(1)
            w = oracle.wram()
            if w[0x384] == 0x60 and int.from_bytes(w[8:10], "little") == 1:
                break
        else:
            raise ValueError("Ordinary original attract did not reach race setup")
        snapshot = C.create_string_buffer(oracle.lib.retro_serialize_size())
        if not oracle.lib.retro_serialize(snapshot, len(snapshot)):
            raise ValueError("Race source snapshot failed")
        state = SnesState(snapshot.raw)
        expected = race["vram"]
        if state.vram[1:0x4000:2] != race["road_tiles"]:
            raise ValueError("Race road tiles differ from source VRAM")
        if state.vram[:0x8000:2] != race["road_map"]:
            raise ValueError("Race road map differs from source VRAM")
        # Hook44FE replaces the two live HUD character tiles at word5180
        # from low WRAM E100..E13F before the first visible page.
        if state.vram[0xA300:0xA340] != state.wram[0xE100:0xE140]:
            raise ValueError("Race live HUD upload differs from original source buffer")
        for begin, end in (
            (0xA000, 0xA300),
            (0xA340, 0xA540),
            (0xC000, 0xD800),
            (0xE000, 0xE110),
            (0xE200, 0xF200),
        ):
            if state.vram[begin:end] != expected[begin:end]:
                differences = [i for i in range(begin, end) if state.vram[i] != expected[i]]
                raise ValueError(f"Race static VRAM differs at {differences[:16]}")
        if state.wram[0x10A00:0x1C600] != race["bike_pixels"]:
            differences = [
                i for i in range(0xBC00) if state.wram[0x10A00 + i] != race["bike_pixels"][i]
            ]
            raise ValueError(f"Race immutable source sheets differ at {differences[:16]}")
        if state.cgram != race["palette"]:
            raise ValueError("Race palette differs from original CGRAM")
        first_frame = oracle.frame
        static_result = dict(
            frame=first_frame,
            counter=1,
            selector=0x60,
            core_sha256=oracle.system["core_sha256"],
            road_tiles_sha256=hashlib.sha256(state.vram[1:0x4000:2]).hexdigest(),
            road_map_sha256=hashlib.sha256(state.vram[:0x8000:2]).hexdigest(),
            bike_pixels_sha256=hashlib.sha256(state.wram[0x10A00:0x1C600]).hexdigest(),
            live_hud_upload=dict(
                source_wram=0xE100,
                vram_byte=0xA300,
                bytes=64,
                sha256=hashlib.sha256(state.vram[0xA300:0xA340]).hexdigest(),
            ),
            scope="Static source PPU assets and immutable initialized sheets; not race gameplay",
        )
        # Capture the ordinary attract's live race display for the native
        # hardware host, including the exact horizon/window/HDMA boundaries.
        oracle.run(58)
        previous = C.create_string_buffer(oracle.lib.retro_serialize_size())
        if not oracle.lib.retro_serialize(previous, len(previous)):
            raise ValueError("Race previous-frame capture failed")
        oracle.run(1)
        current = C.create_string_buffer(oracle.lib.retro_serialize_size())
        if not oracle.lib.retro_serialize(current, len(current)):
            raise ValueError("Race display capture failed")
        live = SnesState(current.raw)
        from snes_ppu import Frame

        display = Frame(live, read_rom(path), SnesState(previous.raw))
        directory = ROOT / "build/re/sequence"
        directory.mkdir(parents=True, exist_ok=True)
        prefix = directory / "race-attract-counter60"
        oracle.save(prefix)
        line_rows = []
        bands = []
        for y, line in enumerate(display.lines):
            regs = line["regs"]
            row = dict(
                y=y,
                mode=regs[5] & 7,
                bg12nba=regs[0xB],
                bg34nba=regs[0xC],
                main=regs[0x2C],
                sub=regs[0x2D],
                windows=list(regs[0x23:0x30]),
                scroll=line["scroll"],
                m7=line["m7"],
                fixed=line["fixed"],
            )
            line_rows.append(row)
            key = (
                row["mode"],
                row["main"],
                row["sub"],
                row["bg12nba"],
                row["bg34nba"],
                tuple(row["windows"]),
            )
            if bands and bands[-1]["key"] == key:
                bands[-1]["end"] = y + 1
            else:
                bands.append(dict(key=key, begin=y, end=y + 1))
        records = []
        for channel in range(8):
            at = 0x3D45 + channel * 5
            if live.wram[at] == 255:
                break
            records.append(
                dict(
                    channel=channel,
                    dmap=live.wram[at],
                    b_address=live.wram[at + 1],
                    a_address=int.from_bytes(live.wram[at + 2 : at + 4], "little"),
                    bank=live.wram[at + 4],
                )
            )
        proof = dict(
            frame=oracle.frame,
            counter=int.from_bytes(live.wram[8:10], "little"),
            selector=live.wram[0x384],
            scope="Untouched original idle attract race; prepared story FF00/09 may use different HUD/camera scripts",
            obsel=display.lines[0]["regs"][1],
            source_obj_base=live.ppu["OBJNameBase"],
            source_obj_name_select=live.ppu["OBJNameSelect"],
            source_obj_size_select=live.ppu["OBJSizeSelect"],
            hdma_enable=live.wram[0x38C],
            setup_hdma_records=records,
            dma=live.dma,
            bands=[
                {k: v for k, v in band.items() if k != "key"}
                | dict(mode=band["key"][0], main=band["key"][1], sub=band["key"][2])
                for band in bands
            ],
            lines=line_rows,
            low_state_hex={
                f"{begin:04X}": live.wram[begin:end].hex()
                for begin, end in (
                    (0x380, 0x3A0),
                    (0xA00, 0xB40),
                    (0x1400, 0x1546),
                    (0x3D45, 0x3D72),
                )
            },
            png=str(prefix.with_suffix(".png")),
            state=str(prefix.with_suffix(".state")),
            wram=str(prefix.with_suffix(".wram")),
        )
        proof_path = directory / "race-source-display.json"
        proof_path.write_text(json.dumps(proof, indent=2) + "\n")
        static_result["display_proof"] = str(proof_path)
        return static_result
    finally:
        oracle.lib.retro_unload_game()
        oracle.lib.retro_deinit()


def extract(path, out, verify=True):
    rom = read_rom(path)
    all_packets = packets(rom)
    overlay = lz_decompress(rom, 0x31313)
    if len(overlay) != 34175:
        raise ValueError("C3 overlay bounds changed")
    race = race_data(all_packets)
    entry7 = entry7_data(all_packets)
    capture = original_race_capture(path, race) if verify else None
    out.mkdir(parents=True, exist_ok=True)
    (out / "sequence_rom.bin").write_bytes(rom)
    (out / "sequence_overlay.bin").write_bytes(overlay)
    assembly = [
        '/* Source-bound original tables for native sequence logic. */\n.section .rodata.ct_sequence_rom,"a",%progbits\n.balign 4\n'
    ]
    for name, filename, size in (
        ("ct_sequence_rom", "sequence_rom.bin", len(rom)),
        ("ct_sequence_overlay", "sequence_overlay.bin", len(overlay)),
    ):
        asset = (out / filename).resolve().as_posix()
        assembly.append(
            f'.section .rodata.{name},"a",%progbits\n.balign 4\n.global {name}\n.type {name}, %object\n{name}:\n.incbin "{asset}"\n.size {name}, {size}\n'
        )
    (out / "sequence_assets.s").write_text("".join(assembly), encoding="ascii")
    source = [
        '/* Generated from verified local USA ROM; local use only. */\n#include "sequence_assets.h"\n'
    ]
    payload = 0
    arrays = {}

    def add(name, kind, data):
        nonlocal payload
        values = data if kind != "uint32_t" else words32(data)
        source.append(c_array(name, kind, f"[{len(values)}]", values))
        payload += len(values) * {"uint8_t": 1, "uint16_t": 2, "uint32_t": 4}[kind]
        encoded = bytes(
            v
            for value in values
            for v in value.to_bytes({"uint8_t": 1, "uint16_t": 2, "uint32_t": 4}[kind], "little")
        )
        arrays[name] = dict(
            type=kind, count=len(values), sha256=hashlib.sha256(encoded).hexdigest()
        )

    add(
        "ct_sequence_rom_pages",
        "uint8_t",
        b"".join(rom[page << 12 : (page + 1) << 12] for page in ROM_PAGES),
    )
    add("ct_sequence_rom_page_ids", "uint16_t", list(ROM_PAGES))
    add("ct_race_road_tiles", "uint8_t", race["road_tiles"])
    add("ct_race_road_map", "uint8_t", race["road_map"])
    add("ct_race_sky_tiles", "uint32_t", race["sky_tiles"])
    for bg, tmap in enumerate(race["sky_maps"]):
        add(f"ct_race_sky_map{bg}", "uint16_t", tmap)
    add("ct_race_bg_palette", "uint16_t", race["palette"])
    add("ct_race_hud_obj_tiles", "uint32_t", race["hud_obj_tiles"])
    add("ct_race_bike_pixels", "uint8_t", race["bike_pixels"])
    source.append(
        "const CtRaceDisplayAssets ct_race_display={ct_race_road_tiles,ct_race_road_map,ct_race_sky_tiles,\n"
        "{ct_race_sky_map0,ct_race_sky_map1,ct_race_sky_map2},ct_race_bg_palette,\n"
        f"ct_race_hud_obj_tiles,ct_race_bike_pixels,{race['sky_tile_count']},{len(race['hud_obj_tiles']) // 32}"
        + "};\n"
    )
    add("ct_entry7_planet_tiles", "uint8_t", entry7["planet_tiles"])
    add("ct_entry7_planet_map", "uint16_t", entry7["planet_map"])
    add("ct_entry7_obj_tiles", "uint32_t", entry7["obj_tiles"])
    add("ct_entry7_palette", "uint16_t", entry7["palette"])
    source.append(
        "const CtEntry7DisplayAssets ct_entry7_display={ct_entry7_planet_tiles,ct_entry7_planet_map,\n"
        f"ct_entry7_obj_tiles,ct_entry7_palette,{len(entry7['planet_tiles']) // 64},{len(entry7['obj_tiles']) // 32}"
        + "};\n"
    )
    packet_rows = []
    for selector in RUNTIME_PACKETS:
        record = all_packets[selector]
        key = record["data"]
        name = f"ct_sequence_packet_{selector:02x}"
        add(name, "uint8_t", key)
        packet_rows.append(
            "{" + f"{name},{len(key)},{selector},{int(record['compressed'])},0" + "}"
        )
    source.append(
        "const CtSequencePacket ct_sequence_packets[]={\n" + ",\n".join(packet_rows) + "\n};\n"
    )
    source.append(f"const uint16_t ct_sequence_packet_count={len(packet_rows)};\n")
    source.append(
        "const CtSequencePacket *ct_sequence_packet(unsigned selector) {\n"
        "    unsigned i;for(i=0;i<ct_sequence_packet_count;i++)if(ct_sequence_packets[i].selector==selector)return ct_sequence_packets+i;\n"
        "    return 0;\n}\n"
    )
    (out / "sequence_assets.c").write_text("".join(source), encoding="ascii")
    manifests = {}
    for selector, record in all_packets.items():
        manifests[f"{selector:02X}"] = {k: v for k, v in record.items() if k != "data"}
    files = {
        name: hashlib.sha256((out / name).read_bytes()).hexdigest()
        for name in (
            "sequence_assets.s",
            "sequence_assets.c",
            "sequence_rom.bin",
            "sequence_overlay.bin",
        )
    }
    manifest = dict(
        rom_sha256=ROM_SHA256,
        reference_commit="9dcdf6261fa1b85ad282bfa82222350008633032",
        overlay=dict(
            source_file_offset=0x31313,
            decoded_bytes=len(overlay),
            sha256=hashlib.sha256(overlay).hexdigest(),
        ),
        generated_payload_bytes=len(rom) + len(overlay) + payload,
        race=dict(
            road_tiles=128,
            road_map_size=[128, 128],
            sky_tiles=race["sky_tile_count"],
            sky_priority_cells=race["sky_priority_cells"],
            hud_obj_tiles=len(race["hud_obj_tiles"]) // 32,
            bike_source_base=0xA00,
            bike_source_bytes=len(race["bike_pixels"]),
        ),
        entry7=dict(
            planet_tiles=len(entry7["planet_tiles"]) // 64,
            obj_tiles=len(entry7["obj_tiles"]) // 32,
            source_scroll=[-72, -52],
            crop=[8, 32, 240, 160],
        ),
        packets=manifests,
        arrays=arrays,
        source_capture=capture,
        files=files,
        limitations=[
            "Static data extraction and source PPU comparisons do not establish native gameplay",
            "Native dynamic road perspective,bike scaling,HUD and sequence hosts are separate work",
        ],
    )
    (out / "sequence-assets-manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    return manifest


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, default=snes_rom())
    parser.add_argument("--out", type=Path, default=ROOT / "build/generated")
    parser.add_argument("--skip-oracle", action="store_true")
    args = parser.parse_args()
    result = extract(args.rom, args.out, not args.skip_oracle)
    print(
        json.dumps(
            dict(
                passed=True,
                bytes=result["generated_payload_bytes"],
                race=result["race"],
                entry7=result["entry7"],
            )
        )
    )
