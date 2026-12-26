"""Execute original65816 event leaves added for the trial/prison/future slice.

The unchanged local USA ROM owns the instructions. Only isolated scratch RAM
is modified; these tests do not patch the live game or an emulator save.
"""

import unittest

import toolpath  # noqa: F401
from snes_leaf import StoryLeaf


def leaf(operands):
    c = StoryLeaf()
    c.bank = 0xC0
    c.p = 0x20
    c.y = 0x20
    c.bank7f[0x2022 : 0x2022 + len(operands)] = bytes(operands)
    return c


class OriginalStoryEvents(unittest.TestCase):
    def test_any_filtered_button_or_direction_controls_branch(self):
        for face, direction in ((0, 0), (0x80, 0), (2, 0), (0, 1), (0, 2), (0, 4), (0, 8)):
            c = leaf((9,))
            c.write(0xF8, face, 8)
            c.write(0xF9, direction, 8)
            c.run(0x66A5)
            self.assertEqual(c.x, 0x22 if face or direction else 0x2A)
            self.assertEqual(c.p & 1, 1)

    def test_display_camera_box_has_exact_asymmetric_edges(self):
        for camera in (0, 8, 126):
            for x, y, inside in (
                (1, 2, False),
                (2, 1, False),
                (2, 2, True),
                (13, 12, True),
                (14, 12, False),
                (13, 13, False),
            ):
                c = leaf((6, 7))
                c.write(0x1D0A, camera * 2, 8)
                c.write(0x1D0E, camera * 2, 8)
                c.write(0x1807, (camera + x) & 255, 8)
                c.write(0x1887, (camera + y) & 255, 8)
                c.run(0x6655)
                self.assertEqual(c.x, 0x23 if inside else 0x29)

    def test_scroll_mode_zero_clears_both_source_deltas(self):
        for mode in (0, 1, 255):
            c = leaf((mode,))
            c.write(0x1D4E, 0xF0, 8)
            c.write(0x1D4F, 0x10, 8)
            c.run(0x3D84)
            self.assertEqual((c.read(0xBC, 8), c.x, c.p & 1), (mode, 0x22, 1))
            self.assertEqual(
                (c.read(0x1D4E, 8), c.read(0x1D4F, 8)), (0, 0) if not mode else (0xF0, 0x10)
            )

    def test_raster_deadline_is_a_byte_assignment(self):
        for deadline in (0, 0x9A, 255):
            c = leaf((deadline,))
            c.run(0x6788)
            self.assertEqual((c.read(0x6B, 8), c.x, c.p & 1), (deadline, 0x22, 1))

    def test_safe_location_is_separate_from_pending_and_current_location(self):
        for destination in (0, 0x120, 0xFFFF):
            c = leaf((destination & 255, destination >> 8, 7, 9))
            c.write(0, 0x123)
            c.write(0x12, 0x145)
            # Stop at the final TSB, outside this leaf harness's instruction
            # set; the lower flag nibble and bit7 operand are both observed.
            c.run(0x3AF1, 0x3B15)
            self.assertEqual(
                (c.read(0x0A), c.read(0x0C), c.read(0x0E, 8)),
                (destination & 0x1FF, 0x907, (destination >> 9) & 15),
            )
            self.assertEqual(c.a & 255, (destination >> 8) & 0x80)
            self.assertEqual((c.read(0), c.read(0x12)), (0x123, 0x145))

    def test_detach_active_slot_keeps_holes_and_reserve_order(self):
        for selected in range(3):
            c = leaf((3,))
            for slot, char in enumerate((0, 1, 2)):
                actor = 6 + slot * 2
                c.write(0x97 + slot * 2, actor, 8)
                c.write(0x1101 + actor, 3 if selected == slot else char, 8)
                c.write(0x1100 + actor, slot, 8)
                c.write(0x2980 + slot, 3 if selected == slot else char, 8)
            c.write(0x2983, 4, 8)
            c.run(0x3A07)
            self.assertEqual(
                (
                    c.read(0x97 + selected * 2, 8),
                    c.read(0x2980 + selected, 8),
                    c.read(0x1106 + selected * 2, 8),
                ),
                (0x80, 0x80, 3),
            )
            self.assertEqual(c.read(0x2983, 8), 4)
            self.assertEqual((c.x, c.p & 1), (0x22, 1))


if __name__ == "__main__":
    unittest.main(verbosity=2)
