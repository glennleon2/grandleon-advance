"""Native commit-ring profiling checks without launching an emulator."""

from __future__ import annotations
import struct
import unittest
from types import SimpleNamespace
import toolpath  # noqa: F401
from battle_route_test import BattleProbe, RUNNING, committed_costs


class ProfileRing(unittest.TestCase):
    def test_action_cost_reader_wraps_serial_and_retains_both_commits(self):
        addresses = dict(g_present_debug=0x1000, g_present_history=0x2000, g_frame_costs=0x3000)
        history = [1] * 32
        history[0] = 2
        memory = {
            0x1000: struct.pack("<I", 1),
            0x2000: struct.pack("<32I", *history),
            0x3000: struct.pack("<5I", 260000, 20000, 100000, 30000, 113),
            0x3014: struct.pack("<5I", 150000, 10000, 80000, 20000, 113),
        }
        oracle = SimpleNamespace(read=lambda address, size: memory[address][:size])
        serial, costs = committed_costs(oracle, addresses, 0xFFFFFFFF)
        self.assertEqual(serial, 1)
        self.assertEqual([cost["serial"] for cost in costs], [0, 1])
        self.assertEqual([cost["gap"] for cost in costs], [2, 1])
        self.assertEqual([cost["net"] + cost["irq"] for cost in costs], [290000, 170000])

    def test_action_cost_reader_rejects_lost_history(self):
        oracle = SimpleNamespace(read=lambda address, size: struct.pack("<I", 33))
        with self.assertRaisesRegex(AssertionError, "history"):
            committed_costs(oracle, dict(g_present_debug=0x1000), 0)

    def probe(self, previous, current, update=2):
        data = {}
        addresses = {
            name: 0x2000 + i * 256
            for i, name in enumerate(
                (
                    "g_battle_debug",
                    "g_boot_debug",
                    "g_render_profile",
                    "g_audio_debug",
                    "g_battle_anim_debug",
                )
            )
        }
        for name, count in (
            ("g_battle_debug", 32),
            ("g_boot_debug", 16),
            ("g_render_profile", 8),
            ("g_audio_debug", 24),
            ("g_battle_anim_debug", 16),
        ):
            words = [0] * count
            if name == "g_battle_debug":
                words[:3] = [0x4C544142, RUNNING, update]
            if name == "g_audio_debug":
                words[4] = 4000
            data[addresses[name]] = struct.pack("<%dI" % count, *words)
        data[0x3000] = struct.pack("<I", current)
        history = [0] * 32
        history[0] = 1
        history[1] = 2
        data[0x3100] = struct.pack("<32I", *history)
        data[0x4000] = struct.pack("<5I", 12000, 2000, 10000, 4000, 129)
        data[0x4014] = struct.pack("<5I", 14000, 3000, 11000, 5000, 129)
        reads = []

        def read(address, size):
            reads.append((address, size))
            self.assertIn(address, data)
            return data[address][:size]

        remote = SimpleNamespace(read=read, frame=100, opening=lambda _: [0] * 64)
        p = BattleProbe.__new__(BattleProbe)
        p.remote = remote
        p.addresses = addresses
        p.check = self.assertTrue
        p.present_address = 0x3000
        p.present_history = 0x3100
        p.last_present = previous
        p.frame_cost_address = 0x4000
        p.frame_cost = []
        p.frame_cost_commits = []
        p.net_cost_samples = 0
        p.last_snapshot = 10
        p.last_vblank = 98
        p.samples = p.battle_samples = 0
        p.records = []
        p.last_key = None
        p.last_record_frame = -120
        p.setup = {}
        p.maxima = {
            k: 0
            for k in (
                "tick_cycles",
                "render_cycles",
                "frame_cycles",
                "audio_cycles",
                "frame_plus_audio_cycles",
                "net_work_cycles",
                "irq_cycles",
                "net_plus_irq_cycles",
                "frame_delta",
                "raw_vblank_delta",
            )
        }
        p.max_render = [0] * 8
        p.max_audio = [0] * 24
        p.max_boot = [0] * 16
        state = [0] * 32
        state[11] = 12
        state[17] = 19000
        state[25] = 129
        return p, state, reads

    def test_the_update_that_sets_the_encounter_up_has_its_own_peaks(self):
        p, state, _reads = self.probe(31, 33, update=1)
        p.sample(state)
        self.assertEqual(p.maxima["net_plus_irq_cycles"], 0)
        self.assertEqual(p.setup["net_plus_irq_cycles"], 19000)

    def test_committed_slot_wrap_and_irq_exclusion(self):
        p, state, reads = self.probe(31, 33)
        p.sample(state)
        self.assertIn((0x4000, 20), reads)
        self.assertIn((0x4014, 20), reads)
        self.assertEqual([c["serial"] for c in p.frame_cost_commits], [32, 33])
        self.assertEqual(p.net_cost_samples, 2)
        self.assertEqual(p.maxima["net_work_cycles"], 14000)
        self.assertEqual(p.maxima["irq_cycles"], 5000)
        self.assertEqual(p.maxima["net_plus_irq_cycles"], 19000)
        self.assertEqual(p.maxima["frame_plus_audio_cycles"], 23000)
        self.assertEqual(p.maxima["frame_delta"], 2)
        self.assertEqual(p.records[-1]["frame_cost_vector"], [14000, 3000, 11000, 5000, 129])

    def test_commit_serial_uint32_wrap(self):
        p, state, _ = self.probe(0xFFFFFFFF, 1)
        p.sample(state)
        self.assertEqual([c["serial"] for c in p.frame_cost_commits], [0, 1])
        self.assertEqual(p.maxima["net_plus_irq_cycles"], 19000)

    def test_record_preserves_an_earlier_peak_inside_a_two_commit_sample(self):
        p, state, _ = self.probe(31, 33)
        original_read = p.remote.read
        p.remote.read = lambda address, size: (
            struct.pack("<5I", 30000, 2000, 28000, 5000, 129)
            if address == 0x4000
            else original_read(address, size)
        )
        p.sample(state)
        self.assertEqual(p.maxima["net_plus_irq_cycles"], 35000)
        self.assertEqual(p.records[-1]["net_plus_irq_cycles"], 35000)
        self.assertEqual(p.records[-1]["frame_cost_vector"], [14000, 3000, 11000, 5000, 129])
        self.assertEqual(p.records[-1]["frame_cost_commits"][0]["vector"][0], 30000)

    def test_no_commit_does_not_reuse_a_stale_cost(self):
        p, state, _ = self.probe(33, 33)
        p.sample(state)
        self.assertEqual(p.net_cost_samples, 0)
        self.assertEqual(p.frame_cost, [])
        self.assertEqual(p.maxima["net_plus_irq_cycles"], 0)
        self.assertIsNone(p.records[-1]["net_plus_irq_cycles"])


if __name__ == "__main__":
    unittest.main(verbosity=2)
