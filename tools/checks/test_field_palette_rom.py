"""Grade compiled map palettes against original FD/E292 and FD/E39C code."""

import json
import struct
import unittest
import re
import toolpath  # noqa: F401
from c_source import array_text
from extract_assets import ROOT
from field_palette import Record, records, source_palette, compile_tracks, frame_at, step
from snes_leaf import Leaf, ROM


def original(index):
    class PaletteLeaf(Leaf):
        def read(self, address, width=16):
            # Isolated leaf input: a header selecting this original set.
            # Every instruction, pointer and program byte is unmodified.
            if address == 0xF60003 and width == 8:
                return index
            return super().read(address, width)

    c = PaletteLeaf()
    c.bank = 0xFD
    c.db = 0
    c.dp = 0x100
    c.s = 0x1FFF
    c.write(0x1FE, 0)
    c.run(0xE292)
    for i, value in enumerate(source_palette(ROM, index)):
        c.write(0x2000 + i * 2, value)
        c.write(0x2200 + i * 2, value)
    return c


def visit(c):
    c.a = 0
    c.p = 0x20
    c.dp = 0x100
    c.db = 0
    c.bank = 0xFD
    c.s = 0x1FFF
    c.run(0xE39C)


def palette(c, address):
    return [c.read(address + i * 2) for i in range(128)]


class OriginalFieldPalette(unittest.TestCase):
    def test_all_loaded_records_and_native_timelines_match_original_visits(self):
        snapshots = []
        for index in range(91):
            p = records(ROM, index)
            initial = source_palette(ROM, index)
            tracks = compile_tracks(initial, p)
            if not p:
                continue
            c = original(index)
            for r in p:
                slot = c.mem[0x520 + r.slot * 12 : 0x52C + r.slot * 12]
                self.assertEqual(
                    (slot[0] & 0xF0, slot[1], slot[2], slot[5]),
                    (r.mode, r.first, r.count, r.delay & 255),
                    (index, r.slot),
                )
            base = initial[:]
            live = initial[:]
            cl = [0] * len(p)
            ph = [0] * len(p)
            limit = max(2 * (t["intro"] + t["period"]) for t in tracks) if tracks else 64
            for tick in range(limit + 1):
                if tick:
                    visit(c)
                    step(base, live, p, cl, ph)
                actual = palette(c, 0x2200)
                self.assertEqual(actual, live, (index, tick, "source interpreter"))
                compiled = initial[:]
                for t in tracks:
                    compiled[t["first"] : t["first"] + t["count"]] = t["colors"][frame_at(t, tick)]
                self.assertEqual(actual, compiled, (index, tick, "native timeline"))
                if tick in (0, 1, 4, 8, 16, 31, 64, 127, 255, 511):
                    # Hash only writes owned by compiled tracks; untouched
                    # palette entries remain the scene renderer's property.
                    words = [
                        actual[i]
                        for t in tracks
                        for i in range(t["first"], t["first"] + t["count"])
                    ]
                    h = 2166136261
                    for b in struct.pack("<" + "H" * len(words), *words):
                        h = ((h ^ b) * 16777619) & 0xFFFFFFFF
                    snapshots.append((index, tick, h))
        report = ROOT / "build/re/field-palette-source-fixtures.json"
        report.write_text(
            json.dumps(
                dict(
                    passed=True,
                    source="Original65816 FD/E292 table load and FD/E39C visits",
                    snapshots=snapshots,
                ),
                indent=2,
            )
            + "\n"
        )
        c = (ROOT / "tests/test_field_animation.c").read_text()
        retained = [
            (int(p), int(t), int(h, 16))
            for p, t, h in re.findall(
                r"\{(\d+),(\d+),0x([0-9A-Fa-f]+)u\}", array_text(c, "fixtures")
            )
        ]
        self.assertEqual(
            retained,
            snapshots,
            "Native ARM fixtures must match the original code, not a rewritten formula",
        )

    def test_all_timelines_are_bounded_and_overlap_is_one_ordered_group(self):
        for index in range(91):
            tracks = compile_tracks(source_palette(ROM, index), records(ROM, index))
            self.assertLessEqual(len(tracks), 6)
            owned = set()
            for t in tracks:
                self.assertGreater(t["period"], 0)
                self.assertLessEqual(t["intro"] + t["period"], 65535)
                self.assertEqual(sum(t["durations"]), t["intro"] + t["period"])
                cells = set(range(t["first"], t["first"] + t["count"]))
                self.assertFalse(cells & owned)
                owned |= cells
        overlap = compile_tracks(list(range(128)), [Record(0x20, 21, 2, 3), Record(0x30, 22, 2, 4)])
        self.assertEqual(len(overlap), 1)
        self.assertEqual(
            (overlap[0]["first"], overlap[0]["count"], len(overlap[0]["source_records"])),
            (21, 4, 2),
        )


if __name__ == "__main__":
    unittest.main(verbosity=2)
