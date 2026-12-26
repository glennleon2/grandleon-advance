"""Convert source DS cell banks to native GBA OBJ data without invented poses.

Dummy NANR banks remain without animation timing. Sequence indices below are
literal NANR indices, not inferred mappings from field AA/AB action numbers.
"""

import json
import re
import struct
from pathlib import Path
from extract_nds_assets import ROOT, sha256, write_json
from nds_runtime_assets import unpack_lz10, nitro_block
from gba_video import build_sprite
from dream_content import ARM9_SHA
from dream_enemies import ORIGINAL_ENEMIES
from nds_scenes import FIELD_SHA256

SHAPES = (
    ((8, 8), (16, 16), (32, 32), (64, 64)),
    ((16, 8), (32, 8), (32, 16), (64, 32)),
    ((8, 16), (8, 32), (16, 32), (32, 64)),
)

# Actions the field scripts play past the end of their sprite's own bank. The
# DS has no bound there: 0213E5B8 and 0213E2A0 index on into the rows behind.
RUN_ON_ACTIONS = {
    261: (12, 16, 17),
    265: (19,),
    267: (19,),
    268: (18, 19, 30),
    287: (19,),
    330: (1,),
}


def decode_cells(ncgr, ncer, transfers=False):
    g = nitro_block(ncgr, b"RGCN", b"RAHC")
    c = nitro_block(ncer, b"RECN", b"KBEC")
    if struct.unpack_from("<I", g, 12)[0] != 3:
        raise ValueError("Non4bpp NCGR")
    size, offset = struct.unpack_from("<II", g, 24)
    tiles = g[8 + offset : 8 + offset + size]
    if len(tiles) != size:
        raise ValueError("Truncated NCGR")
    count, typ, table, mapping, transfer = struct.unpack_from("<HHIII", c, 8)
    stride = 16 if typ & 1 else 8
    if mapping > 3:
        raise ValueError("Unsupported OBJ mapping")
    start = 8 + table
    cells = []
    all_oams = []
    if transfers:
        if not transfer:
            raise ValueError("Missing source cell transfer table")
        transfer_at = 8 + transfer
        max_transfer, rows = struct.unpack_from("<II", c, transfer_at)
    for i in range(count):
        at = start + i * stride
        n = struct.unpack_from("<H", c, at)[0]
        oam_at = start + stride * count + struct.unpack_from("<I", c, at + 4)[0]
        objects = []
        cell_at, cell_size = (0, len(tiles))
        if transfers:
            cell_at, cell_size = struct.unpack_from("<II", c, transfer_at + rows + i * 8)
            if cell_size > max_transfer or cell_at + cell_size > len(tiles):
                raise ValueError("Invalid NCER cell transfer range")
        for k in range(n):
            a, b, d = struct.unpack_from("<HHH", c, oam_at + k * 6)
            if a & 0x100:
                raise ValueError("Affine cell needs source matrix")
            if a & 0x200:
                continue
            if a & 0x2000 or d >> 12:
                raise ValueError("Non-native color/palette bank")
            if a >> 14 >= 3:
                raise ValueError("Reserved OAM shape")
            w, h = SHAPES[a >> 14][b >> 14]
            x = b & 511
            y = a & 255
            x = x - 512 if x >= 256 else x
            y = y - 256 if y >= 128 else y
            tile = (d & 1023) * (32 << mapping)
            if tile + w * h // 2 > cell_size:
                raise ValueError("OBJ tiles exceed the cell transfer range")
            objects.append((x, y, w, h, bool(b & 0x1000), bool(b & 0x2000), cell_at + tile))
        cells.append(objects)
        all_oams += objects
    left = min([0] + [o[0] for o in all_oams])
    top = min([0] + [o[1] for o in all_oams])
    width = max([8] + [o[0] + o[2] for o in all_oams]) - left
    height = max([8] + [o[1] + o[3] for o in all_oams]) - top
    if width > 255 or height > 255:
        raise ValueError("Source cells exceed native bounds encoding")
    frames = []
    bounds = []
    for objects in cells:
        pixels = bytearray(width * height)
        for x, y, w, h, fx, fy, tile in reversed(objects):
            for py in range(h):
                for px in range(w):
                    sx = w - 1 - px if fx else px
                    sy = h - 1 - py if fy else py
                    at = tile + ((sy // 8) * (w // 8) + sx // 8) * 32 + (sy % 8) * 4 + (sx % 8) // 2
                    if at >= len(tiles):
                        raise ValueError("Cell points outside NCGR")
                    ink = tiles[at] >> ((sx & 1) * 4) & 15
                    if ink:
                        pixels[(y - top + py) * width + x - left + px] = ink
        opaque = [i for i, v in enumerate(pixels) if v]
        bounds.extend(
            (
                min(i % width for i in opaque),
                min(i // width for i in opaque),
                max(i % width for i in opaque) + 1,
                max(i // width for i in opaque) + 1,
            )
            if opaque
            else (0, 0, 0, 0)
        )
        frames.append(bytes(pixels))
    return dict(
        width=width,
        height=height,
        anchor_x=-left,
        anchor_y=-top,
        frames=frames,
        bounds=bounds,
        objects=cells,
        tiles=tiles,
    )


def decode_sequences(nanr, cell_count, translations=False):
    b = nitro_block(nanr, b"RNAN", b"KNBA")
    count, total, seq_at, frame_at, content_at = struct.unpack_from("<HHIII", b, 8)
    result = []
    for i in range(count):
        n, start, typ, mode, off = struct.unpack_from("<HHIII", b, 8 + seq_at + i * 16)
        if typ != 0x10000 and not (translations and typ == 0x10002):
            raise ValueError("NANR transform elements require native SRT")
        frames = []
        durations = []
        offsets = []
        for k in range(n):
            data, ticks, _ = struct.unpack_from("<IHH", b, 8 + frame_at + off + k * 8)
            cell = struct.unpack_from("<H", b, 8 + content_at + data)[0]
            if cell >= cell_count:
                raise ValueError("NANR references absent cell")
            if not ticks:
                raise ValueError("Zero-duration NANR requires native stepping semantics")
            frames.append(cell)
            durations.append(ticks)
            if translations:
                offsets.append(
                    struct.unpack_from("<hh", b, 12 + content_at + data)
                    if typ == 0x10002
                    else (0, 0)
                )
        if start >= n and n:
            raise ValueError("NANR starting frame outside sequence")
        result.append(
            dict(
                cells=frames,
                durations=durations,
                start_frame=start,
                animation_type=typ,
                play_mode=mode,
            )
        )
        if translations:
            result[-1]["offsets"] = offsets
    return result


def palette_colors(nclr):
    b = nitro_block(nclr, b"RLCN", b"TTLP")
    n, at = struct.unpack_from("<II", b, 16)
    data = b[8 + at : 8 + at + n]
    if len(data) < 32:
        raise ValueError("Missing source palette")
    return struct.unpack_from("<16H", data)


def field_animation(arm9, enemy, slots, intervals):
    """Read the legacy field action bank independently of Nitro NANR."""
    # Enemy83 at 02128588 selects the bank from the enemy record.
    # ARM9 getters 02044DE0/02044DF0 return halfword table entries.
    row = 0x58D48 + enemy * 12
    (bank,) = struct.unpack_from("<H", arm9, row + 4)
    start, end = struct.unpack_from("<HH", arm9, 0x58470 + bank * 2)
    (interval_start,) = struct.unpack_from("<H", arm9, 0x582DC + bank * 2)
    stride, remainder = divmod(end - start, 4)
    if remainder or stride <= 0 or end > len(slots) or interval_start + stride > len(intervals):
        raise ValueError(f"Invalid field action bank {bank} for enemy {enemy}")
    # 0213E5B8 selects the facing row and stops on FF. 0213E2A0
    # indexes an independent shared interval row and stops on zero.
    actions = []
    run_on = [action * 4 for action in RUN_ON_ACTIONS.get(enemy, ())]
    for offset in [*range(0, stride, 4), *run_on]:
        last = max(stride, offset + 32)
        facings = []
        for facing in range(4):
            facing_start = start + facing * stride
            row = slots[facing_start + offset : facing_start + last]
            stop = row.find(b"\xff")
            facings.append(list(row[:stop]) if stop >= 0 else None)
        interval_row = intervals[interval_start + offset : interval_start + last]
        stop = interval_row.find(b"\0")
        actions.append(
            dict(
                action=offset // 4,
                slots_by_facing=facings,
                intervals=list(interval_row[:stop]) if stop >= 0 else None,
            )
        )
    return dict(
        bank=bank,
        slot_offset=start,
        facing_stride=stride,
        interval_offset=interval_start,
        actions=actions,
    )


def enemy_cells(enemy):
    """An added enemy's decoded cells, with the objects that make them."""
    root = ROOT / "build/generated/nds/nitrofs/Chara"
    graphics, cells = (
        unpack_lz10((root / f"Chara_{enemy + 263:04d}.{kind}").read_bytes())
        for kind in ("NCGR", "NCER")
    )
    return decode_cells(graphics, cells)


def write_native_rows(path, definitions, opening, gba):
    """Collect the wide actors and the source arrays their records reference."""
    source = "\n".join(definitions)
    arrays = {}
    for match in re.finditer(r"^static const [^\n=]+?\b(\w+)\[[^\n=]*=\s*\{", source, re.M):
        end = source.index("};", match.end()) + 2
        arrays[match[1]] = source[match.start() : end]
    pending = set(re.findall(r"\b\w+\b", " ".join(opening + gba))) & arrays.keys()
    dependencies = set()
    while pending:
        name = pending.pop()
        dependencies.add(name)
        pending.update((set(re.findall(r"\b\w+\b", arrays[name])) & arrays.keys()) - dependencies)
    write_json(
        path,
        dict(
            opening=opening,
            gba=gba,
            definitions=[line for name, line in arrays.items() if name in dependencies],
        ),
    )


def generate(out=ROOT / "build/generated/dream_sprite_assets.c"):
    root = ROOT / "build/generated/nds"
    inv = {r["path"]: r for r in json.loads((root / "filesystem.json").read_text())}
    arm9 = (ROOT / "build/re/nds/arm9-decoded.bin").read_bytes()
    field = (ROOT / "build/re/nds/overlay_04-decoded.bin").read_bytes()
    if sha256(arm9) != ARM9_SHA or sha256(field) != FIELD_SHA256:
        raise ValueError("Changed DS sprite bindings")
    rows = json.loads((root / "dream-routes.json").read_text())["scenes"]
    ids = sorted({enemy for r in rows for enemy in r["enemy_ids"]} | {258, 259, 297})
    lines = [
        "/* Generated from supplied DS ROM. Source cells, no invented timing. */",
        '#include "dream_sprite_assets.h"',
    ]
    manifest = []
    records = []
    rejected = []
    palette_records = []
    default_records = []
    seen = {}
    opening_rows = []
    gba_rows = []
    raw_pieces = []

    def source(path):
        data = (root / "nitrofs" / path).read_bytes()
        if sha256(data) != inv[path]["sha256"]:
            raise ValueError("Changed sprite source: " + path)
        return data

    slot_path = "PS_BIN/SlotAddress.bin"
    interval_path = "PS_BIN/IntervalAddress.bin"
    slots = source(slot_path)
    intervals = source(interval_path)

    def array(name, typ, data):
        values = tuple(data)
        key = (typ, values)
        if key in seen:
            return seen[key]
        seen[key] = name
        lines.append(
            "static const " + typ + " " + name + "[]={" + ",".join(map(str, values or (0,))) + "};"
        )
        return name

    for enemy in ids:
        graphic = enemy + 263
        pal = struct.unpack_from("<H", arm9, 0x58D48 + enemy * 12 + 2)[0] & 0x7FFF
        paths = [f"Chara/Chara_{graphic:04d}.{ext}" for ext in ["NCGR", "NCER", "NANR"]] + [
            f"Chara/ObjPlt_{pal:04d}.NCLR"
        ]
        raw = [unpack_lz10(source(p)) for p in paths]
        palette = palette_colors(raw[3])
        pname = array("pal_" + str(pal), "uint16_t", palette)
        default_records.append((256 + enemy, pname))
        try:
            cells = decode_cells(raw[0], raw[1])
        except ValueError as error:
            rejected.append(dict(enemy_id=enemy, reason=str(error)))
            continue
        try:
            sequences = decode_sequences(raw[2], len(cells["frames"]))
            timing_error = None
        except ValueError as error:
            sequences = []
            timing_error = str(error)
        video = build_sprite(cells["frames"], cells["width"], cells["height"], cells["anchor_y"])
        sid = 256 + enemy
        prefix = f"sprite_{sid}"
        tiles = array(
            prefix + "_tiles",
            "uint32_t",
            struct.unpack("<" + "I" * (len(video["tiles"]) // 4), video["tiles"]),
        )
        tile_starts = array(prefix + "_tile_starts", "uint16_t", video["tile_start"])
        piece_starts = array(prefix + "_piece_starts", "uint16_t", video["piece_start"])
        masks = array(prefix + "_masks", "uint32_t", video["masks"])
        bounds = array(prefix + "_bounds", "uint8_t", cells["bounds"])
        assemblies = array(
            prefix + "_assemblies",
            "uint16_t",
            list(range(min(256, len(cells["frames"]))))
            + [65535] * max(0, 256 - len(cells["frames"])),
        )
        pieces = prefix + "_pieces"
        lines.append("static const CtGbaPiece " + pieces + "[]={")
        for x, y, attr, tile, mask, pixels in video["pieces"]:
            if mask % 16:
                raise ValueError("Unaligned native OBJ mask")
            lines.append("{" + ",".join(map(str, (x, y, attr, tile, mask // 16, pixels))) + "},")
        if not video["pieces"]:
            lines.append("{0,0,0,0,0,0},")
        lines.append("};")
        seq_ref = "0"
        if sequences:
            seq_ref = prefix + "_sequences"
            seqs = []
            for i, s in enumerate(sequences):
                cf = array(prefix + f"_seq{i}_cells", "uint16_t", s["cells"])
                dt = array(prefix + f"_seq{i}_ticks", "uint16_t", s["durations"])
                seqs.append(
                    "{"
                    + f"{cf},{dt},{len(s['cells'])},{s['start_frame']},{s['animation_type']},{s['play_mode']}"
                    + "}"
                )
            lines.append(
                "static const CtDreamSpriteSequence " + seq_ref + "[]={" + ",".join(seqs) + "};"
            )
        animation = field_animation(arm9, enemy, slots, intervals)
        field_actions = []
        for row in animation["actions"]:
            dwells = row["intervals"]
            directional_cells = row["slots_by_facing"]
            if not dwells or any(not p for p in directional_cells):
                continue
            # Playback ends with whichever table runs out first.
            steps = min(len(dwells), *map(len, directional_cells))
            dwells = dwells[:steps]
            directional_cells = [p[:steps] for p in directional_cells]
            frames = [
                frame
                for cells_at_step in zip(*directional_cells, strict=True)
                for frame in cells_at_step
            ]
            if max(frames) >= len(cells["frames"]):
                continue
            action = row["action"]
            frame_ref = array(prefix + f"_action{action}_cells", "uint16_t", frames)
            dwell_ref = array(prefix + f"_action{action}_ticks", "uint8_t", dwells)
            field_actions.append(f"[{action}]={{{len(dwells)},{frame_ref},{dwell_ref}}}")
        animations = "0"
        if field_actions:
            animations = prefix + "_actions"
            lines.append(
                f"static const CtOpeningAnim {animations}[CT_DREAM_FIELD_ACTIONS]={{"
                + ",".join(field_actions)
                + "};"
            )
        elif enemy >= ORIGINAL_ENEMIES:
            animations = prefix + "_actions"
            lines.append(
                f"static const CtOpeningAnim {animations}[CT_DREAM_FIELD_ACTIONS]={{{{0,0,0}}}};"
            )
        op = (
            "{"
            + f"{sid},{cells['width']},{cells['height']},{cells['anchor_x']},{cells['anchor_y']},{len(cells['frames'])},0,{animations},{assemblies},{bounds}"
            + "}"
        )
        gb = "{" + ",".join([tiles, tile_starts, piece_starts, pieces, pname, masks]) + "}"
        records.append("{" + f"{op},{gb},{seq_ref},{sid},{enemy},{pal},{len(sequences)}" + "}")
        if enemy >= ORIGINAL_ENEMIES:
            opening_rows.append(op)
            gba_rows.append(gb.replace(pieces, pieces + "_raw"))
            raw_rows = video["pieces"] or [(0, 0, 0, 0, 0, 0)]
            raw_pieces.append(
                "static const CtGbaPiece "
                + pieces
                + "_raw[]={"
                + ",".join("{" + ",".join(map(str, piece)) + "}" for piece in raw_rows)
                + "};"
            )
        manifest.append(
            dict(
                logical_id=sid,
                enemy_id=enemy,
                graphic_id=graphic,
                palette_id=pal,
                sources=[inv[p] for p in paths],
                width=cells["width"],
                height=cells["height"],
                cell_count=len(cells["frames"]),
                field_animation=animation,
                cell_pixel_sha256=[sha256(p) for p in cells["frames"]],
                sequences=sequences,
                timing_limitation=timing_error
                or (
                    "Dummy NANR; field action mapping/timing is not provided"
                    if not sequences
                    else "Literal NANR sequence indices; field action binding is separate"
                ),
            )
        )
    atel = source("PS_BIN/AtelObjPalette.bin")
    counts = field[0x213F26C - 0x21216E0 : 0x213F26C - 0x21216E0 + 12]
    if len(atel) != 384 or list(counts) != [32, 30, 30, 28, 6, 10, 6, 24, 22, 22, 6, 26]:
        raise ValueError("Changed Atel palette rows/copy counts")
    ar = array("atel_palettes", "uint16_t", struct.unpack("<192H", atel))
    ac = array("atel_counts", "uint8_t", [x // 2 for x in counts])
    write_native_rows(
        Path(out).with_name("dream_sprite_native.json"),
        lines[2:] + raw_pieces,
        opening_rows,
        gba_rows,
    )
    lines += [
        "const CtDreamSprite ct_dream_sprites[]={" + ",".join(records) + "};",
        f"const unsigned ct_dream_sprite_count={len(records)};",
        "const CtDreamSprite *dream_sprite(unsigned id){unsigned lo=0,hi=ct_dream_sprite_count;while(lo<hi){unsigned mid=lo+(hi-lo)/2;if(ct_dream_sprites[mid].logical_id<id)lo=mid+1;else hi=mid;}return lo<ct_dream_sprite_count&&ct_dream_sprites[lo].logical_id==id?ct_dream_sprites+lo:0;}",
        "const uint16_t *dream_actor_palette(unsigned id,unsigned *count){if(count)*count=0;if(id>=12)return 0;if(count)*count="
        + ac
        + "[id];return "
        + ar
        + "+id*16;}",
        "const uint16_t *dream_sprite_palette(unsigned id){switch(id){"
        + "".join(f"case {i}:return {p};" for i, p in default_records)
        + "default:return 0;}}",
        "unsigned dream_sprite_sequence_ticks(unsigned id,unsigned sequence){const CtDreamSprite *s=dream_sprite(id);unsigned i,t=0;if(!s||sequence>=s->sequence_count)return 0;for(i=0;i<s->sequences[sequence].count;i++)t+=s->sequences[sequence].durations[i];return t;}",
    ]
    Path(out).write_text("\n".join(lines) + "\n")
    result = dict(
        sprites=manifest,
        rejected=rejected,
        source_enemy_count=len(ids),
        converted_sprite_count=len(records),
        field_animation_sources=[inv[slot_path], inv[interval_path]],
        atel_palette_source=inv["PS_BIN/AtelObjPalette.bin"],
        atel_copy_colors=[n // 2 for n in counts],
        palette_evidence=[
            "overlay04:021289D0 mode8",
            "ARM9:0202A2E0 row accessor",
            "ARM9:0202A230 loads AtelObjPalette into context48A4/48A8",
        ],
        limitations=[
            "NANR sequence IDs are not assumed to be field action IDs.",
            "Empty/dummy NANR files retain missing timing instead of fabricated dwell.",
            "Source SRT/affine/multiple OBJ palette banks are rejected explicitly.",
            "Native mask offsets use16-word units, matching the current renderer.",
        ],
    )
    write_json(root / "dream-sprites.json", result)
    return result


if __name__ == "__main__":
    r = generate()
    print(json.dumps(dict(sprites=r["converted_sprite_count"], rejected=r["rejected"])))
