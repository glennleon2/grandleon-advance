"""Untouched USA instruction fixtures for the shared later-combat services.

The CPU's scratch operands are test-only; the supplied ROM is read unchanged.
Native ARM fixtures pin the same magic accuracy, equipment and HP results.
"""

import unittest

import toolpath  # noqa: F401
from test_battle_math_rom import cathedral_enemy_effect
from snes_leaf import Leaf, ROM


def original_multi_hit(tech, seed):
    c = Leaf()
    action = ROM[0xC1BEB + tech * 11 : 0xC1BEB + (tech + 1) * 11]
    c.mem[0xAEE6:0xAEF2] = ROM[0xC213F + action[5] * 12 : 0xC213F + (action[5] + 1) * 12]
    for address, value in (
        (0xAE4D, c.read(0xAEED, 8) | (32 if action[1] & 64 else 0)),
        (0xB2CC, action[8]),
        (0xB18B, 0),
        (0xB2EA, 0),
        (0xAD8D, 1),
        (0xAD8E, 3),
        (0x5E3F, 1),
        (0x5E63, 5),
        (0x5E67, 8),
        (0x5E70, 3),
        (0x5FEB, 16),
        (0x5FE8, 8),
        (0x5FBF, 1),
        (0x26, seed),
    ):
        c.write(address, value, 8)
    c.write(0x5E30, 70)
    c.write(0x5E32, 70)
    c.write(0x5FB0, 1000)
    c.run(0xD431, 0xD48E)
    return c.read(0xAE7B), c.read(0xB334), c.read(0x26, 8)


