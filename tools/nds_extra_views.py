"""Generate compact native Extras artwork and source-bound tech guide data.

Source NCG/NCL headers, tile layout and palette payloads are validated before
conversion. Screenshots are presentation assets; original combat rules remain
in their existing native tables. Numeric file names are retained as source
keys and are not treated as proof of a menu binding.
"""

from __future__ import annotations
import argparse
import json
import struct
from pathlib import Path
from PIL import Image
from extract_nds_assets import ROOT, ROM_SHA256, sha256, write_json
import extras_text
from nds_extras_unlocks import MOVIE_ORDER
from nds_runtime_assets import sprite_preview, unpack_lz10
from storage_codec import deflate_packet
from extract_assets import read_rom
from extract_opening_assets import scene_treasures
import dream_field_assets
import sanctum_quests
import visit_guide

# The picture beside a detail page's column (src/render/render_menu_art.inc).
PICTURE_WIDTH, PICTURE_HEIGHT, PICTURE_COLOURS = 104, 88, 79
PARTY_MEMBERS = 7
# The Treasure Atlas map between its title and the treasure's name.
ATLAS_WIDTH, ATLAS_HEIGHT = 208, 84
# The DS pictures of enemies the original draws as backgrounds, and of those
# whose sprite is only one of their parts: file number 263 + enemy ID, with the
# top left of the part that is shown.
ENEMY_PICTURES = {
    272: None,
    273: (None, 12),
    451: (None, 0),
    452: (None, 0),
    453: None,
    466: (None, 20),
    472: (None, 0),
    475: (None, 40),
    498: (None, 32),
    559: (None, 14),
}
ENEMY_FILE_BASE = 263
# The shell fights under three enemy IDs, and the DS keeps its picture for the first.
SHARED_PICTURES = {498: (0xE7, 0xEC)}
TILE = 8
# The Atlas maps of the scenes whose maps the 1999 A.D. rooms with chests borrow:
# each shows the same chests, in the order of the scene's own records.
VISIT_MAPS = {42: 35, 140: 202, 257: 251, 258: 250}
VISIT_ERA = 8
# Gold in the Atlas is stored in tens: a chest of 100 G is recorded as 10.
ATLAS_GOLD_UNIT = 10


