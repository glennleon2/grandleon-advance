"""Store field metatile maps and collision properties as LZ4 packets.

WorldState already owns one writable copy of each layer and of the collision
properties, for scripts that edit them. Packed scenes expand into those
buffers when the scene is entered (src/world/world.c), so the cartridge keeps the
maps compressed and no RAM is added.

Left unpacked, because something reads them straight from ROM:
  * overworld scenes, whose maps belong to the ambient engine;
  * layers of scenes with precomposed screen maps, which the renderer
    compares against the ROM copy to find script-edited cells;
  * maps larger than the writable buffers.

Each array keeps its name and element type; only its contents become the
packet, padded to whole elements. Runs after pack_screen_maps.py.

The DS bonus scenes arrive with a private tile bank each. Every DS tile that
the SNES background dictionary built by pack_rom_assets.py already holds uses
that copy (share_dream_tiles).

Every scene's metatile entry tables are reduced to group numbers into one
dictionary of four-entry groups (pool_entry_tables).
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import re
import struct

from extract_assets import ROOT
from pack_palette_rows import ROW_COLOURS, ROWS_NAME
from c_source import fields
import storage_codec

MARKER = "\n/* CTA_SCENE_MAP_PACKETS */\n"
MAX_CELLS = 4096  # WORLD_MAX_TILES
METHOD_LZ4 = 0x50  # CT_PACKET_LZ4
METHOD_LZ4_WORDS = 0x54  # CT_PACKET_LZ4_WORDS
LAYER_BIT = 1  # CT_SCENE_PACKED_LAYER0
SCENE_FIELDS = 30  # CtOpeningScene as extracted, before packed_maps
PROPERTIES_BIT = 8  # CT_SCENE_PACKED_PROPERTIES
TILE_WORDS = 8  # Eight 4bpp scanlines per tile
MAX_TILE_IDS = 1 << 16
ELEMENT = {"uint16_t": "H", "uint32_t": "I"}
ARRAY = r"const (uint16_t|uint32_t) %s\[[^\]]*\]([^\n=]*=\s*\{)"


def fnv1a(raw):
    value = 2166136261
    for byte in raw:
        value = ((value ^ byte) * 16777619) & 0xFFFFFFFF
    return value


def encode_words(raw, attempts=48):
    """LZ4 block whose literal runs, matches and distances are whole words.

    The block is ordinary LZ4. Because every copy starts on a word and moves
    whole words, the cartridge can expand it with a word loop in IWRAM
    (ct_storage_expand_words) instead of byte copies run from ROM.
    """
    out = bytearray()
    heads = {}

    def length_bytes(extra):
        while extra >= 255:
            out.append(255)
            extra -= 255
        out.append(extra)

    def sequence(literals, match=0, distance=0):
        token_literals = min(len(literals), 15)
        token_match = min(match - 4, 15) if match else 0
        out.append(token_literals << 4 | token_match)
        if token_literals == 15:
            length_bytes(len(literals) - 15)
        out.extend(literals)
        if match:
            out.extend(struct.pack("<H", distance))
            if token_match == 15:
                length_bytes(match - 19)

    at = anchor = 0
    while at < len(raw):
        word = raw[at : at + 4]
        best = distance = 0
        for candidate in reversed(heads.get(word, ())[-attempts:]):
            if at - candidate > 65532:
                break
            length = 4
            while (
                at + length < len(raw)
                and raw[candidate + length : candidate + length + 4]
                == raw[at + length : at + length + 4]
            ):
                length += 4
            if length > best:
                best, distance = length, at - candidate
        if not best:
            heads.setdefault(word, []).append(at)
            at += 4
            continue
        sequence(raw[anchor:at], best, distance)
        for position in range(at, at + best, 4):
            heads.setdefault(raw[position : position + 4], []).append(position)
        at += best
        anchor = at
    # The decoder finishes on a literal run, which may be empty.
    sequence(raw[anchor:])
    return bytes(out)


def packet(raw):
    """Frame an LZ4 block the way src/storage/storage_packet.c reads it."""
    if len(raw) % 4:
        block, method = storage_codec.encode(raw), METHOD_LZ4
    else:
        block, method = encode_words(raw), METHOD_LZ4_WORDS
    assert storage_codec.decode(block, len(raw)) == raw
    return storage_codec.frame_packet(block, len(raw), method)


class Source:
    """One generated C file whose numeric arrays can be replaced by name."""

    def __init__(self, text):
        self.text = text
        self.edits = {}
        self.hashes = {}  # packed array -> FNV-1a of its expanded bytes
        self.raw_bytes = self.stored_bytes = 0

    def locate(self, name):
        match = re.search(ARRAY % re.escape(name), self.text)
        if not match:
            raise ValueError("Missing scene map array " + name)
        end = self.text.index("};", match.end())
        return match, end

    def values(self, name):
        match, end = self.locate(name)
        return list(map(int, re.findall(r"\d+", self.text[match.end() : end])))

    def cells(self, name):
        return len(self.values(name))

    def remove(self, name):
        """Drop an array whose contents moved elsewhere."""
        match, end = self.locate(name)
        start = self.text.rindex("\n", 0, match.start()) + 1
        self.edits[name] = (start, end + 3, "")

    def pack(self, name):
        """Replace the array by its packet; False when that would not be smaller."""
        match, end = self.locate(name)
        code = ELEMENT[match[1]]
        size = struct.calcsize(code)
        values = list(map(int, re.findall(r"\d+", self.text[match.end() : end])))
        raw = struct.pack("<%d%s" % (len(values), code), *values)
        stored = packet(raw)
        stored += bytes(-len(stored) % size)
        if len(stored) >= len(raw):
            return False
        words = struct.unpack("<%d%s" % (len(stored) // size, code), stored)
        # The packet's length replaces any explicit element count.
        declaration = "const %s %s[]%s" % (match[1], name, match[2])
        self.edits[name] = (match.start(), end, declaration + ",".join(map(str, words)))
        self.hashes[name] = fnv1a(raw)
        self.raw_bytes += len(raw)
        self.stored_bytes += len(stored)
        return True

    def apply(self):
        for start, end, body in sorted(self.edits.values(), reverse=True):
            self.text = self.text[:start] + body + self.text[end:]


def used_elsewhere(text, body, end, refs):
    """Arrays that something other than the scene table at [body, end) names.

    The extractors alias identical arrays, so a map can also be a sprite's
    frame table or a palette. Such an array has to stay readable as it is.
    """
    uses = dict.fromkeys(refs, 0)
    for part in (text[:body], text[end:]):
        for match in re.finditer(r"[A-Za-z_]\w*", part):
            if match[0] in uses:
                uses[match[0]] += 1
    # One use outside the table is the array's own definition.
    return {ref for ref, count in uses.items() if count != 1}


def choose(scenes, text, body, end):
    """scenes: rows of (layer refs, property ref, keep_layers_raw, keep_all_raw).

    An array shared by several scenes is packed only if every user allows it.
    """
    wanted, refused = set(), set()
    for layers, properties, raw_layers, raw_all in scenes:
        for ref in layers:
            (refused if raw_all or raw_layers else wanted).add(ref)
        (refused if raw_all else wanted).add(properties)
    wanted -= refused | {"0"}
    return wanted - used_elsewhere(text, body, end, wanted)


def flags(layers, properties, packed):
    value = sum(LAYER_BIT << i for i, ref in enumerate(layers) if ref in packed)
    return value | (PROPERTIES_BIT if properties in packed else 0)


def table_span(text, declaration, terminator="\n};"):
    start = text.index(declaration)
    body = text.index("{", start) + 1
    return body, text.index(terminator, body)


def pack_runtime(text):
    """Positional initializers written by extract_opening_assets.py."""
    source = Source(text)
    body, end = table_span(text, "ct_opening_scenes[CT_OPENING_SCENE_COUNT] = ")
    rows = [fields(line) for line in text[body:end].splitlines() if line.strip()]
    video_body, video_end = table_span(
        text, "const CtGbaScene ct_gba_scenes[CT_OPENING_SCENE_COUNT] = "
    )
    video = [fields(line) for line in text[video_body:video_end].splitlines() if line.strip()]
    if len(rows) != len(video) or any(len(row) != SCENE_FIELDS for row in rows):
        raise ValueError("Unexpected scene table layout")
    scenes = []
    for row, graphics in zip(rows, video):
        layers = [fields(layer)[3] for layer in fields(row[16])]
        has_screen_maps = any(ref != "0" for ref in fields(graphics[-3]))
        scenes.append((layers, row[27], has_screen_maps, row[19] != "0"))
    packed = {
        ref
        for ref in sorted(choose(scenes, text, body, end))
        if source.cells(ref) <= MAX_CELLS and source.pack(ref)
    }
    lines = [
        "    {" + ",".join(row + [str(flags(scene[0], scene[1], packed))]) + "},"
        for row, scene in zip(rows, scenes)
    ]
    # The table follows every array it names, so array edits keep its span.
    source.text = source.text[:body] + "\n" + "\n".join(lines) + source.text[end:]
    source.apply()
    # Expected contents for tests/test_world.c. Nothing in the game refers to
    # this table, so the linker leaves it out of the cartridge.
    checks = [
        "{" + ",".join(str(source.hashes.get(ref, 0)) for ref in scene[0] + [scene[1]]) + "}"
        for scene in scenes
    ]
    source.text += (
        "\nconst uint32_t ct_scene_map_hashes[CT_OPENING_SCENE_COUNT][4] = {\n    "
        + ",\n    ".join(checks)
        + "\n};\n"
    )
    return source


DREAM_SCENES = "ct_dream_field_scenes[CT_DREAM_FIELD_SCENE_COUNT]="
DREAM_GRAPHICS = "ct_dream_field_graphics[CT_DREAM_FIELD_SCENE_COUNT]="


def pool_dream_palettes(source, palettes):
    """Renumber both DS tables' palettes into the shared ct_palette_rows.

    dream_field_assets.py numbers them against a row table of its own, which
    only the standalone DS proof links; the cartridge drops it.
    """
    text = source.text
    body, _ = table_span(text, DREAM_SCENES, "};\nconst CtGbaScene ct_dream_field_graphics")
    _, end = table_span(text, DREAM_GRAPHICS, "};\nstatic unsigned find")
    tables = text[body:end]
    local = source.values(ROWS_NAME)
    refs = sorted(set(re.findall(r"\.palette_rows=([A-Za-z_]\w*)", tables)))
    retained = used_elsewhere(text, body, end, refs)
    numbers, definitions = {}, []
    for ref in refs:
        colours = [
            local[row * ROW_COLOURS + column]
            for row in source.values(ref)
            for column in range(ROW_COLOURS)
        ]
        name = ref.replace("ct_ds_palette_", "ct_dream_palette_", 1)
        numbers[ref], definition = palettes.numbers(colours, name, "static ")
        if definition:
            definitions.append(definition)
        if ref not in retained:
            source.remove(ref)
    source.remove(ROWS_NAME)
    tables = re.sub(
        r"\.palette_rows=(\w+)",
        lambda match: ".palette_rows=" + numbers.get(match[1], match[1]),
        tables,
    )
    # The row numbers precede the tables that name them; every removed array
    # lies before this point, so the recorded edits keep their positions.
    start = text.rindex("\n", 0, text.index(DREAM_SCENES)) + 1
    source.text = text[:start] + "".join(definitions) + text[start:body] + tables + text[end:]


def pack_dream(text, bg_pool, bg_lookup, palettes):
    """Designated initializers written by dream_field_assets.py."""
    source = Source(text)
    body, end = table_span(
        text,
        "ct_dream_field_scenes[CT_DREAM_FIELD_SCENE_COUNT]=",
        "};\nconst CtGbaScene ct_dream_field_graphics",
    )
    rows = text[body:end].split(",\n")
    scenes = []
    for row in rows:
        layers = re.findall(r"\{\d+,\d+,\d+,(\w+),0,0\}", row)
        properties = re.search(r"\.properties=(\w+)\}$", row)
        if len(layers) != 3 or not properties:
            raise ValueError("Unexpected DS scene initializer")
        scenes.append((layers, properties[1], False, False))
    packed = {
        ref
        for ref in sorted(choose(scenes, text, body, end))
        if source.cells(ref) <= MAX_CELLS and source.pack(ref)
    }
    rows = [
        row[:-1] + ",.packed_maps=%d}" % flags(scene[0], scene[1], packed)
        for row, scene in zip(rows, scenes)
    ]
    source.text = source.text[:body] + ",\n".join(rows) + source.text[end:]
    pool_dream_palettes(source, palettes)
    pooled, tile_report = pool_dream_tiles(source, bg_pool, bg_lookup)
    source.apply()
    source.text += pooled
    return source, tile_report


def tile_ids(words, pool, lookup):
    """Intern exact 4bpp tiles and return one dictionary index per source tile."""
    if len(words) % TILE_WORDS:
        raise ValueError("Partial native tile")
    indices = []
    for at in range(0, len(words), TILE_WORDS):
        tile = tuple(words[at : at + TILE_WORDS])
        if tile not in lookup:
            lookup[tile] = len(pool) // TILE_WORDS
            pool.extend(tile)
        indices.append(lookup[tile])
    if len(pool) // TILE_WORDS > MAX_TILE_IDS:
        raise ValueError("Native tile dictionary exceeds 16-bit IDs")
    return indices


def share_dream_tiles(pool, banks, bg_pool, bg_lookup):
    """Use the SNES dictionary's copy of every DS tile it already holds.

    The other DS tiles are appended in their own order, so neighbours that
    both stay DS-only remain one DMA run. A shared tile can split a run:
    platform_copy_tiles then issues one more copy at scene entry, which is
    the only time these banks are uploaded.
    """
    primary_tiles = len(bg_pool) // TILE_WORDS
    remap = []
    for at in range(0, len(pool), TILE_WORDS):
        tile = tuple(pool[at : at + TILE_WORDS])
        destination = bg_lookup.get(tile)
        if destination is None or destination >= primary_tiles:
            destination = len(bg_pool) // TILE_WORDS
            bg_pool.extend(tile)
        remap.append(destination)
    if len(bg_pool) // TILE_WORDS > MAX_TILE_IDS:
        raise ValueError("Shared background dictionary exceeds 16-bit IDs")
    for ids in banks.values():
        for index in ids:
            before = index * TILE_WORDS
            after = remap[index] * TILE_WORDS
            if bg_pool[after : after + TILE_WORDS] != pool[before : before + TILE_WORDS]:
                raise ValueError("Shared background dictionary changes a source tile")
    return remap, len(bg_pool) // TILE_WORDS - primary_tiles


def dream_tiles(directory):
    """Every 8x8 tile of the DS bonus scenes' private banks."""
    source = Source((directory / "dream_field_assets.c").read_text())
    body, end = table_span(source.text, DREAM_GRAPHICS, "};\nstatic unsigned find")
    tiles = set()
    for ref in set(re.findall(r"\.tiles=(\w+),", source.text[body:end])):
        words = source.values(ref)
        tiles.update(tuple(words[at : at + TILE_WORDS]) for at in range(0, len(words), TILE_WORDS))
    return frozenset(tiles)


