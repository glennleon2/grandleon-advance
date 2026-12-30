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
const uint16_t ct_opening_sprite_indices[512] = {0};
const uint16_t ct_opening_sprite_count = 0;
const CtOpeningSprite ct_opening_sprites[1] = {{0}};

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
    if (camera_scripted_crop(&fixture, 36) != 36) {
        for (;;) {}
    }
    static const CtOpeningScene mountains = {.id = 274, .width = 256, .height = 1024};
    memset(&fixture, 0, sizeof(fixture));
    fixture.scene = &mountains;
    fixture.events.system[0x1d0e] = 4;
    fixture.events.system[0x119] = 15;
    fixture.events.global[0x156] = 1;
    fixture.events.actors[6].visible = 1;
    fixture.events.actors[6].y = 238;
    fixture.player.x = 128;
    fixture.player.y = 169;
    fixture.camera_y = 68;
    fixture.camera_held = 1;
    fixture.camera_hold_y = 36;
    mystic_rescue_framing(&fixture);
    mail[0] = 0xdead0005;
    if (fixture.camera_y != 86 || fixture.camera_hold_y != 54) {
        mail[1] = fixture.camera_y;
        mail[2] = fixture.camera_hold_y;
        for (;;) {}
    }
    fixture.events.actors[6].y = 300;
    camera_hold_frame(&fixture);
    mystic_rescue_framing(&fixture);
    if (fixture.camera_y != 86) {
        mail[0] = 0xdead0502;
        mail[1] = fixture.camera_y;
        mail[2] = fixture.camera_hold_y;
        for (;;) {}
    }
    static const CtOpeningScene memory = {.id = 205, .width = 512, .height = 1024};
    memset(&fixture, 0, sizeof(fixture));
    fixture.scene = &memory;
    fixture.events.system[0x1d0a] = 12;
    fixture.events.system[0x1d0e] = 9;
    fixture.events.actor_count = 3;
    fixture.events.actors[0] =
        (EventActor){.sprite = 6, .visible = 1, .positioned = 1, .x = 216, .y = 128};
    fixture.events.actors[1] =
        (EventActor){.sprite = 60, .visible = 1, .positioned = 1, .x = 216, .y = 215};
    fixture.events.actors[2] =
        (EventActor){.sprite = 61, .visible = 1, .positioned = 1, .x = 200, .y = 224};
    fixture.camera_y = 110;
    cyrus_memory_framing(&fixture);
    mail[0] = 0xdead0006;
    if (fixture.camera_y != 84 || fixture.camera_hold_y != 12) {
        for (;;) {}
    }
    static const CtOpeningScene castle = {.id = 165, .width = 256, .height = 768};
    memset(&fixture, 0, sizeof(fixture));
    fixture.scene = &castle;
    fixture.events.system[0x119] = 15;
    field_camera_set(&fixture.events, 1, 400);
    fixture.player.x = 127;
    fixture.player.y = 526;
    fixture.events.actor_count = 1;
    fixture.events.player_locked = 1;
    fixture.events.actors[0].visible = 1;
    fixture.events.actors[0].positioned = 1;
    fixture.events.actors[0].x = 127;
    fixture.events.actors[0].y = 526;
    fixture.camera_base_y = fixture.camera_y = 414;
    fixture.camera_held = 1;
    fixture.camera_hold_y = 14;
    camera_scroll_begin(&fixture, 0, -8);
    mail[0] = 0xdead0008;
    if (!(fixture.camera_scripted & CAMERA_SCENERY_PAN)) {
        for (;;) {}
    }
    int previous_y = fixture.camera_y;
    for (int source_y = 400; source_y >= 48; --source_y) {
        field_camera_set(&fixture.events, 1, source_y);
        camera_hold_frame(&fixture);
        fixture.camera_y = (int16_t)(source_y + camera_scripted_crop(&fixture, 36));
        mail[0] = 0xdead0007;
        if (fixture.camera_y > previous_y || fixture.camera_hold_y != 14 ||
            fixture.camera_y != source_y + 14) {
            for (;;) {}
        }
        previous_y = fixture.camera_y;
    }
    /* The same intent applies to other rooms, without a scene allowlist. */
    static const uint16_t reveal_rooms[] = {240, 119, 135, 205, 274};
    for (unsigned i = 0; i < sizeof(reveal_rooms) / sizeof(reveal_rooms[0]); ++i) {
        static CtOpeningScene reveal;
        reveal = castle;
        reveal.id = reveal_rooms[i];
        fixture.scene = &reveal;
        fixture.camera_scripted = 0;
        field_camera_set(&fixture.events, 1, 400);
        fixture.camera_base_y = fixture.camera_y = 414;
        camera_scroll_begin(&fixture, 0, -8);
        mail[0] = 0xdead0009;
        if (!(fixture.camera_scripted & CAMERA_SCENERY_PAN) || fixture.camera_hold_y != 14) {
            for (;;) {}
        }
    }
    fixture.events.actors[0].moving = 1;
    if (camera_scenery_pan(&fixture, -8)) {
        mail[0] = 0xdead0010;
        for (;;) {}
    }
    fixture.events.actors[0].moving = 0;
    fixture.events.actors[0].sprite = 500;
    if (camera_scenery_pan(&fixture, -8)) {
        mail[0] = 0xdead0011;
        for (;;) {}
    }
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
            oracle.run(120)
            result = struct.unpack("<I", oracle.read(0x02000000, 4))[0]
        self.assertEqual(result, 0x600D600D, hex(result))


if __name__ == "__main__":
    unittest.main()
