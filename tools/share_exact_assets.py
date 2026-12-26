"""Alias identical immutable numeric arrays within reviewed generated units.

Original generated sources remain untouched for independent asset validation.
Numeric aliases retain each symbol, type, dimensions and sizeof. Native action
tables index shared records directly in ROM. Recorded DMA pools are untouched.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import re
import struct

from c_source import fields, initializer

ROOT = Path(__file__).resolve().parents[1]
# These consumers read contents/lengths, not distinct array addresses. In
# particular dissolve frames keep their individual descriptors and step counts.
SOURCES = (
    "battle_dissolve_deltas.c",
    "dream_route_assets.c",
    "events.c",
    "shop_assets.c",
    "world_ambient_assets.c",
)
ARRAY = re.compile(
    r"^(static )?const (uint(?:8|16|32)_t) (\w+)((?:\[[^\]\n]*\])+)\s*"
    r"(__attribute__\(\(aligned\((\d+)\)\)\))?\s*=\s*\{",
    re.M,
)
NUMBER = re.compile(r"(?:0[xX][0-9a-fA-F]+|[0-9]+)[uUlL]*")


def share(source, *, external=False):
    seen, edits, rows = {}, [], []
    for match in ARRAY.finditer(source):
        linkage, c_type, name, dimensions, attribute, alignment = match.groups()
        if not linkage and not external:
            continue
        end = source.index("};", match.end()) + 2
        body = source[match.end() : end - 2]
        # Fail closed: accept only literal integers, braces, commas and whitespace.
        if re.sub(NUMBER, "", body).translate(str.maketrans("", "", "{} ,\t\r\n")):
            continue
        values = [
            int(n.rstrip("uUlL"), 16 if n.lower().startswith("0x") else 10)
            for n in NUMBER.findall(body)
        ]
        width = int(re.search(r"\d+", c_type)[0])
        if not values or any(n >= 1 << width for n in values):
            continue
        data = struct.pack("<" + {8: "B", 16: "H", 32: "I"}[width] * len(values), *values)
        shape = re.sub(r"\s+", "", dimensions)
        # Preserve indexing, object extent and word-aligned DMA inputs.
        alignment = max(int(alignment or 0), width // 8)
        key = c_type, shape, alignment, hashlib.sha256(data).digest()
        if key not in seen:
            seen[key] = name, data
            continue
        target, original = seen[key]
        assert data == original  # Hashes only select candidates; bytes decide.
        if dimensions.startswith("[]"):
            elements = dimensions.count("[")
            if elements != 1:
                continue  # The outer extent of a nested initializer is implicit.
            dimensions = f"[{len(values)}]"
        attributes = f"{attribute} " if attribute else ""
        edits.append(
            (
                match.start(),
                end,
                f"{linkage or 'extern '}const {c_type} {name}{dimensions} "
                f'{attributes}__attribute__((alias("{target}")));',
            )
        )
        rows.append(
            dict(
                symbol=name,
                target=target,
                bytes=len(data),
                alignment=alignment,
                sha256=hashlib.sha256(data).hexdigest(),
            )
        )
    chunks, cursor = [], 0
    for start, end, replacement in edits:
        chunks.extend((source[cursor:start], replacement))
        cursor = end
    chunks.append(source[cursor:])
    return "".join(chunks), rows


ANIMATIONS = re.compile(
    r"^static const CtOpeningAnim (\w+)\[(128|CT_DREAM_FIELD_ACTIONS)\]\s*=\s*(\{[^;]*\});", re.M
)
ACTION_COUNT = 128
ANIMATION_BYTES = 12  # ARM sizeof(CtOpeningAnim), whose ABI is checked in opening_animation.h.
ANIMATION_MARKER = "\n/* CTA_PACKED_ANIMATION_OFFSETS */\n"


def share_animation_tables(source):
    """Store native action slots as byte offsets into exact shared records."""
    empty = ("0", "0", "0")
    records = {empty: 0}
    tables, aliases, chunks = {}, {}, []
    cursor = 0

    for match in ANIMATIONS.finditer(source):
        actions = [empty] * ACTION_COUNT
        action = 0
        for row in fields(match[3]):
            index = re.match(r"\[(\d+)\]\s*=\s*", row)
            if index:
                action = int(index[1])
                row = row[index.end() :]
            record = tuple(fields(row))
            if len(record) != len(empty) or action >= len(actions):
                raise ValueError(f"Invalid action {action} in {match[1]}")
            actions[action] = record
            action += 1

        offsets = tuple(
            records.setdefault(record, len(records) * ANIMATION_BYTES) for record in actions
        )
        if max(offsets) > 0xFFFF:
            raise ValueError("Native animation offsets exceed 16 bits")
        chunks.append(source[cursor : match.start()])
        cursor = match.end()
        if offsets in tables:
            aliases[match[1]] = tables[offsets]
        else:
            tables[offsets] = match[1]
            rows = [",".join(map(str, offsets[i : i + 16])) for i in range(0, ACTION_COUNT, 16)]
            chunks.append(
                f"static const uint16_t {match[1]}[{match[2]}] = {{\n    "
                + ",\n    ".join(rows)
                + "\n};"
            )

    chunks.append(source[cursor:])
    if not tables or re.search(r"^static const CtOpeningAnim ", "".join(chunks), re.M):
        raise ValueError("Incomplete native animation catalogue")
    result = "".join(chunks)
    start = result.index("const CtOpeningSprite ct_opening_sprites[] = {")
    end = result.index("\n};", start)
    catalogue = re.sub(r"\b\w+\b", lambda name: aliases.get(name[0], name[0]), result[start:end])
    bank = "\nconst CtOpeningAnim ct_opening_animation_records[] = {\n    "
    bank += ",\n    ".join(initializer(record) for record in records) + "\n};\n"
    original_bytes = len(tables) * ACTION_COUNT * ANIMATION_BYTES
    packed_bytes = len(tables) * ACTION_COUNT * 2 + len(records) * ANIMATION_BYTES
    return result[:start] + catalogue + result[end:] + bank, dict(
        distinct_tables=len(tables),
        shared_tables=len(aliases),
        records=len(records),
        original_table_bytes=original_bytes,
        packed_bytes=packed_bytes,
    )


def pack_dialogue_window(source):
    """Retain the three 40-pixel columns copied by the native dialogue window."""
    window = re.search(r"^const uint32_t ct_window_tiles\[8\]\[2048\]\s*=\s*", source, re.M)
    if not window:
        raise ValueError("Missing raw dialogue window templates")
    end = source.index(";", window.end())
    raw = fields(source[window.end() : end])
    columns = 3
    stride_words = 512
    visible_words = 320
    packed = []
    for row in raw:
        words = fields(row)
        if len(words) != stride_words * 4:
            raise ValueError("Unexpected raw dialogue window stride")
        packed.append(
            initializer(
                initializer(words[start : start + visible_words])
                for start in range(0, columns * stride_words, stride_words)
            )
        )
    if len(packed) != 8:
        raise ValueError("Missing dialogue window colour")
    template = "const uint32_t ct_dialogue_window_words[8][3][320] = {\n    "
    template += ",\n    ".join(packed) + "\n};"
    return source[: window.start()] + template + source[end + 1 :], (
        8 * columns * visible_words * 4
    )


def pack(directory):
    report = dict(files={}, candidate_bytes=0)
    runtime = directory / "opening_runtime.c"
    source = runtime.read_text()
    if ANIMATION_MARKER not in source:
        source, report["animation_tables"] = share_animation_tables(source)
        source, report["dialogue_window_bytes"] = pack_dialogue_window(source)
        runtime.write_text(source + ANIMATION_MARKER)
    else:
        previous = json.loads((directory / "exact-sharing-manifest.json").read_text())
        report["animation_tables"] = previous["animation_tables"]
        report["dialogue_window_bytes"] = previous["dialogue_window_bytes"]
    for filename in SOURCES:
        path = directory / filename
        source = path.read_text()
        result, rows = share(source, external=filename == "world_ambient_assets.c")
        output = path.with_suffix(".shared.c")
        output.write_text(result)
        report["files"][filename] = dict(
            source_sha256=hashlib.sha256(path.read_bytes()).hexdigest(),
            output_sha256=hashlib.sha256(output.read_bytes()).hexdigest(),
            aliases=rows,
        )
        report["candidate_bytes"] += sum(row["bytes"] for row in rows)
    (directory / "exact-sharing-manifest.json").write_text(json.dumps(report, indent=2) + "\n")
    return dict(
        candidate_bytes=report["candidate_bytes"],
        aliases=sum(len(r["aliases"]) for r in report["files"].values()),
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--directory", type=Path, default=ROOT / "build/generated")
    print(json.dumps(pack(parser.parse_args().directory)))
