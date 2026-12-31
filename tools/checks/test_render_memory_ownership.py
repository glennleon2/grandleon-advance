"""Check the owners and inputs of raster pages, maps and colour caches."""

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


COLOURS = r"""
#include "battle_program.h"
#include "color_tint.h"
static CtProgramFade fx_fades[8] __attribute__((aligned(2)));
static CtTint fx_tint;
static unsigned fx_fade_count, actor_palettes;
static uint8_t fx_tint_on, fx_tint_targets, fx_fade_field, fx_fade_result;
static uint8_t fx_bg_banded, stage_npc_gate, palette_dirty;
static uint16_t fx_math_slots, fx_result_pc_slots;

/* inputs */

static int refreshed(void)
{
    fx_plan_key = 1;
    palette_dirty = 0;
    fx_palette_changes();
    return palette_dirty && !fx_plan_key;
}

void test(void);

void test(void)
{
    volatile uint32_t *mail = (void *)0x02000000;
    fx_tint_on = 1;
    fx_tint_targets = 1;
    fx_tint = (CtTint){1, 2, 3, 0, 0};
    mail[0] = 0xdead0001;
    if (!refreshed() || refreshed() || palette_dirty || !fx_plan_key) {
        for (;;) {}
    }
    fx_tint.g += 8;
    mail[0] = 0xdead0002;
    if (!refreshed()) {
        for (;;) {}
    }
    fx_tint_targets = 0x20;
    mail[0] = 0xdead0003;
    if (!refreshed()) {
        for (;;) {}
    }
    fx_fade_count = 1;
    fx_fades[0] = (CtProgramFade){1, 24, 127, 1};
    mail[0] = 0xdead0004;
    if (!refreshed() || refreshed()) {
        for (;;) {}
    }
    fx_fades[0].k = 128;
    mail[0] = 0xdead0005;
    if (!refreshed()) {
        for (;;) {}
    }
    fx_bg_banded = 1;
    mail[0] = refreshed() ? 0x600d600d : 0xdead0006;
    for (;;) {}
}
"""

