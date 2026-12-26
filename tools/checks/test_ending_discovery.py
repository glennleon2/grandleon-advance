"""Derive ending routing from the unchanged original scene82 program."""

import hashlib
import json
import unittest
import toolpath  # noqa: F401
from extract_events import ROOT, read_rom, script
from event_memory import accesses


def source_route(rom, story, ocean, crono, epoch):
    # Follow original conditional/jump instructions until the first authored
    # destination. Other commands here change party/presentation after the
    # relevant Crono test; they do not decide which destination is taken.
    index = int.from_bytes(rom[0x360008 + 82 * 14 : 0x36000A + 82 * 14], "little")
    _, body = script.load_script(rom, index)
    flags = bytearray(512)
    flags[0] = story
    flags[0xDD] = ocean * 2
    flags[0x6D] = epoch * 128
    p = 8
    local = 0
    for _ in range(200):
        op = body[p]
        n = script.op_len(body, p)
        args = body[p + 1 : p + n]
        q = p + n
        if op == 0x16:
            x, y, c, jump = args
            a = flags[x + (256 if c & 128 else 0)]
            condition = (a == y, a != y, a > y, a < y, a >= y, a <= y, bool(a & y), bool(a | y))[
                c & 7
            ]
            if not condition:
                q = p + 4 + jump
        elif op == 0x10:
            q = p + 1 + args[0]
        elif op == 0x56:
            flags[int.from_bytes(args[1:3], "little")] = args[0]
        elif op == 0xCF:
            if not crono:
                q = p + 2 + args[1]
        elif op == 0x1C:
            local = flags[args[0]]
        elif op == 0x1A:
            if local != args[0]:
                q = p + 2 + args[1]
        elif op in (0xDD, 0xDE, 0xDF, 0xE0, 0xE1):
            destination = int.from_bytes(args[:2], "little") & 511
            if destination in (271, 84) and story >= 0xD4:
                return 1 if crono else 2
            if destination == 37:
                return 7 if flags[0x1AA] else 6
            return {379: 3, 8: 4, 240: 5, 91: 8, 345: 9, 271: 10, 400: 11, 239: 12}[destination]
        p = q
    raise AssertionError("Original ending router did not choose a destination")


class EndingDiscoveryTests(unittest.TestCase):
    def test_original_router_all_story_and_variant_inputs(self):
        rom = read_rom()
        starts = [0, 0x27, 0x2D, 0x54, 0x66, 0x75, 0x84, 0x8A, 0x99, 0xA2, 0xAB, 0xD4]
        numbers = [3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 11, 1]
        cases = []
        for story in range(256):
            for ocean in (0, 1):
                for crono in (0, 1):
                    for epoch in (0, 1):
                        expected = (
                            3
                            if ocean
                            else numbers[max(i for i, start in enumerate(starts) if story >= start)]
                        )
                        if not ocean and story >= 0xD4 and not crono:
                            expected = 2
                        actual = source_route(rom, story, ocean, crono, epoch)
                        self.assertEqual(actual, expected, (story, ocean, crono, epoch))
                        cases.append([story, ocean, crono, epoch, actual])
        _, body = script.load_script(rom, 9)
        out = ROOT / "build/re/ending-discovery-router.json"
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_text(
            json.dumps(
                dict(
                    source_rom_sha256=hashlib.sha256(rom).hexdigest(),
                    scene=82,
                    script=9,
                    body_sha256=hashlib.sha256(body).hexdigest(),
                    method="Original bytecode branch walk to authored destination",
                    cases=cases,
                    limitations=[
                        "Isolated routing analysis; not an earned ending playthrough.",
                        "DS ending13 has no implemented native boss/ending handoff.",
                    ],
                ),
                indent=2,
            )
            + "\n"
        )

    def test_only_original_completion_site_is_bound(self):
        rom = read_rom()
        locations = []
        for index in range(513):
            try:
                _, body = script.load_script(rom, index)
                p = 0
                while p < len(body):
                    n = script.op_len(body, p)
                    if body[p : p + 2] == bytes((0xFF, 0x9F)):
                        locations.append((index, p))
                    p += n
            except (ValueError, IndexError):
                pass
        self.assertEqual(locations, [(298, 0x43)])
        at = 0x360008 + 479 * 14
        self.assertEqual(int.from_bytes(rom[at : at + 2], "little"), 298)

    def test_original_literal_script_accesses_do_not_alias_port_collection(self):
        rom = read_rom()
        overlaps = []
        for index in range(513):
            try:
                _, body = script.load_script(rom, index)
                p = 0
                while p < len(body):
                    n = script.op_len(body, p)
                    span = accesses(body[p], body[p : p + n])
                    if span:
                        address, size, write = span
                        if address < 0x7E3000 and address + size > 0x7E2F00:
                            overlaps.append((index, p, address, size, write))
                    p += n
            except (ValueError, IndexError):
                pass
        self.assertEqual(overlaps, [])


if __name__ == "__main__":
    unittest.main()
