"""BG3 sheet omission requires every reachable path to leave BG3 disabled."""

import unittest

import toolpath  # noqa: F401
from battle_program_census import D1, FX_PROGRAMS, PROGRAM_PTR, background_sheet_usage


class BackgroundSheetUsage(unittest.TestCase):
    def setUp(self):
        self.rom = bytearray(0x120000)
        self.rom[FX_PROGRAMS : FX_PROGRAMS + 1024] = bytes([255]) * 1024
        self.rom[FX_PROGRAMS] = 0
        self.program(0, 0x7000, [0xFF])

    def program(self, ident, address, code):
        self.rom[PROGRAM_PTR + ident * 2 : PROGRAM_PTR + ident * 2 + 2] = address.to_bytes(
            2, "little"
        )
        self.rom[D1 + address : D1 + address + len(code) + 1] = bytes([1, *code])

    def needs_sheet(self):
        flags, effects = background_sheet_usage(self.rom)
        self.assertEqual(bool(flags[0] & 1), effects["00"]["needs_sheet"])
        return effects["00"]["needs_sheet"]

    def test_default_and_field_only_layers_need_no_sheet(self):
        self.program(0, 0x7000, [0x9D, 0x13, 0xFF])
        self.assertFalse(self.needs_sheet())

    def test_layer_enable_needs_sheet(self):
        self.program(0, 0x7000, [0x9D, 0x17, 0xFF])
        self.assertTrue(self.needs_sheet())

    def test_conditional_target_is_followed(self):
        self.program(0, 0x7000, [0xCB, 0x01, 0x71, 0xFF])
        self.program(1, 0x7100, [0x9D, 0x17, 0xFF])
        self.assertTrue(self.needs_sheet())

    def test_call_returns_to_caller(self):
        self.program(0, 0x7000, [0x91, 0x01, 0x71, 0x9D, 0x17, 0xFF])
        self.program(1, 0x7100, [0x92])
        self.assertTrue(self.needs_sheet())

    def test_subroutine_loop_register_survives_return(self):
        self.program(0, 0x7000, [0x91, 0x01, 0x71, 0x84, 0xFF])
        self.program(1, 0x7100, [0x83, 1, 0x92])
        self.assertFalse(self.needs_sheet())

    def test_backward_branch_can_leave_entry_range(self):
        self.program(0, 0x7000, [0xA9, 0, 0x12, 0xFF])
        self.rom[D1 + 0x6FF1 : D1 + 0x6FF4] = bytes([0x9D, 0x17, 0xFF])
        self.assertTrue(self.needs_sheet())

    def test_second_slot_is_included(self):
        self.rom[FX_PROGRAMS + 1] = 1
        self.program(1, 0x7100, [0x9D, 0x17, 0xFF])
        self.assertTrue(self.needs_sheet())

    def test_computed_branch_keeps_full_uploader(self):
        self.program(0, 0x7000, [0xD0, 0, 0xFF])
        self.assertTrue(self.needs_sheet())

    def test_unknown_operation_keeps_full_uploader(self):
        self.program(0, 0x7000, [0x8C, 0xFF])
        self.assertTrue(self.needs_sheet())


if __name__ == "__main__":
    unittest.main()
