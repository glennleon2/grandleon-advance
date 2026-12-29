/* Part of render.c: bitmap dialogue-style windows for menus and shops. */
enum {
    WINDOW_BITMAP_WIDTH = 240,
    WINDOW_PIXELS_PER_WORD = 4,
    WINDOW_BITMAP_WORDS = WINDOW_BITMAP_WIDTH / WINDOW_PIXELS_PER_WORD
};

typedef struct ArtWindowBounds {
    unsigned left, top, right, bottom;
} ArtWindowBounds;

static void port_window_span(uint32_t *dest, const uint32_t *source, unsigned words,
                             int transparent)
{
    unsigned column;

    if (!transparent) {
        platform_copy32(source, dest, words);
        return;
    }
    for (column = 0; column < words; column++) {
        uint32_t pixels = source[column];
        /* Map palette indices above 127 are also opaque. */
        uint32_t high = (pixels | ((pixels & 0x7f7f7f7fu) + 0x7f7f7f7fu)) & 0x80808080u;
        uint32_t mask = high | (high - (high >> 7));
        dest[column] = (dest[column] & ~mask) | (pixels & mask);
    }
}

/* Two fixed edges enclose a repeating 32-pixel centre. */
static void port_window_row(uint32_t *dest, const uint32_t *strip, unsigned width, unsigned start,
                            unsigned end, int transparent)
{
    unsigned right_edge = width - CT_WINDOW_EDGE_WORDS;

    if (start < CT_WINDOW_EDGE_WORDS) {
        unsigned stop = end < CT_WINDOW_EDGE_WORDS ? end : CT_WINDOW_EDGE_WORDS;
        port_window_span(dest + start, strip + start, stop - start, transparent);
        start = stop;
    }
    while (start < end && start < right_edge) {
        unsigned offset = (start - CT_WINDOW_EDGE_WORDS) % CT_WINDOW_REPEAT_WORDS;
        unsigned stop = start + CT_WINDOW_REPEAT_WORDS - offset;
        if (stop > right_edge) {
            stop = right_edge;
        }
        if (stop > end) {
            stop = end;
        }
        port_window_span(dest + start, strip + CT_WINDOW_EDGE_WORDS + offset, stop - start,
                         transparent);
        start = stop;
    }
    if (start < end) {
        port_window_span(dest + start,
                         strip + CT_WINDOW_EDGE_WORDS + CT_WINDOW_REPEAT_WORDS + start - right_edge,
                         end - start, transparent);
    }
}

/* Full aligned row with room for at least one complete centre pattern. */
static inline __attribute__((target("arm"), always_inline)) void
port_window_fill_row(uint32_t *bitmap, const uint32_t *strip, unsigned width, unsigned tail)
{
    const uint32_t *pattern = strip + CT_WINDOW_EDGE_WORDS;
    uint32_t *dest = bitmap + CT_WINDOW_EDGE_WORDS;
    uint32_t *end = bitmap + width - CT_WINDOW_EDGE_WORDS;
    uint32_t *repeat_end = end - tail;

    bitmap[0] = strip[0];
    bitmap[1] = strip[1];
    /* One ARM block store writes each complete centre pattern to EWRAM. */
    __asm__ volatile("ldmia %[pattern], {r4-r11}\n"
                     "1: stmia %[dest]!, {r4-r11}\n"
                     "cmp %[dest], %[end]\n"
                     "blo 1b"
                     : [dest] "+&r"(dest)
                     : [pattern] "r"(pattern), [end] "r"(repeat_end)
                     : "r4", "r5", "r6", "r7", "r8", "r9", "r10", "r11", "cc", "memory");
    while (dest < end) {
        *dest++ = *pattern++;
    }
    end[0] = strip[CT_WINDOW_EDGE_WORDS + CT_WINDOW_REPEAT_WORDS];
    end[1] = strip[CT_WINDOW_EDGE_WORDS + CT_WINDOW_REPEAT_WORDS + 1];
}

/* Draw a panel without crossing the ARM interworking veneer on each row. */
static __attribute__((target("arm"), optimize("O2"))) void
port_window_fill(uint32_t *restrict bitmap, const uint16_t *restrict rows, unsigned width,
                 unsigned height)
{
    unsigned tail = (width - 2 * CT_WINDOW_EDGE_WORDS) % CT_WINDOW_REPEAT_WORDS;
    for (unsigned line = 0; line < height; ++line, bitmap += WINDOW_BITMAP_WORDS) {
        port_window_fill_row(bitmap, ct_port_window_strips[rows[line]], width, tail);
    }
}

