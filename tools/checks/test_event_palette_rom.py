"""Execute the original field palette writers and FD/E39C record service.

The retained ARM fixture is generated ONLY by the unchanged ROM's instructions.
Scratch RAM is private to this test. No captured game/save state supplies it.
"""

import argparse
import json
import unittest
import toolpath  # noqa: F401
from c_source import array_text
from extract_assets import ROOT, ROM_SHA256
from snes_leaf import ScreenLeaf


def fnv(data):
    h = 2166136261
    for b in data:
        h = ((h ^ b) * 16777619) & 0xFFFFFFFF
    return h


def original(mode, sub, rate, acc, limit, ticks):
    c = ScreenLeaf()
    c.bank = 0xFD
    c.db = 0
    c.dp = 0x500
    c.p = 0x20
    c.y = 0
    c.mem[0x520:0x52C] = bytes((mode, 16, 16, 8, 0, rate, sub, acc, limit, 0, 0, 0))
    for i in range(16):
        c.write(0x2020 + i * 2, (i * 1513) & 32767)
        c.write(0x2220 + i * 2, (0x1234 + i * 257) & 32767)
    for _ in range(ticks):
        c.a = 0
        c.p = 0x20
        c.dp = 0x500
        c.db = 0
        c.bank = 0xFD
        c.s = 0x1FFF
        c.run(0xE39C)
    return c, fnv(c.mem[0x2220:0x2240])


def fixtures():
    result = []
    for mode in (0x40, 0x50):
        for sub in range(7):
            for rate, acc, lim in ((2, 255, 0), (2, 0, 255), (0x80, 0, 255)):
                for tick in (1, 2, 20, 128):
                    c, h = original(mode, sub, rate, acc, lim, tick)
                    result.append(
                        (
                            mode,
                            sub,
                            rate,
                            acc,
                            lim,
                            tick,
                            c.mem[0x520],
                            c.mem[0x524],
                            c.mem[0x527],
                            h,
                        )
                    )
    for mode in (0x40, 0x50):
        for rate, acc, lim, tick in (
            (0, 0, 255, 256),
            (1, 0, 255, 32),
            (255, 255, 0, 255),
            (1, 0, 0, 1),
        ):
            c, h = original(mode, 0, rate, acc, lim, tick)
            result.append(
                (mode, 0, rate, acc, lim, tick, c.mem[0x520], c.mem[0x524], c.mem[0x527], h)
            )
    return result


def header(rows):
    return (
        "/* Original 65816 FD/E39C fixtures; tools/checks/test_event_palette_rom.py. */\n"
        "static const struct PaletteSourceFixture {\n"
        "    uint8_t mode, sub, rate, acc, limit;\n"
        "    uint16_t ticks;\n"
        "    uint8_t final_mode, clock, factor;\n"
        "    uint32_t hash;\n"
        "} palette_source_fixtures[] = {\n"
        + "".join("    {" + ", ".join(map(str, r[:-1])) + ", 0x%08xu},\n" % r[-1] for r in rows)
        + "};\n"
    )


class OriginalEventPalette(unittest.TestCase):
    def test_native_fixture_matches_original_record_visits_and_live_words(self):
        rows = fixtures()
        native = (ROOT / "tests/event_palette_fixtures.inc").read_text()
        self.assertEqual(
            array_text(native, "palette_source_fixtures") + ",",
            array_text(header(rows), "palette_source_fixtures"),
        )
        (ROOT / "build/re/event-palette-source-fixtures.json").write_text(
            json.dumps(
                dict(
                    passed=True,
                    source_rom_sha256=ROM_SHA256,
                    source="FD/E39C original instructions",
                    scope="Isolated palette records and 16 live words; not gameplay",
                    fixtures=rows,
                ),
                indent=2,
            )
            + "\n"
        )

    def test_original_actor_writer_seeds_ramps_and_preserves_unrelated_slots(self):
        for select in (0x40, 0x43, 0x50, 0x54):
            c = ScreenLeaf()
            c.bank = 0xC0
            c.db = 0x7E
            c.dp = 0x100
            c.p = 0x20
            c.y = 0x20
            c.write(0x16D, 6, 8)
            c.write(0xF87, 4, 8)
            c.bank7f[0x2022:0x2026] = bytes((select, 0x1F, 0xF0, 2))
            c.run(0x4892)
            self.assertEqual(
                list(c.mem[0x520:0x529]), [select & 0xF0, 0xA1, 15, 8, 0, 2, select & 15, 255, 0]
            )
            self.assertEqual((c.x, c.p & 1), (0x25, 1))

    def test_original_room_object_initializes_gate_palette_tail(self):
        c = ScreenLeaf()
        c.bank = 0xC0
        c.db = 0x7E
        c.dp = 0x100
        c.p = 0x20
        c.y = 0x20
        c.write(0x16D, 0, 8)
        c.write(0xF81, 0, 8)
        c.bank7f[0x2022:0x202B] = bytes.fromhex("8d0800e44c84404330")
        c.run(0x4892)
        for base in (0x2100, 0x2300):
            self.assertEqual(
                [c.read(base + index * 2) for index in (13, 14, 15)],
                [0x4CE4, 0x4084, 0x3043],
            )

    def test_original_full_table_consumes_and_yields(self):
        for select, width in ((0x20, 4), (0x40, 5), (0x50, 5)):
            c = ScreenLeaf()
            c.bank = 0xC0
            c.db = 0x7E
            c.dp = 0x100
            c.p = 0x20
            c.y = 0x20
            c.write(0x16D, 6, 8)
            c.bank7f[0x2022:0x2026] = bytes((select, 0x1F, 0xF0, 2))
            for i in range(8):
                c.write(0x520 + i * 12, 0x20, 8)
            c.run(0x4892)
            self.assertEqual((c.x, c.p & 1), (0x20 + width, 0))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--generate", action="store_true")
    args = parser.parse_args()
    if args.generate:
        (ROOT / "tests/event_palette_fixtures.inc").write_text(header(fixtures()))
    else:
        unittest.main(argv=["test_event_palette_rom"], verbosity=2)
