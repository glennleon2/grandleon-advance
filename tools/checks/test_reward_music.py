"""Reward fanfares resume their saved BGM across popup and dialogue boundaries on ARM."""

import struct
import unittest

import toolpath  # noqa: F401
from arm_program import build_program
from cartridge import ROOT
from gba_oracle import GbaOracle

PROGRAM = r"""
#include "world.c"

void *memset(void *target, int value, size_t size)
{
    volatile unsigned char *bytes = target;
    while (size--) {
        *bytes++ = (unsigned char)value;
    }
    return target;
}

static uint8_t current_song, parent_song;
static int notice, waits_sound;

uint8_t audio_song(void)
{
    return current_song;
}

uint8_t audio_saved_song(void)
{
    return parent_song;
}

int event_dialogue_is_notice(const EventVm *vm)
{
    (void)vm;
    return notice;
}

int event_dialogue_waits_sound(const EventVm *vm)
{
    (void)vm;
    return waits_sound;
}

static WorldState fixture;
void test(void);

void test(void)
{
    volatile uint32_t *mail = (void *)0x02000000;
    unsigned char *data = (void *)&fixture;
    for (unsigned i = 0; i < sizeof(fixture); i++) {
        data[i] = 0;
    }
    for (unsigned scene = 120; scene <= 123; scene++) {
        fixture.events.scene = scene;
        fixture.audio_count = 0;
        fixture.reward_music_state = WORLD_REWARD_MUSIC_OFF;
        current_song = 12;
        parent_song = 12;
        notice = 1;
        waits_sound = 0;
        audio_request(&fixture, 0xEC, 0x14, 0x3D, 0);
        current_song = 0x3D;
        fixture.events.audio_ports[1] = 1;
        world_reward_music(&fixture);
        mail[0] = 0xdead0001;
        if (fixture.audio_count != 1 || fixture.reward_music_state != WORLD_REWARD_MUSIC_ARMED) {
            for (;;) {}
        }
        notice = 0;
        fixture.events.audio_ports[1] = 0;
        world_reward_music(&fixture);
        mail[4] = current_song | (fixture.reward_fanfare << 8);
        mail[5] = fixture.events.audio_ports[1] | (fixture.reward_song << 8);
        mail[1] = fixture.audio_count;
        mail[2] = fixture.reward_music_state;
        mail[3] = fixture.audio_queue[1][0] | (fixture.audio_queue[1][1] << 8);
        mail[0] = 0xdead0002;
        if (fixture.audio_count != 2 || fixture.audio_queue[1][0] != 0xEA ||
            fixture.audio_queue[1][1] != 12 || fixture.reward_music_state) {
            for (;;) {}
        }
        world_reward_music(&fixture);
        if (fixture.audio_count != 2) {
            for (;;) {}
        }
    }
    fixture.audio_count = 0;
    current_song = 12;
    audio_request(&fixture, 0xEC, 0x14, 0x2E, 0);
    current_song = 0x2E;
    notice = 1;
    waits_sound = 1;
    world_reward_music(&fixture);
    mail[0] = 0xdead0003;
    if (fixture.audio_count != 1 || fixture.reward_music_state) {
        for (;;) {}
    }
    waits_sound = 0;
    fixture.audio_count = 0;
    current_song = 12;
    audio_request(&fixture, 0xEC, 0x14, 0x3D, 0);
    current_song = 0x3D;
    notice = 0;
    world_reward_music(&fixture);
    mail[0] = 0xdead0004;
    if (fixture.audio_count != 1) {
        for (;;) {}
    }
    audio_request(&fixture, 0xEA, 20, 0, 0);
    notice = 1;
    world_reward_music(&fixture);
    mail[0] = 0xdead0005;
    if (fixture.audio_count != 2 || fixture.reward_music_state) {
        for (;;) {}
    }
    mail[0] = 0x600d600d;
    for (;;) {}
}
"""


class RewardMusic(unittest.TestCase):
    def test_saved_music_resumes_once_and_sound_waits_remain_owned_by_the_script(self):
        folder = ROOT / "build/reward-music-test"
        folder.mkdir(exist_ok=True)
        source = folder / "test.c"
        source.write_text(PROGRAM)
        rom = build_program(folder, [source], warnings=("-fno-ipa-ra",))
        with GbaOracle(rom) as oracle:
            oracle.run(60)
            result = struct.unpack("<6I", oracle.read(0x02000000, 24))
        self.assertEqual(result[0], 0x600D600D, tuple(hex(word) for word in result))


if __name__ == "__main__":
    unittest.main()