BLANK = r"""
#include <stddef.h>
void platform_vblank(void);
void __aeabi_memcpy(void *d, const void *s, size_t n);
void __aeabi_memcpy4(void *d, const void *s, size_t n);
void __aeabi_memclr(void *d, size_t n);
void __aeabi_memclr4(void *d, size_t n);
#include "platform.c"

struct PaletteRowWalk platform_palette_row;
void (*platform_hblank_handler)(void);
void platform_hblank_palette_row(void) {}
void platform_hblank_scroll_page(void) {}
void platform_copy_tiles(const uint16_t *indices, const uint32_t *pool, volatile void *dest,
                         unsigned count)
{
    (void)indices;
    (void)pool;
    (void)dest;
    (void)count;
}

void test(void);

void test(void)
{
    volatile uint32_t *mail = (void *)0x02000000;
    static const int8_t wave[] = {2, -2, 1, -1};
    const unsigned interrupts = DISPSTAT_VCOUNT_IRQ | DISPSTAT_HBLANK_IRQ;
    const unsigned dma_enable = 0x8000;
    REG16(0x04000208) = 0;
    window_shades_clear();
    platform_scroll_wave_publish(0, 12, wave, 3, 0);
    ++g_present_debug[0];
    restart_window();
    mail[0] = 0xdead0001;
    if (!hblank_wave || !active_wave_raster || !(REG16(0x04000004) & interrupts)) {
        for (;;) {}
    }
    platform_scroll_wave_publish(0, 24, wave, 3, 1);
    platform_video_blank();
    mail[0] = 0xdead0002;
    if ((REG16(0x04000004) & interrupts) || pending_wave || pending_wave_raster) {
        for (;;) {}
    }
    for (unsigned repeat = 0; repeat < 2; ++repeat) {
        restart_window();
        mail[0] = 0xdead0003;
        if (hblank_wave || active_wave_raster || (REG16(0x04000004) & interrupts)) {
            for (;;) {}
        }
        ++g_present_debug[0];
    }
    platform_hblank_handler = palette_dma3_line;
    raster_vcount_at(32);
    platform_video_blank();
    mail[0] = 0xdead0004;
    if (raster_vcount != VCOUNT_NONE || platform_hblank_handler == palette_dma3_line) {
        for (;;) {}
    }
    /* An unshared scroll has one DMA0 halfword for every HBlank, starting
       with line 1. Repeating the display must restart the same page. */
    vblank_irq_enabled = 1;
    platform_scroll_wave_publish(3, 24, wave, 3, 1);
    ++g_present_debug[0];
    for (unsigned repeat = 0; repeat < 2; ++repeat) {
        restart_window();
        mail[0] = 0xdead0005;
        if (!active_wave_raster || (REG16(0x04000004) & interrupts) ||
            REG16(0x040000ba) != 0xa240 || wave_owns_dma3) {
            for (;;) {}
        }
        for (unsigned line = 0; line < 160; ++line) {
            if (active_wave_raster[line] != 24 + wave[(line + 2) & 3]) {
                for (;;) {}
            }
        }
    }
    /* A second stream must survive foreground uploads and repeat VBlanks. */
    static uint16_t window[VIDEO_RASTER_LINES];
    static uint32_t scratch[4];
    active_win0h = window;
    for (unsigned repeat = 0; repeat < 2; ++repeat) {
        restart_window();
        platform_fill32(1, scratch, 4);
        platform_copy32(scratch, scratch + 2, 2);
        platform_copy16(scratch, scratch + 1, 2);
        mail[0] = 0xdead0006;
        if (!wave_owns_dma3 || raster_irq_active || raster_vcount != WAVE_LAST_VISIBLE_LINE ||
            REG16(0x040000ba) != 0xa240 || REG16(0x040000de) != 0xa240 ||
            platform_hblank_handler != wave_dma3_release || scratch[3] != 1) {
            for (;;) {}
        }
        wave_dma3_release();
        if (display_copy_needs_cpu() || (REG16(0x040000de) & dma_enable)) {
            for (;;) {}
        }
    }
    /* A cable IRQ can span two lines. Leave the scroll on DMA3 and keep
       serial bursts from taking it, even if ownership changed mid-copy. */
    platform_serial_handler(platform_hblank);
    restart_window();
    mail[0] = 0xdead0007;
    serial_dma(scratch, scratch + 2, 2, 0x84000000u);
    if (!wave_owns_dma3 || REG16(0x040000de) != 0xa240 || copy_splits(SERIAL_DMA_UNITS + 1)) {
        for (;;) {}
    }
    platform_serial_handler(0);
    window_stream_latch();
    if (wave_owns_dma3 || (REG16(0x040000de) & dma_enable)) {
        for (;;) {}
    }
    /* With both channels streaming, the IRQ must remain interruptible. */
    static uint32_t second[CTA_SCREEN_H];
    active_window_lines = second;
    restart_window();
    mail[0] = 0xdead0008;
    if (!(REG16(0x04000004) & interrupts) || platform_hblank_handler != platform_hblank_wave_arm ||
        !raster_irq_active || REG16(0x040000de) != 0xa640) {
        for (;;) {}
    }
    platform_video_blank();
    if (display_copy_needs_cpu()) {
        for (;;) {}
    }
    /* A static register row consumes no channel. */
    static uint32_t row[VIDEO_RASTER_WORDS];
    active_raster = row;
    active_raster_width = 0;
    platform_scroll_wave_publish(1, 24, wave, 3, 1);
    ++g_present_debug[0];
    restart_window();
    mail[0] = 0xdead0009;
    if (REG16(0x040000ba) != 0xa240 || display_copy_needs_cpu()) {
        for (;;) {}
    }
    /* A palette IRQ without a scroll still needs interruptible uploads. */
    active_raster_first = 4;
    active_raster_width = 1;
    active_raster_lines = second;
    active_palette_raster = platform_palette_raster_begin();
    platform_serial_handler(platform_hblank);
    ++g_present_debug[0];
    restart_window();
    mail[0] = 0xdead000a;
    if (!platform_hblank_palette || !display_copy_needs_cpu() || wave_owns_dma3 ||
        raster_vcount != HBLANK_ARM_LINE) {
        for (;;) {}
    }
    platform_video_blank();
    /* Multi-burst link uploads resume normally after the display releases DMA3. */
    enum { WORDS = SERIAL_DMA_UNITS + 1 };
    static uint32_t source[WORDS], target[WORDS];
    platform_fill32(0x12345678, source, WORDS);
    platform_copy32(source, target, WORDS);
    mail[0] = 0xdead000b;
    if (target[WORDS - 1] != 0x12345678) {
        for (;;) {}
    }
    source[WORDS - 1] = 0x87654321;
    platform_copy16(source, target, WORDS * 2);
    if (target[WORDS - 1] != 0x87654321) {
        for (;;) {}
    }
    platform_serial_handler(0);
    mail[0] = 0x600d600d;
    for (;;) {}
}
"""