def pool_dream_tiles(source, bg_pool, bg_lookup):
    """Map DS logical tiles to the shared background dictionary."""
    text = source.text
    body, end = table_span(
        text, "ct_dream_field_graphics[CT_DREAM_FIELD_SCENE_COUNT]=", "};\nstatic unsigned find"
    )
    table = text[body:end]
    refs = re.findall(r"\.tiles=(\w+),", table)
    retained = used_elsewhere(text, body, end, refs)
    pool, lookup, banks, raw_bytes = [], {}, {}, 0
    for ref in refs:
        if ref in banks:
            continue
        words = source.values(ref)
        banks[ref] = tile_ids(words, pool, lookup)
        raw_bytes += len(words) * 4
        if ref not in retained:
            source.remove(ref)
    remap, appended = share_dream_tiles(pool, banks, bg_pool, bg_lookup)
    table = re.sub(r"\.tiles=\w+,", ".tiles=ct_bg_tile_pool,", table)
    names = {ref: "ct_dream_tile_ids_%d" % index for index, ref in enumerate(banks)}
    source.text = text[:body] + table + text[end:]
    added = [
        "static const uint16_t %s[]={%s};" % (names[ref], ",".join(str(remap[i]) for i in ids))
        for ref, ids in banks.items()
    ]
    added.append(
        "static const uint16_t *const ct_dream_tile_indices[CT_DREAM_FIELD_SCENE_COUNT]={"
        + ",".join(names[ref] for ref in refs)
        + "};"
    )
    added.append(
        "const uint16_t *dream_field_tile_indices(unsigned id){unsigned i=find(id);"
        "return i<CT_DREAM_FIELD_SCENE_COUNT&&ct_dream_field_scenes[i].id==id?ct_dream_tile_indices[i]:0;}"
    )
    stored = appended * TILE_WORDS * 4 + sum(len(ids) * 2 for ids in banks.values()) + len(refs) * 4
    return "\n".join(added) + "\n", dict(
        banks=len(banks),
        unique_tiles=len(lookup),
        shared_tiles=len(lookup) - appended,
        raw_bytes=raw_bytes,
        stored_bytes=stored,
    )


