"""Manual camera handoffs retain the scripted crop before following the lead."""

import struct
import unittest

import toolpath  # noqa: F401
from arm_program import build_program
from cartridge import ROOT
from gba_oracle import GbaOracle

PROGRAM = r"""
#include "world.c"
static const uint8_t enemy_record[7] = {0};
const uint8_t *battle_enemy_record(unsigned sprite)
{
    return sprite == 500 ? enemy_record : 0;
}

void *memset(void *target, int value, size_t size)
{
    volatile unsigned char *bytes = target;
    while (size--) {
        *bytes++ = (unsigned char)value;
    }
    return target;
}

static WorldState fixture;
static const CtOpeningScene rooms[] = {{.id = 138, .y = 16, .width = 256, .height = 464},
                                       {.id = 116, .y = 272, .width = 432, .height = 224},
                                       {.id = 156, .y = 272, .width = 256, .height = 224}};
void test(void);

void test(void)
{
    volatile uint32_t *mail = (void *)0x02000000;
    for (unsigned room = 0; room < sizeof(rooms) / sizeof(rooms[0]); room++) {
        memset(&fixture, 0, sizeof(fixture));
        fixture.scene = &rooms[room];
        fixture.events.system[0x119] = 15;
        int source_y = room ? 272 : 56;
        fixture.events.system[0x1d0e] = (uint8_t)(source_y / 8);
        fixture.camera_base_x = fixture.camera_x = 8;
        fixture.camera_base_y = fixture.camera_y = (int16_t)(source_y + 36);
        fixture.player.x = 88;
        fixture.player.y = (int16_t)(source_y + 83);
        fixture.camera_held = 1;
        fixture.camera_scripted = CAMERA_SCRIPTED_X | CAMERA_SCRIPTED_Y;
        fixture.camera_hold_y = 0;
        camera_release(&fixture);
        mail[0] = 0xdead0001;
        if (fixture.camera_scripted || !fixture.camera_held || fixture.camera_hold_y != 36) {
            for (;;) {}
        }
        int previous = fixture.camera_y;
        for (unsigned step = 0; step < 100; step++) {
            fixture.player.y++;
            fixture.camera_lead_way = 1;
            camera_release(&fixture);
            camera_hold_frame(&fixture);
            mail[0] = 0xdead0002;
            if (fixture.camera_y < previous) {
                for (;;) {}
            }
            previous = fixture.camera_y;
        }
        mail[0] = 0xdead0003;
        if (fixture.camera_y == source_y + 36) {
            for (;;) {}
        }
    }
    memset(&fixture, 0, sizeof(fixture));
    fixture.scene = &rooms[0];
    fixture.events.system[0x1d0e] = 7;
    fixture.player.y = 106;
    fixture.camera_held = 1;
    fixture.camera_scripted = CAMERA_SCRIPTED_X | CAMERA_SCRIPTED_Y;
    mail[0] = 0xdead0004;
    if (camera_scripted_crop(&fixture, 36) != 0) {
        for (;;) {}
    }
    fixture.player.y = 140;
    if (camera_scripted_crop(&fixture, 36) != 0) {
        for (;;) {}
    }
    fixture.camera_scripted = CAMERA_SCRIPTED_X | CAMERA_SCRIPTED_Y | CAMERA_CENTERED_DS;
    if (camera_scripted_crop(&fixture, 20) != 20) {
        for (;;) {}
    }
    fixture.camera_scripted = CAMERA_SCRIPTED_X | CAMERA_SCRIPTED_Y | CAMERA_BATTLE_VIEW;
    fixture.player.y = 106;
    if (camera_scripted_crop(&fixture, 36) != 36) {
        for (;;) {}
    }
    fixture.camera_scripted = CAMERA_SCRIPTED_X | CAMERA_SCRIPTED_Y;
    fixture.events.actor_count = 1;
    fixture.events.actors[0].visible = 1;
    fixture.events.actors[0].positioned = 1;
    fixture.events.actors[0].sprite = 500;
    if (camera_scripted_crop(&fixture, 36) != 36) { for (;;) {} }
    mail[0] = 0x600d600d;
    for (;;) {}
}
"""


class CameraHandoff(unittest.TestCase):
    def test_scripted_and_held_crops_do_not_recenter_on_departure(self):
        folder = ROOT / "build/camera-handoff-test"
        folder.mkdir(exist_ok=True)
        source = folder / "test.c"
        source.write_text(PROGRAM)
        rom = build_program(folder, [source], warnings=("-fno-ipa-ra",))
        with GbaOracle(rom) as oracle:
            oracle.run(60)
            result = struct.unpack("<I", oracle.read(0x02000000, 4))[0]
        self.assertEqual(result, 0x600D600D, hex(result))


if __name__ == "__main__":
    unittest.main()
