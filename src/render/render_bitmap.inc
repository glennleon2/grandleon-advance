/* Drawing in the bitmap pages: rectangles, text and numbers. Part of render.c. */

/* Drawing goes to the 8bpp menu image (stride 240) or to the 4bpp OBJ window
   canvas: 256x64 laid out as four 64x64 OBJ columns, shown as eight 64x32
   OBJs so its halves can use two palettes. The canvas is drawn straight into
   OBJ VRAM, alternating between two 256-tile buffers: the hidden one is
   drawn, then OAM switches at VBlank. */
static uint8_t *framebuffer, *page_base;
static uint8_t surface_window, draw_vram;
static uint32_t menu_cache[240 * 160 / 4 + 64];
static uint8_t field_rgb_loaded;
/* field_rgb.inc's cache of OBJ rows mixed with a wavy sub screen holds (FieldRgbWaveCache). */
static uint8_t field_rgb_wave_valid;
typedef char StreamScratchFits
    [sizeof(menu_cache) >= CT_STORAGE_HISTORY + 2 * STREAM_FRAME_PAGE + 240 * 2 ? 1 : -1];

void *render_storage_scratch(void)
{
    field_rgb_loaded = 0;
    field_rgb_wave_valid = 0;
    return menu_cache;
}

static volatile uint32_t *canvas;
static unsigned window_page, window_base;
static int window_x, window_y;

/* One pixel of a bitmap page in VRAM, which takes halfword writes only. */
static inline __attribute__((always_inline)) void vram_pixel(uint8_t *at, uint8_t color)
{
    uintptr_t address = (uintptr_t)at;
    volatile uint16_t *pair = (volatile uint16_t *)(address & ~(uintptr_t)1);
    *pair = address & 1 ? (uint16_t)((*pair & 0x00FF) | (color << 8))
                        : (uint16_t)((*pair & 0xFF00) | color);
}

static void pixel(int x, int y, uint8_t color)
{
    if (surface_window) {
        unsigned cx = (unsigned)(x - window_x), cy = (unsigned)(y - window_y), shift;
        volatile uint32_t *word;
        if (cx >= 256 || cy >= 64) {
            return;
        }
        word = canvas + (((cx >> 6) << 6) + ((cy >> 3) << 3) + ((cx >> 3) & 7)) * 8 + (cy & 7);
        shift = (cx & 7) * 4;
        *word = (*word & ~(15u << shift)) | ((uint32_t)(color - 239) << shift);
        return;
    }
    if (draw_vram) {
        vram_pixel(framebuffer + y * 240 + x, color);
        return;
    }
    framebuffer[y * 240 + x] = color;
}

static __attribute__((noinline, optimize("O2"), target("arm"), section(".work_window"))) void
work_window_rect(int x0, int y0, int x1, int y1, unsigned value)
{
    uint32_t fill = (uint32_t)value * 0x11111111u;
    x0 -= window_x;
    x1 -= window_x;
    y0 -= window_y;
    y1 -= window_y;
    if (x0 < 0) {
        x0 = 0;
    }
    if (y0 < 0) {
        y0 = 0;
    }
    if (x1 > 256) {
        x1 = 256;
    }
    if (y1 > 64) {
        y1 = 64;
    }
    if (x0 >= x1 || y0 >= y1) {
        return;
    }
    /* One tile column at a time: one mask, then a word per row. */
    for (int tile_x = x0 >> 3; tile_x <= (x1 - 1) >> 3; ++tile_x) {
        int from = tile_x * 8 > x0 ? tile_x * 8 : x0;
        int to = tile_x * 8 + 8 < x1 ? tile_x * 8 + 8 : x1;
        uint32_t mask =
            to - from == 8 ? 0xffffffffu : ((1u << ((to - from) * 4)) - 1u) << ((from & 7) * 4);
        volatile uint32_t *column = canvas + ((tile_x >> 3) << 9) + ((tile_x & 7) << 3);
        uint32_t bits = fill & mask;
        if (mask == 0xffffffffu) {
            for (int y = y0; y < y1; ++y) {
                column[((y >> 3) << 6) + (y & 7)] = bits;
            }
        } else {
            for (int y = y0; y < y1; ++y) {
                volatile uint32_t *word = column + ((y >> 3) << 6) + (y & 7);
                *word = (*word & ~mask) | bits;
            }
        }
    }
}

