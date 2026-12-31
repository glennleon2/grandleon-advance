"""Displayed rasters retain their storage until their replacement is presented."""

from pathlib import Path
import struct
import tempfile
import unittest

import toolpath  # noqa: F401
from arm_program import build_program
from cartridge import GAME, GAME_ELF, ROOT
from gba_oracle import GbaOracle
from native_layout import ElfLayout
from stage_pacing import B, SELECT, START, enter_checkpoint, wait_for_battle

RUNTIME = r"""
#include <stddef.h>
#include <stdint.h>
#include <string.h>

void *memset(void *target, int value, size_t count)
{
    unsigned char *bytes = target;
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
"""

SHADES = r"""
#include "window_shades.h"
#include "palette_effect.h"

/* colour storage */
static uint8_t curve[3 * 32];

static const uint8_t *window_shades_curves(void)
{
    return curve;
}

/* fade */
static CtWindowShades plans[CT_WINDOW_SHADES_SHOWN];

static void set_curve(unsigned value)
{
    memset(curve, value, sizeof(curve));
}

static unsigned colour(unsigned value)
{
    return value | value << 5 | value << 10;
}

void test(void);

void test(void)
{
    enum { WINDOW_PALETTE_ADDRESS = 0x050003c0, WINDOW_DISTANCE = 32 };
    volatile uint32_t *mail = (void *)0x02000000;
    volatile uint16_t *shown_colour = (void *)WINDOW_PALETTE_ADDRESS;
    memset(plans, 0, sizeof(plans));
    for (unsigned i = 0; i < CT_WINDOW_SHADES_SHOWN; ++i) {
        for (unsigned c = 0; c < CT_WINDOW_SHADE_COLOURS; ++c) {
            plans[i].colours[c] = 0x7fff;
        }
        plans[i].lines[0] = 1;
        plans[i].lines[1] = CT_WINDOW_SHADE_END;
    }
    window_shades_clear();
    set_curve(10);
    window_shades_publish(&plans[0], 0);
    window_shades_publish(&plans[1], WINDOW_DISTANCE);
    window_shades_fade();
    window_shades_latch();
    for (unsigned next = 11; next < 16; ++next) {
        mail[0] = 0xdead0000 | next;
        window_shades_restart();
        if (*shown_colour != colour(next - 1)) {
            for (;;) {}
        }
        set_curve(next);
        /* Reverse publication order and prepare the same pending page twice. */
        window_shades_publish(&plans[1], WINDOW_DISTANCE);
        window_shades_publish(&plans[0], 0);
        window_shades_fade();
        window_shades_fade();
        window_shades_line(1);
        if (*shown_colour != colour(next - 1)) {
            for (;;) {}
        }
        window_shades_line(WINDOW_DISTANCE + 1);
        if (*shown_colour != colour(next - 1)) {
            for (;;) {}
        }
        /* Repeated VBlanks retain the displayed page until the latch. */
        window_shades_restart();
        window_shades_line(1);
        if (*shown_colour != colour(next - 1)) {
            for (;;) {}
        }
        window_shades_latch();
    }
    window_shades_clear();
    window_shades_publish(&plans[0], 0);
    set_curve(7);
    window_shades_fade();
    window_shades_latch();
    window_shades_restart();
    mail[0] = *shown_colour == colour(7) ? 0x600d600d : 0xdead0010;
    for (;;) {}
}
"""

