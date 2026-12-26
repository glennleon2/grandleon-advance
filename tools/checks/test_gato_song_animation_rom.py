"""Source-only Gato animation checks, including executed original65816 leaves."""

import unittest

import toolpath  # noqa: F401
from gato_song_source import decode, pose_window
from snes_leaf import Leaf, ROM


class OriginalGatoAnimation(unittest.TestCase):
    def test_original_program_roles_and_alternate(self):
        data = decode(ROM)
        self.assertEqual(data["header"], 0xCD9EDA)
        self.assertEqual(data["enemy_action_config"], "10c8000d0f0f5b")
        self.assertEqual([v["mask"] for v in data["variants"]], [0x98F8, 0x8000])
        self.assertEqual(
            [v["slot"] for v in data["variants"][0]["tracks"]], [0, 3, 4, 8, 9, 10, 11, 12]
        )
        self.assertEqual(data["variants"][1]["tracks"][0]["address"], 0xCD9F8B)
        instructions = [v for track in data["variants"][0]["tracks"] for v in track["instructions"]]
        # The original song flinches earlier and recovers before damage. It
        # does not request a generic impact flash or a separate strike super.
        self.assertFalse({0x69, 0x1E} & {v["opcode"] for v in instructions})
        self.assertEqual(sum(v["opcode"] == 0x50 for v in instructions), 1)
        self.assertEqual([v["operands"] for v in instructions if v["opcode"] == 0x72], [[0x0D]])

    def test_all_five_source_notes(self):
        notes = decode(ROM)["notes"]
        self.assertEqual(
            [(v["slot"], v["heading"], v["pause"]) for v in notes],
            [(0, 0x00, 0), (1, 0xE0, 30), (2, 0x20, 60), (3, 0x10, 15), (4, 0xF0, 60)],
        )
        self.assertTrue(
            all((v["passes"], v["phase_step"], v["period"]) == (48, 1, 2) for v in notes)
        )
        self.assertEqual(
            [v["slot"] for v in notes if v["increments_rendezvous_after_hide"]], [2, 4]
        )

    def test_song_has_five_pose_entries_not_four(self):
        for facing in range(4):
            window = pose_window(ROM, 402, 6, facing)
            self.assertEqual(
                [(v["pose"], v["dwell"]) for v in window["poses"]],
                [(13, 15), (14, 15), (15, 15), (14, 5), (14, 5)],
            )
            self.assertEqual(window["logical_frames"], 55)
        self.assertEqual(pose_window(ROM, 1, 9, 2)["poses"], [dict(pose=0x5B, dwell=5)])

    def test_original_action_dwell_decrement_leaf(self):
        # Execute C1:423A..424B with the actual source opcode bytes. All eleven
        # timers count down each logical action pass, independent of facing.
        for remaining in (0, 1, 5, 15, 255):
            core = Leaf()
            for seat in range(11):
                core.write(0xA12F + seat, remaining, 8)
            core.run(0x423A, 0x424C)
            self.assertEqual(list(core.mem[0xA12F:0xA13A]), [max(0, remaining - 1)] * 11)

    def test_original_effect_speed_pair_leaf(self):
        # The effect arm reads both CC tables. A8 note traversal is half a
        # pixel per frame (step1,period2), not one pixel every video frame.
        self.assertEqual(ROM[0x14FAC:0x14FBA], bytes.fromhex("BFBCF5CC9909A3BFBCF4CC992FA3"))
        for selector, expected in enumerate(
            ((1, 4), (1, 2), (1, 1), (2, 1), (4, 1), (8, 1), (16, 1), (32, 1))
        ):
            core = Leaf()
            core.x = selector
            core.y = 3
            core.run(0x4FAC, 0x4FBA)
            self.assertEqual((core.read(0xA32F + 3, 8), core.read(0xA309 + 3, 8)), expected)

    def test_original_note_pass_count_and_arena_edges(self):
        # CF:F61F executes the actual boundary/count/phase decisions. Stop
        # before its hardware-multiply helper; that helper cannot affect
        # whether this pass terminates or what phase it hands to the sine.
        cases = (
            (48, 152, 45, 47, 1, 0),
            (2, 152, 45, 1, 1, 0),
            (1, 198, 45, 0, 0, 1),
            (48, 181, 15, 48, 0, 1),
            (48, 181, 16, 47, 1, 0),
            (48, 240, 45, 48, 0, 1),
            (48, 239, 45, 47, 1, 0),
            (48, 152, 224, 48, 0, 1),
        )
        for left, x, y, next_left, phase, done in cases:
            core = Leaf()
            core.bank = 0xCF
            core.write(0xC6, 0)
            core.write(0xC8, 0)
            core.write(0xA240, x, 8)
            core.write(0xA250, y, 8)
            core.write(0xA644, left, 8)
            core.write(0xA32F, 1, 8)
            core.run(0xF61F, 0xF657)
            self.assertEqual(
                (core.read(0xA644, 8), core.read(0xA31C, 8), core.read(0xA1E0, 8)),
                (next_left, phase, done),
            )

    def test_original_visibility_and_literal_sync_leaves(self):
        for slot in range(5):
            core = Leaf()
            core.write(0xA2B6, slot)
            core.run(0x5FC1, 0x5FCD)
            self.assertEqual(core.read(0xA1D8 + slot, 8), 1)
            core.run(0x5FD3, 0x75BB)
            self.assertEqual(core.read(0xA1D8 + slot, 8), 0)
        # Start immediately after the original LDA[$E6],Y operand fetch.
        core = Leaf()
        core.a = 10
        core.write(0x5D9D, 5, 8)
        core.run(0x590F, 0x75BB)
        self.assertEqual(core.read(0x5D9D, 8), 10)
        self.assertEqual(core.read(0xA00F, 8), 1)


if __name__ == "__main__":
    unittest.main()