BACKDROP = r"""
enum { FX_FIELD_LAYERS = 4, RING = 32 };
typedef struct { int x, y; } WorldState;
typedef struct { int slot; } CtGbaBg;
static const CtGbaBg layouts[2];
static const CtGbaBg *field_layers;
static unsigned layer_count, drawn_revision, field_load_serial;
static uint16_t map[RING * RING];
static int background_position(const WorldState *w, unsigned layer, unsigned axis)
{
    (void)layer;
    return axis ? w->y : w->x;
}

static volatile uint16_t *field_screen(unsigned layer)
{
    (void)layer;
    return map;
}

/* coverage */

void test(void);

void test(void)
{
    volatile uint32_t *mail = (void *)0x02000000;
    WorldState w = {0, 0};
    field_layers = layouts;
    layer_count = 1;
    memset(map, 1, sizeof(map));
    map[30] = 0;
    mail[0] = 0xdead0001;
    if (field_backdrop_shows(&w)) {
        for (;;) {}
    }
    w.x = 1;
    mail[0] = 0xdead0002;
    if (!field_backdrop_shows(&w)) {
        for (;;) {}
    }
    w.x += RING * 8;
    map[30] = 1;
    mail[0] = 0xdead0003;
    if (field_backdrop_shows(&w)) {
        for (;;) {}
    }
    field_layers = layouts + 1;
    map[0] = 0;
    mail[0] = 0xdead0004;
    if (!field_backdrop_shows(&w)) {
        for (;;) {}
    }
    ++field_load_serial;
    map[0] = 1;
    mail[0] = field_backdrop_shows(&w) ? 0xdead0005 : 0x600d600d;
    for (;;) {}
}
"""

SCROLL = r"""
enum { STAGE_ROW_WORDS = 9, VIDEO_RASTER_LINES = 161, WORDS = VIDEO_RASTER_LINES * STAGE_ROW_WORDS };
static uint32_t stage_rows_cam[2], stage_cam_serial, stage_rows_scroll[2][2];
static uint16_t stage_rows_shake[2], stage_shake_key;
static uint8_t stage_page;

static void platform_copy32(const void *src, void *dest, unsigned words)
{
    memcpy(dest, src, words * sizeof(uint32_t));
}

/* scroll */

void test(void);

void test(void)
{
    volatile uint32_t *mail = (void *)0x02000000;
    static uint32_t pages[2 * WORDS];
    stage_page = 0;
    stage_rows_cam[0] = stage_rows_cam[1] = stage_cam_serial = 3;
    stage_rows_shake[0] = stage_shake_key = 2;
    stage_rows_shake[1] = 1;
    pages[7] = 100;
    pages[WORDS + 7] = 50;
    uint32_t *next = stage_scroll_page(pages);
    mail[0] = 0xdead0001;
    if (stage_page != 1 || next[7] != 100 || stage_rows_shake[1] != 2) {
        for (;;) {}
    }
    stage_rows_cam[0] = 1;
    stage_rows_shake[0] = 0;
    next[7] = 150;
    next = stage_scroll_page(pages);
    mail[0] = 0xdead0002;
    if (stage_page || next[7] != 150 || stage_rows_shake[0] != 2 || stage_rows_cam[0] != 3) {
        for (;;) {}
    }
    mail[0] = 0x600d600d;
    for (;;) {}
}
"""


