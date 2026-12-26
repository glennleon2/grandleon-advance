/* Native presentation of the original FF01/61 five staff-credit pages.
   Timing/stream arithmetic adapted from the pinned MIT BelthasarProject
   title_intro.c; see third_party/belthasar/LICENSE and docs/staff-credits.md. */
#include "credits.h"
#include "credits_assets.h"
#ifndef CTA_CREDITS_LOGIC_ONLY
#include "platform.h"
#include "render.h"
#include "storage_packet.h"
#include <string.h>
#endif

void ct_credits_begin(CtCredits *credits)
{
    unsigned page = credits->page + 1;
    if (page > CT_CREDITS_PAGES) {
        page = 1;
    }
    credits->page = (uint8_t)page;
    credits->frame = 0;
    credits->brightness = credits->display_brightness = credits->done = 0;
}

int ct_credits_tick(CtCredits *credits)
{
    if (credits->done) {
        return 0;
    }
    /* C3:08D0 publishes last visit's brightness before tasks execute. */
    credits->display_brightness = credits->brightness;
    ++credits->frame;
    if (credits->frame <= 15) {
        ++credits->brightness;
    } else if (credits->frame > 90) {
        --credits->brightness;
        if (!credits->brightness) {
            /* C0:0B4E forces black before this same frame's visible scan. */
            credits->display_brightness = 0;
            credits->done = 1;
        }
    }
    return !credits->done;
}

#ifndef CTA_CREDITS_LOGIC_ONLY
enum {
    BG_PALETTE = 0x05000000,
    BG_TILES = 0x06000000,
    BG_MAP = 0x06004000,
    PALETTE_WORDS = 1,
    BRIGHTNESS_MAX = 15,
    DISPLAY_MODE0_BG0 = 0x0100,
    MAP_SCREEN_BLOCK = 8,
};

void ct_credits_render_frame(const CtCredits *credits)
{
    unsigned brightness = credits->display_brightness;
    if (brightness > BRIGHTNESS_MAX) {
        brightness = 0;
    }
    platform_queue_copy(ct_credits_palette[brightness], (volatile void *)BG_PALETTE, PALETTE_WORDS);
}

void ct_credits_render_begin(const CtCredits *credits)
{
    unsigned index = credits->page ? credits->page - 1u : 0;
    const CtCreditsPageAssets *page;
    /* The field is black and frozen, so its render scratch holds the page
       until the queued copies run at the next VBlank. */
    uint8_t *expanded = render_storage_scratch();
    unsigned tile_bytes;
    if (index >= CT_CREDITS_PAGES) {
        index = 0;
    }
    page = &ct_credits_pages[index];
    tile_bytes = page->tile_count * CT_CREDITS_TILE_BYTES;
    memset(&g_video, 0, sizeof g_video);
    if (!ct_storage_unpack(expanded, CT_CREDITS_MAP_BYTES + tile_bytes, page->packet)) {
        return;
    }
    g_video.dispcnt = DISPLAY_MODE0_BG0;
    g_video.bgcnt[0] = MAP_SCREEN_BLOCK << 8;
    platform_queue_copy(expanded, (volatile void *)BG_MAP, CT_CREDITS_MAP_BYTES / 4);
    platform_queue_copy(expanded + CT_CREDITS_MAP_BYTES, (volatile void *)BG_TILES, tile_bytes / 4);
    ct_credits_render_frame(credits);
}
#endif
