"""Field activities retain distinct handheld buttons and current comparison owners."""

import struct
import unittest

import toolpath  # noqa: F401
from arm_program import build_program
from cartridge import ROOT
from gba_oracle import GbaOracle

DANCE = r"""
#include "world.c"

void *memset(void *target, int value, size_t count)
{
    volatile unsigned char *bytes = target;
    while (count--) {
        *bytes++ = (unsigned char)value;
    }
    return target;
}

void *memcpy(void *target, const void *source, size_t count)
{
    unsigned char *out = target;
    const unsigned char *in = source;
    while (count--) {
        *out++ = *in++;
    }
    return target;
}

static WorldState fixture;
void test(void);

void test(void)
{
    volatile uint32_t *mail = (void *)0x02000000;
    static const CtOpeningScene feast = {.id = 280};
    static const CtOpeningScene fair = {.id = 7};
    unsigned char *bytes = (void *)&fixture;
    for (unsigned i = 0; i < sizeof fixture; ++i) {
        bytes[i] = 0;
    }
    fixture.scene = &feast;
    fixture.events.system[0x110] = 1;
    fixture.events.threads[2].active = 1;
    fixture.events.threads[2].pc = 0xEB;
    const unsigned input[] = {GAME_KEY_L,     GAME_KEY_R, GAME_KEY_SELECT,
                              GAME_KEY_START, GAME_KEY_B, GAME_KEY_A};
    const unsigned source[] = {GAME_KEY_L,  GAME_KEY_R, EVENT_KEY_X,
                               EVENT_KEY_Y, GAME_KEY_A, GAME_KEY_B};
    for (unsigned i = 0; i < 6; ++i) {
        mail[0] = 0xdead0001;
        if (field_event_keys(&fixture, input[i], input[i], 0) != source[i]) {
            for (;;) {}
        }
    }
    if (field_menu_keys_allowed(&fixture)) {
        mail[0] = 0xdead0011;
        for (;;) {}
    }
    fixture.events.threads[2].pc = 0x7F;
    if (!field_menu_keys_allowed(&fixture) ||
        field_event_keys(&fixture, GAME_KEY_START, GAME_KEY_START, 0) != GAME_KEY_START) {
        mail[0] = 0xdead0012;
        for (;;) {}
    }
    fixture.events.threads[2].pc = 0xEB;
    fixture.events.dialogue_active = 1;
    if (field_event_keys(&fixture, GAME_KEY_A, GAME_KEY_A, 0) != GAME_KEY_A) {
        for (;;) {}
    }
    fixture.events.scene = 280;
    fixture.events.text_table = 0x18dd80;
    fixture.events.dialogue_index = 0xa6;
    field_control_prompt(&fixture.events);
    mail[0] = 0xdead0002;
    if (fixture.events.dialogue_text[6] != 'S' || fixture.events.dialogue_text[29] != '\n') {
        for (;;) {}
    }
    fixture.events.dialogue_active = 0;
    fixture.scene = &fair;
    if (field_event_keys(&fixture, GAME_KEY_A, GAME_KEY_A, 0) != EVENT_KEY_X ||
        field_event_keys(&fixture, GAME_KEY_B, GAME_KEY_B, 0) != EVENT_KEY_Y ||
        field_event_keys(&fixture, GAME_KEY_L, GAME_KEY_L, 0) != GAME_KEY_L ||
        field_event_keys(&fixture, GAME_KEY_R, GAME_KEY_R, 0) != GAME_KEY_R ||
        field_event_keys(&fixture, GAME_KEY_B | GAME_KEY_UP, GAME_KEY_B, 0) !=
            (GAME_KEY_B | GAME_KEY_UP)) {
        for (;;) {}
    }
    mail[0] = 0x600d600d;
    for (;;) {}
}
"""

CACHE = r"""
#include "field_menu.h"
#include <stddef.h>
CtFieldMenu g_field_menu;

void *memset(void *target, int value, size_t count)
{
    volatile unsigned char *bytes = target;
    while (count--) {
        *bytes++ = (unsigned char)value;
    }
    return target;
}

static uint8_t field_entries[1] = {164};

unsigned field_menu_character(const CtFieldMenu *menu, const EventVm *vm)
{
    (void)vm;
    return menu->character;
}

static unsigned field_list(const WorldState *world)
{
    (void)world;
    return 1;
}

void field_menu_preview(const EventVm *vm, unsigned pc, unsigned item,
                        uint8_t stats[CT_FIELD_STATS])
{
    (void)vm;
    for (unsigned stat = 0; stat < CT_FIELD_STATS; ++stat) {
        stats[stat] = (uint8_t)(10 + pc - (item && stat == 5 ? 2 : 0));
    }
}

/* comparison source */
static WorldState fixture;
void test(void);

void test(void)
{
    volatile uint32_t *mail = (void *)0x02000000;
    g_field_menu.page = CT_FIELD_EQUIP_LIST;
    g_field_menu.revision = 1;
    g_field_menu.cursor = 0;
    g_field_menu.character = 0;
    field_mark(&fixture);
    g_field_menu.character = 1;
    ++g_field_menu.revision;
    field_mark(&fixture);
    for (unsigned stat = 0; stat < CT_FIELD_STATS; ++stat) {
        mail[0] = 0xdead0003;
        if (field_marked.now[stat] != 11 || field_marked.next[stat] != (stat == 5 ? 9 : 11)) {
            for (;;) {}
        }
    }
    mail[0] = 0x600d600d;
    for (;;) {}
}
"""


class FieldActivityControls(unittest.TestCase):
    def arm_case(self, name, program):
        folder = ROOT / "build" / name
        folder.mkdir(exist_ok=True)
        source = folder / "test.c"
        source.write_text(program)
        rom = build_program(folder, [source], warnings=("-fno-ipa-ra",))
        with GbaOracle(rom) as oracle:
            oracle.run(60)
            result = struct.unpack("<I", oracle.read(0x02000000, 4))[0]
        self.assertEqual(result, 0x600D600D, hex(result))

    def test_both_dances_keep_distinct_controls_and_native_prompts(self):
        self.arm_case("field-dance-test", DANCE)

    def test_cached_equipment_list_uses_current_character_stats(self):
        source = (ROOT / "src/render/render_field_menu.inc").read_text()
        first = source.index("static struct {\n    uint32_t revision;")
        last = source.index("static const char *field_stat_label", first)
        self.arm_case(
            "field-comparison-test", CACHE.replace("/* comparison source */", source[first:last])
        )


if __name__ == "__main__":
    unittest.main()
