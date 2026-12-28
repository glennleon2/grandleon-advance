"""Source-executed signatures for complete field brightness and flash clocks."""

from pathlib import Path
import re
import toolpath  # noqa: F401
import unittest

from extract_assets import ROOT
from test_session_event_rom import screen_leaf


SEED = 2166136261
MULTIPLIER = 16777619
BRIGHTNESS_FIELDS = (0x118, 0x119, 0x11B, 0x11C, 0x11D)
FLASH_FIELDS = (0x118, 0x121, 0x122, 0x123, 0x124, 0xBE0)
FLASH_RATES = (0, 1, 2, 0x80, 0x81, 0x7F, 0xFF)


def signature(value, cpu, fields):
    for address in fields:
        value = ((value ^ cpu.read(address, 8)) * MULTIPLIER) & 0xFFFFFFFF
    return value


def brightness_signature():
    result, visits = SEED, 0
    for start in range(16):
        for command in range(256):
            cpu = screen_leaf((command,))
            cpu.dp = 0x100
            cpu.write(0x119, start, 8)
            cpu.run(0x3CD0)
            result = signature(result, cpu, BRIGHTNESS_FIELDS)
            for _ in range(256):
                if not cpu.read(0x118, 8) & 2:
                    break
                cpu.run(0x1F24)
                result = signature(result, cpu, BRIGHTNESS_FIELDS)
                visits += 1
            else:
                raise AssertionError("Original brightness clock did not settle")
    return result, visits


def flash_signature():
    result, visits = SEED, 0
    for start in (0xE0, 0xFF):
        for rate in FLASH_RATES:
            for command in range(256):
                if rate in (0x7F, 0xFF) and command not in (0xE0, 0xE1, 0xFF):
                    continue
                cpu = screen_leaf((command, rate))
                cpu.dp = 0x100
                cpu.write(0x121, start, 8)
                cpu.write(0x122, 0xE0, 8)
                cpu.write(0xBDF, 0x42, 8)
                cpu.write(0xBE0, 0x42, 8)
                cpu.run(0x3D07)
                result = signature(result, cpu, FLASH_FIELDS)
                for _ in range(4096):
                    if not cpu.read(0x118, 8) & 8:
                        break
                    cpu.run(0x1F5A)
                    result = signature(result, cpu, FLASH_FIELDS)
                    visits += 1
                else:
                    raise AssertionError("Original flash clock did not settle")
    return result, visits


class FieldFadeSource(unittest.TestCase):
    def test_native_brightness_signature_comes_from_original_instructions(self):
        expected, _ = brightness_signature()
        self.assert_fixture("BRIGHTNESS_SIGNATURE", expected)

    def test_native_flash_signature_comes_from_original_instructions(self):
        expected, _ = flash_signature()
        self.assert_fixture("FLASH_SIGNATURE", expected)

    def assert_fixture(self, name, expected):
        source = Path(ROOT / "tests/event_fade_tests.inc").read_text()
        value = re.search(r"\b" + name + r"\s*=\s*0x([\da-fA-F]+)u", source)
        self.assertIsNotNone(value)
        self.assertEqual(int(value[1], 16), expected)


if __name__ == "__main__":
    unittest.main()
