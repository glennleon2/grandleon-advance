"""Source-bound DS Vortex/Eclipse fields in the existing native tile formats.

Uses the verified graphics-loader layout and preserves full source collision
properties. Layout bank 6 holds the animated tiles' frames. Source treasure
services remain separate; no synthesized replacements are inserted for them.
"""

from __future__ import annotations
import argparse
from collections import Counter
import json
from pathlib import Path
import random
import struct
import sys

from extract_nds_assets import ROOT, sha256, write_json
from nds_runtime_assets import unpack_lz10
from nds_scenes import decode_map, room_palette, FIELD_SHA256
from nds_arena import ARENA_SCENE
from dream_content import ARM9_SHA
from field_tiles import ds_records, ds_selector, tile_animations
import gba_video
import room_recolour
import sanctum_quests
from pack_palette_rows import PaletteRows

sys.path.insert(0, str(ROOT / "third_party/belthasar/assets"))
from maps import unpack_tile_props  # noqa: E402 - the path is set above


class DsCompositePalettes(gba_video.CompositePalettes):
    """Reserve all eleven DS source palette rows before packing composites."""

    SOURCE_ROWS = 11
    EXTRA_ROWS = 5

    def place(self, words):
        counts = Counter(words)
        need = set(counts)
        if len(need) > 15:
            keep = {c for c, _ in counts.most_common(15)}
            p, lookup = self.place([c for c in words if c in keep])
            for c in need - keep:
                near = min(keep, key=lambda k: (gba_video._distance(c, k), k))
                self.error = max(self.error, gba_video._distance(c, near))
                lookup[c] = lookup[near]
            return p, lookup
        for p in range(self.SOURCE_ROWS):
            row = self.cgram[p * 16 + 1 : p * 16 + 16]
            if need <= set(row):
                return p, {c: row.index(c) + 1 for c in need}
        fits = [
            (len(need - set(row)), i)
            for i, row in enumerate(self.extra)
            if len(set(row) | need) <= 15
        ]
        if fits:
            i = min(fits)[1]
            row = self.extra[i]
            row.extend(sorted(need - set(row)))
            return self.SOURCE_ROWS + i, {c: row.index(c) + 1 for c in need}
        if len(self.extra) < self.EXTRA_ROWS:
            self.extra.append(sorted(need))
            return self.SOURCE_ROWS + len(self.extra) - 1, {
                c: self.extra[-1].index(c) + 1 for c in need
            }
        best = None
        for p in range(16):
            row = (
                self.cgram[p * 16 + 1 : p * 16 + 16]
                if p < self.SOURCE_ROWS
                else self.extra[p - self.SOURCE_ROWS]
            )
            if not row:
                continue
            cost = sum(min(gba_video._distance(c, r) for r in row) for c in need)
            if best is None or cost < best[0]:
                best = cost, p, row
        cost, p, row = best
        self.error = max(self.error, cost)
        return p, {
            c: min(range(len(row)), key=lambda i: gba_video._distance(c, row[i])) + 1 for c in need
        }

    def pack(self, tiles, trials=400):
        sets = []
        for words in tiles:
            counts = Counter(words)
            colors = {c for c, _ in counts.most_common(15)}
            if any(
                colors <= set(self.cgram[p * 16 + 1 : p * 16 + 16]) for p in range(self.SOURCE_ROWS)
            ):
                continue
            sets.append((frozenset(colors), sum(n for c, n in counts.items() if c in colors)))
        rng = random.Random(0x4354)
        best = None
        for trial in range(trials):
            order = sorted(sets, key=lambda x: -len(x[0]) + (rng.random() * 6 if trial else 0))
            rows = []
            lost = 0
            for colors, weight in order:
                fits = [
                    (len(colors - row), i) for i, row in enumerate(rows) if len(row | colors) <= 15
                ]
                if fits:
                    rows[min(fits)[1]] |= colors
                elif len(rows) < self.EXTRA_ROWS:
                    rows.append(set(colors))
                else:
                    lost += weight
            if best is None or lost < best[0]:
                best = lost, rows
            if not lost:
                break
        self.extra = [sorted(row) for row in best[1]] if best else []

    def palette(self):
        words = list(self.cgram[:176]) + [0] * 80
        for i, row in enumerate(self.extra):
            words[176 + i * 16 + 1 : 176 + i * 16 + 1 + len(row)] = row
        return [w & 32767 for w in words]

    def animation_bindings(self):
        return [
            (176 + r * 16 + c + 1, (w >> 16) - 1)
            for r, row in enumerate(self.extra)
            for c, w in enumerate(row)
            if w >> 16
        ]


