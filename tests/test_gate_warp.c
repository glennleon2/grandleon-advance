#include "gate_warp.h"
#include "warp_assets.h"

uint32_t gate_warp_test_count, gate_warp_test_fail_line;
#define CHECK(c)                                     \
    do {                                             \
        gate_warp_test_count++;                      \
        if (!(c)) {                                  \
            if (!gate_warp_test_fail_line)           \
                gate_warp_test_fail_line = __LINE__; \
            failed++;                                \
        }                                            \
    } while (0)
static CtGateWarp warp;

static struct {
    uint32_t before, rows[CT_GATE_LINES][CT_GATE_WORDS], after;
} raster;

static uint32_t signature(const void *source, unsigned length)
{
    const uint8_t *bytes = source;
    uint32_t value = 2166136261u;
    while (length--) {
        value = (value ^ *bytes++) * 16777619u;
    }
    return value;
}

uint32_t gate_warp_run_tests(void)
{
    uint32_t failed = 0;
    unsigned i, j;

    /* Unmodified SNES9x snapshots from normal controller play, identity-
       checked by extract_warp_assets.py. Raster expectations use original
       7F601C/681C scale, 701C centre/scroll and the NMI's active window.
       161st sentinel is excluded: the source has160 displayed crop rows. */
    static const struct {
        uint16_t counter;
        uint8_t radius;
        uint32_t palette, raster;
    } original[] = {{24, 59, 0x20f276ddu, 0x30bced78u}, {408, 0, 0x13e0d171u, 0xc88e8e59u}};

    static const uint16_t durations[4] = {880, 368, 272, 880};
    static const uint8_t pulse_start[8] = {7, 14, 14, 12, 12, 10, 8, 8};
    gate_warp_test_count = gate_warp_test_fail_line = 0;
    CHECK(sizeof(CtGateWarp) < 1100);
    CHECK(!gate_warp_open(&warp, 0x7f));
    CHECK(!gate_warp_open(&warp, 0x84));
    CHECK(gate_warp_open(&warp, 0x80));
    for (i = 0; i < sizeof(original) / sizeof(original[0]); i++) {
        while (warp.counter < original[i].counter) {
            CHECK(!gate_warp_tick(&warp));
        }
        CHECK(warp.frames == 113 + original[i].counter);
        CHECK(warp.next_radius == original[i].radius);
        CHECK(signature(warp.working_palette, 512) == original[i].palette);
        raster.before = 0x1214cafeu;
        raster.after = 0x1974babau;
        gate_warp_raster(&warp, raster.rows);
        CHECK(signature(raster.rows, 160 * 9 * 4) == original[i].raster);
        CHECK(raster.before == 0x1214cafeu && raster.after == 0x1974babau);
        for (j = 0; j < 9; j++) {
            CHECK(raster.rows[160][j] == raster.rows[159][j]);
        }
    }
    for (i = 0; i < 4; i++) {
        CHECK(gate_warp_open(&warp, (uint8_t)(0x80 + i)));
        for (j = 1; j < durations[i]; j++) {
            CHECK(!gate_warp_tick(&warp));
            if (j <= 112) {
                CHECK(warp.blank && warp.counter == 0);
            }
            if (j == 113) {
                CHECK(!warp.blank && warp.brightness == 0 && warp.counter == 0);
            }
            if (i == 3 && j > 113) {
                unsigned tick = j - 113;
                CHECK(warp.brightness ==
                      (ctGatePulse[tick == 1 ? 32 : ((tick * 0x98u) >> 8) & 31] & 15));
                if (tick <= 8) {
                    CHECK(warp.brightness == pulse_start[tick - 1]);
                }
            }
        }
        CHECK(gate_warp_tick(&warp));
        CHECK(warp.frames == durations[i]);
        CHECK(warp.blank && warp.done && warp.brightness == 0);
        CHECK(gate_warp_tick(&warp) && warp.frames == durations[i]);
    }
    return failed;
}
