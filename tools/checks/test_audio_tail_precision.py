"""Quiet reverb retains fractional output steps without changing voiced audio."""

import struct
import unittest

import toolpath  # noqa: F401
from arm_program import build_program
from cartridge import ROOT
from gba_oracle import GbaOracle

PROGRAM = r"""
#include "audio-fixture.c"
static uint8_t curve[417];
static int32_t mixed[142];
static int8_t left[73], right[73];
void test(void);

void test(void)
{
    volatile uint32_t *mail = (void *)0x02000000;
    for (unsigned i = 0; i < 417; i++) {
        curve[i] = (uint8_t)(96 + 31 * i / (i + 31));
    }
    for (unsigned voice = 0; voice < AUDIO_TRACKS; voice++) {
        voices[voice].active = 0;
    }
    for (unsigned shift = HALF_SHIFT; shift <= FULL_SHIFT; shift++) {
        for (unsigned count = 1; count <= 71; count++) {
            for (unsigned i = 0; i < count * 2; i++) {
                mixed[i] = (int32_t)((i * 7919 + count * 13) % 60000) - 30000;
            }
            left[count] = right[count] = 77;
            unsigned clipped = audio_quantize_run(mixed, left, right, count, curve, shift);
            unsigned expected_clips = 0;
            for (unsigned i = 0; i < count * 2; i++) {
                int value = (mixed[i] + (1 << (shift - 1))) >> shift;
                unsigned magnitude = (unsigned)(value ^ (value >> 31));
                if (magnitude > 96) {
                    unsigned index = magnitude - 96;
                    if (index > 416) {
                        index = 416;
                    }
                    value = value < 0 ? ~curve[index] : curve[index];
                    expected_clips++;
                }
                mail[0] = 0xdead0001;
                if ((i & 1 ? right[i / 2] : left[i / 2]) != value) {
                    for (;;) {}
                }
            }
            mail[0] = 0xdead0002;
            if (clipped != expected_clips || left[count] != 77 || right[count] != 77) {
                for (;;) {}
            }
        }
    }
    for (unsigned level = 1; level <= 255; level += 31) {
        for (unsigned volume = 1; volume <= 255; volume += 17) {
            for (unsigned envelope = 0; envelope <= 2047; ++envelope) {
                uint64_t exact = (uint64_t)level * (envelope << 4) * volume;
                if ((uint32_t)voice_gain(level, (int32_t)(envelope << 4), volume) !=
                    (uint32_t)(exact >> 22)) {
                    mail[0] = 0xdead0007;
                    for (;;) {}
                }
            }
        }
    }
    if (voice_gain(255, 2047 << 4, 255) != 507) {
        mail[0] = 0xdead0008;
        for (;;) {}
    }
    nds_mode = 0;
    opening.shift = HALF_SHIFT;
    tail_error[0] = tail_error[1] = 0;
    for (unsigned i = 0; i < 128; i++) {
        mixed[i] = i & 1 ? -16 : 16;
    }
    audio_finish_run(mixed, left, right, 64, curve, HALF_SHIFT);
    int sum_left = 0, sum_right = 0;
    for (unsigned i = 0; i < 64; i++) {
        sum_left += left[i];
        sum_right += right[i];
    }
    mail[0] = 0xdead0003;
    if (sum_left != 16 || sum_right != -16) {
        for (;;) {}
    }
    for (unsigned i = 0; i < 128; i++) {
        mixed[i] = 0;
    }
    audio_finish_run(mixed, left, right, 64, curve, HALF_SHIFT);
    mail[0] = 0xdead0004;
    for (unsigned i = 0; i < 64; i++) {
        if (left[i] || right[i]) {
            for (;;) {}
        }
    }
    voices[0].active = 1;
    for (unsigned i = 0; i < 128; i++) {
        mixed[i] = 16;
    }
    audio_finish_run(mixed, left, right, 64, curve, HALF_SHIFT);
    mail[0] = 0xdead0005;
    for (unsigned i = 0; i < 64; i++) {
        if (left[i] || right[i]) {
            for (;;) {}
        }
    }
    voices[0].active = 0;
    nds_mode = 1;
    for (unsigned i = 0; i < 128; i++) {
        mixed[i] = 16;
    }
    audio_finish_run(mixed, left, right, 64, curve, HALF_SHIFT);
    mail[0] = 0xdead0006;
    for (unsigned i = 0; i < 64; i++) {
        if (left[i] || right[i]) {
            for (;;) {}
        }
    }
    mail[0] = 0x600d600d;
    for (;;) {}
}
"""


class AudioTailPrecision(unittest.TestCase):
    def test_quantizer_equivalence_tail_precision_and_exact_silence(self):
        folder = ROOT / "build/audio-tail-test"
        folder.mkdir(exist_ok=True)
        audio = (ROOT / "src/audio/audio.c").read_text()
        declaration = "static Voice voices[AUDIO_TRACKS] IWRAM_DATA;"
        self.assertEqual(audio.count(declaration), 1)
        # The small ARM fixture keeps mutable voice state in its ordinary RAM section.
        (folder / "audio-fixture.c").write_text(
            audio.replace(declaration, "static Voice voices[AUDIO_TRACKS];")
        )
        source = folder / "test.c"
        source.write_text(PROGRAM)
        rom = build_program(folder, [source, "src/audio/audio_mix.s"], warnings=("-fno-ipa-ra",))
        with GbaOracle(rom) as oracle:
            oracle.run(300)
            result = struct.unpack("<I", oracle.read(0x02000000, 4))[0]
        self.assertEqual(result, 0x600D600D, hex(result))


if __name__ == "__main__":
    unittest.main()
