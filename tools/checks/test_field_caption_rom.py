"""Original65816 caption writers/line service and FF9E blocking-loop fixtures.

Calls to VRAM rebuild, frame housekeeping and VBlank are explicit boundaries;
their internals are not interpreted or claimed covered. All text conversion,
line addresses, source counters and the106 wait requests execute original bytes.
"""

import re
import unittest
import toolpath  # noqa: F401
from c_source import array_text
from extract_assets import ROOT
import port_font
from snes_leaf import ROM, ScreenLeaf
from test_iris_rom import original, table_hash


def cpu():
    c = ScreenLeaf()
    c.bank = 0xC0
    c.dp = 0x100
    c.p = 0x20
    c.y = 0x20
    return c


class CaptionLeaf(ScreenLeaf):
    def __init__(self):
        super().__init__()
        self.line = bytearray(64)
        self.port = 0

    def write(self, address, value, width=16, hardware=False):
        if address == 0x2180:
            if self.port < len(self.line):
                self.line[self.port] = value & 255
            self.port += 1
        super().write(address, value, width, hardware)


def caption_fixture(record, col=0, row=0):
    c = CaptionLeaf()
    c.bank = 0xC0
    c.dp = 0x100
    c.p = 0x20
    c.y = 0x20
    c.bank7f[0x2022] = record
    c.x = 0x21
    c.run(0x3E9C)
    c.write(0xBE3, col, 8)
    c.write(0xBE4, row, 8)
    c.write(0x154, 16, 8)
    plane = bytearray(2048)
    lines = 0
    while c.read(0x154, 8) & 16:
        c.line[:] = bytes(64)
        c.port = 0
        c.run(0x27B5)
        lines += 1
        address = c.read(0xBE5)
        count = c.read(0xBE7) // 2
        for i in range(count):
            plane[address + i - 0x7000] = c.line[i * 2]
        if lines > 64:
            raise AssertionError("Caption did not terminate")
    h = 2166136261
    for byte in plane:
        h = ((h ^ byte) * 16777619) & 0xFFFFFFFF
    return h, lines, c.read(0xBE1), c.read(0xBE4, 8)


