"""Pin compound-reaction outcomes to complete original counter execution."""

import unittest

import toolpath  # noqa: F401
from boss_ai_phase_test import source_fixture
from snes_leaf import Leaf, ROM


class OriginalBossReactions(unittest.TestCase):
    def test_lavos_left_bit_fallback_depends_on_the_fixed_core_seat_hp(self):
        formation = (0xED, 255, 255, 255, 255, 255, 0xEF)
        for hp, selected in ((29999, "C64D"), (30000, "C662")):
            _, result = source_fixture(0xED, dict(formation=formation, ally_hp=hp, vigor=0))
            self.assertEqual((result["selected"], result["rng"]), (selected, 0))

    def test_guardian_with_two_bits_selects_its_allied_reaction(self):
        _, result = source_fixture(0xD4, dict(counter=1, formation=(0xD4, 0xCF, 0xCF)))
        self.assertEqual((result["selected"], result["rng"]), ("BFF9", 0))

    def test_azala_reads_the_living_ally_defence_across_its_threshold(self):
        for defence, selected in ((191, "AA24"), (192, "AA24"), (193, "AA2E")):
            _, result = source_fixture(0x9A, dict(companion=0xBC, ally_defence=defence))
            self.assertEqual((result["selected"], result["rng"]), (selected, 0))

    def test_lavos_allied_tech_records_and_selects_the_right_arm_counter(self):
        cpu = Leaf()
        cpu.mem[0xB18E:0xB192] = bytes.fromhex("56 b1 04 00")
        cpu.write(0xAD8D, 1, 8)
        cpu.write(0xAD8E, 3, 8)
        cpu.run(0xD508)
        self.assertEqual(cpu.mem[0xB19E:0xB1A2], bytes.fromhex("56 b1 04 00"))
        _, result = source_fixture(0xCD, dict(counter=1, **{"class": 0x56}, action=0xB1, element=4))
        self.assertEqual((result["selected"], result["rng"]), ("BD6C", 0))

    def test_slash_saved_cursor_advances_and_restarts_at_the_section_boundary(self):
        self.assertEqual(ROM[0x1B08F:0x1B092], bytes.fromhex("9e 63 b2"))
        for resume, selected in ((1, "ABF6"), (2, "ABFC"), (14, "ABF2")):
            _, result = source_fixture(0x9E, dict(resume=resume))
            self.assertEqual((result["selected"], result["rng"]), (selected, 0))

    def test_zombor_rejected_death_plan_preserves_target_draw(self):
        self.assertEqual(ROM[0xCB220:0xCB229], bytes.fromhex("20 00 00 00 04 00 b4 00 fe"))
        _, result = source_fixture(0xB3, dict(counter=1, companion=0xB4))
        self.assertEqual((result["selected"], result["rng"]), ("FFFF", 1))

    def test_zombor_death_falls_through_when_lower_half_is_absent(self):
        _, result = source_fixture(0xB3, dict(counter=1, dying=1))
        self.assertEqual((result["selected"], result["rng"]), ("B235", 1))

    def test_zombor_death_keeps_the_second_planned_target(self):
        _, result = source_fixture(0xB3, dict(counter=1, dying=1, companion=0xB4))
        # The native host performs the final target draw after AI returns.
        self.assertEqual((result["selected"], result["rng"]), ("B229", 1))

    def test_sun_flame_comparison_gate_retains_both_phase_outcomes(self):
        for vigor, selected in ((1, "C8EE"), (99, "C8DE")):
            _, result = source_fixture(
                0xF7, dict(counter=1, vigor=vigor, **{"class": 0x50}, action=0xAD)
            )
            self.assertEqual(result["selected"], selected)

    def test_sun_flame_ally_action_uses_the_enemy_scheduling_list(self):
        formation = (0xF6,) + (0xF7,) * 5
        for allies, selected in ((formation, "C908"), ((0xF7,), "C914")):
            _, result = source_fixture(
                0xF7, dict(counter=1, formation=allies, stat_bytes=((0x3C, 99),), hp=20000)
            )
            self.assertEqual((result["selected"], result["rng"]), (selected, 0))


if __name__ == "__main__":
    unittest.main()
