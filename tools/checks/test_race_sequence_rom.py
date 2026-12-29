"""Bounded original65816 sequence/race fixtures over isolated64KiB scratch.

The verified cartridge supplies the executable overlay. Audio handshakes are
explicit leaf boundaries: mailbox writes remain observed, while sound-driver
execution is excluded. No game/emulator/save data is modified.
"""

from __future__ import annotations
import re
import unittest
import toolpath  # noqa: F401
from cartridge import ROOT
from snes_leaf import OVERLAY, OverlayLeaf, ProjectionLeaf, put, seed_memory

LOGIC_SPANS = (
    (0x44, 0x7A),
    (0x380, 0x1C),
    (0x920, 0x30),
    (0xA00, 0x140),
    (0x46CE, 2),
    (0x46E4, 2),
    (0x510D, 1),
    (0xE111, 1),
    (0xE113, 1),
    (0xE131, 1),
    (0xE133, 1),
)


def logic_hash(w):
    h = 2166136261
    for at, n in LOGIC_SPANS:
        for b in w[at : at + n]:
            h = ((h ^ b) * 16777619) & 0xFFFFFFFF
    return h


def race_seed(case):
    w = seed_memory()
    for at, value in (
        (0x55, 0x4000),
        (0x59, 0x4000),
        (0x7A, 0x3000),
        (0x7E, 0x5000),
        (0x4E, 0x6000),
        (0x73, 0x2000),
        (0xA8, 0x20),
        (0xA2, 1),
        (0xB6, 0x0200),
        (0xB8, 0x0100),
        (0x98, 0x8000),
    ):
        put(w, at, value)
    # Independent valid gameplay arrangements cover steering, boost edges,
    # active boost, front/back/side collisions, finish and score tiers.
    if case == 0:
        return w
    if case == 1:
        put(w, 0x06, 0x8000)
        put(w, 0x9A, 3)
    elif case == 2:
        put(w, 0x06, 0x0200)
    elif case == 3:
        put(w, 0x06, 0x0100)
    elif case == 4:
        put(w, 0x4A, 0x7F80)
        put(w, 0x6F, 0x7000)
        put(w, 0xBA, 8)
        put(w, 0x9A, 2)
    elif 5 <= case <= 12:
        side = (1, 2, 0x10, 0x11, 0x12, 0x20, 0x21, 0x22)[case - 5]
        put(w, 0xA8, side)
        put(w, 0x4E, 0x3000)
        put(w, 0x73, 0x3000)
        put(w, 0x51, 0x2000)
        put(w, 0x76, 0x2000)
        put(w, 0x4A, 0x2000)
        put(w, 0x6F, 0x4000)
    elif 13 <= case <= 22:
        score = (0, 122, 123, 777, 1000, 1234, 1300, 1500, 2000, 3000)[case - 13]
        put(w, 0x53, 8)
        put(w, 0x69, score * 2)
        put(w, 0x8E, 9)
    elif case == 23:
        put(w, 0x78, 8)
        put(w, 0x4A, 0x2000)
        put(w, 0x6F, 0x4000)
    elif case >= 24:
        # Fixed deterministic generated states, not implementation answers.
        rng = case * 0x9E3779B1 & 0xFFFFFFFF
        for at, limit in (
            (0x4A, 0x8000),
            (0x6F, 0x8000),
            (0x4E, 0x7001),
            (0x73, 0x7001),
            (0x51, 65536),
            (0x76, 65536),
            (0x65, 0x300),
            (0x67, 0x300),
            (0x8A, 0x300),
            (0x8C, 0x300),
            (0x69, 0x2000),
        ):
            rng = (rng * 1664525 + 1013904223) & 0xFFFFFFFF
            put(w, at, rng % limit)
        put(w, 0x53, case % 8)
        put(w, 0x78, (case + 1) % 8)
        put(w, 0x06, (0, 0x100, 0x200, 0x8000)[case & 3])
        put(w, 0x9A, case % 4)
    return w


def original_race(case):
    c = OverlayLeaf(race_seed(case))
    c.run(0x485D)
    return c.result, logic_hash(c.mem)