def caption_plane(record):
    """The plane of tile indices the original line service leaves for a record."""
    c = CaptionLeaf()
    c.bank = 0xC0
    c.dp = 0x100
    c.p = 0x20
    c.y = 0x20
    c.bank7f[0x2022] = record
    c.x = 0x21
    c.run(0x3E9C)
    c.write(0xBE3, 0, 8)
    c.write(0xBE4, 0, 8)
    c.write(0x154, 16, 8)
    plane = bytearray(2048)
    while c.read(0x154, 8) & 16:
        c.line[:] = bytes(64)
        c.port = 0
        c.run(0x27B5)
        address = c.read(0xBE5)
        for i in range(c.read(0xBE7) // 2):
            plane[address + i - 0x7000] = c.line[i * 2]
    return plane


GRAPHIC = bytes(ord(c) - 64 for c in "GRAPHIC")


def composed(plane, rows, font):
    """Independent model of field_caption_compose: whole-line bitmaps cut into tiles."""
    face, letter_gap, word_gap = 13, 1, 5
    tiles, tilemap = [bytes(64)], [0] * 2048
    for row in range(rows):
        cells = [c if c <= 27 else 0 for c in plane[row * 32 : row * 32 + 32]]
        used = max((c + 1 for c, cell in enumerate(cells) if cell), default=0)
        if bytes(cells[max(used - 7, 0) : used]) == GRAPHIC:
            cells[used] = ord("S") - 64  # DIV-009
        image = [[0] * 272 for _ in range(8)]
        x = 0
        for column, cell in enumerate(cells):
            if not cell:
                continue
            if column == 0 or cells[column - 1]:
                x += letter_gap if column else 0
            elif column > 1 and cells[column - 2]:
                x += word_gap
            else:
                x = column * 8
            columns = [b for b in font[ord("." if cell == 27 else chr(64 + cell)) - 32] if b]
            for bits in columns:
                for y in range(8):
                    if bits >> y & 1:
                        image[y][x] = face
                x += 1
        for column in range(32):
            tile = bytes(image[y][column * 8 + x] for y in range(8) for x in range(8))
            if any(tile):
                if tile not in tiles:
                    tiles.append(tile)
                tilemap[row * 32 + column] = tiles.index(tile)
    return tiles, tilemap


def composed_digest():
    """FNV-1a over every record's map entries, then its tiles' packed pixels."""
    font = port_font.glyphs()
    h = 2166136261
    for record in range(47):
        tiles, tilemap = composed(caption_plane(record), 21, font)
        for value in (
            *tilemap,
            *(a | b << 4 for tile in tiles for a, b in zip(tile[::2], tile[1::2])),
        ):
            h = (h ^ value) * 16777619 & 0xFFFFFFFF
    return h


class SequenceLeaf(ScreenLeaf):
    def __init__(self):
        super().__init__()
        self.waits = []
        self.radii = []

    def next(self, width=8):
        if width == 8 and self.bank == 0xC0:
            op = ROM[self.pc]
            if op == 0x20:
                dest = int.from_bytes(ROM[self.pc + 1 : self.pc + 3], "little")
                if dest in (0x75E9, 0x74E8, 0x74F7, 0x00DE, 0xEC60):
                    if dest == 0xEC60:
                        self.waits.append(
                            (
                                self.read(0x13C, 8),
                                self.read(0x354, 8),
                                self.read(0xBD9, 8),
                                self.bank7f[0x1520],
                                self.bank7f[0x1522],
                                self.read(0xBDB, 8),
                            )
                        )
                    self.pc += 3
                    return 0xEA
            if self.pc == 0x2748 and op == 0x22:
                self.radii.append(self.read(0x354, 8))
                self.pc += 4
                return 0xEA
        return super().next(width)


class OriginalCaptionServices(unittest.TestCase):
    def test_returning_destination_mirrors_live_loader_slots(self):
        for entry in (0x3B1B, 0x3B45):
            for hi in (0, 3, 0x85, 0xFF):
                c = cpu()
                c.bank7f[0x2022:0x2026] = bytes((0x12, hi, 8, 13))
                c.run(entry)
                self.assertEqual(
                    (c.read(0x100), c.read(0x102), c.read(0x104, 8)),
                    (0x12 | ((hi & 1) << 8), 0x0D08, ((hi >> 1) & 15) | (hi & 128)),
                )
                self.assertEqual(c.read(0x11E, 8), int(entry == 0x3B45))
                self.assertEqual((c.x, c.p & 1), (0x25, 1))

    def test_request_bits_and_scroll_operands(self):
        for entry, bit in ((0x3ED6, 4), (0x3EDE, 8), (0x3EE2, 16)):
            c = cpu()
            c.write(0x154, 0x83, 8)
            c.run(entry)
            self.assertEqual((c.read(0x154, 8), c.x, c.p & 1), (0x83 | bit, 0x21, 0))
        for x, y in ((0, 0), (31, 32), (255, 255)):
            c = cpu()
            c.bank7f[0x2022:0x2024] = bytes((x, y))
            c.run(0x3EE6)
            self.assertEqual(
                (c.read(0x1D8F), c.read(0x1D91), c.x, c.p & 1), (x * 8, y * 8, 0x23, 0)
            )
            c = cpu()
            c.bank7f[0x2022:0x2024] = bytes((x, y))
            c.run(0x3F12)
            self.assertEqual((c.read(0xBE3, 8), c.read(0xBE4, 8), c.x, c.p & 1), (x, y, 0x23, 1))

    def test_all_original_record_plane_hashes(self):
        source = (ROOT / "tests/test_field_sequence.c").read_text()
        section = array_text(source, "source_caption_hashes")
        hashes = [int(s, 16) for s in re.findall(r"0x([0-9a-f]+)u", section)]
        self.assertEqual(len(hashes), 47)
        for record, expected in enumerate(hashes):
            self.assertEqual(caption_fixture(record)[0], expected)

    def test_menu_font_lines_match_the_native_fixture(self):
        source = (ROOT / "tests/test_field_sequence.c").read_text()
        expected = int(re.search(r"COMPOSED_CAPTIONS_DIGEST = 0x([0-9a-f]+)u", source)[1], 16)
        self.assertEqual(composed_digest(), expected)

    def test_caption_cursor_and_page_wrap(self):
        self.assertEqual(caption_fixture(0), (0x182BFAE3, 3, 24, 4))
        self.assertEqual(caption_fixture(37, 31, 63)[1:], (1, 1859, 65))

    def test_map_pulse_executes_106_waits_and_original_radius_order(self):
        c = SequenceLeaf()
        c.bank = 0xC0
        c.dp = 0x100
        c.p = 0x20
        c.write(0x139, 12, 8)
        c.run(0x264F, 0x2722)
        self.assertEqual(len(c.waits) + 1, 106)  # The final BRL tail is one more VBlank request.
        self.assertEqual(c.radii, list(range(1, 40, 2)) + [41] * 32 + list(range(41, 2, -2)))
        self.assertEqual(
            [wait[2:] for wait in c.waits], [(0, 0x13, 0x11, 0)] * 33 + [(0x22, 0x13, 0x11, 0)] * 72
        )
        self.assertEqual(
            (c.read(0x139, 8), c.read(0x13C, 8), c.read(0x128, 8), c.read(0xBD9, 8)), (13, 1, 0, 0)
        )
        for state, expected_state, expected_pc in (
            (0, 12, 0x20),
            (12, 12, 0x20),
            (13, 13, 0x22),
            (7, 7, 0x20),
        ):
            c = cpu()
            c.write(0x139, state, 8)
            c.run(0x41C8)
            self.assertEqual((c.read(0x139, 8), c.x), (expected_state, expected_pc))

    def test_preserved_circle_tables_match_native_fixtures(self):
        source = (ROOT / "tests/test_field_sequence.c").read_text()
        section = array_text(source, "source_pulse_hashes")
        hashes = [int(s, 16) for s in re.findall(r"0x([0-9a-f]+)u", section)]
        raster = None
        for radius, expected in zip(
            list(range(1, 40, 2)) + [41] * 32 + list(range(41, 2, -2)), hashes
        ):
            raster = original(120, 32, radius, 128, raster)
            self.assertEqual(table_hash(raster), expected)
        self.assertEqual(len(hashes), 72)


if __name__ == "__main__":
    unittest.main(verbosity=2)