class RenderMemoryOwnership(unittest.TestCase):
    def arm_case(self, name, program, extra=(), *, runtime=RUNTIME):
        folder = ROOT / "build" / name
        folder.mkdir(exist_ok=True)
        source = folder / "test.c"
        source.write_text(runtime + program)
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

    @staticmethod
    def palette_comparison():
        source = (ROOT / "src/render/field_rgb.inc").read_text()
        first = source.index('static int __attribute__((optimize("O2"))) field_rgb_same')
        return source[first : source.index("static inline", first)]

    def test_palette_and_plan_follow_channels_targets_and_fade_inputs(self):
        source = (ROOT / "src/render/render_effect_colours.inc").read_text()
        tint = source[source.index("static uint32_t fx_tint_key") : source.index("/* The fit")]
        keys = source[source.index("static uint32_t fx_plan_key") : source.index("/* C1/5DDC")]
        inputs = self.palette_comparison() + tint + keys
        self.arm_case("palette-plan-inputs", COLOURS.replace("/* inputs */", inputs))

    def test_subtraction_fit_follows_palette_contents_and_visible_rows(self):
        source = (ROOT / "src/render/render_effect_colours.inc").read_text()
        first = source.index("static uint32_t fx_tint_key")
        fit = source[first : source.index("/* Whether the backdrop", first)]
        comparison = self.palette_comparison()
        self.arm_case(
            "tint-fit-dependencies",
            TINT.replace("/* fit */", fit).replace("/* comparison */", comparison),
            [ROOT / "src/field/color_tint.c"],
        )

    def test_blank_cancels_scroll_restarts_and_pending_palette_interrupts(self):
        self.arm_case("raster-blank", BLANK, [ROOT / "src/core/window_shades.c"], runtime="")

    def test_backdrop_follows_fine_scroll_ring_wrap_and_layout(self):
        source = (ROOT / "src/render/render_effect_colours.inc").read_text()
        start = source.index("static __attribute__((noinline)) int field_backdrop_shows")
        coverage = source[start : source.index("/* A four-layer room", start)]
        self.arm_case("backdrop-coverage", BACKDROP.replace("/* coverage */", coverage))

    def test_stage_scroll_page_preserves_current_shake(self):
        source = (ROOT / "src/render/render_stage.inc").read_text()
        start = source.index("static __attribute__((noinline)) uint32_t *stage_scroll_page")
        scroll = source[start : source.index("/* The same camera", start)]
        self.arm_case("stage-scroll-page", SCROLL.replace("/* scroll */", scroll))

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

            # Interrupt the first visible BG3 effect once its sheets are complete.
            for _ in range(1500):
                oracle.run(1)
                if (
                    oracle.read(symbols["fx_bg_host"], 1) == b"\x00"
                    and oracle.read(symbols["fx_sheet_step"], 1) == b"\x10"
                ):
                    break
            else:
                self.fail("The stage never showed the first effect")
            chars, maps = 0x06008000, 0x0600C000
            tiles = oracle.read(chars, 16384)
            quadrants = oracle.read(maps, 8192)
            oracle.run(5, START | SELECT)
            oracle.run(20)
            self.assertTrue(word(oracle, "developer_active"))
            self.assertNotEqual(oracle.read(chars, len(tiles)), tiles)
            oracle.tick(B)
            oracle.run(10)
            self.assertFalse(word(oracle, "developer_active"))
            self.assertEqual(oracle.read(chars, len(tiles)), tiles)
            self.assertEqual(oracle.read(maps, len(quadrants)), quadrants)


if __name__ == "__main__":
    unittest.main()