def unpack_tiles(data):
    data = unpack_lz10(data)
    if data[:4] != b"NCG\0" or int.from_bytes(data[6:8], "little") != 0:
        raise ValueError("Unsupported DS field NCG")
    count = int.from_bytes(data[4:6], "little")
    if len(data) != 8 + count * 32:
        raise ValueError("Incomplete DS field tile bank")
    return [
        [
            data[8 + t * 32 + y * 4 + x // 2] >> ((x & 1) * 4) & 15
            for y in range(8)
            for x in range(8)
        ]
        for t in range(count)
    ]


def screen_layers(designation):
    """The main and sub screen masks of a map's designation byte, as TM and TS.

    Each nibble holds BG1-3 in bits 0-2 and the sprites in bit 3; TM and TS
    hold the sprites in bit 4.
    """
    return tuple(nibble & 7 | (nibble & 8) << 1 for nibble in (designation & 15, designation >> 4))


def is_two_bpp(tiles):
    """Whether a BG3 bank keeps the SNES 2bpp inks in its 4bpp tiles."""
    return max(max(tile) for tile in tiles) < 4


def metas(data, count, tile_count, bg3=False, used=None, palette_colours=16):
    """Metatile corners. A 2bpp BG3 numbers four-colour sub-palettes, as the
    SNES tile words do; every other layer numbers 16-colour rows."""
    if len(data) != count * 12:
        raise ValueError("Unexpected DS chip table extent")
    result = []
    for m in range(count):
        corners = []
        for c in range(4):
            at = m * 12 + c * 3
            word = int.from_bytes(data[at : at + 2], "little")
            priority = data[at + 2]
            if priority not in (0, 1):
                raise ValueError("Unreviewed DS chip priority flags")
            tile = word & 1023
            if tile >= tile_count:
                # Some source tables retain corners outside the loaded bank in
                # unused definitions (630:197/198). Never admit such a corner
                # into an initial map or its door-increment state.
                if used is None or m in used:
                    raise ValueError("DS chip references absent graphics")
                corners.append((0xFFFF, 0, False, False, False))
                continue
            corners.append(
                (
                    0xFFFF if bg3 and not tile else tile,
                    (word >> 12) * palette_colours,
                    bool(word & 1024),
                    bool(word & 2048),
                    bool(priority),
                )
            )
        result.append(corners)
    return result


class Sources:
    def __init__(self):
        self.root = ROOT / "build/generated/nds"
        self.inventory = {
            r["path"]: r for r in json.loads((self.root / "filesystem.json").read_text())
        }
        self.arm9 = (ROOT / "build/re/nds/arm9-decoded.bin").read_bytes()
        self.field = (ROOT / "build/re/nds/overlay_04-decoded.bin").read_bytes()
        if sha256(self.arm9) != ARM9_SHA or sha256(self.field) != FIELD_SHA256:
            raise ValueError("Changed DS field program")
        self.bindings = {
            r["scene_id"]: r
            for r in json.loads((self.root / "scene-decoding.json").read_text())["scenes"]
        }
        self.layout_at = struct.unpack_from("<I", self.field, 0x213EDC0 - 0x21216E0)[0] - 0x21216E0
        self.used = {}

    def read(self, path):
        row = self.inventory[path]
        data = (self.root / "nitrofs" / path).read_bytes()
        if sha256(data) != row["sha256"]:
            raise ValueError("Changed DS field asset: " + path)
        self.used[path] = row
        return data

    def scene(self, sid):
        before = set(self.used)
        h = self.arm9[0x59E04 + sid * 20 : 0x59E04 + (sid + 1) * 20]
        if h[1] == 255:
            raise ValueError("No source main field graphics")
        layout = self.field[self.layout_at + h[1] * 8 : self.layout_at + (h[1] + 1) * 8]
        chips = [[0] * 64 for _ in range(896)]
        for bank, slot in [(i, i) for i in range(6)] + [(7, 6)]:
            if layout[bank] == 255:
                continue
            tiles = unpack_tiles(self.read(f"Map/Bg/Bg_{layout[bank]:04d}_ncg.bin"))
            if len(tiles) > 128:
                raise ValueError("DS bank exceeds source loader slot")
            chips[slot * 128 : slot * 128 + len(tiles)] = tiles
        room_recolour.repaint(sid, chips)
        animations = {}
        if layout[6] != 255:
            frames = unpack_tiles(self.read(f"Map/Bg/Bg_{layout[6]:04d}_ncg.bin"))
            animations = tile_animations(frames, ds_records(self.field, ds_selector(h)), len(chips))
        chip_id = int.from_bytes(h[2:4], "little")
        map_id = int.from_bytes(h[8:10], "little")
        main_meta = metas(
            self.read(f"PS_BIN/ChipTable/ChipTable_{chip_id:04d}.dat"), 512, len(chips)
        )
        raw_map = self.read(f"PS_BIN/MapTable/MapTable_{map_id:04d}.dat")
        m = decode_map(raw_map)
        planes = [bytes.fromhex(p) for p in m["property_planes"]["raw_plane_hex"]]
        pw = m["property_planes"]["width"]
        ph = m["property_planes"]["height"]
        layers = []
        sizes = []
        for li, layer in enumerate(m["layers"]):
            w, hh = layer["width"], layer["height"]
            ids = list(bytes.fromhex(layer["tiles_hex"]))
            if li < 2:
                if w > pw or hh > ph:
                    raise ValueError("Layer exceeds reviewed property plane")
                ids = [
                    v + (256 if planes[0][i // w * pw + i % w] & (1 << li) else 0)
                    for i, v in enumerate(ids)
                ]
            layers.append(ids)
            sizes.append((w, hh))
        while len(layers) < 3:
            layers.append([])
            sizes.append((0, 0))
        if h[4] != 255 and layers[2]:
            ch3 = unpack_tiles(self.read(f"Map/Bg/Bg_{h[4]:04d}_ncg.bin"))
            used3 = set(layers[2])
            used3.update(v + 1 for v in layers[2] if v < 255)
            two_bpp = is_two_bpp(ch3)
            meta3 = metas(
                self.read(f"PS_BIN/ChipTable/ChipTableBg3_{sid:04d}.dat"),
                256,
                len(ch3),
                True,
                used3,
                4 if two_bpp else 16,
            )
        else:
            two_bpp = False
            ch3 = [[0] * 64]
            meta3 = [[(0xFFFF, 0, False, False, False)] * 4 for _ in range(256)]
        palette = self.read(f"Map/Bg/BgPlt_{h[5]:04d}_ncl.bin")
        cgram = room_palette(palette)
        if len(cgram) != 176:
            raise ValueError("Unexpected DS field palette")
        cgram = room_recolour.palette(sid, cgram)
        if h[16] & 128:
            x, y, width, height = 0, 0, sizes[0][0] * 16, sizes[0][1] * 16
        else:
            x, y, width, height = (
                h[16] * 16,
                h[17] * 16,
                (h[18] - h[16] + 1) * 16,
                (h[19] - h[17] + 1) * 16,
            )
        if width <= 0 or height <= 0:
            raise ValueError("Invalid source camera box")
        (main, sub), effect = screen_layers(raw_map[4]), raw_map[5]
        previous = gba_video.CompositePalettes
        try:
            gba_video.CompositePalettes = DsCompositePalettes
            video = gba_video.build_scene(
                [(chips, main_meta, False), (ch3, meta3, two_bpp)],
                [0, 0, 1],
                cgram,
                layers,
                sizes,
                main,
                sub,
                effect,
                (x, y, width, height),
                animations=animations,
                composite_crop=(
                    0,
                    0,
                    max(w for w, _ in sizes) * 16,
                    max(hh for _, hh in sizes) * 16,
                ),
            )
        finally:
            gba_video.CompositePalettes = previous
        properties = []
        for a, b, c in zip(*planes):
            shape, plane, flags, mover = unpack_tile_props(a, b, c)
            properties.append(shape | plane << 8 | flags << 16 | mover << 24)
        exits = []
        unresolved = []
        for e in sanctum_quests.change_exits(sid, self.bindings[sid]["exits"]):
            if not any(bytes.fromhex(e["source"]["raw_hex"])):
                continue
            dest = e["destination_word"] & 1023
            flags = e["transition_flags_raw"]
            if not dest:
                unresolved.append(e)
                continue
            world = 496 <= dest < 512
            tx, ty = e["destination_tile"]
            scale = 8 if world else 16
            dx = tx * scale + (0 if world else 8) - (8 if flags & 4 else 0)
            dy = ty * scale + (0 if world else 15) - (8 if flags & 8 else 0)
            ex, ey = e["source_tile"]
            span = e["span_tiles"] * 16
            exits.append(
                (
                    ex * 16,
                    ey * 16,
                    16 if e["orientation"] == "vertical" else span,
                    span if e["orientation"] == "vertical" else 16,
                    dest - 496 if world else dest,
                    dx,
                    dy,
                    flags & 3,
                    int(world),
                )
            )
        return dict(
            id=sid,
            header=h,
            layout=list(layout),
            map_id=map_id,
            chip_id=chip_id,
            layers=layers,
            sizes=sizes,
            camera=(x, y, width, height),
            properties=properties,
            map_size=(pw, ph),
            exits=exits,
            unresolved_exits=unresolved,
            main=main & 7,
            sub=sub & 7,
            effect=effect,
            scroll=list(raw_map[1:4]),
            video=video,
            sources=[self.used[p] for p in sorted(set(self.used) - before)],
            animation_bank=layout[6] if layout[6] != 255 else None,
            animated_tiles=len(animations),
        )


def extract(out=ROOT / "build/generated/dream_field_assets.c"):
    source = Sources()
    ids = sorted(
        r["scene"] for r in json.loads((source.root / "dream-routes.json").read_text())["scenes"]
    )
    if len(ids) != 70 + len(sanctum_quests.SCENES):
        raise ValueError("Update the native DS scene-count contract")
    scenes = []
    rows = []
    graphics = []
    lines = [
        "/* Generated from supplied DS ROM. Local use only. */",
        '#include "dream_field_assets.h"',
    ]
    pool = {}
    # Palettes are row numbers (src/storage/palette_rows.h). This file carries its own
    # row table for the standalone DS proof; the cartridge build renumbers the
    # rows into the shared table (tools/pack_scene_maps.py).
    palettes = PaletteRows()

    def palette_rows(colours):
        name = "ct_ds_palette_" + sha256(struct.pack("<%dH" % len(colours), *colours))[:20]
        ref, definition = palettes.numbers(colours, name, "static ")
        if definition:
            lines.append(definition.rstrip("\n"))
        return ref

    def array(ctype, data):
        if not data:
            return "0"
        data = list(data)
        raw = (
            bytes(data)
            if ctype == "uint8_t"
            else struct.pack("<" + ("H" if ctype == "uint16_t" else "I") * len(data), *data)
        )
        digest = sha256(raw)
        key = (ctype, digest)
        if key not in pool:
            name = "ct_ds_field_" + digest[:20]
            pool[key] = name
            lines.append(
                "static const " + ctype + " " + name + "[]={" + ",".join(map(str, data)) + "};"
            )
        return pool[key]

    treasures = sanctum_quests.chests(source.field)
    for sid in ids:
        scene = source.scene(sid)
        scenes.append(scene)
        v = scene["video"]
        prefix = f"ct_ds_exits_{sid}"
        layer_refs = [array("uint16_t", m) for m in scene["layers"]]
        property_ref = array("uint32_t", scene["properties"])
        palette = palette_rows(v["palette"])
        exits = "0"
        if scene["exits"]:
            exits = prefix
            lines.append(
                "static const CtOpeningExit "
                + prefix
                + "[]={"
                + ",".join("{" + ",".join(map(str, e)) + "}" for e in scene["exits"])
                + "};"
            )
        chests = treasures.get(sid, [])
        if chests:
            lines.append(
                f"static const CtOpeningTreasure ct_ds_treasures_{sid}[]={{"
                + ",".join("{" + ",".join(map(str, chest)) + "}" for chest in chests)
                + "};"
            )
        x, y, w, h = scene["camera"]
        mw, mh = scene["map_size"]
        layer_initializers = [
            "{" + f"{lw},{lh},{512 if i < 2 else 256},{layer_refs[i]},0,0" + "}"
            for i, (lw, lh) in enumerate(scene["sizes"])
        ]
        name = "Time's Eclipse" if sid <= 594 else "Dimensional Vortex"
        if sid == ARENA_SCENE:
            name = "Arena of the Ages"
        if sid in sanctum_quests.SCENES:
            name = sanctum_quests.room_name(sid)
        rows.append(
            "{"
            + f".id={sid},.x={x},.y={y},.width={w},.height={h},.map_w={mw},.map_h={mh},.exit_count={len(scene['exits'])},"
            + f".palette_rows={palette},.exits={exits},.treasure_count={len(chests)},"
            + f".treasures={f'ct_ds_treasures_{sid}' if chests else 0},.layers={{"
            + ",".join(layer_initializers)
            + '},.name="'
            + name
            + '",'
            + f".main_layers={scene['main']},.sub_layers={scene['sub']},.effect_flags={scene['effect']},.scroll={{"
            + ",".join(map(str, scene["scroll"]))
            + "},"
            + f".properties={property_ref}"
            + "}"
        )
        tile_ref = array("uint32_t", struct.unpack("<" + "I" * (len(v["tiles"]) // 4), v["tiles"]))
        entry_refs = [array("uint16_t", e) if any(e) else "0" for e in v["entries"]]
        keys = array("uint32_t", v["pair_keys"])
        values = array("uint16_t", v["pair_entries"])
        bgs = [
            "{{"
            + ",".join(map(str, sub))
            + (",255" if len(sub) == 1 else "")
            + "},"
            + f"{priority},0"
            + "}"
            for priority, sub in v["plan"]
        ]
        bgs += ["{{255,255},0,0}"] * (4 - len(bgs))
        tracks = "0"
        if v["animations"]:
            tracks = f"ct_ds_animations_{sid}"
            records = []
            for track in v["animations"]:
                first, second = (track["drivers"] + (0, 0))[:2]
                frames = array(
                    "uint32_t", struct.unpack("<%dI" % (len(track["tiles"]) // 4), track["tiles"])
                )
                records.append(
                    "{"
                    + ",".join(
                        [
                            frames,
                            array("uint16_t", track["destinations"]),
                            array("uint16_t", track["durations"]),
                            str(len(track["destinations"])),
                            str(len(track["durations"])),
                            "{%d,%d}" % (first, second),
                            str(track["first_count"]),
                        ]
                    )
                    + "}"
                )
            lines.append(f"static const CtGbaAnim {tracks}[]={{" + ",".join(records) + "};")
        graphics.append(
            "{"
            + f".tiles={tile_ref},.palette_rows={palette},.entries={{"
            + ",".join(entry_refs)
            + "},"
            + f".pair_keys={keys},.pair_entries={values},.tile_count={v['tile_count']},.pair_count={len(v['pair_keys'])},"
            + ".map_w={"
            + ",".join(str(s[0]) for s in scene["sizes"])
            + "},.map_h={"
            + ",".join(str(s[1]) for s in scene["sizes"])
            + "},"
            + f".bldcnt={v['bldcnt']},.bldalpha={v['bldalpha']},.bg_count={len(v['plan'])},.actor_light={v['actor_light']},.bg={{"
            + ",".join(bgs)
            + "}"
            + f",.animations={tracks},.animation_count={len(v['animations'])}"
            + "}"
        )
        print(
            f"DS field {sid}: {v['tile_count']}tiles, {len(v['plan'])}layers, composite error{v['composite_error']}",
            flush=True,
        )
    lines.append(palettes.table().rstrip())
    lines += [
        "const CtOpeningScene ct_dream_field_scenes[CT_DREAM_FIELD_SCENE_COUNT]={"
        + ",\n".join(rows)
        + "};",
        "const CtGbaScene ct_dream_field_graphics[CT_DREAM_FIELD_SCENE_COUNT]={"
        + ",\n".join(graphics)
        + "};",
        "static unsigned find(unsigned id){unsigned lo=0,hi=CT_DREAM_FIELD_SCENE_COUNT;while(lo<hi){unsigned m=lo+(hi-lo)/2;if(ct_dream_field_scenes[m].id<id)lo=m+1;else hi=m;}return lo;}",
        "const CtOpeningScene *dream_field_scene(unsigned id){unsigned i=find(id);return i<CT_DREAM_FIELD_SCENE_COUNT&&ct_dream_field_scenes[i].id==id?ct_dream_field_scenes+i:0;}",
        "const CtGbaScene *dream_field_graphics(unsigned id){unsigned i=find(id);return i<CT_DREAM_FIELD_SCENE_COUNT&&ct_dream_field_scenes[i].id==id?ct_dream_field_graphics+i:0;}",
    ]
    Path(out).write_text("\n".join(lines) + "\n")
    manifest = dict(
        scene_count=len(scenes),
        source_assets=list(source.used.values()),
        scenes=[
            {
                k: s[k]
                for k in (
                    "id",
                    "map_id",
                    "chip_id",
                    "camera",
                    "map_size",
                    "layout",
                    "animation_bank",
                    "animated_tiles",
                    "unresolved_exits",
                )
            }
            | dict(
                tile_count=s["video"]["tile_count"],
                animation_tracks=len(s["video"]["animations"]),
                bg_count=len(s["video"]["plan"]),
                composite_error=s["video"]["composite_error"],
                composite_palettes=s["video"]["composite_palettes"],
            )
            for s in scenes
        ],
        limitations=[
            "Treasure awards are not synthesized into original SNES treasure records.",
            "Nonempty destination0 exits are retained as unresolved rather than activated.",
            "More than15 colors in a merged tile may use the existing measured GBA composite adaptation; per-scene error is recorded.",
            "Dynamic map states beyond initial maps and the converter's next-metatile admission need runtime verification.",
        ],
    )
    write_json(source.root / "dream-field-assets.json", manifest)
    return scenes, manifest


if __name__ == "__main__":
    p = argparse.ArgumentParser()
    p.add_argument("--out", type=Path, default=ROOT / "build/generated/dream_field_assets.c")
    args = p.parse_args()
    scenes, manifest = extract(args.out)
    print(json.dumps(dict(scene_count=len(scenes), source_assets=len(manifest["source_assets"]))))
