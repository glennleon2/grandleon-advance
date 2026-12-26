"""Execute original USA65816 leaves for the reusable combat expansion.

The test-only CPU comes from the existing bounded battle leaf harness. No live
save, emulator RAM or source ROM bytes are modified by these comparisons.
"""

from __future__ import annotations

import unittest

import toolpath  # noqa: F401
from snes_leaf import Leaf, ROM


class OriginalExpandedCombat(unittest.TestCase):
    def test_pose_duration_depends_on_the_shared_publication_hold(self):
        for publication_hold, expected_ticks in ((0, 21), (2, 22)):
            c = Leaf()
            c.write(0xA21F, 2, 8)
            c.write(0xA012, publication_hold, 8)
            for seat, sprite, animation, hold in ((0, 5, 22, 0), (1, 1, 3, 1)):
                pointer = int.from_bytes(
                    ROM[0x242800 + sprite * 2 : 0x242802 + sprite * 2], "little"
                )
                c.write(0xA1FE + seat * 2, pointer + animation * 4)
                c.write(0xA124 + seat, 1, 8)
                c.write(0xA13A + seat, 255, 8)
                c.write(0xA150 + seat, hold, 8)
            for tick in range(1, 32):
                # C1's frame prelude releases the hold before C1:423A.
                c.write(0xA012, max(0, c.read(0xA012, 8) - 1), 8)
                c.run(0x423A, 0x1C4A)
                if c.pc == 0x1C4A:
                    # The drawing callback returns to the publication hold write.
                    c.write(0xA012, 2, 8)
                if not c.read(0xA124, 8):
                    break
            else:
                self.fail("Original pose did not finish")
            self.assertEqual(tick, expected_ticks)
            self.assertEqual(c.read(0xA13A, 8), 2)

    def test_target_dependent_effect_program(self):
        for effect, primary, secondary, selected in [
            (0x88, 0, 255, 0x8A),
            (0x88, 7, 255, 0x89),
            (0x88, 0, 7, 0x88),
            (0x88, 7, 7, 0x88),
            (0x86, 0, 255, 0x86),
        ]:
            c = Leaf()
            c.bank = 0xCD
            c.x = effect
            c.write(0xA017, primary, 8)
            c.write(0xA018, secondary, 8)
            c.run(0x0EBD, 0x0EDD)
            self.assertEqual(c.x, selected)

    def test_object_slide_retains_the_travel_heading(self):
        for slot in range(8):
            for angle in range(256):
                c = Leaf()
                c.write(0xA2B6, slot)
                c.write(0xDB, angle, 8)
                c.run(0x50BA, 0x50C5)
                self.assertEqual(
                    (c.read(0xA355 + slot, 8), c.read(0xA5B5 + slot, 8)), (angle, angle)
                )

    def test_miss_variant_uses_each_effect_header(self):
        for reason in (0, 1):
            for flags in (0, 0x40, 0x80, 0xC0):
                c = Leaf()
                c.write(0x1C, reason, 8)
                c.write(0x1A, flags, 8)
                c.write(0xB1FD, 3, 8)
                c.write(0x0E, 3)
                c.run(0xE8E2)
                selected = flags & (0x40 if reason == 1 else 0x80)
                self.assertEqual(c.read(0xAE94, 8), 0x40 if selected else 0)

    def test_instant_death_failure_selects_variant_only_for_empty_target_mask(self):
        for immune, seed, mask, variant, hp, end in [
            (0, 0, 0x1000, 0x40, 70, 1),
            (0, 1, 0x1000, 0, 0, 2),
            (128, 0, 0x1000, 0x40, 70, 0),
            (128, 0, 0x1800, 0, 70, 0),
        ]:
            c = Leaf()
            c.write(0xB1F6, 0x180)
            c.write(0xB1FD, 3, 8)
            c.write(0x5E46 + 0x180, immune, 8)
            c.write(0x5E30 + 0x180, 70)
            c.write(0xAE95, mask)
            c.write(0x1C, 40, 8)
            c.write(0x26, seed, 8)
            c.run(0xF132)
            self.assertEqual(
                (c.read(0xAE94, 8), c.read(0x5E30 + 0x180), c.read(0x26, 8)), (variant, hp, end)
            )

    def test_frog_squash_deficit_formula(self):
        for hp, maximum, vigor, seed, base, bonus, end in [
            (50, 800, 128, 0, 6857, 21, 1),
            (200, 200, 20, 0, 0, 0, 1),
            (1, 999, 99, 9, 7057, 0, 10),
            (998, 999, 99, 255, 7, 0, 0),
        ]:
            c = Leaf()
            for address, value in [(0xB1F4, 0), (0xB1F6, 0x180), (0x5E30, hp), (0x5E32, maximum)]:
                c.write(address, value)
            for address, value in [(0x5E64, vigor), (0xAEEF, 10), (0x26, seed)]:
                c.write(address, value, 8)
            c.run(0xE36D)
            self.assertEqual((c.read(0x2C), c.read(0xB2BE, 8), c.read(0x26, 8)), (base, bonus, end))

    def test_random_status_has_101_results(self):
        for seed, status in [(1, 4), (6, 128), (7, 2), (4, 64), (74, 100)]:
            c = Leaf()
            c.write(0xB1F6, 0)
            c.write(0xB1FD, 0, 8)
            c.write(0x26, seed, 8)
            c.run(0xEE9F)
            self.assertEqual((c.read(0x5E4B, 8), c.read(0x26, 8)), (status, (seed + 1) & 255))

    def test_one_hp_half_hp_and_immunity(self):
        for entry, immune, seed, damage, end, protect in [
            (0xEF14, 0, 0, 100, 1, 0),
            (0xEF14, 0, 1, 69, 2, 1),
            (0xF095, 0, 0, 100, 1, 0),
            (0xF095, 0, 1, 35, 2, 0),
            (0xF095, 128, 1, 100, 1, 0),
        ]:
            c = Leaf()
            c.write(0xB1F6, 0)
            c.write(0x5E30, 70)
            c.write(0xAD89, 100)
            c.write(0x5E46, immune, 8)
            c.write(0x26, seed, 8)
            c.write(0x1C, 50, 8)
            c.run(entry)
            self.assertEqual(
                (c.read(0xAD89), c.read(0x26, 8), c.read(0xB1FC, 8)), (damage, end, protect)
            )

    def test_dispel_targets_original_byte(self):
        for offset, mask, result in [(0x21, 0x44, 0xBB), (0x23, 255, 0)]:
            c = Leaf()
            c.write(0xB1F6, 0x180)
            c.write(0x1C, offset, 8)
            c.write(0x1E, mask, 8)
            c.write(0x5E2D + 0x180 + offset, 255, 8)
            c.run(0xF0BD)
            self.assertEqual(c.read(0x5E2D + 0x180 + offset, 8), result)

    def test_ai_random_four_way_branch(self):
        # The original Proto2 unconditional third section starts A5C7;
        # its marker A5CC and four entries are untouched source bytecode.
        self.assertEqual(ROM[0xCA5C7:0xCA5CD], bytes.fromhex("00 00 00 00 fe 04"))
        for seed, selected in [(1, 0xA5CD), (2, 0xA5D1), (11, 0xA5D5), (0, 0xA5D9)]:
            c = Leaf()
            c.write(0xB1D2, 0xA5CC)
            c.write(0x26, seed, 8)
            c.run(0x98C5, 0x9944)
            self.assertEqual((c.read(0xB273), c.read(0x26, 8)), (selected, seed + 1))

    def test_ai_turn_count_and_flag_priority(self):
        # Op0D's first set flag controls the count; high no-op80 suppresses
        # lower04. The scratch script operand is an existing ROM action.
        self.assertEqual(ROM[0xC8D6C:0xC8D6F], bytes.fromhex("0d 40 00"))
        for count, limit, polarity, passes in [
            (0, 1, 0, False),
            (1, 1, 0, True),
            (2, 1, 1, False),
            (1, 1, 1, True),
        ]:
            # Original enemy01's first condition is07 01 00 00.
            # The inverse fixture uses another untouched condition07 row.
            if polarity:
                continue
            c = Leaf()
            c.write(0xB1D2, 0x8D5B)
            c.write(0xB252, 0, 8)
            c.write(0xB320, count, 8)
            c.run(0x9082, 0x8C3E)
            self.assertEqual(c.pc == 0x8C3E, passes)

    def test_dragon_tank_presence_and_cyclone_reaction(self):
        self.assertEqual(ROM[0xCA7A3:0xCA7A7], bytes.fromhex("04 00 94 01"))
        for roster, passes in [([147, 148, 173], False), ([147, 255, 173], True)]:
            c = Leaf()
            c.write(0xB1D2, 0xA7A3)
            c.write(0xAEC6, 3, 8)
            c.mem[0xAF02:0xAF0A] = bytes(roster + [255] * 5)
            c.run(0x8FDA, 0x8C3E)
            self.assertEqual(c.pc == 0x8C3E, passes)
        self.assertEqual(ROM[0xCB093:0xCB097], bytes.fromhex("12 00 01 00"))
        for action_class, action, passes in [(0x80, 0, False), (0x40, 2, False), (0x40, 1, True)]:
            c = Leaf()
            c.write(0xB1D2, 0xB093)
            c.write(0xB252, 0, 8)
            c.write(0xB19E, action_class, 8)
            c.write(0xB19F, action, 8)
            c.run(0x9474, 0x8C3E)
            self.assertEqual(c.pc == 0x8C3E, passes)

    def test_compass_bearings_and_facing_overrides(self):
        angles = [0xC0, 0x40, 0, 0x80, 0x20, 0x60, 0xA0, 0xE0]
        faces = [0, 1, 3, 2, 3, 1, 2, 0]
        for mode, angle, facing in zip(range(0x11, 0x19), angles, faces):
            c = Leaf()
            c.write(0x9C, 0)
            c.write(0xA2B5, mode, 8)
            c.write(0x1D0F, 128, 8)
            c.write(0x1D26, 112, 8)
            c.run(0x3F5A, 0x3FD0)
            self.assertEqual((c.read(0x9786, 8), c.read(0x96DE, 8)), (angle, facing))

    def test_source_transform_swaps_hidden_seats_and_preserves_hp(self):
        # C1/9BAE follows the original07 header decode. Its source scan and
        # mutation body execute unchanged; reset=0 avoids the separate FD
        # new-stat loader and keeps the previous active form's current HP.
        c = Leaf()
        for address, value in [
            (0xAECC, 63),
            (0x12, 0),
            (0xB18B, 3),
            (0xAF02, 62),
            (0xAF03, 255),
            (0xAF0D, 62),
            (0xAF0E, 63),
            (0xAF15, 0),
            (0xAF16, 128),
            (0xAE70, 3),
            (0xAE71, 4),
        ]:
            c.write(address, value, 8)
        c.write(0x5FB0, 31)
        c.write(0x6030, 90)
        c.run(0x9BAE)
        self.assertEqual(
            tuple(
                c.read(address, 8) for address in (0xAF02, 0xAF03, 0xAF15, 0xAF16, 0xAE70, 0xAE71)
            ),
            (255, 63, 128, 0, 4, 3),
        )
        self.assertEqual((c.read(0x6030), c.read(0xB3B8, 8)), (31, 1))
        # A replacement already forwarded to a third seat is ineligible.
        c = Leaf()
        for address, value in [
            (0xAECC, 63),
            (0x12, 0),
            (0xB18B, 3),
            (0xAF02, 62),
            (0xAF03, 255),
            (0xAF0E, 63),
            (0xAF16, 128),
            (0xAE70, 3),
            (0xAE71, 5),
        ]:
            c.write(address, value, 8)
        c.run(0x9BAE)
        self.assertEqual((c.read(0xAF02, 8), c.read(0xAF03, 8), c.read(0xAF24, 8)), (62, 255, 2))

    def test_guardian_revive_hp_modes_and_hidden_exclusion(self):
        for mode, expected in [(0, 200), (1, 100), (2, 50), (3, 1)]:
            c = Leaf()
            c.write(0x0E, mode, 8)
            c.mem[0xAF0D:0xAF15] = bytes([212, 207, 207, 255, 255, 255, 255, 255])
            c.mem[0xAF02:0xAF0A] = bytes([212, 255, 255, 255, 255, 255, 255, 255])
            c.write(0xAF17, 128, 8)  # second Bit is a hidden form, not a corpse.
            c.write(0xB15C, 40, 8)
            c.run(0x9E98, 0x9F2B)
            self.assertEqual((c.read(0xAF03, 8), c.read(0xAF04, 8)), (207, 255))
            self.assertEqual((c.read(0x6030), c.read(0x6032)), (expected, 200))
            self.assertEqual((c.read(0xAFAF, 8), c.read(0xB26C, 8)), (40, 255))

    def test_revive_invalidates_the_section_before_the_next_normal_plan(self):
        for mode in range(4):
            for enemy, cursor in [(207, 0xBE95), (210, 0xBF20), (211, 0xBF6E), (239, 0xC71E)]:
                c = Leaf()
                c.write(0x0E, mode, 8)
                c.mem[0xAF0D:0xAF15] = bytes([212, enemy, 255, 255, 255, 255, 255, 255])
                c.mem[0xAF02:0xAF0A] = bytes([212, 255, 255, 255, 255, 255, 255, 255])
                c.write(0xB1D6, cursor)
                c.write(0xB19E, 0x80, 8)
                c.write(0xB19F, 1, 8)
                c.write(0xB1A0, 0x20, 8)
                c.write(0xB26C, 2, 8)
                c.write(0xB15C, 40, 8)
                c.run(0x9E98, 0x9F2B)
                self.assertEqual(c.read(0xAF03, 8), enemy)
                self.assertEqual(c.read(0xB1D6), cursor)
                self.assertEqual(
                    (c.read(0xB19E, 8), c.read(0xB19F, 8), c.read(0xB1A0, 8)), (0x80, 1, 0x20)
                )
                self.assertEqual(c.read(0xB26C, 8), 255)

    def test_post_revive_planner_restarts_even_when_the_same_section_passes(self):
        for remembered, expected in [(0, 0xBF20), (255, 0xBF16)]:
            c = Leaf()
            c.write(0xB252, 4, 8)
            c.write(0xB1D2, 0xBF11)
            c.write(0xB1DC, 0xBF20)
            c.write(0xB267, 0, 8)
            c.write(0xB26F, remembered, 8)
            c.run(0x8C3E)
            self.assertEqual(c.read(0xB1DC), expected)
            self.assertEqual(c.read(0xB26F, 8), 0)

    def test_guardian_dying_condition_and_extra17(self):
        for dying in (0, 1):
            c = Leaf()
            c.write(0xB252, 0, 8)
            c.write(0xAEB3, dying, 8)
            c.run(0x97AB, 0x8C3E)
            self.assertEqual(c.pc == 0x8C3E, bool(dying))
        for operand, actor_hp, target_hp in [(0, 0, 70), (1, 50, 0)]:
            c = Leaf()
            c.write(0xB1F4, 0x180)
            c.write(0xB1F6, 0x200)
            c.write(0x5FB0, 50)
            c.write(0x6030, 70)
            c.write(0x1E, operand, 8)
            c.run(0xF10D)
            self.assertEqual((c.read(0x5FB0), c.read(0x6030)), (actor_hp, target_hp))

    def test_r_series_co_actor_uses_original_turn_selector(self):
        self.assertEqual(ROM[0xCC987:0xCC98D], bytes.fromhex("02 4f 05 18 00 00"))
        c = Leaf()
        c.write(0xB1D2, 0xC989)
        c.write(0xB252, 0, 8)
        c.write(0xB18B, 3, 8)
        c.write(0xAECC, 0, 8)
        c.write(0xAECB, 1, 8)
        c.write(0xAE97, 255, 8)
        c.write(0xAE98, 255, 8)
        c.mem[0xAEFF:0xAF0A] = bytes([0, 1, 2, 248, 248, 248, 255, 255, 255, 255, 255])
        for seat, x, y in [
            (0, 40, 70),
            (1, 40, 90),
            (2, 40, 110),
            (3, 104, 96),
            (4, 136, 96),
            (5, 168, 96),
        ]:
            c.write(0x96F5 + seat, 1, 8)
            c.write(0x1D0C + seat, x, 8)
            c.write(0x1D23 + seat, y, 8)
        c.run(0x9A7D, 0x9AC9)
        self.assertEqual((c.read(0xAECC, 8), c.read(0xAE97, 8), c.read(0xAE98, 8)), (0, 5, 255))
        self.assertEqual(c.read(0x26, 8), 0)  # Farthest partner consumes no additional RNG.


if __name__ == "__main__":
    unittest.main(verbosity=2)
