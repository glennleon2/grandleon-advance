"""Source-bound DS Extras unlock rules and image bindings.

The source checks are presentation/discovery rules, not replacements for
original SNES battle, inventory or ending-selection mechanics.
"""

import json
import struct
from extract_nds_assets import ROOT, sha256, write_json
from nds_program import ARM9_DECODED_SHA256

OVERLAY_BASE = 0x021216E0
OVERLAY_SHA256 = "36a1669b3935acdad9fa81233e1c9acb84c5e721fad08bfe592b63f57b3cebad"
MOVIE_ORDER = [0, 3, 4, 5, 6, 7, 8, 9, 1, 2]
ATLAS_RULES = [
    dict(era=0, label="Prehistory", enemies_all=[154, 188]),
    dict(era=1, label="Antiquity", enemies_any=[250], gallery_any=[6]),
    dict(era=2, label="Middle Ages", enemies_all=[168, 58, 189], items_all=[66]),
    dict(era=3, label="Present", items_all=[85, 222]),
    dict(era=4, label="Future", enemies_all=[190], items_all=[238]),
    dict(era=5, label="End of Time", enemies_all=[239]),
    dict(era=6, label="Black Omen", enemies_all=[176]),
    dict(era=7, label="Bonus Areas", enemies_all=[296]),
]


def _u32(data, address):
    return struct.unpack_from("<I", data, address - OVERLAY_BASE)[0]


def image_pairs(data, address, count):
    result = []
    for index in range(count):
        pair = []
        for pointer in struct.unpack_from("<II", data, address - OVERLAY_BASE + index * 8):
            offset = pointer - OVERLAY_BASE
            if not 0 <= offset < len(data):
                raise ValueError("Image pointer escapes overlay")
            pair.append(data[offset : data.index(0, offset)].decode("ascii").lstrip("/"))
        result.append(dict(index=index, ncg=pair[0], ncl=pair[1]))
    return result


def atlas_geometry(data, count=523):
    """Reader 02138EDC: variable records with three bounded child arrays."""
    position = 0x02141BB4 - OVERLAY_BASE
    result = []
    for index in range(count):
        start = position
        kind, world_class, width, height, blocks, count_a = struct.unpack_from(
            "<6h", data, position
        )
        if not (0 <= count_a <= 32 and 0 < blocks <= 8):
            raise ValueError("Invalid native atlas geometry header")
        position += 12 + count_a * 8
        count_b = struct.unpack_from("<h", data, position)[0]
        if not 0 <= count_b <= 20:
            raise ValueError("Invalid atlas B child count")
        position += 2 + count_b * 12
        count_c = struct.unpack_from("<h", data, position)[0]
        if not 0 <= count_c <= 20:
            raise ValueError("Invalid atlas C child count")
        position += 2 + count_c * 12
        result.append(
            dict(
                index=index,
                source_address=OVERLAY_BASE + start,
                kind=kind,
                world_class=world_class,
                width=width if kind == 1 else width * 8,
                height=height if kind == 1 else height * 8,
                source_pixel_width=blocks * 128,
                child_counts=[count_a, count_b, count_c],
            )
        )
    return result


def atlas_unlocks(enemies, items, gallery):
    enemies, items, gallery = map(set, (enemies, items, gallery))
    mask = 0
    for row in ATLAS_RULES:
        if not all(i in enemies for i in row.get("enemies_all", [])):
            continue
        if not all(i in items for i in row.get("items_all", [])):
            continue
        if "enemies_any" in row and not (
            enemies.intersection(row["enemies_any"])
            or gallery.intersection(row.get("gallery_any", []))
        ):
            continue
        mask |= 1 << row["era"]
    return mask


def atlas_navigation(data, geometry):
    """Native era selector, world-root lookup and map-exit graph."""
    classes = list(struct.unpack_from("<8H", data, 0x02149CC4 - OVERLAY_BASE))
    roots = list(struct.unpack_from("<15H", data, 0x02141B94 - OVERLAY_BASE))
    if classes != [0, 1, 4, 5, 6, 7, 8, 9]:
        raise ValueError("Changed era selector table")
    links = []
    for row in geometry:
        position = row["source_address"] - OVERLAY_BASE + 12
        a, b, c = row["child_counts"]
        position += a * 8 + 2
        exits = []
        for count in (b, c):
            for i in range(count):
                kind, target, x, y, tx, ty = struct.unpack_from("<6h", data, position + i * 12)
                if kind:
                    if not 0 <= target < len(geometry):
                        raise ValueError("Map link escapes atlas catalog")
                    exits.append(
                        dict(kind=kind, target=target, x=x, y=y, arrival_x=tx, arrival_y=ty)
                    )
            position += count * 12 + 2
        links.append(exits)

    def reachable(start):
        seen = set()
        pending = list(start)
        while pending:
            node = pending.pop()
            if node in seen:
                continue
            seen.add(node)
            pending.extend(link["target"] for link in links[node])
        return sorted(seen)

    visible = reachable(roots)
    return dict(
        era_classes=classes,
        world_roots=roots,
        era_roots=[roots[c] for c in classes],
        links=links,
        reachable_from_all_world_roots=visible,
        unreachable_from_world_roots=sorted(set(range(len(geometry))) - set(visible)),
        boundary="Reachability through native nonzero B/C map exits from all15 native world roots; no inferred filename exclusions.",
        point_labels=dict(
            coordinates="pixels; hit center=x+4,y+4",
            kinds_1_2_original="For atlas index<=383, source_index selects ex_item.msg",
            kinds_1_2_bonus="For atlas index>383, packed DS item ID maps to itemname.msg;4021->ex_item248 and4022->ex_item249",
            kind_3="Gold amount in source_index; values>9999 render ex_item252 (100,000 G)",
            source_consumer=0x0213C6E8,
        ),
    )


