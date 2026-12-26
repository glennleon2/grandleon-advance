"""Rebuild every table tools/pack_scene_maps.py rewrote and compare it with
the extractor's original array.

Covers the packed field maps and collision properties, the pooled entry
groups (with the flips of mirrored tile slots, tools/pack_bg_flips.py), and
the DS scenes' pooled tiles. The decoder used here is the Python
reference; the ARM test cartridge checks the cartridge's own expansion.
"""

import json
import re
import struct
import unittest

import toolpath  # noqa: F401
from extract_assets import ROOT
from pack_bg_flips import toggle
import storage_codec

BASE = ROOT / "build/generated"
ARRAY = re.compile(r"^(?:static )?const (uint16_t|uint32_t) (\w+)\[[^\]]*\][^\n=]*=\s*\{", re.M)
WIDTH = {"uint16_t": "H", "uint32_t": "I"}
METHODS = (0x50, 0x54)


class Arrays:
    """Numeric arrays of one generated C file, parsed on demand."""

    def __init__(self, path):
        self.text = path.read_text()
        self.spans = {match[2]: (match[1], match.end()) for match in ARRAY.finditer(self.text)}

    def __contains__(self, name):
        return name in self.spans

    def values(self, name):
        kind, start = self.spans[name]
        return kind, list(
            map(int, re.findall(r"\d+", self.text[start : self.text.index("};", start)]))
        )

    def raw(self, name):
        kind, values = self.values(name)
        return struct.pack("<%d%s" % (len(values), WIDTH[kind]), *values)


def unpack(stored):
    length, tag = struct.unpack_from("<II", stored)
    if tag & 255 not in METHODS:
        raise ValueError("Not a scene map packet")
    return storage_codec.decode(stored[8 : 4 + length], tag >> 8)


class SceneMapPacking(unittest.TestCase):
    def check_file(self, packed, original, scene_rows, pool_name, tile_pool=None, mirrors=None):
        checked = dict(maps=0, entries=0, tiles=0)
        mirrors = mirrors or {}
        for name in sorted(packed.spans):
            if not name.endswith("_groups"):
                continue
            mirror = mirrors.get(name[:-7])
            source = mirror["original"] if mirror else name[:-7]
            if source not in original:
                continue
            expected = original.values(source)[1]
            if mirror:
                expected = toggle(
                    expected, {int(slot): flip for slot, flip in mirror["flips"].items()}
                )
            kind, numbers = packed.values(name)
            _, pool = packed.values(pool_name)
            rebuilt = [entry for number in numbers for entry in pool[number * 4 : number * 4 + 4]]
            self.assertEqual(rebuilt, expected, name)
            checked["entries"] += 1
        for row in scene_rows:
            flags = row["flags"]
            for bit, name in enumerate(row["maps"]):
                if flags >> bit & 1:
                    self.assertEqual(unpack(packed.raw(name)), original.raw(name), name)
                    checked["maps"] += 1
        if tile_pool:
            _, pool = tile_pool.values("ct_bg_tile_pool")
            for ids_name, raw_name in self.dream_tile_banks(packed, original):
                _, ids = packed.values(ids_name)
                rebuilt = [word for tile in ids for word in pool[tile * 8 : tile * 8 + 8]]
                self.assertEqual(rebuilt, original.values(raw_name)[1], raw_name)
                checked["tiles"] += 1
        return checked

    @staticmethod
    def dream_tile_banks(packed, original):
        table = original.text.split("ct_dream_field_graphics[CT_DREAM_FIELD_SCENE_COUNT]={", 1)[1]
        raw = re.findall(r"\.tiles=(\w+),", table)
        ids = (
            packed.text.split("ct_dream_tile_indices[CT_DREAM_FIELD_SCENE_COUNT]={", 1)[1]
            .split("}", 1)[0]
            .split(",")
        )
        return sorted(set(zip(ids, raw)))

    def test_field_scenes(self):
        packed = Arrays(BASE / "opening_runtime.c")
        original = Arrays(BASE / "opening_assets.c")
        table = packed.text.split("ct_opening_scenes[CT_OPENING_SCENE_COUNT] = {", 1)[1].split(
            "\n};", 1
        )[0]
        rows = []
        for line in table.splitlines():
            if not line.strip():
                continue
            layers = re.findall(r"\{\d+,\d+,\d+,(\w+),0,0\}", line)
            tail = line.rstrip().rstrip(",").rstrip("}").split(",")
            # ..., properties, treasures, treasure count, packed_maps
            rows.append(dict(maps=layers + [tail[-4]], flags=int(tail[-1])))
        mirrors = json.loads((BASE / "bg-mirror-tables.json").read_text())["tables"]
        checked = self.check_file(packed, original, rows, "ct_bg_entry_groups", mirrors=mirrors)
        self.assertGreater(checked["maps"], 500)
        self.assertGreater(checked["entries"], 500)

    def test_ds_scenes(self):
        packed = Arrays(BASE / "dream_field_assets.packed.c")
        original = Arrays(BASE / "dream_field_assets.c")
        table = packed.text.split("ct_dream_field_scenes[CT_DREAM_FIELD_SCENE_COUNT]={", 1)[1]
        table = table.split("};\nstatic const uint", 1)[0].split("};\nconst CtGbaScene", 1)[0]
        rows = []
        for line in table.split(",\n"):
            layers = re.findall(r"\{\d+,\d+,\d+,(\w+),0,0\}", line)
            properties = re.search(r"\.properties=(\w+)", line)[1]
            rows.append(
                dict(
                    maps=layers + [properties],
                    flags=int(re.search(r"\.packed_maps=(\d+)", line)[1]),
                )
            )
        shared = Arrays(BASE / "opening_runtime.c")
        checked = self.check_file(packed, original, rows, "ct_dream_entry_groups", shared)
        manifest = json.loads((BASE / "nds/dream-field-assets.json").read_text())
        self.assertEqual(len(rows), manifest["scene_count"])
        self.assertGreater(checked["maps"], 200)
        self.assertGreater(checked["entries"], 100)
        self.assertGreater(checked["tiles"], 60)


if __name__ == "__main__":
    unittest.main()