ENTRY_ARRAY = re.compile(r"^(?:static )?const uint16_t (\w+)\[[^\]]*\][^\n=]*=\s*\{", re.M)


def pool_entry_tables(text, declaration, terminator, pool, linkage):
    """Store each distinct group of four screen entries once.

    A scene's entry tables hold four screen entries per metatile and are four
    fifths blank. Each table becomes one group number per metatile, and the
    groups go into one dictionary that the renderer reads directly: one more
    load per map cell drawn, and no RAM. Group 0 is the blank group.
    """
    body, end = table_span(text, declaration, terminator)
    table = text[body:end]
    refs = sorted(
        set(
            ref
            for group in re.findall(r"\{((?:\w+,){5}\w+)\}", table)
            for ref in group.split(",")
            if ref.startswith("ct_")
        )
    )
    spans = {
        match[1]: (match.start(), match.end(), text.index("};", match.end()))
        for match in ENTRY_ARRAY.finditer(text[:body])
    }
    keep = used_elsewhere(text, body, end, refs)
    groups, lookup, edits, added, raw_bytes, index_bytes = (
        [0, 0, 0, 0],
        {(0, 0, 0, 0): 0},
        [],
        [],
        0,
        0,
    )
    for ref in refs:
        start, values_at, close = spans[ref]
        values = list(map(int, re.findall(r"\d+", text[values_at:close])))
        if len(values) % 4:
            raise ValueError("Partial metatile in " + ref)
        numbers = []
        for at in range(0, len(values), 4):
            group = tuple(values[at : at + 4])
            if group not in lookup:
                lookup[group] = len(groups) // 4
                groups.extend(group)
            numbers.append(lookup[group])
        added.append(
            "%sconst uint16_t %s_groups[%d] = {%s};"
            % (linkage, ref, len(numbers), ",".join(map(str, numbers)))
        )
        raw_bytes += len(values) * 2
        index_bytes += len(numbers) * 2
        if ref not in keep:
            edits.append((text.rindex("\n", 0, start) + 1, close + 3))
    if len(lookup) > 65536:
        raise ValueError("Entry group dictionary exceeds 16-bit numbers")
    added.insert(
        0,
        "%sconst uint16_t %s[%d] = {%s};"
        % (linkage, pool, len(groups), ",".join(map(str, groups))),
    )
    table = (
        re.sub(
            r"\b(%s)\b" % "|".join(map(re.escape, refs)), lambda name: name[0] + "_groups", table
        )
        if refs
        else table
    )
    start = text.rindex("\n", 0, text.index(declaration)) + 1
    text = text[:start] + "\n".join(added) + "\n" + text[start:body] + table + text[end:]
    for first, last in sorted(edits, reverse=True):
        text = text[:first] + text[last:]
    return text, dict(
        tables=len(refs),
        groups=len(groups) // 4,
        raw_bytes=raw_bytes,
        stored_bytes=index_bytes + len(groups) * 2,
    )


