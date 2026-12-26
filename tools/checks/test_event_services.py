"""Every script-visible engine address and FF selector has a recorded owner."""

import re
import unittest

import toolpath  # noqa: F401
from c_source import array_text, unspaced
import event_audit as audit
import event_services as services
from event_memory import accesses, canonical
from extract_events import movement_boxes
from lz import lz_decompress
from opening_content import EVENT_ONLY_SCENES, EVENT_SCENES
import script
import sprites
from snes_leaf import Leaf


def field_leaf():
    cpu = Leaf()
    cpu.bank = 0xC0
    cpu.dp = 0x1D00
    # Leave $01FE (the scene header offset) clear of the synthetic return.
    cpu.s = 0x1CF
    return cpu


class EventServices(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rom = audit.read_rom()
        cls.addresses = set()
        cls.tile_writes = set()
        for scene in dict.fromkeys(EVENT_SCENES):
            _, _, body = audit.load_program(cls.rom, scene)
            p = 0
            while p < len(body):
                n = script.op_len(body, p)
                span = accesses(body[p], body[p : p + n])
                if span:
                    address = canonical(span[0])
                    cls.addresses.add(address)
                    if span[2] and 0x7F0400 <= address < 0x7F0580:
                        cls.tile_writes.add((address, span[1]))
                p += n

    def test_every_engine_address_has_a_registered_owner(self):
        pages = [a for a in self.addresses if a >= 0x7E0000 and not 0x7F0000 <= a < 0x7F0400]
        missing = [f"{a:06X}" for a in sorted(pages) if not services.memory_service(a)]
        self.assertEqual(missing, [])

    def test_demo_battles_stay_behind_the_attract_flag(self):
        setters, demo = set(), {}
        for scene in dict.fromkeys(EVENT_SCENES):
            _, functions, body = audit.load_program(self.rom, scene)
            p = 0
            starts = sorted({e for obj in functions for e in obj})
            guarded = False
            while p < len(body):
                n = script.op_len(body, p)
                i = body[p : p + n]
                if p in starts:
                    guarded = False
                if i[0] == 0x16 and i[1] == 0x57 and i[2] & 4 and i[3] & 7 == 6:
                    guarded = True
                if i[0] == 0x65 and i[1] == 2 and i[2] == 0x57:
                    setters.add(scene)
                span = accesses(i[0], i)
                # Scene 0, the new-game boot, clears the byte with 56 00 57 00.
                if span and span[2] and span[0] == 0x7F0057 and not (i[0] == 0x56 and not i[1] & 4):
                    setters.add(scene)
                if i[0] == 0xD8 and i[1] & 0x20:
                    demo[scene] = guarded
                p += n
        self.assertEqual(setters, {431, 433})
        self.assertEqual(demo, {125: True, 134: True, 135: True, 173: True})

    def test_native_rows_cite_code_that_exists(self):
        for row in services.MEMORY:
            if row["status"] in ("native", "partial"):
                path, text = row["evidence"].split(":", 1)
                source = (audit.ROOT / path).read_text(encoding="utf-8")
                self.assertIn(unspaced(text), unspaced(source), row["evidence"])

    def test_rows_do_not_overlap(self):
        ordered = sorted(services.MEMORY, key=lambda r: r["first"])
        for a, b in zip(ordered, ordered[1:]):
            self.assertLess(a["last"], b["first"])

    def test_tile_dma_art_sources_are_constant(self):
        # Rate words are read live. The generated art patches bind the eight
        # source addresses in the back half of each 32-byte record.
        self.assertTrue(self.tile_writes)
        for address, width in self.tile_writes:
            self.assertLessEqual((address & 31) + width, 16, hex(address))

    def test_box_defaults_match_the_original_loader(self):
        pointers = sprites.get_entries_3byte(self.rom, 0x361E00, 202)
        for scene, box in movement_boxes(self.rom).items():
            with self.subTest(scene=scene):
                cpu = field_leaf()
                offset = scene * 14
                header = self.rom[0x360000 + offset : 0x36000E + offset]
                if header[10] & 0x80:
                    map_id = int.from_bytes(header[4:6], "little")
                    packet = lz_decompress(self.rom, pointers[map_id])
                    cpu.write(0xB500, packet[0], 8)
                    cpu.run(0xA3D9, stop=0xA3F5)
                cpu.write(0x01FE, offset)
                cpu.run(0x7477)
                self.assertEqual(tuple(cpu.mem[0x1D1A:0x1D1E]), box)

    def test_box_directions_match_original_motion_filter(self):
        tests = (audit.ROOT / "tests/test_game.c").read_text(encoding="utf-8")
        rows = tests.split("field_mask_cases[][7] = {", 1)[1].split("};", 1)[0]
        cases = re.findall(r"\{([^}]+)\}", rows)
        self.assertTrue(cases)
        for case in cases:
            *box, x, y, expected = (int(n, 0) for n in case.split(","))
            with self.subTest(box=box, x=x, y=y):
                allowed = 0
                for velocity, horizontal, vertical in ((0xF0, 0x20, 0x40), (0x20, 0x10, 0x80)):
                    cpu = field_leaf()
                    cpu.mem[0x1D1A:0x1D1E] = bytes(box)
                    cpu.write(0x0197, 6, 8)  # Current actor's coordinate offset.
                    cpu.write(0x1807, x, 8)
                    cpu.write(0x1887, y, 8)
                    cpu.write(0x1D2E, velocity, 8)
                    cpu.write(0x1D30, velocity, 8)
                    cpu.run(0x9175)
                    if cpu.read(0x1D32, 8):
                        allowed |= horizontal
                    if cpu.read(0x1D33, 8):
                        allowed |= vertical
                self.assertEqual(allowed, expected)

    def test_bg3_wave_matches_original_hdma_words(self):
        tests = (audit.ROOT / "tests/test_field_sequence.c").read_text(encoding="utf-8")
        rows = array_text(tests, "source_bg3_wave")
        cases = re.findall(r"\{([^}]+)\}", rows)
        self.assertTrue(cases)
        for case in cases:
            phase, x, *offsets = (int(n, 0) for n in case.split(","))
            with self.subTest(phase=phase, x=x):
                cpu = field_leaf()
                cpu.bank = 0xFD
                cpu.write(0x1DFB, (phase - 1) & 255, 8)
                cpu.write(0x1D8F, x)
                cpu.write(0x1D91, 0xBEEF)
                cpu.run(0xC5E2, stop=0xC6D7)
                self.assertEqual(cpu.read(0x1DFB, 8), phase)
                for line, offset in enumerate(offsets):
                    self.assertEqual(cpu.read(0x1D27 + line * 4), (x + offset) & 65535)
                    self.assertEqual(cpu.read(0x1D29 + line * 4), 0xBEEF)

    def test_script_velocity_precedes_controller_velocity(self):
        for bias in (0, 0x10, 0xF0, 0x7F, 0x80):
            for pc, direction, offset in (
                (0x8925, 1, 0x2E),
                (0x8944, -1, 0x2E),
                (0x8963, -1, 0x30),
                (0x8982, 1, 0x30),
            ):
                cpu = field_leaf()
                cpu.p = 0x20
                cpu.write(0x1D2A, bias, 8)
                cpu.write(0x1D2B, bias, 8)
                cpu.run(0x88E5)
                self.assertEqual((cpu.read(0x1D2E, 8), cpu.read(0x1D30, 8)), (bias, bias))
                for running in (False, True):
                    cpu.write(0x1D00 + offset, bias, 8)
                    cpu.write(0xF8, 2 if running else 0, 8)
                    cpu.run(pc)
                    self.assertEqual(
                        cpu.read(0x1D00 + offset, 8),
                        (bias + direction * (32 if running else 16)) & 255,
                    )

    def test_bg3_flag_selects_the_wave_table(self):
        for flag in (0, 1, 0x80):
            cpu = Leaf()
            cpu.bank = 0xFD
            cpu.p = 0
            cpu.write(0x1DF9, flag, 8)
            cpu.write(0x1D8F, 0xF01D)
            cpu.write(0x1D91, 0x1C0)
            cpu.write(0x1518, 0x2468)
            cpu.write(0x151A, 0x1357)
            cpu.run(0xC5C5, stop=0xC5E2 if flag else 0xC5DE)
            self.assertEqual(
                (cpu.read(0x1518), cpu.read(0x151A)), (0x2468, 0x1357) if flag else (0xF01D, 0x1C0)
            )

    def test_battle_results_bit_seven_clears_only_the_keep_song_bit(self):
        for flag in (0, 1, 2, 0x10, 0x80, 0xFF):
            cpu = Leaf()
            cpu.bank = 0xCD
            cpu.p = 0x20
            cpu.write(0x2A21, flag, 8)
            cpu.write(0x2A1F, 0xE7, 8)
            cpu.run(0x03B4, stop=0x03C1)
            self.assertEqual(cpu.read(0x2A1F, 8), 0xA7 if flag & 0x80 else 0xE7)

    def test_original_battle_result_and_effect_flag_branches(self):
        class ResultLeaf(Leaf):
            def __init__(self):
                super().__init__()
                self.bank = 0xCD
                self.calls = []

            def read(self, address, width=16):
                return super().read(0x1EC if address == 0x7F01EC else address, width)

            def next(self, width=8):
                if self.pc in (0x0DB1, 0x0D93, 0x0E79, 0x3E75):
                    self.calls.append(self.pc)
                    self.pc += 1
                    return 0x60  # Return at the audio/effect or PPU wait boundary.
                return super().next(width)

        for flags, loss, route in (
            (0, 0, ()),
            (1, 0, (0x0DB1,)),
            (1, 1, (0x0D93,)),
            (0x10, 0, ()),
            (0x10, 1, (0x0D93,)),
            (0x11, 1, (0x0D93,)),
        ):
            cpu = ResultLeaf()
            cpu.write(0x2A21, flags, 8)
            cpu.write(0x1EC, loss, 8)
            cpu.run(0x03EE, stop=0x040D)
            self.assertEqual(tuple(cpu.calls), route)
            cpu.run(0x0438, stop=0x043B)
            self.assertEqual(cpu.read(0x2A21, 8), 0)
        for flags, layers, wait in ((0, 0, 0), (0, 4, 15), (1, 0, 31), (1, 4, 31)):
            cpu = ResultLeaf()
            cpu.write(0x2A21, flags, 8)
            cpu.write(0x2C67, layers, 8)
            cpu.write(0xBE89, 0x17, 8)
            cpu.run(0x0EFD, stop=0x0F2D)
            self.assertEqual(cpu.calls.count(0x3E75), wait)
            self.assertEqual(cpu.read(0xBE89, 8), 0x15 if flags & 1 else 0x13)
            cpu.bank = 0xD1
            cpu.write(0xCD46, 0xFF, 8)
            cpu.run(0xF337, stop=0xF343)
            self.assertEqual(cpu.read(0xCD46, 8), 0xFD if flags & 1 else 0xFF)

    def test_battle_palette_bit_controls_record_retention_and_retarget(self):
        for flags in (0, 2, 0x80, 0xFF):
            cpu = Leaf()
            cpu.bank = 0xD1
            cpu.write(0x2A21, flags, 8)
            for i in range(8):
                cpu.write(0x0520 + i * 12, 0x20, 8)
                cpu.write(0x0521 + i * 12, 0xA1 if i & 1 else 0x21, 8)
            cpu.run(0xF2DD, stop=0xF2F8)
            for i in range(8):
                self.assertEqual(
                    cpu.read(0x0520 + i * 12, 8), 0 if i & 1 and not flags & 2 else 0x20
                )
            for page, xor in ((0x2100, 0), (0x2300, 0x53)):
                cpu.mem[page : page + 256] = bytes(i ^ xor for i in range(256))
            cpu.run(0xE70A, stop=0xE776)
            self.assertEqual(cpu.read(0x0575, 8), 0xE1 if flags & 2 else 0xA1)
            for page, xor in ((0x2100, 0), (0x2300, 0x53)):
                for i in range(256):
                    src = i ^ 0x80 if i & 0x60 else i
                    self.assertEqual(cpu.mem[page + i], src ^ xor)

    def test_blank_stages_use_the_original_headers_and_packets(self):
        generated = (audit.ROOT / "build/generated/events.c").read_text()
        stages = generated.split("const CtOpeningScene ct_event_stages[] = {", 1)[1].split("};", 1)[
            0
        ]
        ids = tuple(int(s) for s in re.findall(r"\.id=(\d+)", stages))
        self.assertEqual(ids, tuple(s for s in EVENT_ONLY_SCENES if s != 271 and s < 496))
        for scene in ids:
            header = self.rom[0x360000 + scene * 14 : 0x36000E + scene * 14]
            self.assertEqual(header[1:3], b"\xff\xff", scene)
            _, objects, _ = audit.load_program(self.rom, scene)
            self.assertTrue(objects)

    def test_table_generation_covers_every_selector(self):
        self.assertEqual(services.generate_c().count("EVENT_FF_"), 256)
        self.assertEqual(services.ff_service(0x9F)["action"], "COMPLETE")
        for selector in (0x26, 0x2A, 0x9B):
            self.assertEqual(services.ff_service(selector)["action"], "SEQUENCE")


if __name__ == "__main__":
    unittest.main(verbosity=2)
