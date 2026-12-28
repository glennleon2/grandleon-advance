"""Pool exact native tiles and opacity pieces without changing their pixels.

Runs after extraction, before linking. Raw arrays remain offline validation
references; section garbage collection omits them from the cartridge. Maps,
animation destinations and frame offsets keep their original numbering.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import re
import struct

from extract_assets import ROOT, c_array
from c_source import fields, initializer
from pack_bg_flips import MirrorTiles, toggle, toggle_pairs
from pack_palette_rows import PaletteRows
from pack_scene_maps import dream_tiles, pack_dream_assets, tile_ids

MARKER = "/* CTA_ROM_PACK_DATA */\n"
ORIGINAL = "/* CTA_ROM_PACK_ORIGINAL\n"
TABLES = ("CtGbaScene ct_gba_scenes", "CtGbaSprite ct_gba_sprites")
HEIGHTS = ((8, 16, 32, 64), (8, 8, 16, 32), (16, 32, 32, 64))
WIDTHS = ((8, 16, 32, 64), (16, 32, 32, 64), (8, 8, 16, 32))
SNES_SCENE_IDS = 512
# CtOpeningScene field: the property grid on extraction, a world-map marker on
# the cartridge.
WORLD_MAP_FIELD = 19
WORLD_MAP_MARKER = "ct_world_map_marker"
WORLD_MAP_DECLARATION = (
    "    /* World-only 192x128 8px-cell property nibbles; zero for field scenes. */\n"
    "    const uint8_t *world_props;",
    "    /* ct_world_map_marker for the eight world maps, 0 for field scenes.\n"
    "       The ambient engine reads world terrain from its own property blocks. */\n"
    "    const uint8_t *world_map;",
)
# Scene palettes become row numbers into ct_palette_rows (pack_palette_rows.py).
SCENE_PALETTE_FIELD = 14  # CtOpeningScene
VIDEO_PALETTE_FIELD = 1  # CtGbaScene
# CtGbaScene fields that hold screen entries, rewritten by mirror sharing
# (pack_bg_flips.py), and the animations whose destination slots stay exact.
ENTRIES_FIELD, PAIR_KEYS_FIELD, PAIR_RESULTS_FIELD = 2, 4, 5
ANIMATIONS_FIELD, SCREEN_MAPS_FIELD = 15, 17
PALETTE_DECLARATIONS = (
    (
        "    const uint16_t *palette;\n    const CtOpeningExit *exits;",
        "    /* Sixteen ct_palette_rows numbers (src/storage/palette_rows.h); 0 when absent. */\n"
        "    const uint16_t *palette_rows;\n    const CtOpeningExit *exits;",
    ),
    (
        "    const uint16_t *palette;      /* 256 BG colors: CGRAM 0..127, composites 128.. */",
        "    /* 256 BG colors as sixteen ct_palette_rows numbers: CGRAM 0..127,\n"
        "       composites 128.. */\n"
        "    const uint16_t *palette_rows;",
    ),
    (
        "extern const uint32_t ct_bg_tile_pool[],ct_obj_tile_pool[];\n",
        "extern const uint32_t ct_bg_tile_pool[],ct_obj_tile_pool[];\n"
        "/* The distinct 16-colour rows of every scene palette. */\n"
        "extern const uint16_t ct_palette_rows[][16];\n",
    ),
)


def overlap_lists(lists):
    """Lay halfword lists over each other; return each one's start and the shared array.

    A list found inside the array is not stored again, and a new one begins on
    the longest end of the array that matches its own beginning.
    """
    stored = bytearray()
    starts = {}
    for values in sorted(set(lists), key=lambda values: (-len(values), values)):
        raw = struct.pack(f"<{len(values)}H", *values)
        at = stored.find(raw)
        while at & 1 and at >= 0:
            at = stored.find(raw, at + 1)
        if at < 0:
            shared = next(n for n in range(len(raw), -1, -2) if stored.endswith(raw[:n]))
            at = len(stored) - shared
            stored += raw[shared:]
        starts[values] = at // 2
    shared_array = struct.unpack(f"<{len(stored) // 2}H", stored)
    if any(shared_array[at : at + len(values)] != values for values, at in starts.items()):
        raise ValueError("A shared list changed")
    return [starts[values] for values in lists], shared_array


def check_opacity(words, tile_start, piece_start, pieces, masks, name):
    """Verify every opacity row and return local bounds and immutable row masks."""
    bounds = [(1, 0, 0, 0)] * (len(pieces) // 6)
    opacity = [()] * len(bounds)
    for frame in range(len(piece_start) - 1):
        for at in range(piece_start[frame] * 6, piece_start[frame + 1] * 6, 6):
            _, _, attr, tile, mask, _ = pieces[at : at + 6]
            width = WIDTHS[(attr >> 2) & 3][attr & 3]
            height = HEIGHTS[(attr >> 2) & 3][attr & 3]
            base = tile_start[frame] + tile
            columns, first, last = 0, height, 0
            raster = []
            for y in range(height):
                derived = 0
                for x in range(width):
                    cell = base + (y >> 3) * (width >> 3) + (x >> 3)
                    if (words[cell * 8 + (y & 7)] >> ((x & 7) * 4)) & 15:
                        derived |= 1 << x
                stored = masks[mask + y * 2] | masks[mask + y * 2 + 1] << 32
                if derived != stored:
                    raise ValueError(
                        f"Opacity of {name} frame {frame} row {y} differs from its pixels"
                    )
                raster.append((derived & 0xFFFFFFFF, derived >> 32))
                if derived:
                    columns |= derived
                    first = min(first, y)
                    last = y
            if columns:
                bounds[at // 6] = (
                    (columns & -columns).bit_length() - 1,
                    columns.bit_length() - 1,
                    first,
                    last,
                )
            opacity[at // 6] = tuple(raster)
    return bounds, opacity


def table(source, declaration):
    start = source.index("const " + declaration + "[")
    body = source.index("{", start)
    end = source.index("\n};", body) + 3
    rows = [fields(line) for line in source[body + 1 : end - 3].splitlines() if line.strip()]
    return start, end, source[start : body + 1], rows


def scene_indices(rows):
    """Index the native scene table by its nine-bit SNES scene ID."""
    missing = len(rows)
    indices = [missing] * SNES_SCENE_IDS
    for slot, row in enumerate(rows):
        scene = int(row[0])
        if scene < 0 or scene >= SNES_SCENE_IDS or indices[scene] != missing:
            raise ValueError(f"Invalid or duplicate native scene ID {scene}")
        indices[scene] = slot
    return c_array("ct_opening_scene_indices", "uint16_t", f"[{len(indices)}]", indices)


def added_actors(directory):
    """The actors that join the original ones: the DS's, then the 1999 A.D. outfits."""
    joined = {}
    for name in ("dream_sprite_native.json", "visit_sprite_native.json"):
        path = directory / name
        if path.exists():
            for key, rows in json.loads(path.read_text()).items():
                joined.setdefault(key, []).extend(rows)
    return joined


