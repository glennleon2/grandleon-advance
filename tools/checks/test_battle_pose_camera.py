"""Party cell poses and result animations do not reframe the battle on ARM."""

import struct
import unittest

import toolpath  # noqa: F401
from arm_program import build_program
from cartridge import ROOT
from gba_oracle import GbaOracle

PROGRAM = r"""
#include "world.h"
#include "opening_scene_index.h"
#include "dream_battle.h"
#include <string.h>

static void actor_bounds_measure(const EventActor *a, int bounds[4])
{
    bounds[0] = -16;
    bounds[1] = a->animation ? -64 : -40;
    bounds[2] = 16;
    bounds[3] = a->animation ? 12 : 4;
}

static int view_scroll(const WorldState *w, unsigned axis)
{
    (void)w;
    (void)axis;
    return 0;
}

int lavos_stage_room(unsigned scene, const uint8_t *global)
{
    (void)scene;
    (void)global;
    return -1;
}

volatile uint8_t g_battle_grid[256];
#include "world_battle_view.inc"

void *memcpy(void *dest, const void *source, size_t size)
{
    unsigned char *to = dest;
    const unsigned char *from = source;
    while (size--) {
        *to++ = *from++;
    }
    return dest;
}

static WorldState world;
static const CtOpeningScene scene = {.width = 256, .height = 256};
void test(void);

void test(void)
{
    volatile uint32_t *mail = (void *)0x02000000;
    unsigned char *bytes = (void *)&world;
    for (unsigned i = 0; i < sizeof(world); i++) {
        bytes[i] = 0;
    }
    world.scene = &scene;
    world.events.system[SAVED_BATTLE_FLAGS] = 2;
    world.battle.phase = BATTLE_RUNNING;
    CtBattleUnit *unit = &world.battle.units[1];
    EventActor *actor = &world.events.actors[0];
    unit->present = 1;
    actor->visible = 1;
    actor->x = 120;
    actor->y = 100;
    unit->saved = *actor;
    int standing[4], jumping[4];
    battle_unit_measure(&world, 1, 0, standing);
    actor->animation = 1;
    battle_unit_measure(&world, 1, 0, jumping);
    mail[0] = 0xdead0001;
    for (unsigned i = 0; i < 4; i++) {
        if (standing[i] != jumping[i]) {
            for (;;) {}
        }
    }
    actor->x += 12;
    battle_unit_measure(&world, 1, 0, jumping);
    mail[0] = 0xdead0002;
    if (jumping[0] != standing[0] + 12 || jumping[2] != standing[2] + 12) {
        for (;;) {}
    }
    actor->x = 230;
    battle_frame_camera(&world, 0);
    mail[0] = 0xdead0003;
    if (!world.battle_view_x) {
        for (;;) {}
    }
    for (unsigned phase = BATTLE_VICTORY; phase <= BATTLE_DEFEAT; phase++) {
        world.battle.phase = phase;
        world.camera_x = 8;
        world.camera_y = 16;
        actor->x = 0;
        actor->y = 0;
        battle_frame_camera(&world, 0);
        mail[0] = 0xdead0004;
        if (world.camera_x != 8 || world.camera_y != 16) {
            for (;;) {}
        }
    }
    world.battle.phase = BATTLE_RUNNING;
    world.battle.units[3].present = 1;
    world.battle.units[3].actor = 1;
    world.events.actors[1].visible = 1;
    world.events.actors[1].x = 120;
    world.events.actors[1].y = 230;
    world.battle.units[3].saved = world.events.actors[1];
    actor->x = 120;
    actor->y = 40;
    world.battle.action = 1;
    world.battle.actor = world.battle.victim = 3;
    battle_frame_camera(&world, 0);
    int held = world.battle_view_y;
    world.battle.action = 0;
    for (unsigned gap = 0; gap < 12; ++gap) {
        battle_frame_camera(&world, 0);
        mail[0] = 0xdead0005;
        if (world.battle_view_y != held) {
            for (;;) {}
        }
    }
    /* Another actor starts immediately, even while the handoff hold is live. */
    world.battle.action = 1;
    world.battle.actor = world.battle.victim = 1;
    battle_frame_camera(&world, 0);
    mail[0] = 0xdead0006;
    if (world.battle_view_y == held) {
        for (;;) {}
    }
    /* The SNES blanks from row 211. Only the part above it counts for
       framing, including when a leap takes the entire actor offscreen. */
    int edges[4];

    mail[0] = 0xdead0007;
    if (!battle_unit_measure(&world, 3, 1, edges) || edges[3] != 211) {
        for (;;) {}
    }
    world.events.actors[1].y = 256;
    mail[0] = 0xdead0008;
    if (battle_unit_measure(&world, 3, 1, edges)) {
        for (;;) {}
    }
    /* Entry can align the source to another tile. The view slides into it
       without a jump and without going further out, then the whole display
       stays inside, even behind the top strip, which Select can hide. */
    world.battle.action = 0;
    world.events.system[SAVED_BATTLE_FLAGS] = 0;
    world.battle.arena_x = 16;
    world.battle.arena_y = 32;
    world.camera_x = 8;
    world.camera_y = 30;
    camera_pan_reset(&world.camera_pan, world.camera_x, world.camera_y);
    actor->y = 72;
    for (unsigned frame = 0; frame < 90; ++frame) {
        if (frame == 30) {
            actor->x = 270;
            actor->y = 240;
        }
        int old_x = world.camera_x, old_y = world.camera_y;
        int least_x = old_x < 16 ? old_x : 16, least_y = old_y < 32 ? old_y : 32;
        battle_frame_camera(&world, !frame);
        mail[0] = 0xdead0009;
        if ((!frame && (world.camera_x > old_x + 1 || world.camera_y > old_y + 1)) ||
            (frame >= 30 && (world.camera_x < 16 || world.camera_y < 32)) ||
            world.camera_x < least_x || world.camera_x > 32 || world.camera_y < least_y ||
            world.camera_y > 83 || world.battle_view_x < 16 || world.battle_view_x > 32 ||
            world.battle_view_y < 32 || world.battle_view_y > 83) {
            for (;;) {}
        }
    }
    /* A two-frame spin leaves the view still. A held pose that extends
       below the saved stance must eventually clear the lower HUD. */
    world.events.system[SAVED_BATTLE_FLAGS] = 2;
    world.battle.units[3].present = 0;
    actor->x = 128;
    actor->y = 170;
    actor->animation = 0;
    world.camera_y = 40;
    world.camera_x = 24;
    battle_frame_camera(&world, 1);
    int standing_y = world.battle_view_y;
    actor->animation = 1;
    for (int frame = 0; frame < 2; ++frame) {
        battle_frame_camera(&world, 0);
    }
    mail[0] = 0xdead000a;
    if (world.battle_view_y != standing_y) {
        for (;;) {}
    }
    for (int frame = 0; frame < 14; ++frame) {
        battle_frame_camera(&world, 0);
    }
    mail[0] = 0xdead000b;
    if (world.camera_y + BATTLE_FIELD_H < actor->y + 12) {
        for (;;) {}
    }
    /* An enemy above the SNES view's top rows, which the panel covers. For half a second it
       may be a bat in passing; then the view goes up past the crop until it can be aimed at,
       and stays there. */
    enum { PANEL = CROP_H - BATTLE_FIELD_H, PASSING = 29, SETTLED = 120, SEEN_ROWS = 16 };

    actor->animation = 0;
    actor->x = 120;
    actor->y = 110;
    unit->saved = *actor;
    world.battle.units[3].present = 1;
    world.battle.units[3].stats.hp = 1;
    world.events.actors[1].x = 120;
    world.events.actors[1].y = 44;
    world.battle.units[3].saved = world.events.actors[1];
    world.events.system[SAVED_BATTLE_FLAGS] = 0;
    world.battle.arena_x = 0;
    world.battle.arena_y = 32;
    world.battle_covered = 0;
    world.battle_pose_hold = 0;
    world.battle_focus_hold = 0;
    world.camera_x = 8;
    world.camera_y = 32;
    world.battle_view_x = 8;
    world.battle_view_y = 32;
    camera_pan_reset(&world.camera_pan, world.camera_x, world.camera_y);
    for (int frame = 0; frame < PASSING; ++frame) {
        battle_frame_camera(&world, 0);
    }
    mail[0] = 0xdead000c;
    if (world.battle_view_y < 32) {
        for (;;) {}
    }
    for (int frame = 0; frame < SETTLED; ++frame) {
        battle_frame_camera(&world, 0);
    }
    mail[0] = 0xdead000d;
    if (world.battle_view_y >= 32 || world.battle_view_y < 32 - PANEL) {
        for (;;) {}
    }
    mail[0] = 0xdead000e;
    if (world.events.actors[1].y + 4 - world.camera_y - PANEL < SEEN_ROWS) {
        for (;;) {}
    }
    mail[0] = 0x600d600d;
    for (;;) {}
}
"""


class BattlePoseCamera(unittest.TestCase):
    def test_poses_hold_the_view_and_movement_still_reframes(self):
        folder = ROOT / "build/battle-pose-camera"
        folder.mkdir(exist_ok=True)
        source = folder / "test.c"
        source.write_text(PROGRAM)
        rom = build_program(folder, [source, "src/field/camera_pan.c"])
        with GbaOracle(rom) as oracle:
            oracle.run(60)
            result = struct.unpack("<I", oracle.read(0x02000000, 4))[0]
        self.assertEqual(result, 0x600D600D, hex(result))


if __name__ == "__main__":
    unittest.main()
