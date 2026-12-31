#include "window_shades.h"
#include "platform.h"

enum {
    OBJ_PALETTES = 0x05000200,
    PALETTE_BYTES = 32,
    WINDOW_COLOURS = OBJ_PALETTES + CT_WINDOW_PALETTE * PALETTE_BYTES,
    SCREEN_LINES = 160,
    /* A lower window's palettes are loaded this many lines above it. */
    LOAD_LINES = 4
};

static WindowShades published[CT_WINDOW_SHADES_SHOWN], shown[CT_WINDOW_SHADES_SHOWN];
static uint8_t published_count, shown_count;
static uint8_t shown_page;
/* The window being drawn, whether its palettes are loaded, and its next write. */
static uint8_t window, window_loaded, next_write;

void window_shades_publish(const CtWindowShades *plan, int top)
{
    unsigned at = published_count;

    if (at == CT_WINDOW_SHADES_SHOWN) {
        return;
    }
    for (; at && published[at - 1].top > top; --at) {
        published[at] = published[at - 1];
    }
    published[at] = (WindowShades){plan, plan->colours, (int16_t)top};
    ++published_count;
}

WindowShades *window_shades_published(unsigned *count)
{
    *count = published_count;
    return published;
}

unsigned window_shades_pending_page(void)
{
    return shown_page ^ 1u;
}

void window_shades_latch(void)
{
    for (unsigned i = 0; i < published_count; ++i) {
        shown[i] = published[i];
    }
    shown_count = published_count;
    published_count = 0;
    shown_page ^= 1u;
}

void window_shades_clear(void)
{
    shown_count = 0;
    published_count = 0;
    shown_page = 0;
}

static void window_load(const WindowShades *shades)
{
    volatile uint16_t *palettes = (volatile uint16_t *)WINDOW_COLOURS;

    for (unsigned i = 0; i < CT_WINDOW_SHADE_PALETTES; ++i) {
        palettes[i] = shades->colours[i];
    }
    window_loaded = 1;
    next_write = 0;
}

unsigned window_shades_line(unsigned line)
{
    for (; window < shown_count; ++window, window_loaded = 0) {
        const WindowShades *shades = shown + window;
        const CtWindowShades *plan = shades->plan;
        if (!window_loaded) {
            int load = shades->top - LOAD_LINES;
            if (load > (int)line) {
                return load < SCREEN_LINES ? (unsigned)load : WINDOW_SHADES_NO_LINE;
            }
            window_load(shades);
        }
        for (; plan->lines[next_write] != CT_WINDOW_SHADE_END; ++next_write) {
            int at = shades->top + plan->lines[next_write];
            if (at > (int)line) {
                return at < SCREEN_LINES ? (unsigned)at : WINDOW_SHADES_NO_LINE;
            }
            ((volatile uint16_t *)WINDOW_COLOURS)[plan->entries[next_write]] =
                shades->colours[CT_WINDOW_SHADE_PALETTES + next_write];
        }
    }
    return WINDOW_SHADES_NO_LINE;
}

unsigned window_shades_restart(void)
{
    window = 0;
    window_loaded = 0;
    if (!shown_count) {
        return WINDOW_SHADES_NO_LINE;
    }
    window_load(shown);
    return window_shades_line(0);
}
