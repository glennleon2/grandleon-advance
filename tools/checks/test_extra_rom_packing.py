"""Compare every packed field/OBJ/UI word with retained original C arrays.

The row decoder below is deliberately independent of the packing producer.
These checks cover immutable storage; controller rendering remains separate.
"""

import functools
import json
import re
import unittest
import toolpath  # noqa: F401
from extract_assets import ROOT
from c_source import fields

BASE = ROOT / "build/generated"
SCREEN_MAPS = 17  # CtGbaScene.screen_maps, then screen_w and screen_h


class CArrays:
    def __init__(self, source):
        self.source = source
        self.locations = {}
        pattern = r"^(?:static )?const (?:uint(?:8|16|32)_t|CtGbaPiece) (\w+)\[[^\n=]*=\s*\{"
        for match in re.finditer(pattern, source, re.M):
            self.locations[match[1]] = (match.end(), source.index("};", match.end()))

    @functools.lru_cache(maxsize=128)
    def values(self, name):
        start, end = self.locations[name]
        return tuple(map(int, re.findall(r"-?\d+", self.source[start:end])))

    def pointers(self, name):
        match = re.search(r"const uint16_t \*const " + name + r"\[[^\n=]*=\s*\{", self.source)
        end = self.source.index("};", match.end())
        return self.source[match.end() : end].strip().split(",")


def table_rows(source, declaration):
    match = re.search(r"const " + declaration + r"\[[^\n]*=\s*\{", source)
    end = source.index("\n};", match.end())
    return [fields(line) for line in source[match.end() : end].splitlines() if line.strip()]


def decode_rows(packet, width, height):
    if len(packet) < height:
        raise ValueError("Missing row directory")
    result = []
    for y in range(height):
        at = packet[y]
        limit = packet[y + 1] if y + 1 < height else len(packet)
        if not height <= at < limit <= len(packet):
            raise ValueError("Invalid row directory")
        row = []
        while at < limit:
            token = packet[at]
            at += 1
            count = token & 32767
            if count == 0 or len(row) + count > width:
                raise ValueError("Invalid row run")
            if token & 32768:
                if at >= limit:
                    raise ValueError("Missing repeated word")
                row.extend([packet[at]] * count)
                at += 1
            else:
                if at + count > limit:
                    raise ValueError("Truncated literal run")
                row.extend(packet[at : at + count])
                at += count
        if len(row) != width:
            raise ValueError("Incomplete row")
        result.extend(row)
    return tuple(result)


class ExtraRomPackingTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        source = (BASE / "opening_assets.c").read_text()
        marker = "/* CTA_ROM_PACK_ORIGINAL\n"
        cls.originals = json.loads(source.split(marker, 1)[1].split("\n*/", 1)[0])
        cls.original = CArrays(source.split(marker, 1)[0])
        cls.runtime = CArrays((BASE / "opening_runtime.c").read_text())

    def test_all_precomposed_screen_words_match_original(self):
        rows = table_rows(self.originals["CtGbaScene ct_gba_scenes"], "CtGbaScene ct_gba_scenes")
        packed_rows = table_rows(self.runtime.source, "CtGbaScene ct_gba_scenes")
        self.assertEqual(len(rows), 480)
        self.assertEqual(len(packed_rows), 480)
        # Slots that load a mirror image toggle the flip bits of every screen
        # word naming them (tools/pack_bg_flips.py).
        mirrors = json.loads((BASE / "bg-mirror-tables.json").read_text())["scenes"]
        checked = {}
        originals = set()
        for scene, (row, packed_row) in enumerate(zip(rows, packed_rows)):
            flips = {int(slot): flip for slot, flip in mirrors.get(str(scene), {}).items()}
            refs = fields(row[SCREEN_MAPS])
            packed_refs = fields(packed_row[SCREEN_MAPS])
            widths = list(map(int, fields(row[SCREEN_MAPS + 1])))
            heights = list(map(int, fields(row[SCREEN_MAPS + 2])))
            for name, packed, width, height in zip(refs, packed_refs, widths, heights):
                if name == "0":
                    continue
                self.assertEqual(len(self.original.values(name)), width * height, (scene, name))
                expected = tuple(
                    word ^ flips.get(word & 1023, 0) for word in self.original.values(name)
                )
                originals.add(name)
                if packed in checked:
                    self.assertEqual(checked[packed], (width, height, expected), (scene, packed))
                    continue
                self.assertEqual(
                    decode_rows(self.runtime.values(packed), width, height),
                    expected,
                    (scene, packed),
                )
                checked[packed] = (width, height, expected)
        self.assertEqual(len(originals), 84)

    def test_all_logical_bg_and_obj_tiles_match_original(self):
        # A BG slot that loads a mirror image shows it through its screen
        # entries' flips (tools/pack_bg_flips.py); undo the flip to compare.
        mirrors = json.loads((BASE / "bg-mirror-tables.json").read_text())["scenes"]
        for kind, declaration in [
            ("bg", "CtGbaScene ct_gba_scenes"),
            ("obj", "CtGbaSprite ct_gba_sprites"),
        ]:
            rows = table_rows(self.originals[declaration], declaration)
            indices = self.runtime.pointers("ct_" + kind + "_tile_indices")
            pool = self.runtime.values("ct_" + kind + "_tile_pool")
            # The bonus rooms' actors follow the SNES catalogue.
            self.assertGreaterEqual(len(indices), len(rows))
            checked = set()
            for scene, (row, ref) in enumerate(zip(rows, indices)):
                flips = mirrors.get(str(scene), {}) if kind == "bg" else {}
                key = (row[0], ref, tuple(sorted(flips.items())))
                if key in checked:
                    continue
                checked.add(key)
                original = self.original.values(row[0])
                logical = self.runtime.values(ref)
                self.assertEqual(len(original), len(logical) * 8, key)
                for at, physical in enumerate(logical):
                    self.assertLess(physical * 8 + 7, len(pool), key)
                    words = list(pool[physical * 8 : physical * 8 + 8])
                    flip = flips.get(str(at), 0)
                    if flip & 1024:
                        words = [
                            sum((word >> (4 * x) & 15) << (4 * (7 - x)) for x in range(8))
                            for word in words
                        ]
                    if flip & 2048:
                        words = words[::-1]
                    self.assertEqual(
                        tuple(words), original[at * 8 : at * 8 + 8], (kind, key[:2], at)
                    )

    def test_all_obj_piece_masks_match_original_pixel_rows(self):
        declaration = "CtGbaSprite ct_gba_sprites"
        before = table_rows(self.originals[declaration], declaration)
        after = table_rows(self.runtime.source, declaration)
        self.assertGreaterEqual(len(after), len(before))
        starts = self.runtime.values("ct_obj_piece_opacity_start")
        records = self.runtime.values("ct_obj_piece_opacity_rows")
        opacity = self.runtime.values("ct_obj_opacity_rows")
        checked = set()
        # GBA OBJ shape/size dimensions, independently specified by hardware.
        heights = ((8, 16, 32, 64), (8, 8, 16, 32), (16, 32, 32, 64))
        for original, runtime in zip(before, after):
            key = (original[3], original[5], runtime[3], runtime[5])
            if key in checked:
                continue
            checked.add(key)
            pieces = self.original.values(original[3])
            packed = self.runtime.values(runtime[3])
            old_masks = self.original.values(original[5])
            self.assertEqual(len(pieces), len(packed), key)
            for at in range(0, len(pieces), 6):
                old = pieces[at : at + 6]
                new = packed[at : at + 6]
                self.assertEqual(old[:4] + old[5:], new[:4] + new[5:], (key, at))
                height = heights[(old[2] >> 2) & 3][old[2] & 3]
                rows = records[starts[new[4]] : starts[new[4]] + height]
                self.assertEqual(
                    old_masks[old[4] : old[4] + height * 2],
                    tuple(word for row in rows for word in opacity[row * 2 : row * 2 + 2]),
                    (key, at),
                )


if __name__ == "__main__":
    unittest.main()
