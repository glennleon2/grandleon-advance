"""Execute bounded original65816 battle leaves to verify native test fixtures.

Reads only the verified original USA ROM. The isolated scratch RAM and CPU are
test-only: neither enters the GBA cartridge nor changes a live emulator/state.
Unlike retyping a damage formula in Python, this executes its original opcodes.
"""

from __future__ import annotations
import unittest
import toolpath  # noqa: F401
from snes_leaf import Leaf, ROM


def formula(kind, power, stat, weapon=0, level=1, seed=0):
    cpu = Leaf()
    cpu.write(0x16, kind, 8)
    cpu.write(0xAEEF, power, 8)
    cpu.write(0xB1F4, 0)
    cpu.write(0xB1F6, 0x180)
    cpu.write(0x5E2D + 0x36, stat, 8)
    cpu.write(0x5E2D + 0x39, stat, 8)
    cpu.write(0x5E2D + 0x3A, stat, 8)
    cpu.write(0x5E2D + 0x3D, stat, 8)
    cpu.write(0x5E2D + 0x43, weapon, 8)
    cpu.write(0x5E2D + 0x12, level, 8)
    cpu.write(0x26, seed, 8)
    cpu.run(0xE0F5, 0xE575)
    return cpu.read(0x2C), cpu.read(0xB2BE, 8), cpu.read(0x26, 8)


def cathedral_enemy_effect(enemy, tech, seed=0, *, target_magic=None, target_resistance=None):
    """Original D2DE, not a translated damage expression. PC operands are
    Crono's known original derived opening stats; enemy operands are ROM rows."""
    c = Leaf()
    base = 0x5FAD
    rec = ROM[0xC4700 + enemy * 23 : 0xC4700 + (enemy + 1) * 23]
    c.mem[base + 0x37 : base + 0x43] = rec[8:20]
    c.mem[base + 0x19 : base + 0x1C] = rec[20:23]
    c.mem[0x5E2D:0x5E7D] = ROM[0xC0000:0xC0050]
    for address, value in [
        (base + 3, int.from_bytes(rec[:2], "little")),
        (base + 5, int.from_bytes(rec[:2], "little")),
    ]:
        c.write(address, value)
    for address, value in [
        (0x5E3F, 1),
        (base + 0x12, rec[2]),
        (0x5E67, 8),
        (0x5E68, 8),
        (0x5E69, 2),
        (0x5E6B, 16),
        (0xB18B, 3),
        (0xAD8D, 1),
        (0xAD8E, 0),
        (0x26, seed),
    ]:
        c.write(address, value, 8)
    if target_magic is not None:
        c.write(0x5E66, target_magic, 8)
    if target_resistance is not None:
        for i, value in enumerate(target_resistance):
            c.write(0x5E6C + i, value, 8)
    action = ROM[0xC6FCA + tech * 11 : 0xC6FCA + (tech + 1) * 11]
    header = ROM[0xC7AC9 + action[4] * 12 : 0xC7AC9 + (action[4] + 1) * 12]
    c.mem[0xAEE6:0xAEF2] = header
    c.write(0xAE4D, header[7] | (0x20 if action[0] & 0x40 else 0), 8)
    c.write(0xB2CC, action[7], 8)
    c.write(0xB190, action[2], 8)
    c.run(0xD2DE)
    return c.read(0xB328), c.read(0x5E4B, 8), c.read(0x26, 8)