def ncg_image(graphic: bytes, palette: bytes, width: int, allow_blank_tail=False) -> Image.Image:
    graphic, palette = unpack_lz10(graphic), unpack_lz10(palette)
    if graphic[:4] != b"NCG\0" or palette[:4] != b"NCL\0":
        raise ValueError("Unsupported source graphic/palette header")
    count, mode = struct.unpack_from("<HH", graphic, 4)
    if mode != 1 or count * 64 + 8 != len(graphic) or len(palette) != 520:
        raise ValueError("Unsupported source pixel format")
    if width % 8:
        raise ValueError("Source width must contain whole tiles")
    if count % (width // 8):
        if allow_blank_tail and count % (width // 8) == 1 and not any(graphic[-64:]):
            pass  # Native rows round up; the remaining tiles are palette0.
        else:
            raise ValueError("Tile count cannot fill the supplied source width")
    height = (count + (width // 8) - 1) // (width // 8) * 8
    colours = struct.unpack_from("<256H", palette, 8)
    rgb = [
        ((c & 31) * 255 // 31, ((c >> 5) & 31) * 255 // 31, ((c >> 10) & 31) * 255 // 31)
        for c in colours
    ]
    out = Image.new("RGB", (width, height))
    pixels = out.load()
    for y in range(height):
        for x in range(width):
            tile = (y // 8) * (width // 8) + x // 8
            pixels[x, y] = (
                rgb[graphic[8 + tile * 64 + (y & 7) * 8 + (x & 7)]] if tile < count else rgb[0]
            )
    return out


def atlas_records(overlay):
    """Retain the native geometry, treasure points and exact file bindings.

    Point index semantics are deliberately not labelled as item identities:
    native records and their later consumers decide their meaning.
    """
    from nds_extras_unlocks import atlas_geometry

    result = []
    for geometry in atlas_geometry(overlay):
        i = geometry["index"]
        ordinal, asset, variant, caption_scene, submap = struct.unpack_from(
            "<5H", overlay, 0x02148854 - 0x021216E0 + i * 10
        )
        if ordinal != i:
            raise ValueError("Changed atlas file-binding index")
        position = geometry["source_address"] - 0x021216E0
        count = struct.unpack_from("<h", overlay, position + 10)[0]
        points = [
            dict(source_kind=t, source_index=index, x=x, y=y)
            for t, index, x, y in (
                struct.unpack_from("<4h", overlay, position + 12 + j * 8) for j in range(count)
            )
        ]
        position += 12 + count * 8
        links = []
        for _ in range(2):
            link_count = struct.unpack_from("<h", overlay, position)[0]
            position += 2
            links += [
                dict(kind=t, target=index, x=x, y=y, entry_x=dx, entry_y=dy)
                for t, index, x, y, dx, dy in (
                    struct.unpack_from("<6h", overlay, position + j * 12) for j in range(link_count)
                )
            ]
            position += link_count * 12
        result.append(
            dict(
                geometry=geometry,
                asset_id=asset,
                variant=variant,
                caption_scene=caption_scene,
                submap_index=submap,
                points=points,
                links=links,
            )
        )
    roots = struct.unpack_from("<15H", overlay, 0x02141B94 - 0x021216E0)
    visible = set()
    todo = list(roots)
    while todo:
        index = todo.pop()
        if index in visible:
            continue
        if not 0 <= index < len(result):
            raise ValueError("Atlas graph target outside source catalog")
        visible.add(index)
        todo.extend(link["target"] for link in result[index]["links"] if link["kind"])
    for row in result:
        row["visible"] = row["geometry"]["index"] in visible
        group = row["geometry"]["world_class"]
        row["era"] = 0 if group == 0 else 1 if group <= 3 else group - 2 if group <= 8 else 7
    return result


def better_chests():
    """The port's own contents for Lost Sanctum chests, by scene and chest tile."""
    changed = {int(index) for index in sanctum_quests.quests()["better_chests"]}
    chests = sanctum_quests.chests(dream_field_assets.Sources().field)
    return {
        (scene, x, y): int(sanctum_quests.quests()["better_chests"][str(index)], 16)
        for scene, rows in chests.items()
        for x, y, _, index in rows
        if index in changed
    }


def port_point(scene, point, chests):
    """An Atlas record with the contents the port gives that place."""
    payload = chests.get((scene, point["x"] // TILE, point["y"] // TILE))
    if payload is None and point["source_kind"] == 2:
        foods = sanctum_quests.quests()["food_replacements"]
        packed = foods.get(f"{point['source_index']:04X}")
        payload = int(packed, 16) if packed else None
    if payload is None:
        return point
    if payload & sanctum_quests.CHEST_GOLD:
        # A chest holds half its gold, an Atlas record a tenth.
        return dict(
            point,
            source_kind=3,
            source_index=(payload & ~sanctum_quests.CHEST_GOLD) * 2 // ATLAS_GOLD_UNIT,
        )
    return dict(point, source_index=payload)


def atlas_point_label(atlas_index, point, legacy_names, item_names):
    index = point["source_index"]
    if point["source_kind"] == 3:
        return f"{index * ATLAS_GOLD_UNIT} G"
    if atlas_index <= 383:
        if not 0 <= index < len(legacy_names):
            raise ValueError("Atlas legacy item text index outside source table")
        return legacy_names[index]["text"]
    if index in (0x4021, 0x4022):
        return legacy_names[248 + (index == 0x4022)]["text"]
    return packed_label(index, item_names)


def packed_label(index, item_names):
    """The name of a packed DS item."""
    category, local = index >> 12, index & 0xFFF
    bases = (0, 111, 161, 200, 259, 302)
    lengths = (111, 50, 39, 59, 43, 45)
    if not 0 <= category < 6 or local >= lengths[category]:
        raise ValueError("Atlas packed item identity outside source category")
    return item_names[bases[category] + local]["text"]


def visit_rows(snes, items):
    """(room, Atlas map, its points) of each 1999 A.D. room that holds chests.

    A point is the DS record of the chest the room shares its place with, and
    what the room's own chest holds.
    """
    rows = []
    for room in visit_guide.rooms():
        if not room.get("chests"):
            continue
        places = [(chest["x"], chest["y"]) for chest in scene_treasures(snes, room["scene"])]
        points = []
        for chest in room["chests"]:
            packed = sanctum_quests.packed_item(int(chest["item"], 16))
            points.append((places.index(tuple(chest["at"])), packed_label(packed, items)))
        rows.append((room, VISIT_MAPS[room["scene"]], points))
    return rows


def atlas_place_names(overlay, records):
    """Native area-list label/root pairs, then their linked field rooms.

    The table starts with a pointer at2148454 and its count at2148458;
    these are not scene metadata or the following illustration filenames.
    """
    from collections import deque

    base = 0x021216E0
    seeds = {}
    for world in range(9):
        pointer, count = struct.unpack_from("<II", overlay, 0x02148454 - base + world * 8)
        if not 0 < count <= 32:
            raise ValueError("Invalid native Atlas place list")
        for i in range(count):
            label, index = struct.unpack_from("<2H", overlay, pointer - base + i * 4)
            seeds[index] = label
    # Bonus Areas has a separate six-entry list immediately before Prehistory.
    for i in range(6):
        label, index = struct.unpack_from("<2H", overlay, 0x021482B8 - base + i * 4)
        seeds[index] = label
    names = {}
    pending = deque((index, label) for index, label in seeds.items())
    while pending:
        index, label = pending.popleft()
        if index in names:
            continue
        names[index] = label
        for link in records[index]["links"]:
            target = link["target"]
            if (
                link["kind"]
                and records[target]["geometry"]["kind"] == 1
                and records[target]["era"] == records[index]["era"]
                and (target not in seeds or seeds[target] == label)
            ):
                pending.append((target, label))
    return names


def dojo_name(name):
    """A tech's name; a magic tech keeps its star in front, as in every DS tech list."""
    return extras_text.guide_text(name).strip()


def dojo_page(snes, tech_id, description):
    """C1/CB93 participants; C1/CB48 MP costs, without equipped discounts."""
    row = snes[0x0C1BEB + tech_id * 11 : 0x0C1BEB + (tech_id + 1) * 11]
    group = row[0] & 0x7F
    kind = "Single" if tech_id <= 56 else "Dual" if tech_id <= 101 else "Triple"
    page = [f"{extras_text.HEADING}{kind} Tech"]
    users = [(snes[0x0C249F + group * 3 + k], k) for k in range(3)]
    # The DS lists the members in party order (0x02044B28).
    for character, k in sorted(user for user in users if user[0] != 0xFF):
        if character >= PARTY_MEMBERS:
            raise ValueError("Invalid original tech participant")
        page.append(
            f"{extras_text.COST}{chr(extras_text.FIRST_NAME + character)}\t{snes[0x0C253B + (row[5 + k] & 0x7F)]} MP"
        )
    return extras_text.page_text(
        [[*page, "", *extras_text.paragraphs(description, extras_text.COLUMN)]]
    )


def gba_palette(image, colours):
    """The image's first colours as BGR555 words."""
    rgb = (image.getpalette() or [])[: colours * 3]
    rgb += [0] * (colours * 3 - len(rgb))
    return [
        (rgb[i] >> 3) | ((rgb[i + 1] >> 3) << 5) | ((rgb[i + 2] >> 3) << 10)
        for i in range(0, colours * 3, 3)
    ]


def convert_picture(image):
    """A tech's screenshot at its own size, cut about its middle; one byte per pixel."""
    left, top = (image.width - PICTURE_WIDTH) // 2, (image.height - PICTURE_HEIGHT) // 2
    image = image.crop((left, top, left + PICTURE_WIDTH, top + PICTURE_HEIGHT))
    image = image.quantize(
        colors=PICTURE_COLOURS, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE
    )
    # Zero is the transparent index of every picture.
    pixels = bytes(value + 1 for value in image.tobytes())
    return dict(
        width=PICTURE_WIDTH,
        height=PICTURE_HEIGHT,
        palette=gba_palette(image, PICTURE_COLOURS),
        data=deflate_packet(pixels),
        raw_sha256=sha256(pixels),
    )


def pack_nibbles(pixels, width, height):
    """Row-major 4bpp, the left pixel in the low half."""
    packed = bytearray()
    for y in range(height):
        for x in range(0, width, 2):
            right = pixels[y * width + x + 1] if x + 1 < width else 0
            packed.append(pixels[y * width + x] | right << 4)
    return packed


def enemy_picture(files, origin):
    """A DS enemy picture at its own size, cut to the page's picture and trimmed of empty edges."""
    preview = sprite_preview(*files)
    width, height, pixels = preview["width"], preview["height"], preview["pixels"]
    image = Image.frombytes("L", (width, height), pixels)
    left, top = origin or (None, None)
    shown_width, shown_height = min(width, PICTURE_WIDTH), min(height, PICTURE_HEIGHT)
    left = (width - shown_width) // 2 if left is None else left
    top = (height - shown_height) // 2 if top is None else top
    image = image.crop((left, top, left + shown_width, top + shown_height))
    image = image.crop(image.getbbox())
    raw = pack_nibbles(image.tobytes(), *image.size)
    return dict(
        width=image.width,
        height=image.height,
        palette=list(struct.unpack("<16H", preview["palette"])),
        data=deflate_packet(raw),
        raw_sha256=sha256(raw),
    )


def convert_bitmap(image: Image.Image, max_width=192, max_height=128):
    image = image.copy()
    image.thumbnail((max_width, max_height), Image.Resampling.LANCZOS)
    image = image.quantize(colors=16, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    width, height = image.size
    packed = pack_nibbles(image.tobytes(), width, height)
    palette = gba_palette(image, 16)
    encoded = deflate_packet(packed)
    return dict(
        width=width, height=height, palette=palette, data=encoded, raw_sha256=sha256(packed)
    )


def generate(out=ROOT / "build/generated/extras_content_assets.c"):
    root = ROOT / "build/generated/nds"
    fs = json.loads((root / "filesystem.json").read_text())
    inventory = {r["path"]: r for r in fs}
    manifest = json.loads((root / "manifest.json").read_text())
    if manifest["source"]["sha256"] != ROM_SHA256:
        raise ValueError("Unexpected DS source")
    overlay = (ROOT / "build/re/nds/overlay_09-decoded.bin").read_bytes()
    if sha256(overlay) != "36a1669b3935acdad9fa81233e1c9acb84c5e721fad08bfe592b63f57b3cebad":
        raise ValueError("Unexpected Extras overlay")

    def pairs(address, count):
        result = []
        for i in range(count):
            row = []
            for ptr in struct.unpack_from("<II", overlay, address - 0x021216E0 + i * 8):
                offset = ptr - 0x021216E0
                if not 0 <= offset < len(overlay):
                    raise ValueError("Extras asset pointer outside overlay")
                row.append(
                    overlay[offset : overlay.index(0, offset)].decode("ascii").removeprefix("/")
                )
            if not row[0].endswith("_ncg.bin") or row[1] != row[0].replace("_ncg.bin", "_ncl.bin"):
                raise ValueError("Unsupported Extras asset pair")
            result.append(row[0].removesuffix("_ncg.bin"))
        return result

    def message(name):
        return json.loads((root / "messages" / f"{name}.json").read_text())["rows"]

    def source(path):
        data = (root / "nitrofs" / path).read_bytes()
        if sha256(data) != inventory[path]["sha256"]:
            raise ValueError("Source identity mismatch: " + path)
        return data

    def c_string(s):
        return extras_text.c_string(extras_text.label(s))

    lines = [
        "/* Generated native DS Extras presentation assets. */",
        '#include "extras_content_assets.h"',
    ]
    snes = read_rom()
    catalog = {
        "source_rom_sha256": ROM_SHA256,
        "snes_rom_sha256": sha256(snes),
        "art": [],
        "skills": [],
        "enemies": [],
        "atlas": [],
        "visits": [],
    }
    total = 0
    blobs = {}
    palettes = {}

    def store(name, b):
        """A converted picture's C initializer; equal data and palettes are stored once."""
        nonlocal total
        key = sha256(b["data"])
        palette_key = tuple(b["palette"])
        if key not in blobs:
            blobs[key] = name + "_data"
            lines.append(
                f"static const uint8_t {blobs[key]}[] __attribute__((aligned(4))) = "
                + "{"
                + ",".join(map(str, b["data"]))
                + "};"
            )
            total += len(b["data"])
        if palette_key not in palettes:
            palettes[palette_key] = name + "_palette"
            lines.append(
                f"static const uint16_t {palettes[palette_key]}[] = "
                + "{"
                + ",".join(map(str, b["palette"]))
                + "};"
            )
            total += 2 * len(b["palette"])
        record = {k: v for k, v in b.items() if k not in ("data", "palette")}
        record.update(packed_bytes=len(b["data"]), packed_sha256=sha256(b["data"]))
        return (
            "{" + f"{blobs[key]},{palettes[palette_key]},{b['width']},{b['height']}" + "}",
            record,
        )

    def bitmap(name, path, width, convert, palette_path=None, crop=None, virtual_footer=False):
        palette_path = palette_path or path + "_ncl.bin"
        graphic = source(path + "_ncg.bin")
        palette = source(palette_path)
        image = ncg_image(graphic, palette, width, allow_blank_tail=crop is not None)
        if crop:
            if virtual_footer:
                crop = (min(crop[0], image.width), min(crop[1], image.height))
            if crop[0] > image.width or crop[1] > image.height:
                raise ValueError("Atlas crop exceeds source image")
            image = image.crop((0, 0, *crop))
        reference, record = store(name, convert(image))
        record.update(
            source_graphic=inventory[path + "_ncg.bin"],
            source_palette=inventory[palette_path],
            source_width=width,
        )
        return reference, record

    # The Art Gallery is deliberately omitted from this cartridge by design.
    # Its source tables remain in extraction data.
    skills = []
    for tech_index, path in enumerate(pairs(0x021522BC, 116)):
        stem = Path(path).name
        group, index = map(int, stem.split("_"))
        b, r = bitmap("skill_" + stem, path, 144, convert_picture)
        r.update(source_group=group, source_index=index, tech_id=tech_index + 1)
        catalog["skills"].append(r)
        skills.append(b)
    if len(skills) != 116:
        raise ValueError("Unexpected Dojo screenshot count")
    lines.append("const CtExtraBitmap ct_extras_skill_bitmaps[116] = {" + ",".join(skills) + "};")
    portraits = []
    for number, origin in sorted(ENEMY_PICTURES.items()):
        paths = [f"menu/obj/mon_{number}.{kind}" for kind in ("NCGR", "NCER", "NCLR")]
        b, r = store(
            f"enemy_{number}", enemy_picture([unpack_lz10(source(path)) for path in paths], origin)
        )
        r.update(enemy_id=number - ENEMY_FILE_BASE, sources=[inventory[path] for path in paths])
        catalog["enemies"].append(r)
        portraits += [
            f"{{{b},{enemy}}}"
            for enemy in (number - ENEMY_FILE_BASE, *SHARED_PICTURES.get(number, ()))
        ]
    lines.append(
        f"const CtExtraEnemyBitmap ct_extras_enemy_bitmaps[{len(portraits)}] = "
        + "{"
        + ",".join(portraits)
        + "};"
    )
    lines.append(f"const unsigned ct_extras_enemy_bitmap_count={len(portraits)};")
    # ex_illust rows 30-39 caption the movies by DS movie number.
    captions = message("ex_illust")
    lines.append(
        f"const CtExtrasEntry ct_extras_theater[{len(MOVIE_ORDER)}] = {{"
        + ",".join(
            "{" + c_string(captions[30 + number]["text"]) + f',"",{number}' + "}"
            for number in MOVIE_ORDER
        )
        + "};"
    )
    lines.append(f"const unsigned ct_extras_theater_count={len(MOVIE_ORDER)};")
    names, descriptions = message("tech"), message("tec_mes")
    lines.append(
        "const CtExtrasEntry ct_extras_dojo[116] = {"
        + ",".join(
            "{"
            + extras_text.c_string(dojo_name(names[i]["text"]))
            + ","
            + extras_text.c_string(dojo_page(snes, i, descriptions[i]["text"]))
            + ","
            + str(i - 1)
            + "}"
            for i in range(1, 117)
        )
        + "};"
    )
    lines.append("const unsigned ct_extras_dojo_count=116;")
    maps = []
    map_names = message("map")
    legacy = message("ex_item")
    items = message("item")
    arm9 = (ROOT / "build/re/nds/arm9-decoded.bin").read_bytes()
    from nds_program import ARM9_DECODED_SHA256

    if sha256(arm9) != ARM9_DECODED_SHA256:
        raise ValueError("Unexpected scene table source")
    atlas_rows = atlas_records(overlay)
    place_names = atlas_place_names(overlay, atlas_rows)
    from collections import Counter

    chests = better_chests()
    # The field-room list keeps the rooms that hold a treasure. The DS also shows
    # the empty ones, because its overview is walked from room to room.
    listed = [r for r in atlas_rows if r["visible"] and r["geometry"]["kind"] == 1]
    if len(listed) != 482:
        raise ValueError("Changed reachable native field-map catalog")
    listed = [r for r in listed if r["points"]]
    room_counts = Counter((r["era"], place_names[r["geometry"]["index"]]) for r in listed)
    room_ordinals = Counter()
    drawn = {}
    for row in listed:
        g = row["geometry"]
        index = g["index"]
        asset = row["asset_id"]
        variant = row["variant"]
        base = f"menu/Extra/treasure/{asset:03d}"
        path = base + (f"_{variant}" if variant else "")
        b, r = bitmap(
            f"atlas_{index}",
            path,
            g["source_pixel_width"],
            lambda image: convert_bitmap(image, ATLAS_WIDTH, ATLAS_HEIGHT),
            palette_path=base + "_ncl.bin",
            crop=(g["width"], g["height"]),
            virtual_footer=True,
        )
        raw = unpack_lz10(source(path + "_ncg.bin"))
        tile_count = struct.unpack_from("<H", raw, 4)[0]
        actual_height = (
            (tile_count + g["source_pixel_width"] // 8 - 1) // (g["source_pixel_width"] // 8)
        ) * 8
        width = min(g["width"], g["source_pixel_width"])
        height = min(g["height"], actual_height)
        name_index = place_names.get(index)
        name = map_names[name_index]["text"] if name_index is not None else f"Map {index}"
        # The GBA uses a flat field-room list instead of DS overview links.
        # Number rooms in their source record order to distinguish each row.
        room_key = (row["era"], name_index)
        room_ordinals[room_key] += 1
        if room_counts[room_key] > 1:
            name += f" ({room_ordinals[room_key]})"
        points = []
        for p in row["points"]:
            label = atlas_point_label(
                index, port_point(row["caption_scene"], p, chests), legacy, items
            )
            points.append(
                "{" + ",".join(str(p[k]) for k in ("x", "y")) + "," + c_string(label) + "}"
            )
            p["label"] = label
        ref = f"atlas_{index}_points" if points else "0"
        if points:
            lines.append(
                "static const CtExtraAtlasPoint " + ref + "[] = {" + ",".join(points) + "};"
            )
        entry = "{" + c_string(name) + ',"",' + str(index) + "}"
        drawn[index] = (b, width, height, row["points"])
        maps.append(
            "{"
            + entry
            + ","
            + b
            + ","
            + ref
            + f",{width},{height},{len(points)},{row['era']}"
            + "}"
        )
        r.update(
            source_record=row,
            effective_width=width,
            effective_height=height,
            name=name,
            name_text_index=name_index,
        )
        catalog["atlas"].append(r)
    for number, (room, index, points) in enumerate(visit_rows(snes, items)):
        picture, width, height, shown = drawn[index]
        ref = f"atlas_visit_{number}_points"
        marks = [f"{{{shown[at]['x']},{shown[at]['y']},{c_string(name)}}}" for at, name in points]
        lines.append(f"static const CtExtraAtlasPoint {ref}[] = {{" + ",".join(marks) + "};")
        maps.append(
            f'{{{{{c_string(room["place"])},"",{index}}},{picture},{ref},'
            f"{width},{height},{len(points)},{VISIT_ERA}}}"
        )
        catalog["visits"].append(
            dict(name=room["place"], map=index, points=[dict(point=p, label=n) for p, n in points])
        )
    lines.append("const CtExtraAtlasMap ct_extras_atlas_maps[] = {" + ",".join(maps) + "};")
    lines.append(f"const unsigned ct_extras_atlas_count={len(maps)};")
    lines.append(
        "const char *const ct_extras_atlas_eras[8] = {"
        + ",".join(c_string(r["text"]) for r in message("extra")[42:50])
        + "};"
    )
    out = Path(out)
    out.parent.mkdir(parents=True, exist_ok=True)
    temporary = out.with_suffix(out.suffix + ".tmp")
    temporary.write_text("\n".join(lines) + "\n", encoding="ascii")
    temporary.replace(out)
    catalog["native_bitmap_bytes"] = total
    catalog["limitations"] = [
        "Dojo screenshots are cut to the picture beside the page; field maps are reduced to the native display.",
        "Dojo image ordering follows native overlay pointer table021522BC.",
        "The Art Gallery is omitted by design; discovery metadata is retained for DS-compatible Atlas predicates.",
        "The GBA Atlas presents the reachable field maps that hold a treasure as era lists instead of DS world-overview navigation.",
        "Native0213C2A0 clamps visible map height to source tile rows; oversized geometry does not create invented image rows.",
    ]
    write_json(root / "extras-content-assets.json", catalog)
    return dict(
        skills=len(skills), enemies=len(portraits), atlas=len(maps), native_bitmap_bytes=total
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--out", type=Path, default=ROOT / "build/generated/extras_content_assets.c"
    )
    print(json.dumps(generate(parser.parse_args().out)))
