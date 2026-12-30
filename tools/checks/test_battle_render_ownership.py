"""Combatant priorities and portal masks keep their owners across presentation changes."""

import struct
import unittest

import toolpath  # noqa: F401
from arm_program import build_program
from cartridge import ROOT
from gba_oracle import GbaOracle

PRIORITY = r"""
#include "world.h"
#include "platform.h"
#include <stddef.h>
#include <string.h>

void *memset(void *target, int value, size_t count)
{
    volatile unsigned char *bytes = target;
    while (count--) {
        *bytes++ = (unsigned char)value;
    }
    return target;
}

static unsigned stage_on;
static const uint8_t obj_priority[4] = {3, 3, 2, 1};
/* implementation */
static WorldState fixture;
void test(void);

void test(void)
{
    volatile uint32_t *mail = (void *)0x02000000;
    memset(&fixture, 0, sizeof fixture);
    fixture.events.system[SAVED_BATTLE_FLAGS] = 0x92;
    fixture.battle.phase = BATTLE_RUNNING;
    fixture.battle.script.on = 1;
    fixture.battle.units[0].present = 1;
    fixture.battle.units[0].actor = 1;
    fixture.battle.script.unit[0].priority = 0x30;
    battle_actor_style_update(&fixture);
    mail[0] = 0xdead0001;
    if (actor_battle_priority(1) != 2) {
        for (;;) {}
    }
    fixture.battle.script.on = 0;
    fixture.battle.phase = BATTLE_VICTORY;
    battle_actor_style_update(&fixture);
    if (actor_battle_priority(1) != 2) {
        for (;;) {}
    }
    fixture.battle.phase = BATTLE_RUNNING;
    fixture.battle.script.on = 1;
    fixture.battle.script.unit[0].priority = 0x20;
    battle_actor_style_update(&fixture);
    if (actor_battle_priority(1) != 3) {
        for (;;) {}
    }
    fixture.battle.phase = BATTLE_INTRO;
    battle_actor_style_update(&fixture);
    if (actor_battle_priority(1)) {
        for (;;) {}
    }
    fixture.battle.phase = BATTLE_OFF;
    battle_actor_style_update(&fixture);
    if (actor_battle_priority(1)) {
        for (;;) {}
    }
    mail[0] = 0x600d600d;
    for (;;) {}
}
"""

IRIS = r"""
#include "world.h"
#include "platform.h"
#include "field_iris.h"
#include <stddef.h>
#include <string.h>

static uint16_t iris_source[224], iris_lines[2][161];
static unsigned iris_page, quad_lines_kept, layer_count;
static unsigned stage_on;
VideoState g_video;

static struct {
    struct {
        unsigned source[2];
    } bg[4];
} fixture_video, *video = &fixture_video;

void *memset(void *target, int value, size_t count)
{
    volatile unsigned char *bytes = target;
    while (count--) {
        *bytes++ = (unsigned char)value;
    }
    return target;
}

static void stage_iris_view(const WorldState *world, int *x, int *y)
{
    (void)world;
    *x = *y = 0;
}

/* implementation */
static WorldState fixture;
void test(void);

void test(void)
{
    volatile uint32_t *mail = (void *)0x02000000;
    volatile uint32_t *objects = (void *)0x06010000;
    volatile uint32_t *oam = (void *)0x07000000;
    memset(&fixture, 0, sizeof(fixture));
    fixture.camera_x = 8;
    fixture.camera_y = 36;
    fixture.events.system[0x13a] = 135;
    fixture.events.system[0x13b] = 103;
    fixture.iris_radius = 32;
    layer_count = 4;
    fixture_video.bg[0].source[0] = 1;
    fixture_video.bg[1].source[0] = 0;
    fixture_video.bg[2].source[0] = 2;
    fixture_video.bg[3].source[0] = 4;
    iris_page = stage_on = 0;
    for (unsigned i = 0; i < 512; ++i) {
        objects[i] = 0x12345678 ^ i;
    }
    for (unsigned i = 0; i < 256; ++i) {
        oam[i] = 0x87654321 ^ i;
    }
    iris_registers(&fixture);
    mail[0] = 0xdead0002;
    if (g_video.winin != 0x38 || g_video.winout != 0x3f || g_video.win0h != iris_lines[1]) {
        for (;;) {}
    }
    unsigned centre = g_video.win0h[103 - 36];
    if ((centre >> 8) >= 127 || (centre & 255) <= 127) {
        for (;;) {}
    }
    for (unsigned i = 0; i < 512; ++i) {
        if (objects[i] != (0x12345678 ^ i)) {
            for (;;) {}
        }
    }
    for (unsigned i = 0; i < 256; ++i) {
        if (oam[i] != (0x87654321 ^ i)) {
            for (;;) {}
        }
    }
    mail[0] = 0x600d600d;
    for (;;) {}
}
"""


class BattleRenderOwnership(unittest.TestCase):
    def arm_case(self, name, program, extra=()):
        folder = ROOT / "build" / name
        folder.mkdir(exist_ok=True)
        source = folder / "test.c"
        source.write_text(program)
        rom = build_program(folder, [source, *extra], warnings=("-fno-ipa-ra",))
        with GbaOracle(rom) as oracle:
            oracle.run(60)
            result = struct.unpack("<I", oracle.read(0x02000000, 4))[0]
        self.assertEqual(result, 0x600D600D, hex(result))

    def test_battle_priority_is_selected_before_masks_and_survives_victory(self):
        source = (ROOT / "src/render/render.c").read_text()
        first = source.index("enum { BATTLE_OBJ_FRONT")
        last = source.index("static IWRAM uint32_t actor_depth", first)
        self.arm_case(
            "battle-priority-owner", PRIORITY.replace("/* implementation */", source[first:last])
        )

    def test_gate_window_preserves_all_obj_pixels_and_attributes(self):
        source = (ROOT / "src/render/render_rasters.inc").read_text()
        first = source.index("static __attribute__((noinline)) void iris_registers")
        last = source.index("/* Out of IWRAM, like the iris:", first)
        self.arm_case(
            "portal-window-owner",
            IRIS.replace("/* implementation */", source[first:last]),
            extra=(ROOT / "src/field/field_iris.c",),
        )


if __name__ == "__main__":
    unittest.main()