WIN_CASES = 32
WIN_TASKS = (0x4677, 0x416D)


def win_seed(case):
    """The race just won: both modes, the camera's turn, the lanes and the skip button."""
    w = race_seed(24 + case)
    story = case & 1
    for at, value in (
        (0x44, story),
        (0x384, 9 * story),
        (0x388, case % 5 == 4),
        (0x88, case >> 1 & 1),
        (0xB0, 1 + (case % 7 == 6)),
        (0xB2, (0, 1, 0x80, 0xFF)[case >> 2 & 3]),
        (0x06, 0x80 * (case % 3 == 2)),
        (0x9C, 0x3FF + (case >> 3 & 1)),
        (0x9E, 8),
        (0xA2, case >> 1 & 1),
        (0x08, case),
        (0xA00, 0x9F + case % 3),
        (0xA0C, 0x37 + case % 3),
        (0xA04, 0x8F + case % 3),
    ):
        put(w, at, value)
    if case % 3 == 0:
        put(w, 0x4E, 0x4000)
    if story and case & 2:
        put(w, 0x46CE, 0x6000)
        put(w, 0x46E4, 0x2000)
    return w


def original_win(case, task):
    c = OverlayLeaf(win_seed(case))
    c.run(task)
    return logic_hash(c.mem)


def script_seed(case):
    w = seed_memory()
    for i in range(16):
        put(w, 0xA00 + i * 2, (case * 257 + i * 73) & 65535)
    if case < 16:
        body = bytes((case, 0x01, 0x80, 0xFC))
    elif case < 32:
        body = bytes((0x10 | (case & 15), 0xFF, 0xFF, 0xFC))
    elif case < 48:
        body = bytes((0x20 | (case & 15), (15 - (case & 15)) * 2, 0xFC))
    elif case < 64:
        body = bytes((0x30 | (case & 15), (15 - (case & 15)) * 2, 0xFC))
    else:
        bodies = {
            64: bytes((0xF2, 0x23, 1, 0xEF, 0xBE, 0xFC)),
            65: bytes((0xF1, 0x21, 3, 0x5A, 0xFC)),
            66: bytes((0xFA, 0x34, 0x12, 0xF8, 0x78, 0x56, 0xFC)),
            67: bytes(
                (0xFA, 0x34, 0x12, 0xF9, 0x34, 0x12, 0xF8, 0x78, 0x56, 0xF7, 0x78, 0x56, 0xFC)
            ),
            68: bytes((0xFE, 6, 0x2E, 0xFF, 0xFF, 0xFF, 0xFC)),
            69: bytes((0xFD, 6, 0x2E, 0xFF, 0xFF, 0xFF, 0xFC)),
            70: bytes((0xFC,)),
            71: bytes((0xFF,)),
            72: bytes((0xF3, 8, 0x2E, 0xFC, 0, 0, 0, 0, 7, 1, 0x80, 0xF4)),
            73: bytes((0xF5, 4, 0xFC)),
            74: bytes((0xF5, 0, 0xFC)),
            75: bytes((0xF6, 0x19, 0x98, 0x80, 0, 0xFC)),
            76: bytes((0xF0, 0x59, 0x3F, 0xFC)),
            77: bytes((0x90, 0, 0, 0, 0x2E, 0xFC)),
            78: bytes((0x90, 3, 0, 0, 0x2E, 0xFC)),
            79: bytes((0x80, 2, 0, 0, 0x2E, 0xFC)),
            80: bytes((0x90, 1, 0, 0, 0x2E, 0xFC)),
        }
        body = bodies[case]
        if case == 80:
            put(w, 0xA22, 1)
    w[0x2E00 : 0x2E00 + len(body)] = body
    put(w, 0xA20, 0x2E00)
    return w


def script_hash(w):
    h = 2166136261
    for at, n in ((0, 2), (0x123, 2), (0x321, 1), (0x920, 0x30), (0xA00, 256), (0x1E00, 4)):
        for b in w[at : at + n]:
            h = ((h ^ b) * 16777619) & 0xFFFFFFFF
    return h