static void port_window_region(const CtPortWindow *window, ArtWindowBounds clip, int transparent)
{
    unsigned left = clip.left > window->x ? clip.left : window->x;
    unsigned top = clip.top > window->y ? clip.top : window->y;
    unsigned right = window->x + window->width;
    unsigned bottom = window->y + window->height;
    const uint16_t *rows = window->rows + window_colour * window->height;
    unsigned y;

    if (clip.right < right) {
        right = clip.right;
    }
    if (clip.bottom < bottom) {
        bottom = clip.bottom;
    }
    if (left >= right || top >= bottom) {
        return;
    }
    left = (left - window->x) / WINDOW_PIXELS_PER_WORD;
    right = (right - window->x + WINDOW_PIXELS_PER_WORD - 1) / WINDOW_PIXELS_PER_WORD;
    if (!transparent && left == 0 && right == window->width / WINDOW_PIXELS_PER_WORD &&
        right >= CT_WINDOW_STRIP_WORDS) {
        uint32_t *dest = (uint32_t *)framebuffer + top * WINDOW_BITMAP_WORDS +
                         window->x / WINDOW_PIXELS_PER_WORD;
        port_window_fill(dest, rows + top - window->y, right, bottom - top);
        return;
    }
    for (y = top; y < bottom; y++) {
        uint32_t *dest =
            (uint32_t *)framebuffer + y * WINDOW_BITMAP_WORDS + window->x / WINDOW_PIXELS_PER_WORD;
        const uint32_t *strip = ct_port_window_strips[rows[y - window->y]];
        port_window_row(dest, strip, window->width / WINDOW_PIXELS_PER_WORD, left, right,
                        transparent);
    }
}

static void port_window(const CtPortWindow *window, int transparent)
{
    ArtWindowBounds bounds = {window->x, window->y, window->x + window->width,
                              window->y + window->height};
    port_window_region(window, bounds, transparent);
}

/* A whole layout, such as a page's title, body and footer. */
static void port_windows(const CtPortWindow *windows, unsigned count, int transparent)
{
    unsigned index;

    for (index = 0; index < count; index++) {
        port_window(&windows[index], transparent);
    }
}

#define PORT_WINDOW_COUNT(windows) (sizeof(windows) / sizeof *(windows))

/* One strip in the bitmap's own colours. `inks` is on the stack, in IWRAM. */
static __attribute__((noinline, optimize("O2"), target("arm"), section(".work_window"))) void
work_window_inks(uint32_t *restrict mapped, const uint32_t *restrict strip,
                 const uint8_t *restrict inks)
{
    const uint32_t *end = strip + CT_WINDOW_STRIP_WORDS;

    do {
        uint32_t pixels = *strip++;
        uint32_t colours = inks[pixels & 0xFF];

        colours |= (uint32_t)inks[pixels >> 8 & 0xFF] << 8;
        colours |= (uint32_t)inks[pixels >> 16 & 0xFF] << 16;
        colours |= (uint32_t)inks[pixels >> 24] << 24;
        *mapped++ = colours;
    } while (strip != end);
}

/* File rows can show several themes in the same bitmap palette. */
static __attribute__((target("arm"), optimize("O2"))) void
port_window_remap(const CtPortWindow *window, unsigned x, unsigned y, unsigned theme,
                  const uint8_t *inks)
{
    const uint16_t *rows = window->rows + theme * window->height;
    unsigned width = window->width / WINDOW_PIXELS_PER_WORD;
    unsigned tail = (width - 2 * CT_WINDOW_EDGE_WORDS) % CT_WINDOW_REPEAT_WORDS;
    uint32_t *dest = (uint32_t *)framebuffer + y * WINDOW_BITMAP_WORDS + x / WINDOW_PIXELS_PER_WORD;
    unsigned row;

    platform_work_bank(PLATFORM_WORK_WINDOW);
    for (row = 0; row < window->height; row++, dest += WINDOW_BITMAP_WORDS) {
        uint32_t mapped[CT_WINDOW_STRIP_WORDS];

        work_window_inks(mapped, ct_port_window_strips[rows[row]], inks);
        if (width >= CT_WINDOW_STRIP_WORDS) {
            port_window_fill_row(dest, mapped, width, tail);
        } else {
            port_window_row(dest, mapped, width, 0, width, 0);
        }
    }
}
