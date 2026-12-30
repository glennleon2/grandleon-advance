"""Party cell poses and result animations do not reframe the battle on ARM."""

import struct
import unittest

import toolpath  # noqa: F401
from arm_program import build_program
from cartridge import ROOT
from gba_oracle import GbaOracle

PROGRAM = r"""
#include "world.h"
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