static __attribute__((noinline)) void window_rect(int x0, int y0, int x1, int y1, unsigned value)
{
    platform_work_bank(PLATFORM_WORK_WINDOW);
    work_window_rect(x0, y0, x1, y1, value);
}

static void rect(int x, int y, int width, int height, uint8_t color)
{
    int bottom = y + height, row;
    if (x < 0) {
        width += x;
        x = 0;
    }
    if (y < 0) {
        y = 0;
    }
    if (x + width > 240) {
        width = 240 - x;
    }
    if (bottom > 160) {
        bottom = 160;
    }
    if (width <= 0) {
        return;
    }
    if (surface_window) {
        window_rect(x, y, x + width, bottom, (unsigned)color - 239);
        return;
    }
    for (row = y; row < bottom; row++) {
        memset(framebuffer + row * 240 + x, color, (unsigned)width);
    }
}

/* Window surfaces use the proportional small font; full-screen menus keep
   the monospaced 5x7 one. */
static unsigned small_width(unsigned c)
{
    return ct_ui_font_small[ui_font_index(c)].width + 1u;
}

static unsigned small_text_width(const char *s)
{
    unsigned width = 0;
    while (*s) {
        width += small_width((unsigned char)*s++);
    }
    return width;
}

static unsigned glyph_width(unsigned c)
{
    return surface_window ? small_width(c) : CT_UI_FONT_ADVANCE;
}

/* Window glyphs: each row of a glyph and its one-pixel drop shadow is
   precomputed as one 4bpp word (values 1 body / 2 shadow) and a mask, so
   drawing it is one or two masked word writes. window_ink recolours the
   body (the battle HUD's labels and warnings). */
enum { WINDOW_GLYPH_ROWS = CT_SMALL_FONT_HEIGHT + 1 };

static uint32_t glyph_bits[CT_SMALL_FONT_COUNT][WINDOW_GLYPH_ROWS],
    glyph_mask[CT_SMALL_FONT_COUNT][WINDOW_GLYPH_ROWS];
static unsigned window_ink = TEXT_BODY;

static inline __attribute__((always_inline)) uint32_t window_glyph_ink(uint32_t value, unsigned ink)
{
    uint32_t body = value & 0x11111111u;
    return (value & ~(body * 15u)) | body * ink;
}

/* The field frame can load the stage before its renderer bank is available.
   Only the stage frame's own HUD can use the overlay glyph writer. */
static uint8_t stage_glyphs;

static inline __attribute__((always_inline)) void window_glyph_rows(int x, int y,
                                                                    unsigned character)
{
    enum {
        CANVAS_WIDTH = 256,
        CANVAS_HEIGHT = 64,
        TILE_PIXELS = 8,
        COLUMN_PIXELS = 64,
        COLUMN_WORDS = 512,
        TILE_ROW_WORDS = 64
    };

    unsigned cx = (unsigned)(x - window_x);
    unsigned cy = (unsigned)(y - window_y);
    unsigned index = ui_font_index(character);
    unsigned shift = (cx % TILE_PIXELS) * 4;
    unsigned ink = window_ink;
    const uint32_t *bits = glyph_bits[index];
    const uint32_t *masks = glyph_mask[index];

    if (cx >= CANVAS_WIDTH) {
        return;
    }
    unsigned column_x = cx & (COLUMN_PIXELS - TILE_PIXELS);
    volatile uint32_t *column = canvas + (cx / COLUMN_PIXELS) * COLUMN_WORDS + column_x;
    volatile uint32_t *next =
        column + (column_x == COLUMN_PIXELS - TILE_PIXELS ? COLUMN_WORDS - column_x : TILE_PIXELS);
    for (unsigned row = 0; row < WINDOW_GLYPH_ROWS; ++row, ++cy) {
        uint32_t mask = masks[row];
        if (!mask || cy >= CANVAS_HEIGHT) {
            continue;
        }
        uint32_t value = bits[row];
        if (ink != TEXT_BODY) {
            value = window_glyph_ink(value, ink);
        }
        unsigned at = cy / TILE_PIXELS * TILE_ROW_WORDS + cy % TILE_PIXELS;
        volatile uint32_t *word = column + at;
        *word = (*word & ~(mask << shift)) | (value << shift);
        if (shift && (mask >> (32 - shift)) && cx < CANVAS_WIDTH - TILE_PIXELS) {
            word = next + at;
            *word = (*word & ~(mask >> (32 - shift))) | (value >> (32 - shift));
        }
    }
}

