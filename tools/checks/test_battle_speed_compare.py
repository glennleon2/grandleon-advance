"""Strict and aggregate timing policies retain the same state checks."""

from copy import deepcopy
import unittest

import toolpath  # noqa: F401
from battle_speed_compare import compare


def fixture(gaps):
    return dict(
        summary=dict(checkpoint="fight", command=[0, 3, 60, 3], prepared=True),
        rows=[
            dict(
                action=1,
                script=[frame],
                feet="feet",
                tracks="tracks",
                palette="palette",
                costs=[dict(gap=gap, net=100)],
            )
            for frame, gap in enumerate(gaps)
        ],
    )


class BattleSpeedComparison(unittest.TestCase):
    def test_lower_total_with_a_new_miss_is_rejected(self):
        result = compare(fixture([2, 2, 1]), fixture([1, 1, 2]))
        self.assertFalse(result["passed"])
        self.assertEqual(result["new_late_updates"], [2])

    def test_improvement_preserving_every_on_time_update_passes(self):
        self.assertTrue(compare(fixture([2, 1, 2]), fixture([1, 1, 2]))["passed"])

    def test_positive_net_change_can_relocate_a_miss(self):
        result = compare(fixture([2, 2, 1]), fixture([1, 1, 2]), net_improvement=True)
        self.assertTrue(result["passed"])
        self.assertEqual(result["slow_updates_saved"], 1)
        self.assertEqual(result["lost_refreshes_saved"], 1)
        self.assertEqual(result["new_late_updates"], [2])

    def test_shorter_stall_can_improve_without_changing_slow_update_count(self):
        result = compare(fixture([4, 1]), fixture([2, 1]), net_improvement=True)
        self.assertTrue(result["passed"])
        self.assertEqual(result["slow_updates_saved"], 0)
        self.assertEqual(result["lost_refreshes_saved"], 2)

    def test_net_policy_rejects_more_slow_updates(self):
        self.assertFalse(compare(fixture([4, 1]), fixture([2, 2]), net_improvement=True)["passed"])

    def test_net_policy_counts_every_commit_in_a_sample(self):
        before, after = fixture([3]), fixture([2])
        after["rows"][0]["costs"] *= 3
        result = compare(before, after, net_improvement=True)
        self.assertFalse(result["passed"])
        self.assertEqual(result["lost_refreshes_saved"], -1)

    def test_pixels_remain_required_for_both_timing_policies(self):
        before, after = fixture([2, 2, 1]), fixture([1, 1, 2])
        for row in before["rows"] + after["rows"]:
            row["pixels"] = "same"
        after["rows"][1]["pixels"] = "different"
        for policy in (False, True):
            result = compare(before, after, net_improvement=policy)
            self.assertFalse(result["passed"])
            self.assertEqual(result["state_changes"], [1])

    def test_longer_existing_stall_is_rejected(self):
        self.assertFalse(compare(fixture([2, 1]), fixture([3, 1]))["passed"])

    def test_changed_script_is_rejected(self):
        before = fixture([1, 1])
        after = deepcopy(before)
        after["rows"][1]["script"] = [9]
        self.assertEqual(compare(before, after)["state_changes"], [1])

    def test_changed_duration_or_setup_is_not_comparable(self):
        with self.assertRaises(ValueError):
            compare(fixture([1]), fixture([1, 1]))
        after = fixture([1])
        after["summary"]["command"][2] = 8
        with self.assertRaises(ValueError):
            compare(fixture([1]), after)


if __name__ == "__main__":
    unittest.main()
