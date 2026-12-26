#include "credits.h"
#include "credits_assets.h"
#include "storage_packet.h"
#include <stdint.h>
#include <string.h>

uint32_t credits_test_count, credits_test_fail_line;
#define CHECK(c)                                   \
    do {                                           \
        ++credits_test_count;                      \
        if (!(c)) {                                \
            if (!credits_test_fail_line)           \
                credits_test_fail_line = __LINE__; \
            failed++;                              \
        }                                          \
    } while (0)

uint32_t credits_run_tests(void)
{
    CtCredits state;
    uint32_t failed = 0;
    unsigned page, frame;
    credits_test_count = credits_test_fail_line = 0;
    memset(&state, 0, sizeof state);
    for (page = 0; page < 10; page++) {
        ct_credits_begin(&state);
        CHECK(state.page == page % 5 + 1);
        CHECK(!state.frame && !state.brightness && !state.display_brightness && !state.done);
        for (frame = 1; frame <= CT_CREDITS_TICKS; frame++) {
            unsigned prior = state.brightness;
            int active = ct_credits_tick(&state);
            /* This array comes from the original ROM's own NMI visits. */
            CHECK(state.brightness == ct_credits_source_brightness[frame - 1]);
            CHECK(state.display_brightness == (frame == CT_CREDITS_TICKS ? 0 : prior));
            CHECK(state.frame == frame);
            CHECK(active == (frame != CT_CREDITS_TICKS));
            CHECK(state.done == (frame == CT_CREDITS_TICKS));
        }
        CHECK(!ct_credits_tick(&state) && state.frame == CT_CREDITS_TICKS);
    }
    state.page = 255;
    ct_credits_begin(&state);
    CHECK(state.page == 1);
    for (page = 0; page < CT_CREDITS_PAGES; page++) {
        const CtCreditsPageAssets *assets = &ct_credits_pages[page];
        const uint8_t *packet = assets->packet;
        unsigned expanded = packet[5] | (unsigned)packet[6] << 8 | (unsigned)packet[7] << 16;
        /* The tiles end below the map's screen block at 16 KiB. */
        CHECK(assets->tile_count > 1 && assets->tile_count <= 512);
        CHECK(packet[4] == CT_PACKET_DEFLATE);
        CHECK(expanded ==
              CT_CREDITS_MAP_BYTES + (unsigned)assets->tile_count * CT_CREDITS_TILE_BYTES);
    }
    return failed;
}
