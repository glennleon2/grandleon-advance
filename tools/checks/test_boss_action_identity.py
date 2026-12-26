"""Keep AI action identity independent of incidental source timing drift."""

import unittest
from copy import deepcopy

import toolpath  # noqa: F401
from battle_trace import compare, parity_differences, spans


def action_rows(tech):
    return [
        dict(action=0, actor=3, command=2, action_id=0, show=0),
        dict(action=1, actor=3, command=2, action_id=tech, show=0),
        dict(action=1, actor=3, command=2, action_id=tech, show=1),
        dict(action=0, actor=3, command=2, action_id=0, show=0),
    ]


class BossActionIdentity(unittest.TestCase):
    def test_identity_is_retained_when_the_close_clears_the_command(self):
        action = spans(action_rows(0x43))[0]
        self.assertEqual((action["actor"], action["command"], action["action_id"]), (3, 2, 0x43))
        self.assertEqual((action["open"], action["show"], action["close"]), (1, 2, 3))

    def test_same_actor_with_a_different_tech_is_still_a_behavior_difference(self):
        def recording(start, tech):
            frame = dict(
                feet=[(80, 100)] + [(0, 0)] * 2 + [(128, 72)] + [(0, 0)] * 7,
                atb=[0] * 11,
                mode=[0] * 8,
                active=[0] * 8,
                cadence=[0] * 8,
                angle=[0] * 8,
                ptr=0,
                rng=0,
                order=[0, 3] + [255] * 9,
                field=(0, 134),
                camera=(0, 0),
                rect=[(10, 18, 10, 18)] * 11,
                action=0,
                actor=3,
                command=2,
                action_id=0,
                show=0,
            )
            rows = [deepcopy(frame) for _ in range(40)]
            for offset, action in enumerate(action_rows(tech)):
                rows[start + offset].update(action)
            return rows

        once = dict(grid=[0] * 256)
        source = recording(25, 0x43)
        comparison = compare(source, once, recording(22, 0x73), once, 10)
        self.assertTrue(comparison["actions"][0]["actor_same"])
        self.assertFalse(comparison["actions"][0]["identity_same"])
        self.assertIn("action commands or tech identities differ", parity_differences(comparison))
        matching = compare(source, once, recording(22, 0x43), once, 10)
        self.assertTrue(matching["actions"][0]["identity_same"])
        self.assertNotIn("action commands or tech identities differ", parity_differences(matching))


if __name__ == "__main__":
    unittest.main()