def pool_runtime_entries(text):
    declaration = "const CtGbaScene ct_gba_scenes[CT_OPENING_SCENE_COUNT] = "
    text, report = pool_entry_tables(text, declaration, "\n};", "ct_bg_entry_groups", "")
    body, end = table_span(text, declaration)
    rows = [
        line.rstrip()[:-2] + ",ct_bg_entry_groups},"
        for line in text[body:end].splitlines()
        if line.strip()
    ]
    return text[:body] + "\n" + "\n".join(rows) + text[end:], report


def pool_dream_entries(text):
    declaration = "ct_dream_field_graphics[CT_DREAM_FIELD_SCENE_COUNT]="
    terminator = "};\nstatic unsigned find"
    text, report = pool_entry_tables(
        text, "const CtGbaScene " + declaration, terminator, "ct_dream_entry_groups", "static "
    )
    body, end = table_span(text, declaration, terminator)
    table = re.sub(r"(\.entries=\{[^}]*\})", r"\1,.quads=ct_dream_entry_groups", text[body:end])
    return text[:body] + table + text[end:], report


def pack_dream_assets(directory, bg_pool, bg_lookup, palettes):
    """Pack the DS graphics while the shared background pool and palette row
    table are still writable."""
    source, tiles = pack_dream(
        (directory / "dream_field_assets.c").read_text(), bg_pool, bg_lookup, palettes
    )
    text, entries = pool_dream_entries(source.text)
    (directory / "dream_field_assets.packed.c").write_text(text)
    maps = dict(
        arrays=len(source.hashes), raw_bytes=source.raw_bytes, stored_bytes=source.stored_bytes
    )
    return dict(dream=maps, dream_entries=entries, dream_tiles=tiles)


def pack(directory=ROOT / "build/generated"):
    directory = Path(directory)
    report = {}
    runtime = directory / "opening_runtime.c"
    text = runtime.read_text()
    if MARKER in text:
        report = json.loads((directory / "scene-map-packing.json").read_text())
    else:
        source = pack_runtime(text)
        text, report["entries"] = pool_runtime_entries(source.text)
        runtime.write_text(text + MARKER)
        report["runtime"] = dict(
            arrays=len(source.hashes), raw_bytes=source.raw_bytes, stored_bytes=source.stored_bytes
        )
    base_report = json.loads((directory / "rom-packing-manifest.json").read_text())
    report.update(base_report["dream_storage"])
    report["saved_bytes"] = sum(
        report[part]["raw_bytes"] - report[part]["stored_bytes"]
        for part in ("runtime", "dream", "dream_tiles", "entries", "dream_entries")
    )
    report["runtime_sha256"] = hashlib.sha256(runtime.read_bytes()).hexdigest()
    (directory / "scene-map-packing.json").write_text(json.dumps(report, indent=2) + "\n")
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--directory", type=Path, default=ROOT / "build/generated")
    print(json.dumps(pack(parser.parse_args().directory)))
