"""Run the SNES C1/82A2 status-channel scan on original ROM instructions."""

import unittest
import toolpath  # noqa: F401
from snes_leaf import Leaf


class StatusChannelRom(unittest.TestCase):
    def test_stop_redirects_each_active_timer_to_its_own_countdown(self):
        c = Leaf()
        # Array 0 is Stop; array 2 is poison; array 12 is ATB.
        for channel, count in ((0, 60), (2, 10), (12, 9)):
            c.write(0xAFB6 + 11 * channel, 1, 8)
            c.write(0xAF27 + 11 * channel, count, 8)
        c.run(0x8231, 0x8290)
        self.assertEqual([c.read(0xAF27 + 11 * i, 8) for i in (0, 2, 12)], [57, 10, 9])

    def test_expired_channels_do_not_count_down_stop(self):
        c = Leaf()
        for channel, flag, count in ((0, 1, 60), (2, 0x81, 10), (12, 1, 9)):
            c.write(0xAFB6 + 11 * channel, flag, 8)
            c.write(0xAF27 + 11 * channel, count, 8)
        c.run(0x8231, 0x8290)
        self.assertEqual([c.read(0xAF27 + 11 * i, 8) for i in (0, 2, 12)], [58, 10, 9])

    def test_stop_countdown_can_wrap_after_it_expires_within_a_pass(self):
        c = Leaf()
        for channel, count in ((0, 2), (2, 10), (12, 9)):
            c.write(0xAFB6 + 11 * channel, 1, 8)
            c.write(0xAF27 + 11 * channel, count, 8)
        c.run(0x8231, 0x8290)
        self.assertEqual((c.read(0xAF27, 8), c.read(0xAFB6, 8)), (255, 0x81))

    def test_two_expiries_are_offered_in_turn_order_on_successive_passes(self):
        c = Leaf()
        c.write(0x27, 1, 8)
        c.mem[0xB163:0xB16E] = bytes([5, 3, 4, 0, 1, 2, 6, 7, 8, 9, 10])
        c.write(0xAFC1 + 3, 0x81, 8)
        c.write(0xAFC1 + 4, 0x81, 8)
        c.run(0x82A2, 0x8313)
        self.assertEqual((c.read(0xB17A, 8), c.read(0xB186) & 0x0800), (2, 0x0800))
        c.write(0xAFC1 + 3, 1, 8)
        c.write(0xB186, 0)
        c.run(0x82A2, 0x8313)
        self.assertEqual((c.read(0xB17A, 8), c.read(0xB186) & 0x0800), (3, 0x0800))
        c.write(0xAFC1 + 4, 1, 8)
        c.write(0xB186, 0)
        c.run(0x82A2, 0x8313)
        self.assertEqual((c.read(0xB17A, 8), c.read(0xB186) & 0x0800), (0, 0))

    def test_one_past_order_reads_original_adjacent_target_byte(self):
        c = Leaf()
        c.write(0x27, 1, 8)
        c.write(0xB17A, 11, 8)
        c.write(0xB16E, 4, 8)
        c.write(0xAFC1 + 4, 0x81, 8)
        c.run(0x82A2, 0x8313)
        self.assertEqual((c.read(0xB17A, 8), c.read(0xB186) & 0x0800), (12, 0x0800))


if __name__ == "__main__":
    unittest.main()
