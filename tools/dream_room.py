"""Convert the DS Eclipse room's original graphics to native GBA BG data.

Graphics layout getter0213EDB4 uses scene-header byte1 (eight bank IDs).
Loader020358A4 loads banks0..5 at1000-byte intervals and bank7 at6000.
Palette is scene-header byte5. Neither byte5 nor byte6 names a tile bank.
"""

import json
import struct
from PIL import Image
from extract_nds_assets import ROOT, sha256, write_json
from nds_runtime_assets import unpack_lz10
from nds_scenes import decode_map, room_palette
from gba_video import TileBank
from dream_content import ARM9_SHA

FIELD_SHA = "017e0056c8c3165b21283f0d262526d6fe9b9297b696822473d20be7da6e5304"


def extract():
    root = ROOT / "build/generated/nds"
    inv = {r["path"]: r for r in json.loads((root / "filesystem.json").read_text())}
    used = []

    def source(path):
        data = (root / "nitrofs" / path).read_bytes()
        if sha256(data) != inv[path]["sha256"]:
            raise ValueError("Changed room asset: " + path)
        used.append(inv[path])
        return data

    arm9 = (ROOT / "build/re/nds/arm9-decoded.bin").read_bytes()
    field = (ROOT / "build/re/nds/overlay_04-decoded.bin").read_bytes()
    if sha256(arm9) != ARM9_SHA or sha256(field) != FIELD_SHA:
        raise ValueError("Changed DS field program")
    header = arm9[0x59E04 + 592 * 20 : 0x59E04 + 593 * 20]
    layout_at = struct.unpack_from("<I", field, 0x213EDC0 - 0x21216E0)[0] - 0x21216E0
    layout = field[layout_at + header[1] * 8 : layout_at + (header[1] + 1) * 8]
    vram = bytearray(0x7000)
    for bank, slot in [(i, i) for i in range(6)] + [(7, 6)]:
        if layout[bank] == 255:
            continue
        data = unpack_lz10(source(f"Map/Bg/Bg_{layout[bank]:04d}_ncg.bin"))
        if (
            data[:4] != b"NCG\0"
            or struct.unpack_from("<H", data, 6)[0] != 0
            or len(data) != 8 + int.from_bytes(data[4:6], "little") * 32
        ):
            raise ValueError("Unsupported source BG encoding")
        if len(data) > 4104:
            raise ValueError("Source BG exceeds bank")
        vram[slot * 4096 : slot * 4096 + len(data) - 8] = data[8:]
    palette = source(f"Map/Bg/BgPlt_{header[5]:04d}_ncl.bin")
    colors = room_palette(palette)
    chips = source("PS_BIN/ChipTable/ChipTable_0592.dat")
    m = decode_map(source("PS_BIN/MapTable/MapTable_0592.dat"))
    if len(chips) != 6144 or any(chips[2::3]) or any(bytes.fromhex(m["layers"][2]["tiles_hex"])):
        raise ValueError("Eclipse room requires a new priority/BG3 path")
    bank = TileBank()
    maps = []
    layers = []
    for li in range(2):
        ids = bytes.fromhex(m["layers"][li]["tiles_hex"])
        props = bytes.fromhex(m["property_planes"]["raw_plane_hex"][0])
        screen = []
        pixels = []
        for y in range(32):
            for x in range(32):
                at_map = y // 2 * 16 + x // 2
                chip = ids[at_map] + (256 if props[at_map] & (1 << li) else 0)
                at = chip * 12 + (y % 2 * 2 + x % 2) * 3
                word = int.from_bytes(chips[at : at + 2], "little")
                tile = vram[(word & 1023) * 32 : (word & 1023) * 32 + 32]
                unpacked = [
                    tile[py * 4 + px // 2] >> ((px & 1) * 4) & 15
                    for py in range(8)
                    for px in range(8)
                ]
                # DS/GBA screen-entry flips and palette fields coincide.
                screen.append(bank.add(unpacked) ^ (word & 0xFC00))
        maps.append(screen)
        for y in range(256):
            for x in range(256):
                at_map = y // 16 * 16 + x // 16
                chip = ids[at_map] + (256 if props[at_map] & (1 << li) else 0)
                at = chip * 12 + ((y // 8) % 2 * 2 + (x // 8) % 2) * 3
                w = int.from_bytes(chips[at : at + 2], "little")
                px = 7 - x % 8 if w & 1024 else x % 8
                py = 7 - y % 8 if w & 2048 else y % 8
                ink = vram[(w & 1023) * 32 + py * 4 + px // 2] >> ((px & 1) * 4) & 15
                pixels.append(colors[(w >> 12) * 16 + ink] if ink else None)
        layers.append(pixels)
    rgb = Image.new("RGB", (256, 256))
    native = []
    for i in range(65536):
        color = next((layers[li][i] for li in [0, 1] if layers[li][i] is not None), colors[0])
        native.append(color)
        rgb.putpixel(
            (i % 256, i // 256),
            (
                (color & 31) * 255 // 31,
                ((color >> 5) & 31) * 255 // 31,
                ((color >> 10) & 31) * 255 // 31,
            ),
        )
    previews = ROOT / "build/previews"
    previews.mkdir(parents=True, exist_ok=True)
    rgb.save(previews / "dream-devourer-source-room-full.png")
    lines = [
        "/* Original DS room592, losslessly converted to GBA4bpp. */",
        '#include "dream_room.h"',
    ]

    def array(name, ctype, data):
        lines.append(
            "static const " + ctype + " " + name + "[]={" + ",".join(map(str, data)) + "};"
        )

    array(
        "tiles", "uint32_t", struct.unpack("<" + "I" * (len(bank.tiles) * 8), b"".join(bank.tiles))
    )
    array("palette", "uint16_t", list(colors) + [0] * (256 - len(colors)))
    for i, screen in enumerate(maps):
        array("map" + str(i), "uint16_t", screen)
    lines.append(
        f"const CtDreamRoomGraphics ct_dream_room_graphics={{tiles,palette,{{map0,map1}},{len(bank.tiles)},32,32}};"
    )
    (ROOT / "build/generated/dream_room_assets.c").write_text("\n".join(lines) + "\n")
    info = dict(
        scene=592,
        layout=list(layout),
        palette_id=header[5],
        tile_count=len(bank.tiles),
        scene_header_hex=header.hex(),
        sources=used,
        composition_order_back_to_front=[1, 0],
        limitations=[
            "Static room graphics only; actors, source scroll/animation and encounter staging are separate."
        ],
    )
    write_json(root / "dream-room.json", info)
    return dict(info=info, pixels=native, maps=maps, tiles=bank.tiles, colors=list(colors))


if __name__ == "__main__":
    print(json.dumps(extract()["info"]))