static __attribute__((noinline, optimize("O2"), target("arm"), section(".fast_stage"))) void
stage_window_glyph(int x, int y, unsigned character)
{
    window_glyph_rows(x, y, character);
}

static __attribute__((noinline, optimize("O2"), target("arm"), section(".work_window"))) void
work_window_glyph(int x, int y, unsigned character)
{
    window_glyph_rows(x, y, character);
}

static __attribute__((optimize("O2"))) void window_glyph(int x, int y, unsigned character)
{
    platform_work_bank(PLATFORM_WORK_WINDOW);
    work_window_glyph(x, y, character);
}

static __attribute__((noinline, section(".work_window"))) void work_window_text(int x, int y,
                                                                                const char *s)
{
    while (*s) {
        unsigned character = (unsigned char)*s++;
        work_window_glyph(x, y, character);
        x += (int)small_width(character);
    }
}

static void window_text(int x, int y, const char *s)
{
    platform_work_bank(PLATFORM_WORK_WINDOW);
    work_window_text(x, y, s);
}

static __attribute__((optimize("O2"))) void glyph(int x, int y, unsigned c, uint8_t color)
{
    int row, col;
    const uint8_t *data;
    if (surface_window) {
        if (stage_glyphs) {
            stage_window_glyph(x, y, c);
        } else {
            window_glyph(x, y, c);
        }
        return;
    }
    data = ct_ui_font[ui_font_index(c)];
    /* A menu page is rebuilt whole: this runs for every character, twice. */
    if (x >= 0 && y >= 0 && x + CT_UI_FONT_WIDTH <= 240 && y + CT_UI_FONT_HEIGHT <= 160) {
        uint8_t *top = framebuffer + y * 240 + x;
        if (draw_vram) {
            for (col = 0; col < CT_UI_FONT_WIDTH; ++col, ++top) {
                uint8_t *at = top;
                for (unsigned bits = data[col] & ((1u << CT_UI_FONT_HEIGHT) - 1u); bits;
                     bits >>= 1, at += 240) {
                    if (bits & 1) {
                        vram_pixel(at, color);
                    }
                }
            }
            return;
        }
        for (col = 0; col < CT_UI_FONT_WIDTH; col++, top++) {
            unsigned bits = data[col] & ((1u << CT_UI_FONT_HEIGHT) - 1u);
            uint8_t *p = top;
            for (; bits; bits >>= 1, p += 240) {
                if (bits & 1) {
                    *p = color;
                }
            }
        }
        return;
    }
    for (row = 0; row < CT_UI_FONT_HEIGHT; row++) {
        for (col = 0; col < CT_UI_FONT_WIDTH; col++) {
            if ((data[col] & (1u << row)) && x + col >= 0 && x + col < 240 && y + row >= 0 &&
                y + row < 160) {
                pixel(x + col, y + row, color);
            }
        }
    }
}

static __attribute__((optimize("O2"))) void text(int x, int y, const char *s, uint8_t color)
{
    if (surface_window && !stage_glyphs) {
        window_text(x, y, s);
        return;
    }
    while (*s && (surface_window || x < 236)) {
        unsigned character = (unsigned char)*s++;
        glyph(x, y, character, color);
        x += (int)glyph_width(character);
    }
}

static void hex_text(int x, int y, uint32_t value, unsigned digits)
{
    static const char h[] = "0123456789ABCDEF";
    while (digits--) {
        glyph(x, y, h[(value >> (digits * 4)) & 15], GOLD);
        x += 8;
    }
}

static void number(int x, int y, unsigned value, uint8_t color)
{
    char digits[11];
    unsigned n = 0;
    do {
        digits[n++] = (char)('0' + value % 10);
        value /= 10;
    } while (value);
    while (n) {
        unsigned c = (unsigned)digits[--n];
        /* Menu numbers carry the same shadow as art_text's words. */
        if (color == INK && !surface_window) {
            glyph(x + 1, y + 1, c, SHADOW);
        }
        glyph(x, y, c, color);
        x += (int)glyph_width(c);
    }
}
