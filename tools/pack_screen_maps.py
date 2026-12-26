"""Lossless row packets for the precomposed initial field screen maps.

Keeps source rasters untouched. Each row can be read without expanding a map
or allocating a persistent cache. Literal and repeated runs preserve tile words.
"""

import json
import re
import hashlib
from pathlib import Path
from c_source import fields
from extract_assets import ROOT


def encode_row(words):
    out = []
    at = 0
    while at < len(words):
        end = at + 1
        while end < len(words) and words[end] == words[at]:
            end += 1
        if end - at >= 3:
            out.extend((0x8000 | (end - at), words[at]))
            at = end
        else:
            start = at
            at = end
            while at < len(words):
                end = at + 1
                while end < len(words) and words[end] == words[at]:
                    end += 1
                if end - at >= 3:
                    break
                at = end
            out.extend((at - start, *words[start:at]))
    return out


def decode_row(packet):
    out = []
    at = 0
    while at < len(packet):
        token = packet[at]
        at += 1
        n = token & 0x7FFF
        if token & 0x8000:
            out.extend([packet[at]] * n)
            at += 1
        else:
            out.extend(packet[at : at + n])
            at += n
    return out


def pack(directory=ROOT / "build/generated"):
    directory = Path(directory)
    path = directory / "opening_runtime.c"
    source = path.read_text()
    if "CTA_SCREEN_ROW_PACKETS" in source:
        return json.loads((directory / "screen-map-packing.json").read_text())
    body = (
        source.split("const CtGbaScene ct_gba_scenes[", 1)[1].split("\n};", 1)[0].split("{", 1)[1]
    )
    shapes = {}
    for line in body.splitlines():
        if not line.strip():
            continue
        row = fields(line)
        refs = fields(row[-3])
        widths = list(map(int, fields(row[-2])))
        heights = list(map(int, fields(row[-1])))
        for ref, w, h in zip(refs, widths, heights):
            if ref != "0":
                if ref in shapes:
                    assert shapes[ref] == (w, h)
                shapes[ref] = (w, h)
    edits = []
    raw = stored = 0
    records = []
    for name, (width, height) in shapes.items():
        match = re.search(r"const uint16_t " + re.escape(name) + r"\[[^\n]*?=\s*\{", source)
        if not match:
            raise ValueError("Missing screen map " + name)
        end = source.index("};", match.end()) + 2
        words = list(map(int, re.findall(r"\d+", source[match.end() : end - 2])))
        assert len(words) == width * height
        offsets = []
        data = []
        for y in range(height):
            offsets.append(height + len(data))
            row = words[y * width : (y + 1) * width]
            packed = encode_row(row)
            assert decode_row(packed) == row
            data.extend(packed)
        assert max(offsets) < 65536
        packet = offsets + data
        replacement = (
            "const uint16_t "
            + name
            + "[] __attribute__((aligned(4))) = {"
            + ",".join(map(str, packet))
            + "};"
        )
        edits.append((match.start(), end, replacement))
        raw += len(words) * 2
        stored += len(packet) * 2
        records.append(
            dict(
                symbol=name,
                width=width,
                height=height,
                raw_bytes=len(words) * 2,
                stored_bytes=len(packet) * 2,
            )
        )
    for start, end, replacement in sorted(edits, reverse=True):
        source = source[:start] + replacement + source[end:]
    source += "\n/* CTA_SCREEN_ROW_PACKETS */\n"
    path.write_text(source)
    report = dict(
        raw_bytes=raw,
        stored_bytes=stored,
        saved_bytes=raw - stored,
        maps=records,
        output_sha256=hashlib.sha256(path.read_bytes()).hexdigest(),
    )
    (directory / "screen-map-packing.json").write_text(json.dumps(report, indent=2) + "\n")
    return report


if __name__ == "__main__":
    r = pack()
    print(json.dumps({k: r[k] for k in ("raw_bytes", "stored_bytes", "saved_bytes")}))
