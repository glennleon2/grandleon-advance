"""Converted battle blocks follow the storage and palette that own them."""

import struct
import unittest

import toolpath  # noqa: F401
from arm_program import build_program
from cartridge import ROOT
from gba_oracle import GbaOracle

PROGRAM = r"""
#include <stdint.h>
#include <stddef.h>
#include <string.h>
enum { FX_BLOCK_SLOTS = 8, FX_PREFETCH_NONE = 0xffff, CT_STAGE_MAGUS = 0 };
static uint16_t fx_block_key[FX_BLOCK_SLOTS];
static uint8_t fx_block_valid, fx_bg_banded, fx_block_decoded, fx_block_queued;
static uint16_t fx_block_staged, fx_prefetch_key;
static unsigned stage_on;
static struct { unsigned room; } stage_camera;
static unsigned fx_bg_palette(void) { return fx_bg_banded ? 13 : 1; }
void render_battle_scratch_release(void);
void *memset(void *target, int value, size_t count)
{
    unsigned char *bytes = target;
    while (count--) {
        *bytes++ = (unsigned char)value;
    }
    return target;
}
/* implementation */
void test(void);
void test(void)
{
    volatile uint32_t *mail = (void *)0x02000000;
    fx_block_cache_begin();
    fx_block_key[0] = 0x0c00;
    fx_block_cache_begin();
    mail[0] = 0xdead0001;
    if (fx_block_key[0] != 0x0c00) { for (;;) {} }
    fx_bg_banded = 1;
    fx_prefetch_key = 0x0c01;
    fx_block_cache_begin();
    mail[0] = 0xdead0002;
    if (fx_block_key[0] != 0xffff || fx_prefetch_key != FX_PREFETCH_NONE) { for (;;) {} }
    fx_block_key[0] = 0x0c00;
    stage_on = 1;
    fx_block_cache_begin();
    mail[0] = 0xdead0003;
    if (fx_block_key[0] != 0xffff) { for (;;) {} }
    fx_block_key[0] = 0x0c00;
    fx_block_decoded = 1;
    fx_block_queued = 2;
    render_battle_scratch_release();
    mail[0] = 0xdead0004;
    if (fx_block_valid || fx_block_decoded || fx_block_queued != 0xff) { for (;;) {} }
    fx_block_cache_begin();
    if (fx_block_key[0] != 0xffff) { for (;;) {} }
    mail[0] = 0x600d600d;
    for (;;) {}
}
"""


class EffectCacheOwnership(unittest.TestCase):
    def test_reuse_invalidates_storage_and_conversion_context(self):
        source = (ROOT / "src/render/render_effect_bg.inc").read_text()
        first = source.index("static void fx_block_cache_begin")
        end = source.index("static void fx_prefetch_start", first)
        release = source.index("void render_battle_scratch_release")
        release_end = source.index("/* Give CGRAM", release)
        program = PROGRAM.replace(
            "/* implementation */", source[first:end] + source[release:release_end]
        )
        folder = ROOT / "build/effect-cache-ownership"
        folder.mkdir(exist_ok=True)
        path = folder / "test.c"
        path.write_text(program)
        rom = build_program(folder, [path])
        with GbaOracle(rom) as oracle:
            oracle.run(30)
            result = struct.unpack("<I", oracle.read(0x02000000, 4))[0]
        self.assertEqual(result, 0x600D600D, hex(result))


if __name__ == "__main__":
    unittest.main()