TINT = r"""
#include "color_tint.h"
static CtTint fx_tint;
static CtTintLayer fx_tint_blend;
static uint16_t palette[512];
typedef struct CtGbaScene {
    unsigned marker;
} CtGbaScene;
typedef struct CtGbaBg {
    unsigned marker;
} CtGbaBg;
static CtGbaScene scene;
static CtGbaBg layouts[2];
static const CtGbaScene *video;
static const CtGbaBg *field_layers;
static unsigned layer_count, visible_rows, scans;
static uint32_t drawn_revision, field_load_serial;
static uint8_t fx_field_map_mask;
static int drawn_x0[4], drawn_y0[4], drawn_x1[4], drawn_y1[4];

static unsigned field_ring_palettes(unsigned layer)
{
    (void)layer;
    ++scans;
    return visible_rows;
}

/* comparison */
/* fit */

static int fit_matches(void)
{
    CtTintLayer expected;
    fx_tint_blend_fit();
    color_tint_layer(&expected, &fx_tint, palette, visible_rows);
    return fx_tint_blend.solid == expected.solid && fx_tint_blend.bldalpha == expected.bldalpha;
}

void test(void);

void test(void)
{
    volatile uint32_t *mail = (void *)0x02000000;
    memset(palette, 0, sizeof(palette));
    video = &scene;
    field_layers = layouts;
    layer_count = 1;
    scans = 0;
    drawn_revision = field_load_serial = fx_field_map_mask = 0;
    memset(drawn_x0, 0, sizeof(drawn_x0));
    memset(drawn_y0, 0, sizeof(drawn_y0));
    memset(drawn_x1, 0, sizeof(drawn_x1));
    memset(drawn_y1, 0, sizeof(drawn_y1));
    visible_rows = 1;
    fx_tint = (CtTint){8, 8, 8, 1, 0};
    mail[0] = 0xdead0001;
    if (!fit_matches() || !fit_matches() || scans != 1) {
        for (;;) {}
    }
    for (unsigned i = 0; i < 16; ++i) {
        palette[i] = 0x7fff;
    }
    mail[0] = 0xdead0002;
    if (!fit_matches()) {
        for (;;) {}
    }
    visible_rows = 2;
    ++drawn_revision;
    mail[0] = 0xdead0003;
    if (!fit_matches()) {
        for (;;) {}
    }
    visible_rows = 1;
    ++drawn_x0[0];
    mail[0] = 0xdead0006;
    if (!fit_matches()) {
        for (;;) {}
    }
    visible_rows = 2;
    ++field_load_serial;
    mail[0] = 0xdead0007;
    if (!fit_matches()) {
        for (;;) {}
    }
    visible_rows = 1;
    field_layers = layouts + 1;
    mail[0] = 0xdead0008;
    if (!fit_matches()) {
        for (;;) {}
    }
    visible_rows = 2;
    fx_field_map_mask = 1;
    mail[0] = 0xdead0009;
    if (!fit_matches()) {
        for (;;) {}
    }
    visible_rows = 1;
    fx_field_map_mask = 0;
    mail[0] = 0xdead000a;
    if (!fit_matches()) {
        for (;;) {}
    }
    palette[17] = 0x1f;
    mail[0] = 0xdead0004;
    if (!fit_matches()) {
        for (;;) {}
    }
    fx_tint.subtract = 0;
    mail[0] = 0xdead0005;
    if (!fit_matches()) {
        for (;;) {}
    }
    mail[0] = 0x600d600d;
    for (;;) {}
}
"""


class RenderMemoryOwnership(unittest.TestCase):
    def arm_case(self, name, program, extra):
        folder = ROOT / "build" / name
        folder.mkdir(exist_ok=True)
        source = folder / "test.c"
        source.write_text(RUNTIME + program)
        rom = build_program(
            folder,
            [source, *extra],
            warnings=("-Wall", "-Wextra", "-Werror", "-Wshadow", "-Wmissing-prototypes"),
        )
        with GbaOracle(rom) as oracle:
            oracle.run(60)
            result = struct.unpack("<I", oracle.read(0x02000000, 4))[0]
        self.assertEqual(result, 0x600D600D, hex(result))

    def test_displayed_window_colours_survive_pending_fades_and_repeated_vblanks(self):
        source = (ROOT / "src/render/render_window_shades.inc").read_text()
        first = source.index("static uint16_t shade_faded")
        declaration = source[first : source.index(";", first) + 1]
        fade = source[source.index("static void window_shades_fade") :]
        program = SHADES.replace("/* colour storage */", declaration).replace("/* fade */", fade)
        self.arm_case(
            "window-shade-ownership",
            program,
            [ROOT / "src/core/window_shades.c", ROOT / "src/field/palette_map.s"],
        )

    def test_subtraction_fit_follows_palette_contents_and_visible_rows(self):
        source = (ROOT / "src/render/render_effect_colours.inc").read_text()
        first = source.index("static __attribute__((noinline)) void fx_tint_blend_fit")
        fit = source[first : source.index("/* FE", first)]
        comparison = (ROOT / "src/render/field_rgb.inc").read_text()
        first = comparison.index('static int __attribute__((optimize("O2"))) field_rgb_same')
        comparison = comparison[first : comparison.index("static inline", first)]
        self.arm_case(
            "tint-fit-dependencies",
            TINT.replace("/* fit */", fit).replace("/* comparison */", comparison),
            [ROOT / "src/field/color_tint.c"],
        )

    def test_developer_menu_releases_the_displayed_stage_raster(self):
        symbols = ElfLayout(GAME_ELF).symbols()

        def word(oracle, name):
            return int.from_bytes(oracle.read(symbols[name], 4), "little")

        with (
            tempfile.TemporaryDirectory() as folder,
            GbaOracle(GAME, directory=Path(folder)) as oracle,
        ):
            enter_checkpoint(oracle, symbols["g_developer_debug"], "boss-magus")
            wait_for_battle(oracle, symbols["g_battle_debug"], 16000)
            oracle.run(8)
            cache = symbols["menu_cache"]
            cache_end = cache + 240 * 160 + 256
            self.assertTrue(cache <= word(oracle, "active_raster_lines") < cache_end)
            observed = 0
            for frame in range(30):
                oracle.run(1, START | SELECT if frame < 10 else 0)
                if (
                    word(oracle, "developer_active")
                    and oracle.read(symbols["last_menu"], 1) == b"\x09"
                ):
                    self.assertEqual(word(oracle, "active_raster_lines"), 0)
                    observed += 1
            self.assertGreater(observed, 10)
            oracle.tick(B)
            oracle.run(8)
            self.assertFalse(word(oracle, "developer_active"))
            self.assertTrue(cache <= word(oracle, "active_raster_lines") < cache_end)


if __name__ == "__main__":
    unittest.main()