def completion_gallery(existing):
    result = set(existing) | set(range(16, 23))
    if 15 in existing:
        result.update(range(23, 31))
    result.add(15)
    return result


def extract():
    re = ROOT / "build/re/nds"
    data = (re / "overlay_09-decoded.bin").read_bytes()
    arm9 = (re / "arm9-decoded.bin").read_bytes()
    if sha256(data) != OVERLAY_SHA256 or sha256(arm9) != ARM9_DECODED_SHA256:
        raise ValueError("Unexpected source program identity")
    movie_table = _u32(data, 0x0212706C)
    movie_order = list(struct.unpack_from("<10I", data, movie_table - OVERLAY_BASE))
    if movie_order != MOVIE_ORDER:
        raise ValueError("Changed native movie binding")
    geometry = atlas_geometry(data)
    result = dict(
        schema_version=1,
        authority="Static original DS program bytes and generated Ghidra ARM listings",
        sources=dict(arm9=ARM9_DECODED_SHA256, overlay09=OVERLAY_SHA256),
        access=dict(
            title="Extras after first saved file; select occupied save",
            field=["Bestiary"],
            settings=[],
            locked_home_label="??? (extra.msg row17; unlocked uses9+section)",
        ),
        flags=dict(
            movies=dict(offset=0x2486, bytes=2),
            gallery=dict(offset=0x2488, bytes=4),
            techs=dict(offset=0x2495, bytes=15),
            atlas_eras=dict(offset=0x24D2, bytes=1),
        ),
        section_enabled=dict(
            Theater="Intro movie0 registered when Extras opens",
            Art_Gallery="Any of gallery0..29",
            Music_Box="Any of music0..68",
            Dojo="Any of tech0..115",
            Bestiary="Any of the246 display records",
            Item_Encyclopedia="Any item0..346",
            Ending_Log="Any ending0..12",
            Treasure_Atlas="Any of8 era bits",
        ),
        movie_order=movie_order,
        movie_table=movie_table,
        ending_movie_grants={"0": 1, "12": 2},
        gallery=dict(
            count=30,
            first_join="Set bit equal to character ID0..6",
            completion=dict(
                always=list(range(16, 23)) + [15], if_bit15_already_set=list(range(23, 31))
            ),
            thresholds=[
                dict(bit=7, catalog="music", total=69, percent=30),
                dict(bit=11, catalog="music", total=69, percent=60),
                dict(bit=9, catalog="techs", total=116, percent=30),
                dict(bit=13, catalog="techs", total=116, percent=60),
                dict(bit=8, catalog="bestiary", total=246, percent=30, movie_bit=4),
                dict(bit=12, catalog="bestiary", total=246, percent=60),
                dict(bit=10, catalog="items", total=347, percent=30, movie_bit=7),
                dict(bit=14, catalog="items", total=347, percent=60, movie_bit=8),
            ],
            comparison="count*100 >= total*percent; bestiary rounds only values greater than99percent upward before integer conversion",
        ),
        atlas_rules=ATLAS_RULES,
        art_images=image_pairs(data, 0x0214EF30, 30),
        tech_images=image_pairs(data, 0x021522BC, 116),
        atlas_geometry=geometry,
        atlas_navigation=atlas_navigation(data, geometry),
        listings=[
            "extras-unlocks-menu.txt",
            "extras-unlock-arm9.txt",
            "extras-unlock-arm9-more.txt",
            "extras-unlock-register-full.txt",
            "extras-ending-unlocks.txt",
            "extras-image-loaders.txt",
            "extras-atlas-records.txt",
            "extras-atlas-era-lists.txt",
            "extras-atlas-routing.txt",
        ],
        limitations=[
            "Native REA ARM analysis is unavailable on this Windows provider; source-bound bundled Ghidra listings are retained instead.",
            "Gameplay movie triggers require explicit adaptation from original SNES event paths; guide assumptions are not used as executable rules.",
            "Gallery art30 is not a selectable gallery row; ex_illust text30..39 belongs to the movies.",
        ],
    )
    write_json(ROOT / "build/generated/nds/extras-unlocks.json", result)
    return result


if __name__ == "__main__":
    result = extract()
    print(
        json.dumps(
            dict(
                gallery=len(result["art_images"]),
                techs=len(result["tech_images"]),
                atlas=len(result["atlas_geometry"]),
            )
        )
    )
