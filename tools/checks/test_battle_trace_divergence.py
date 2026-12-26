"""Check that the battle trace triage preserves actionable distinctions."""

import unittest
import toolpath  # noqa: F401
from battle_trace_divergence import differences, cadence_transitions


def row():
    return {
        "atb": [0] * 11,
        "ptr": 0,
        "rng": 0,
        "mode": [0] * 8,
        "active": [0] * 8,
        "cadence": [0] * 8,
        "angle": [0] * 8,
        "latch": [0] * 11,
        "feet": [(0, 0)] * 11,
    }


class FirstDivergence(unittest.TestCase):
    def test_tolerance_absent_seats_and_earliest_frame(self):
        a = [row() for _ in range(3)]
        b = [row() for _ in range(3)]
        b[0]["feet"][3] = (1, 1)
        b[0]["atb"][8] = 1
        b[1]["feet"][3] = (2, 0)
        b[1]["cadence"][0] = 3
        b[2]["feet"][3] = (8, 0)
        b[2]["cadence"][0] = 4
        result = differences(a, b, [0, 3])
        self.assertEqual(result["feet"]["frame"], 1)
        self.assertEqual(result["cadence"]["frame"], 1)
        self.assertNotIn("atb", result)

    def test_one_sided_tick_requires_equal_previous_state_and_idle(self):
        a = [row() for _ in range(4)]
        b = [row() for _ in range(4)]
        for x in a + b:
            x["action"] = 0
        a[0]["cadence"][0] = b[0]["cadence"][0] = 4
        a[1]["cadence"][0] = 3
        b[1]["cadence"][0] = 4
        a[2]["cadence"][0] = b[2]["cadence"][0] = 3
        a[3]["cadence"][0] = 3
        b[3]["cadence"][0] = 2
        b[3]["action"] = 1
        found = cadence_transitions(a, b, [0, 3])
        self.assertEqual([(x["frame"], x["kind"]) for x in found], [(1, "snes_only")])


if __name__ == "__main__":
    unittest.main()