class SharedCombatSource(unittest.TestCase):
    def test_reserve_experience_uses_recruited_mask_and_inverse_seat_map(self):
        for character in range(7):
            for recruited in (False, True):
                for seat in (0, 1, 2, 255):
                    c = Leaf()
                    c.write(0x29AF, (0x80 >> character) if recruited else 0, 8)
                    c.write(0xB1BE + character, seat, 8)
                    c.write(0xB28C, 2500)
                    c.run(0xF9EB, 0xFA47)
                    eligible = recruited and seat == 255
                    self.assertEqual(c.pc == 0xFA47, eligible)
                    if eligible:
                        self.assertEqual(c.read(0xB285), 0x2600 + character * 80)
                        self.assertEqual(c.read(0xB28C), 1875)

    def test_reserve_experience_rounding_and_field_ko_growth_guard(self):
        for xp in (0, 1, 2, 3, 4, 2500, 4369, 65535):
            c = Leaf()
            c.write(0x29AF, 128, 8)
            c.write(0xB1BE, 255, 8)
            c.write(0xB28C, xp)
            c.run(0xF9EB, 0xFA47)
            self.assertEqual(c.read(0x2613) | c.read(0x2615, 8) << 16, xp * 15 // 20)
        for hp, status, next_xp in [(100, 0, 1125), (0, 0, 1125), (0, 128, 3000)]:
            c = Leaf()
            c.write(0x29AF, 128, 8)
            c.write(0xB1BE, 255, 8)
            c.write(0xB28C, 2500)
            c.write(0x2603, hp)
            c.write(0x2612, 10, 8)
            c.write(0x261D, status, 8)
            c.write(0x262B, 3000)
            c.run(0xF9EB)
            self.assertEqual((c.read(0x2613), c.read(0x262B)), (1875, next_xp))

    def test_reserve_growth_runs_once_and_does_not_spend_excess_xp_on_the_new_threshold(self):
        for award, total in [(27, 20), (2500, 1875), (65535, 49151)]:
            c = Leaf()
            c.mem[0x2600:0x2650] = ROM[0xC0000:0xC0050]
            c.write(0x29AF, 128, 8)
            c.write(0xB1BE, 255, 8)
            c.write(0xB28C, award)
            c.run(0xF9EB)
            self.assertEqual(c.read(0x2613), total)
            self.assertEqual((c.read(0x2612, 8), c.read(0x262B)), (2, 40))
            self.assertEqual(
                (c.read(0x2603), c.read(0x2605), c.read(0x2607), c.read(0x2609)), (70, 83, 8, 10)
            )

    def test_magic_accuracy_uses_header_operands_and_keeps_rng_order(self):
        # Bugger's tech14: magic39 against magic39, without auto-hit20.
        action = ROM[0xC6FCA + 20 * 11 : 0xC6FCA + 21 * 11]
        header = ROM[0xC7AC9 + action[4] * 12 : 0xC7AC9 + (action[4] + 1) * 12]
        self.assertEqual(header, bytes.fromhex("03 00 00 39 39 03 3c 50 00 04 00 00"))
        for seed, damage, end in ((0, 0, 1), (1, 44, 3), (9, 43, 11), (255, 0, 0)):
            self.assertEqual(
                cathedral_enemy_effect(84, 20, seed, target_magic=255), (damage, 0, end)
            )

    def test_enemy_high_indices_are_headers_while_pc_bit7_skips(self):
        self.assertEqual(ROM[0x1D81D:0x1D824], bytes.fromhex("c9 ff d0 03 4c aa d8"))
        self.assertIn(bytes.fromhex("89 80 f0 03 4c 1e d7"), ROM[0x1D5C0:0x1D5DF])
        fixtures = (
            (2, 176, (226, 226, 224)),
            (188, 185, (197, 198, 197)),
            (239, 186, (573, 568, 566)),
        )
        for enemy, tech, damages in fixtures:
            action = ROM[0xC6FCA + tech * 11 : 0xC6FCA + (tech + 1) * 11]
            self.assertGreaterEqual(action[4], 128)
            for seed, damage in zip((0, 1, 9), damages):
                self.assertEqual(
                    cathedral_enemy_effect(
                        enemy, tech, seed, target_magic=5, target_resistance=(5, 4, 4, 4)
                    ),
                    (damage, 0, seed + 1),
                )

    def test_last_attacker_weapon_predicate(self):
        self.assertEqual(ROM[0xC8F52:0xC8F56], bytes.fromhex("18 3d 04 29"))
        for weapon, passes in ((0, False), (61, True), (66, False)):
            c = Leaf()
            c.write(0xB252, 0, 8)
            c.write(0xB1D2, 0x8F52)
            c.write(0xB19E, 1, 8)
            c.write(0x5E2D + 0x80 + 0x29, weapon, 8)
            c.mem[0xAEFF:0xAF0A] = bytes((0, 1, 2, 10, 255, 255, 255, 255, 255, 255, 255))
            c.run(0x95FA, 0x8C3E)
            self.assertEqual(c.pc == 0x8C3E, passes)

    def test_fixed_other_enemy_half_hp_and_stop_guard(self):
        self.assertEqual(ROM[0xC9CED:0xC9CF1], bytes.fromhex("01 28 00 00"))
        for hp, stop, passes in ((50, 0, True), (51, 0, False), (50, 128, False)):
            c = Leaf()
            c.write(0xB252, 0, 8)
            c.write(0xB1D2, 0x9CED)
            c.write(0x6030, hp)
            c.write(0x6032, 100)
            c.write(0x604B, stop, 8)
            c.run(0x8EAB, 0x8C3E)
            self.assertEqual(c.pc == 0x8C3E, passes)

    def test_scripted_death_clears_hp_and_both_roster_identities(self):
        # C1/9CD5 starts after the action header was decoded. The original
        # death mutation and target-mask producer execute without a stub.
        c = Leaf()
        c.write(0xB18B, 3, 8)
        c.write(0x5FB0, 90)
        c.write(0xAF02, 58, 8)
        c.write(0xAF0D, 58, 8)
        c.run(0x9CD5)
        self.assertEqual((c.read(0x5FB0), c.read(0x5FCA, 8)), (0, 128))
        self.assertEqual((c.read(0xAF02, 8), c.read(0xAF0D, 8)), (255, 255))
        self.assertEqual((c.read(0xAECC, 8), c.read(0xB3B8, 8)), (3, 1))

    def test_scripted_removal_is_not_a_normal_defeat_and_cannot_be_revived(self):
        for defeated in (0, 1, 0xA5):
            c = Leaf()
            c.write(0xB18B, 3, 8)
            c.write(0x5FB0, 15000)
            c.write(0xAF02, 0xF3, 8)
            c.write(0xAF0D, 0xF3, 8)
            c.write(0xAE85, defeated, 8)
            c.run(0x9CD5)
            self.assertEqual(c.read(0xAE85, 8), defeated)
            self.assertEqual((c.read(0xAF02, 8), c.read(0xAF0D, 8)), (255, 255))
            c.write(0x0E, 0, 8)
            c.run(0x9E98, 0x9F2B)
            self.assertEqual((c.read(0xAF02, 8), c.read(0x5FB0)), (255, 0))

    def test_source_departure_preserves_hp_and_formation_identity(self):
        c = Leaf()
        c.write(0xB18B, 3, 8)
        c.write(0x5FB0, 90)
        c.write(0xAF02, 58, 8)
        c.write(0xAF0D, 58, 8)
        c.run(0x9C87)
        self.assertEqual((c.read(0x5FB0), c.read(0x5FCA, 8)), (90, 128))
        self.assertEqual((c.read(0xAF02, 8), c.read(0xAF0D, 8)), (255, 58))
        self.assertEqual((c.read(0xAEE3, 8), c.read(0xB3B8, 8)), (7, 1))

    def test_confuse_and_triple_kick_sums_and_draws(self):
        for tech, damage, draws in ((7, 112, 5), (48, 138, 4)):
            for seed in (0, 1, 9):
                self.assertEqual(original_multi_hit(tech, seed), (damage, damage, seed + draws))

    def test_charm_preference_fallback_and_empty_inventory(self):
        # Stop immediately before the separate inventory grant, retaining
        # the source item in A and its real availability/RNG mutations.
        for seed, available, code, item, remaining, end in (
            (0, 192, 254, 254, 192, 1),
            (1, 192, 1, 51, 64, 3),
            (1, 64, 1, 208, 0, 3),
            (1, 128, 1, 51, 0, 3),
            (1, 0, 255, 255, 0, 3),
        ):
            c = Leaf()
            c.write(0xB1F4, 0)
            c.write(0xB1F6, 0x180)
            for address, value in (
                (0xB1FD, 3),
                (0xAF0D, 1),
                (0xAE5D, available),
                (0x16, 70),
                (0x26, seed),
                (0xB2CC, ROM[0xC1BEB + 45 * 11 + 8]),
            ):
                c.write(address, value, 8)
            c.run(0xE9D5, 0xEA57)
            self.assertEqual(
                (c.read(0xB3BF, 8), c.a & 255, c.read(0xAE5D, 8), c.read(0x26, 8)),
                (code, item, remaining, end),
            )


if __name__ == "__main__":
    unittest.main(verbosity=2)