def original_script(case):
    c = OverlayLeaf(script_seed(case))
    c.bank = 0xC3
    c.dp = 0xA00
    c.run(0x0B03)
    return script_hash(c.mem)


PROJECTION_SPANS = (
    (0x44, 0x7A),
    (0xA00, 0x140),
    (0x1400, 0x146),
    (0x700, 0x220),
    (0xF100, 0x708),
    (0x35FD, 2),
    (0x360B, 2),
    (0x3616, 2),
    (0x3623, 2),
    (0x362B, 2),
    (0x3632, 8),
    (0x5171, 2),
)


def projection_seed(case):
    w = race_seed(0)
    values = (
        (0x13, 0x900),
        (0x0A00, 0x60 + (case % 4) * 8),
        (0x0A02, 0x3F0 + case),
        (0x0A04, 0x80 + (case % 3) * 8),
        (0x0A0A, (0, 64, 128, 255, 256, 384, 512, 768)[case % 8]),
        (0x0A0C, 0x60),
        (0x0A10, 16),
        (0x0A16, case & 1),
        (0x0A18, (case // 8) & 7),
        (0x0A12, 3),
        (0x0B04, 0xFFE0 + case),
        (0x0B1A, 1),
        (0x8E, ((case % 5) - 2) * 32),
        (0x69, case * 127),
        (0x9A, case % 4),
        (0x35FD, 0x45B0),
        (0x63, case & 1),
        (0x88, (case >> 1) & 1),
    )
    for at, value in values:
        put(w, at, value & 65535)
    w[0x700:0x900] = bytes((0xE0,)) * 512
    return w


def projection_hash(w):
    h = 2166136261
    for at, n in PROJECTION_SPANS:
        for b in w[at : at + n]:
            h = ((h ^ b) * 16777619) & 0xFFFFFFFF
    return h


def original_projection(case, task):
    c = ProjectionLeaf(projection_seed(case), joy=(case & 3) * 0x101)
    c.run(task)
    return projection_hash(c.mem)


def original_tiles(case):
    c = ProjectionLeaf()
    c.bank = 0xC3
    c.p = 0x20
    c.x = 0x0C00
    c.y = 0x0200
    c.wmaddr = 0xB574
    c.run(0x09E9)
    rows = bytes(((i * 37 + (i >> 3)) ^ (case * 73)) & 255 for i in range(2048))
    c.bank7f[0x200:0xA00] = rows
    c.bank = 0x7E
    c.db = 0x7F
    c.dp = 0
    c.p = 0
    c.run(0xB574)
    return bytes(c.mem[0xC00:0x1400])


class OriginalRace(unittest.TestCase):
    def test_original_overlay_identity_and_bounds(self):
        self.assertEqual(len(OVERLAY), 34175)
        self.assertLess(0x3000 + len(OVERLAY), 65536)

    def test_race_original_cases_execute(self):
        for case in range(64):
            result, digest = original_race(case)
            self.assertIn(result, (0, 0x4677, 0x485D))
            self.assertNotEqual(digest, 0)

    def test_win_fixtures_match_the_original(self):
        source = (ROOT / "tests/test_sequence_core.c").read_text(encoding="utf-8")
        table = source.split("win_fixtures[][2] = {")[1].split("};")[0]
        native = [int(value, 16) for value in re.findall(r"0x([0-9a-f]+)u", table)]
        original = [original_win(case, task) for case in range(WIN_CASES) for task in WIN_TASKS]
        self.assertEqual(native, original)

    def test_shared_interpreter_original_cases_execute(self):
        for case in range(81):
            self.assertNotEqual(original_script(case), 0)

    def test_original_projection_calls_execute(self):
        for task in (0x42CE, 0x4D0D, 0x4F54, 0x428B, 0x4447, 0x449C):
            for case in range(16):
                self.assertNotEqual(original_projection(case, task), 0)

    def test_original_generated_tile_walk_executes(self):
        for case in range(4):
            self.assertEqual(len(original_tiles(case)), 2048)


if __name__ == "__main__":
    unittest.main(verbosity=2)