class OriginalBattleLeaves(unittest.TestCase):
    def test_source_formulas(self):
        # Filled from actual original65816 execution. C tests pin these same
        # fixtures instead of duplicating an invented Python damage equation.
        fixtures = [
            ((1, 8, 5, 3, 1, 0), (33, 1, 1)),
            ((1, 8, 6, 3, 2, 7), (38, 1, 8)),
            ((2, 6, 8, 5, 1, 2), (34, 1, 3)),
            ((3, 10, 8, 0, 1, 3), (72, 0, 4)),
            ((4, 12, 2, 0, 1, 4), (2, 0, 5)),
            ((5, 9, 20, 0, 10, 5), (153, 1, 6)),
        ]
        for args, expected in fixtures:
            with self.subTest(args=args):
                self.assertEqual(formula(*args), expected)

    def test_hit_cut_crit_leaves(self):
        for hit, evade, seed, verdict, roll, cursor in [
            (8, 2, 0, 1, 77, 1),
            (2, 8, 0, 0, 77, 1),
            (2, 8, 1, 1, 2, 2),
            (0, 0, 0, 1, 77, 1),
            (0, 255, 9, 1, 0, 10),
            (255, 255, 255, 1, 12, 0),
        ]:
            c = Leaf()
            c.write(0x16, hit, 8)
            c.write(0x18, evade, 8)
            c.write(0x26, seed, 8)
            c.run(0xDC64)
            self.assertEqual(
                (c.read(0x16, 8), c.read(0x18, 8), c.read(0x26, 8)), (verdict, roll, cursor)
            )
        for base, defence, bonus, expected in [
            (33, 127, 0, 16),
            (33, 127, 1, 17),
            (2, 16, 0, 1),
            (2, 16, 1, 2),
            (0, 255, 0, 1),
            (65535, 255, 255, 510),
        ]:
            c = Leaf()
            c.write(0x16, base)
            c.write(0x18, defence)
            c.write(0xB2BE, bonus, 8)
            c.write(0xB1F6, 0x180)
            c.run(0xDCAD, 0xDCFD)
            self.assertEqual(c.read(0xAD89), expected)
        # The rate-equality fixture closes the reference's documented ungraded
        # <= boundary; a zero rate still crits when the original draw is zero.
        for rate, seed, damage, cursor, flag in [
            (10, 0, 16, 1, 0),
            (10, 1, 32, 2, 128),
            (77, 0, 32, 1, 128),
            (76, 0, 16, 1, 0),
            (0, 9, 32, 10, 128),
            (255, 255, 32, 0, 128),
        ]:
            c = Leaf()
            c.write(0xAD89, 16)
            c.write(0xB1F4, 0)
            c.write(0x5E72, rate, 8)
            c.write(0x1E, 2, 8)
            c.write(0xB3E6, seed, 8)
            c.run(0xED89)
            self.assertEqual(
                (c.read(0xAD89), c.read(0xB3E6, 8), c.read(0xAE9B, 8)), (damage, cursor, flag)
            )

    def test_original_level_evade_quirk(self):
        for diff, evade, expected in [
            (19, 200, 200),
            (20, 153, 153),
            (20, 154, 255),
            (239, 153, 153),
            (240, 153, 255),
            (255, 5, 5),
        ]:
            c = Leaf()
            c.write(0x18, evade)
            c.write(0xB1F4, 0)
            c.write(0xB1F6, 0x180)
            c.write(0x5E3F, diff, 8)
            c.run(0xDEF0)
            self.assertEqual(c.read(0x18), expected)

    def test_original_attack_modifiers(self):
        for buff, ailment, expected in [
            (128, 96, 49),
            (8, 0, 48),
            (2, 0, 40),
            (0, 64, 26),
            (0, 32, 26),
            (0, 4, 8),
            (0, 96, 20),
        ]:
            c = Leaf()
            c.write(0x2C, 33)
            c.write(0xB1F4, 0)
            c.write(0x5E4E, buff, 8)
            c.write(0x5E4B, ailment, 8)
            c.run(0xE575)
            self.assertEqual(c.read(0x2C), expected)

    def test_original_item_restore_and_cure(self):
        for base, mult, flags, hp_delta, mp_delta, cursor in [
            (50, 1, 0x80, -50, 0, 0),
            (10, 1, 0x40, 0, -10, 0),
            (0, 15, 0xC2, -70, -99, 0),
            (7, 3, 0x80, -23, 0, 1),
        ]:
            c = Leaf()
            c.write(0x16, base)
            c.write(0x18, mult)
            c.write(0x1A, flags)
            c.write(0xB1F6, 0)
            c.write(0xB1FD, 0, 8)
            c.write(0x5E30, 5)
            c.write(0x5E32, 70)
            c.write(0x5E34, 2)
            c.write(0x5E36, 99)
            c.run(0xDA37)
            self.assertEqual(
                (c.read(0xB328), c.read(0xB354), c.read(0x26, 8)),
                (hp_delta & 65535, mp_delta & 65535, cursor),
            )
        for mask, status in [(0, 0xC0), (0xF2, 0x40)]:
            c = Leaf()
            c.write(0x16, mask)
            c.write(0xB1F6, 0)
            c.write(0xB1FD, 0, 8)
            c.write(0x5E4A, 255, 8)
            c.write(0x5E4B, 255, 8)
            c.write(0x5E4C, 255, 8)
            c.run(0xDB5E)
            self.assertEqual(
                (c.read(0x5E4A, 8), c.read(0x5E4B, 8), c.read(0x5E4C, 8)), (status, 0, 0xC2)
            )
            self.assertEqual(c.read(0x26, 8), 0)

    def test_original_first_level_growth(self):
        # Original F623 operates on the fresh raw ROM sheet through B285.
        # No pre-derived desktop battle block or copied Python growth law.
        c = Leaf()
        c.mem[0x5E2D : 0x5E2D + 80] = ROM[0xC0000:0xC0050]
        c.write(0xB285, 0x5E2D)
        c.write(0xB28C, 20)
        c.run(0xF623)
        self.assertEqual(c.read(0x5E3F, 8), 2)
        self.assertEqual((c.read(0x5E32), c.read(0x5E36)), (83, 10))
        self.assertEqual(bytes(c.mem[0x5E38:0x5E3F]), bytes.fromhex("06 09 0c 05 08 08 03"))
        self.assertEqual((c.read(0x5E30), c.read(0x5E34), c.read(0x5E58)), (70, 8, 40))

    def test_cathedral_healing_element_and_status_leaves(self):
        # Source restore multipliers retain their original variance draws;
        # Slurp/Aura's magic7 *5 gives37 from the untouched seed.
        for mult, expected, cursor in [(10, 72, 1), (5, 37, 1), (15, 70, 0)]:
            c = Leaf()
            c.write(0x16, 7)
            c.write(0x18, mult)
            c.write(0x1A, 0x80)
            c.write(0xB1F6, 0)
            c.write(0xB1FD, 0, 8)
            c.write(0x5E32, 70)
            c.run(0xDA37)
            self.assertEqual((c.read(0xB328), c.read(0x26, 8)), ((-expected) & 65535, cursor))
        for resist, expected, absorbed in [
            (4, 36, 0),
            (5, 28, 0),
            (8, 18, 0),
            (0, 0, 0),
            (0x84, 36, 0x40),
        ]:
            c = Leaf()
            c.write(0xAD89, 36)
            c.write(0xB190, 0x10, 8)
            c.write(0xB1F6, 0x180)
            c.write(0x5E2D + 0x180 + 0x42, resist, 8)
            c.run(0xEF39)
            self.assertEqual((c.read(0xAD89), c.read(0xB1FC, 8)), (expected, absorbed))
        for immune, expected in [(0, 0x20), (0x20, 0)]:
            c = Leaf()
            c.write(0x16, 1)
            c.write(0x18, 0x20)
            c.write(0xB1F6, 0)
            c.write(0xB1FD, 0, 8)
            c.write(0x5E50, immune, 8)
            c.run(0xDBAA)
            self.assertEqual(c.read(0x5E4B, 8), expected)

    def test_original_slash_and_flame_toss_bands(self):
        for shortened, expected in [(0, [3, 4, 5, 7]), (1, [3, 5, 7])]:
            c = Leaf()
            for address, value in [
                (0x9604, 0),
                (0x9605, 0),
                (0x9606, 3),
                (0x9607, 2),
                (0x9608, shortened),
            ]:
                c.write(address, value, 8)
            for i, (x, y) in enumerate(
                [(40, 80), (0, 0), (0, 0), (100, 80), (140, 80), (80, 80), (80, 112), (80, 96)]
            ):
                c.write(0x1D0C + i, x, 8)
                c.write(0x1D23 + i, y, 8)
                c.write(0x96F5 + i, 1, 8)
            c.run(0x25A3)
            self.assertEqual([v for v in c.mem[0x99C0:0x99CB] if v != 255], expected)

    def test_cathedral_enemy_damage_and_slow_rider(self):
        # Full original D2DE through dispatch, cut, rider and staged HP slot.
        for enemy, tech, seed, expected in [
            (30, 5, 0, (1, 32, 3)),
            (30, 5, 9, (1, 0, 12)),
            (30, 5, 255, (1, 32, 2)),
            (72, 6, 0, (10, 0, 2)),
            (72, 6, 9, (9, 0, 11)),
            (72, 6, 255, (9, 0, 1)),
            (144, 14, 0, (51, 0, 1)),
            (144, 14, 7, (49, 0, 8)),
            (144, 14, 255, (51, 0, 0)),
            (144, 77, 0, (15, 0, 1)),
            (144, 77, 7, (13, 0, 8)),
            (144, 78, 0, (15, 0, 1)),
            (144, 78, 7, (13, 0, 8)),
        ]:
            with self.subTest(enemy=enemy, tech=tech, seed=seed):
                self.assertEqual(cathedral_enemy_effect(enemy, tech, seed), expected)

    def test_mad_bat_original_hp_drain(self):
        for hp, seed, amount, cursor in [(70, 0, 7, 1), (70, 1, 8, 2), (4, 1, 4, 2)]:
            c = Leaf()
            c.write(0xB18B, 3, 8)
            c.write(0xAD8D, 1, 8)
            c.write(0xAD8E, 0, 8)
            # Actual Mad Bat selector10 -> original header kind05,80,02.
            action = ROM[0xC88CA + 10 * 11 : 0xC88CA + 11 * 11]
            c.mem[0xAEE6:0xAEF2] = ROM[0xC89C6 + action[4] * 12 : 0xC89C6 + (action[4] + 1) * 12]
            c.write(0x5E30, hp)
            c.write(0x5E32, 70)
            c.write(0x26, seed, 8)
            c.write(0x5FAD + 3, 8)
            c.write(0x5FAD + 5, 18)
            c.run(0xD371)
            self.assertEqual(
                (c.read(0xB328), c.read(0xB334), c.read(0x26, 8)),
                (amount, (-amount) & 65535, cursor),
            )

    def test_status_reapply_and_category_boundaries(self):
        for cat, mask, permanent, expected in [
            (4, 4, 0, (32, 128, 0)),
            (3, 64, 0, (32, 192, 0)),
            (1, 32, 0, (32, 0, 0)),
            (1, 32, 128, (0, 128, 0)),
            (5, 32, 0, (32, 128, 32)),
        ]:
            c = Leaf()
            c.write(0x16, cat)
            c.write(0x18, mask)
            c.write(0xB1F6, 0)
            c.write(0xB1FD, 0, 8)
            c.write(0x5E4B, 32, 8)
            c.write(0x5E4D, 128, 8)
            c.write(0x5E52, permanent, 8)
            c.write(0xB05B, 4, 8)
            c.write(0xB0EA, 90, 8)
            c.run(0xDBAA)
            self.assertEqual((c.read(0x5E4B, 8), c.read(0x5E4D, 8), c.read(0x5E4F, 8)), expected)
            self.assertEqual(c.read(0xB05B, 8), 4)  # E006 never resets the expiry counter.

    def test_original_combo_mp_cost_and_discount(self):
        for tech, expected in [(0x39, [1, 2, 0]), (0x3C, [2, 1, 0]), (0x42, [2, 2, 0])]:
            got = []
            for pc in [0xCB48, 0xCB61, 0xCB7A]:
                c = Leaf()
                c.a = tech
                c.run(pc)
                got.append(c.a & 255)
            self.assertEqual(got, expected)
        # CCE602 records character04's battle seat, then CCE64D scales it
        # by5. C1/0FE3 requires weapon42 at that seat for Grand Dream74.
        for weapon, blocked in [(0, 0x80), (0x41, 0x80), (0x42, 0)]:
            c = Leaf()
            c.write(0x88, 0)
            c.write(0x1A80, 0x74, 8)
            c.write(0xA0FF, 10, 8)
            c.write(0x1C48 + 10, weapon, 8)
            c.run(0x0FD9, 0x100F)
            self.assertEqual(c.read(0x1A82, 8) & 0x80, blocked)
        for accessory, expected in [
            (0, [1, 2, 3, 5, 9, 99]),
            (0xA2, [1, 1, 2, 3, 5, 50]),
            (0xA3, [1, 1, 1, 2, 3, 25]),
        ]:
            got = []
            for cost in [1, 2, 3, 5, 9, 99]:
                c = Leaf()
                c.a = accessory
                c.y = cost
                c.run(0xCBF6)
                got.append(c.y)
            self.assertEqual(got, expected)

    def test_yakra_counter_range_and_party_victims(self):
        # Actual A74C script1F040100. Last attacker1 varies; nearer seats
        # 0 and2 stay inside. The source must test1 and consumes no RNG here.
        for dx, dy, passes, square in [
            (47, 0, False, 2209),
            (48, 0, False, 2304),
            (49, 0, True, 2401),
            (33, 34, False, 2245),
            (34, 34, True, 2312),
            (183, 183, False, 1442),
        ]:
            c = Leaf()
            c.write(0xB1D2, 0xA74C)
            c.write(0xB252, 0, 8)
            c.write(0xB19E, 0x51, 8)
            for seat, x, y in [(3, 10, 10), (0, 11, 10), (1, 10 + dx, 10 + dy), (2, 12, 10)]:
                c.write(0x1D0C + seat, x, 8)
                c.write(0x1D23 + seat, y, 8)
                c.write(0x96F5 + seat, 1, 8)
            c.run(0x9765, 0x8C3E)
            self.assertEqual(
                (c.pc == 0x8C3E, c.read(0xAECC, 8), c.read(0xAF), c.read(0x26, 8)),
                (passes, 1, square, 0),
            )
        # Original C1/C1DD reads tech4E's group08: every living PC, even
        # though the AI's initial target6 was just the nearest PC.
        for roster, expected in [([0, 2, 4], [0, 1, 2]), ([0, 255, 4], [0, 2])]:
            c = Leaf()
            c.write(0xB18B, 3, 8)
            c.write(0xB18C, 0x4E, 8)
            c.write(0xB2AE, 0, 8)
            c.write(0xAD8D, 1, 8)
            c.write(0xAD8E, 0, 8)
            c.mem[0xAEFF:0xAF0A] = bytes([*roster, 144, 255, 255, 255, 255, 255, 255, 255])
            c.mem[0xB1BE:0xB1C5] = bytes([0, 255, 1, 255, 2, 255, 255])
            c.run(0xC1DD)
            self.assertEqual(list(c.mem[0xAD8E : 0xAD8E + c.read(0xAD8D, 8)]), expected)


if __name__ == "__main__":
    unittest.main()