def pack(directory):
    directory = Path(directory)
    path = directory / "opening_assets.c"
    source = path.read_text()
    if MARKER in source:
        originals = json.loads(source.split(ORIGINAL, 1)[1].split("\n*/", 1)[0])
        source = source.split(MARKER, 1)[0]
        for declaration, original in originals.items():
            try:
                start, end, _, _ = table(source, declaration)
                source = source[:start] + original + source[end:]
            except ValueError:
                source += "\n" + original + "\n"
    bonus = added_actors(directory)
    bonus_source = "\n".join(bonus["definitions"]) + "\n" if bonus else ""
    raw_source = source + "\n" + bonus_source
    declarations = {
        m[2]: (m.start(), m.end(), m[1])
        for m in re.finditer(
            r"(?:static )?const (uint(?:8|16|32)_t|CtGbaPiece) (\w+)\[[^\n]*?=\s*\{", raw_source
        )
    }
    cache = {}

    def values(name):
        if name not in cache:
            _, begin, _ = declarations[name]
            end = raw_source.index("};", begin)
            cache[name] = list(map(int, re.findall(r"\d+", raw_source[begin:end])))
        return cache[name]

    added, edits, originals, report = [], [], {}, {}
    palettes = PaletteRows()

    def palette_rows(row, field):
        if row[field] == "0":
            return
        ref, definition = palettes.numbers(values(row[field]), row[field])
        if definition:
            added.append(definition)
        row[field] = ref

    def animation_slots(ref):
        """Destination slots of one scene's tile animations."""
        if ref == "0":
            return set()
        start = raw_source.index("CtGbaAnim " + ref + "[")
        body = raw_source[raw_source.index("{", start) + 1 : raw_source.index("};", start)]
        return {
            slot
            for record in re.findall(r"\{([A-Za-z_]\w*),([A-Za-z_]\w*),", body)
            for slot in values(record[1])
        }

    mirrored_arrays, mirrored_tables, mirrored_scenes = {}, {}, {}

    def mirrored(ref, c_type, numbers, index, flips):
        key = c_type, tuple(numbers)
        if key not in mirrored_arrays:
            name = f"{ref}_mirrored_{index}"
            mirrored_arrays[key] = name
            mirrored_tables[name] = dict(
                original=ref, flips={str(slot): flip for slot, flip in sorted(flips.items())}
            )
            added.append(c_array(name, c_type, f"[{len(numbers)}]", numbers))
        return mirrored_arrays[key]

    def mirror_entries(row, index, flips):
        """Toggle the flip bits of every screen entry naming a mirrored slot."""
        mirrored_scenes[str(index)] = {str(slot): flip for slot, flip in sorted(flips.items())}
        row[ENTRIES_FIELD] = initializer(
            ref
            if ref == "0"
            else mirrored(ref, "uint16_t", toggle(values(ref), flips), index, flips)
            for ref in fields(row[ENTRIES_FIELD])
        )
        if row[PAIR_KEYS_FIELD] != "0":
            keys, results = toggle_pairs(
                values(row[PAIR_KEYS_FIELD]), values(row[PAIR_RESULTS_FIELD]), flips
            )
            row[PAIR_KEYS_FIELD] = mirrored(row[PAIR_KEYS_FIELD], "uint32_t", keys, index, flips)
            row[PAIR_RESULTS_FIELD] = mirrored(
                row[PAIR_RESULTS_FIELD], "uint16_t", results, index, flips
            )
        row[SCREEN_MAPS_FIELD] = initializer(
            ref
            if ref == "0"
            else mirrored(ref, "uint16_t", toggle(values(ref), flips), index, flips)
            for ref in fields(row[SCREEN_MAPS_FIELD])
        )

    # Index zero belongs to pieces whose opacity changes at runtime.
    opacity_ids = {}
    opacity_rows = {(0, 0): 0}
    opacity_lists = [()]
    extent_rows = [(0, 0, 0, 0)]
    for kind, declaration in zip(("bg", "obj"), TABLES):
        start, end, prefix, rows = table(source, declaration)
        originals[declaration] = source[start:end]
        if kind == "obj" and bonus:
            rows.extend(fields(row) for row in bonus["gba"])
            sprite_count = len(rows)
        pool, lookup, bank_refs, banks, raw_size, index_size = [], {}, [], {}, 0, 0
        pool_name = f"ct_{kind}_tile_pool"
        mask_before = mask_after = 0
        piece_cache, piece_banks, raw_masks = {}, {}, set()
        if kind == "bg":
            mirrors = MirrorTiles(pool, lookup, dream_tiles(directory))
        for index, row in enumerate(rows):
            raw_ref = row[0]
            words = values(raw_ref)
            flips = {}
            if kind == "bg":
                ids, flips = mirrors.scene_ids(words, animation_slots(row[ANIMATIONS_FIELD]) | {0})
            else:
                ids = tile_ids(words, pool, lookup)
            key = tuple(ids)
            if key not in banks:
                ref = f"ct_{kind}_tile_ids_{index}"
                added.append(c_array(ref, "uint16_t", f"[{len(ids)}]", ids))
                banks[key] = ref
                raw_size += len(words) * 4
                index_size += len(ids) * 2
            bank_refs.append(banks[key])
            row[0] = pool_name
            if kind == "bg":
                palette_rows(row, VIDEO_PALETTE_FIELD)
                if flips:
                    mirror_entries(row, index, flips)
            if kind == "obj":
                pieces_ref, masks_ref = row[3], row[5]
                piece_values = values(pieces_ref)
                if len(piece_values) % 6:
                    raise ValueError("Invalid OBJ pieces: " + pieces_ref)
                if masks_ref not in raw_masks:
                    mask_before += len(values(masks_ref)) * 4
                    raw_masks.add(masks_ref)
                geometry = raw_ref, row[1], row[2], pieces_ref, masks_ref
                if geometry not in piece_cache:
                    bounds, opacity = check_opacity(
                        words,
                        values(row[1]),
                        values(row[2]),
                        piece_values,
                        values(masks_ref),
                        pieces_ref,
                    )
                    pieces = []
                    for at, extent in enumerate(bounds):
                        raster = opacity[at]
                        if raster not in opacity_ids:
                            opacity_ids[raster] = len(extent_rows)
                            extent_rows.append(extent)
                            opacity_lists.append(
                                tuple(
                                    opacity_rows.setdefault(pair, len(opacity_rows))
                                    for pair in raster
                                )
                            )
                        extent_id = opacity_ids[raster]
                        start_piece = at * 6
                        pieces.append(
                            initializer(
                                map(
                                    str,
                                    piece_values[start_piece : start_piece + 4]
                                    + [extent_id, piece_values[start_piece + 5]],
                                )
                            )
                        )
                    piece_key = tuple(pieces)
                    if piece_key not in piece_banks:
                        piece_banks[piece_key] = f"ct_obj_pieces_{index}_pooled"
                        added.append(
                            "static const CtGbaPiece "
                            + piece_banks[piece_key]
                            + "[] = {"
                            + ",".join(pieces)
                            + "};\n"
                        )
                    piece_cache[geometry] = piece_banks[piece_key]
                row[3], row[5] = piece_cache[geometry], "0"
        primary_bytes = len(pool) * 4
        if kind == "bg":
            report["bg_mirrors"] = mirrors.report()
            (directory / "bg-mirror-tables.json").write_text(
                json.dumps(dict(tables=mirrored_tables, scenes=mirrored_scenes), indent=2) + "\n"
            )
            report["dream_storage"] = pack_dream_assets(directory, pool, lookup, palettes)
        added.append(c_array(pool_name, "uint32_t", f"[{len(pool)}]", pool))
        added.append(
            "const uint16_t *const ct_"
            + kind
            + "_tile_indices[] = {"
            + ",".join(bank_refs)
            + "};\n"
        )
        edits.append(
            (
                start,
                end,
                prefix + "\n" + "".join("    " + initializer(row) + ",\n" for row in rows) + "};",
            )
        )
        report[kind] = dict(
            banks=len(rows),
            unique_tiles=len(lookup),
            linked_tiles=len(pool) // 8,
            raw_tile_bytes=raw_size,
            pool_bytes=primary_bytes,
            linked_pool_bytes=len(pool) * 4,
            index_bytes=index_size + len(rows) * 4,
            mask_bytes_before=mask_before,
            mask_bytes_after=mask_after,
        )
    declaration = "CtOpeningScene ct_opening_scenes"
    start, end, prefix, rows = table(source, declaration)
    index_source = scene_indices(rows)
    originals[declaration] = source[start:end]
    collision_refs = set()
    added.append(f"const uint8_t {WORLD_MAP_MARKER}[1] = {{1}};\n")
    for row in rows:
        if row[27] == "0" and row[WORLD_MAP_FIELD] == "0":
            raise ValueError("Field has no packed collision properties")
        collision_refs.update(ref for ref in row[10:14] if ref != "0")
        row[10:14] = ["0"] * 4
        palette_rows(row, SCENE_PALETTE_FIELD)
        # The world maps' 192x128 property grids stay offline references: the
        # cartridge reads terrain from the world ambient engine's property
        # blocks and only needs to know that a scene is a world map.
        row[WORLD_MAP_FIELD] = "0" if row[WORLD_MAP_FIELD] == "0" else WORLD_MAP_MARKER
    report["collision_bytes_removed"] = sum(len(values(ref)) for ref in collision_refs)
    edits.append(
        (
            start,
            end,
            prefix + "\n" + "".join("    " + initializer(row) + ",\n" for row in rows) + "};",
        )
    )
    if len(extent_rows) > 1 << 16 or len(opacity_rows) > 1 << 16:
        raise ValueError("Native OBJ opacity dictionary exceeds 16-bit indices")
    opacity_offsets, opacity_indices = overlap_lists(opacity_lists)
    extent_source = "const uint8_t ct_obj_piece_extents[][4] = {\n    "
    extent_source += (
        ",\n    ".join(initializer(map(str, extent)) for extent in extent_rows) + "\n};\n"
    )
    added.append(extent_source)
    report["obj"]["extent_bytes"] = len(extent_rows) * 4
    added.append(
        c_array(
            "ct_obj_piece_opacity_start", "uint32_t", f"[{len(opacity_offsets)}]", opacity_offsets
        )
    )
    added.append(
        c_array(
            "ct_obj_piece_opacity_rows", "uint16_t", f"[{len(opacity_indices)}]", opacity_indices
        )
    )
    added.append(
        c_array(
            "ct_obj_opacity_rows",
            "uint32_t",
            f"[{len(opacity_rows) * 2}]",
            [word for pair in opacity_rows for word in pair],
        )
    )
    report["obj"]["opacity_records"] = len(opacity_ids)
    report["obj"]["opacity_rows"] = len(opacity_rows)
    report["obj"]["mask_bytes_after"] = (
        len(opacity_offsets) * 4 + len(opacity_indices) * 2 + len(opacity_rows) * 8
    )
    added.append(palettes.table())
    report["palette_rows"] = palettes.report()
    if bonus:
        declaration = "CtOpeningSprite ct_opening_sprites"
        start, end, prefix, rows = table(source, declaration)
        originals[declaration] = source[start:end]
        rows.extend(fields(row) for row in bonus["opening"])
        if len(rows) != sprite_count:
            raise ValueError("Native and field actor catalogues differ")
        edits.append(
            (
                start,
                end,
                prefix + "\n" + "".join("    " + initializer(row) + ",\n" for row in rows) + "};",
            )
        )
    for start, end, replacement in sorted(edits, reverse=True):
        source = source[:start] + source[end:]
    # Define packed arrays before the runtime tables that reference them.
    source = (
        source.rstrip()
        + "\n"
        + MARKER
        + bonus_source
        + "".join(added)
        + "".join(edit[2] + "\n" for edit in edits)
        + ORIGINAL
        + json.dumps(originals)
        + "\n*/\n"
    )
    path.write_text(source)
    # Keep the large decoded raster oracles available to asset tests, but do
    # not make the 32-bit ARM compiler parse them. Follow initializer references
    # from the exported API; the linker still collects unused exported roots.
    runtime = source.split(ORIGINAL, 1)[0]
    if bonus:
        runtime = '#include "dream_sprite_assets.h"\n' + runtime
        runtime = re.sub(
            r"(const uint16_t ct_opening_sprite_count = )\d+", rf"\g<1>{sprite_count}", runtime
        )
    arrays = {}
    for match in re.finditer(r"^(?:static )?const [^\n=]+?\b(\w+)\[[^\n=]*=\s*\{", runtime, re.M):
        end = runtime.index(";", match.end()) + 1
        arrays[match[1]] = (match.start(), end, runtime[match.end() : end])
    header_path = directory / "opening_assets.h"
    header = header_path.read_text()
    original_header = header
    # Cached extraction headers may still declare the unpacked table type.
    if "const CtOpeningAnim *animations;" in header:
        header = header.replace(
            "    const CtOpeningAnim *animations;",
            "    /* Native offsets in ct_opening_sprites, raw steps in the DS source catalogue. */\n"
            "    const void *animations;",
        )
    header = header.replace(
        "packed table holds mask 0 and no masks array.",
        "packed table uses this slot for an immutable opacity record and has no masks array.",
    )
    header = header.replace(
        "packed table uses this slot for an opaque-bounds index and has no masks array.",
        "packed table uses this slot for an immutable opacity record and has no masks array.",
    )
    if "ct_obj_piece_opacity_start" not in header:
        header = header.replace(
            "#endif",
            "/* Shared immutable OBJ opacity records, local scanline IDs and 64-bit rows. */\n"
            "extern const uint32_t ct_obj_piece_opacity_start[],ct_obj_opacity_rows[];\n"
            "extern const uint16_t ct_obj_piece_opacity_rows[];\n#endif",
        )
    header = header.replace(*WORLD_MAP_DECLARATION)
    for old, new in PALETTE_DECLARATIONS:
        if new not in header:
            header = header.replace(old, new)
    if header != original_header:
        header_path.write_text(header)
    pending = set(re.findall(r"\b\w+\b", header)) & arrays.keys()
    pending.add("ct_obj_piece_extents")
    reachable = set()
    while pending:
        name = pending.pop()
        if name in reachable:
            continue
        reachable.add(name)
        pending.update((set(re.findall(r"\b\w+\b", arrays[name][2])) & arrays.keys()) - reachable)
    chunks, cursor = [], 0
    for name, (start, end, _) in sorted(arrays.items(), key=lambda pair: pair[1][0]):
        if name not in reachable:
            chunks.append(runtime[cursor:start])
            cursor = end
    chunks.append(runtime[cursor:])
    runtime = "".join(chunks) + index_source
    (directory / "opening_runtime.c").write_text(runtime)
    report["runtime_arrays"] = len(reachable)
    report["offline_arrays"] = len(arrays) - len(reachable)
    report["runtime_sha256"] = hashlib.sha256(
        (directory / "opening_runtime.c").read_bytes()
    ).hexdigest()
    report["generated_sha256"] = hashlib.sha256(path.read_bytes()).hexdigest()
    report["saved_bytes"] = report["collision_bytes_removed"] + sum(
        r["raw_tile_bytes"]
        - r["pool_bytes"]
        - r["index_bytes"]
        + r["mask_bytes_before"]
        - r["mask_bytes_after"]
        for r in (report["bg"], report["obj"])
    )
    (directory / "rom-packing-manifest.json").write_text(json.dumps(report, indent=2) + "\n")
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--directory", type=Path, default=ROOT / "build/generated")
    print(json.dumps(pack(parser.parse_args().directory)))
