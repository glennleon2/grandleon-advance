/* GBA hardware presentation of the native title machine (title_intro.c).
   The original 256x224 picture is shown 1:1 through a 240x160 window, so the
   logo, clock numerals and copyright keep their exact pixels. Mode 7 maps to
   the affine BG2, the SNES BG2 clock rim to a text BG, sprites to OBJs, and
   the TRIGGER offset-per-tile ripple to per-column tile strips rewritten only
   when the wave moves. */
#include "title_intro.h"
#include "render.h"
#include "raster_scratch.h"
#include "mode_workspace.h"
#include "boot_assets.h"
#include "platform.h"
#include "title_render_assets.h"
#include <string.h>

#define TITLE_X             12 /* original columns 12..251: the whole logo and pendulum */
#define TITLE_Y             28 /* original lines 28..187: clock numerals to copyright */
#define ADVANCE_X           96 /* "ADVANCE" in original coordinates, centred under the logo */
#define ADVANCE_Y           137
#define ADVANCE_HEIGHT      8   /* the (c) 1995 SQUARE logo's letter height */
#define ADVANCE_TILE        416 /* 14x2 tiles after the TRIGGER strips */
#define ADVANCE_SB          10
#define ADVANCE_PALETTE     12 /* BG view of OBJ palette 4: the (c) SQUARE logo's ramp */
#define PROMPT_TILE         (ADVANCE_TILE + 28)
#define PROMPT_SB           11
#define PROMPT_WIDTH        52
#define PROMPT_X            ((240 - PROMPT_WIDTH) / 2)
#define PROMPT_Y            148
#define PROMPT_HEIGHT       8
#define PROMPT_GLYPH_WIDTH  4
#define PROMPT_PITCH        5
#define PROMPT_SPACE        3
#define PROMPT_BLINK_FRAMES 30
#define COPYRIGHT_NINE_TILE 3
#define COPYRIGHT_FIVE_TILE 16
#define STRIP_TILE          256 /* TRIGGER: 32 columns x 5 tiles of 4bpp strips */
#define STRIP_ROWS          5
#define RIM_SB              8 /* SNES BG2 (clock rim) map */
#define TRIGGER_SB          9
#define AFFINE_CHAR         2
#define AFFINE_SB           24
#define TRIGGER_ROWS        CT_TITLE_LOGO_ROWS
#define TRIGGER_PALETTE     2
#define VRAM16(offset)      ((volatile uint16_t *)(0x06000000u + (offset)))
#define VRAM32(offset)      ((volatile uint32_t *)(0x06000000u + (offset)))

enum {
    TITLE_OBJ_TILE_ROWS = 32,
    TITLE_OBJ_SOURCE_COLUMNS = 16,
    TITLE_TILE_WORDS = 8,
    TITLE_OBJ_VRAM = 0x06010000
};

typedef char TitleRimFits[CT_TITLE_RIM_TILE_COUNT <= STRIP_TILE ? 1 : -1];
typedef char TitleTriggerSourceFits[sizeof(ct_title_trigger_columns) ==
                                            CT_TITLE_LOGO_COLUMNS * TRIGGER_ROWS * sizeof(uint32_t)
                                        ? 1
                                        : -1];

/* The title's working copies live in the title side of g_mode_workspace;
   CtTitleRenderBegin rebuilds or invalidates each of them. */
static CtTitleWorkspace *const workspace = &g_mode_workspace.title;
/* Word copies and pack4 read these as words. */
typedef char
    TitleWorkspaceWordAligned[(sizeof(CtTitleIntro) % 4 == 0 &&
                               __builtin_offsetof(CtTitleWorkspace, advance_pixels) % 4 == 0)
                                  ? 1
                                  : -1];

/* "ADVANCE" is lettered like the (c) 1995 SQUARE logo. Its E and red
   triangle A are copied from that logo's own sprite tiles; A, D, V, N and C
   are drawn to match, with the logo's italic slant and palette: colour 1 is
   the silver face, colours 2-5 its darkening edge, colour 6 the red. */
enum { ADVANCE_LIGHT = 1, ADVANCE_DRAWN_COLUMNS = 12, ADVANCE_LETTERS = 7, LOGO_TILE_COLUMNS = 7 };

enum AdvanceDrawnLetter { DRAWN_A, DRAWN_D, DRAWN_V, DRAWN_N, DRAWN_C, DRAWN_LETTERS };

static const char advance_drawn[DRAWN_LETTERS][ADVANCE_HEIGHT][ADVANCE_DRAWN_COLUMNS + 1] = {
    [DRAWN_A] =
        {
            "......41111.",
            ".....511112.",
            ".....11411..",
            "....114412..",
            "...1111115..",
            "..3111111...",
            ".411..114...",
            "511..511....",
        },
    [DRAWN_D] =
        {
            "....2111111.",
            "....11111114",
            "...312...113",
            "...11....11.",
            "..412...312.",
            "..115...115.",
            ".511111114..",
            ".1111111....",
        },
    [DRAWN_V] =
        {
            "....115...51",
            "....11....11",
            "....11...115",
            "....11..214.",
            "...511.313..",
            "...511411...",
            "...41111....",
            "...3111.....",
        },
    [DRAWN_N] =
        {
            "....211...21",
            "....1115..11",
            "...31113.313",
            "...11312.11.",
            "..412.11312.",
            "..115.11115.",
            ".511..2111..",
            ".114..4114..",
        },
    [DRAWN_C] =
        {
            ".....5111111",
            "....31111111",
            "...312......",
            "...11.......",
            "..412.......",
            "..114.......",
            "..11111111..",
            "..51111114..",
        },
};
/* "SQUARE" occupies OBJ tiles at original (120,176) onwards, 8 pixels apart
   (OAM 89-99 of the settled title). A letter copied from it is a column span
   per row, relative to that left edge; the copy starts at the span's
   leftmost column. */
static const uint8_t logo_tiles[LOGO_TILE_COLUMNS] = {0x11, 0x12, 0x53, 0x54, 0x55, 0x56, 0x5a};

typedef struct LogoLetter {
    uint8_t first[ADVANCE_HEIGHT];
    uint8_t last[ADVANCE_HEIGHT];
    uint8_t stretch[ADVANCE_HEIGHT]; /* face pixels inserted before the row's last pixel */
} LogoLetter;

static const LogoLetter logo_triangle_a = {
    {34, 32, 31, 31, 30, 29, 28, 27},
    {34, 35, 35, 35, 36, 36, 36, 36},
    {0},
};
/* The E's top and bottom bars are lengthened to the C's; its middle bar
   keeps the logo's length. */
static const LogoLetter logo_e = {
    {48, 47, 47, 47, 46, 46, 46, 46},
    {53, 53, 49, 52, 51, 48, 51, 51},
    {2, 2, 0, 0, 0, 0, 2, 2},
};

typedef struct AdvanceLetter {
    uint8_t drawn;          /* an AdvanceDrawnLetter, unless copied from the logo */
    uint8_t x;              /* left column in the subtitle */
    const LogoLetter *logo; /* the SQUARE letter to copy, or NULL */
} AdvanceLetter;

static const AdvanceLetter advance_letters[ADVANCE_LETTERS] = {
    {DRAWN_A, 0, NULL},  {DRAWN_D, 10, NULL}, {DRAWN_V, 20, NULL}, {0, 30, &logo_triangle_a},
    {DRAWN_N, 41, NULL}, {DRAWN_C, 52, NULL}, {0, 64, &logo_e},
};
/* Two register rows: a frame that runs past VBlank must not let the VBlank
   apply a half-built row (that flickered as TRIGGER slid in). */
static uint32_t rows[2][VIDEO_RASTER_WORDS] __attribute__((aligned(4)));
static unsigned row_page;
static uint16_t *const palette = g_mode_workspace.title.palette;
static uint16_t *const oam = g_mode_workspace.title.oam;
static uint16_t *const last_cgram = g_mode_workspace.title.last_cgram;
static uint8_t last_bri;
static int8_t strip_top[32];
static uint32_t strip_key[32];
static uint8_t *const oam_seen = g_mode_workspace.title.oam_seen;
static unsigned oam_mode, square_seen;
static int prompt_start_frame;
static int differs(const uint8_t *a, const uint8_t *b, unsigned bytes);

static unsigned title_obj_pixel(unsigned tile, unsigned x, unsigned y)
{
    return (ct_title_obj_tiles[tile * TITLE_TILE_WORDS + y] >> (x * 4)) & 15;
}

/* The copyright's 1995 tiles contain four-pixel numeral strokes, including
   their original grey edge pixels. Extend those strokes into the capitals. */
static unsigned prompt_pixel(unsigned letter, unsigned x, unsigned y)
{
    unsigned nine = title_obj_pixel(COPYRIGHT_NINE_TILE, x, y);
    unsigned five_bar = title_obj_pixel(COPYRIGHT_FIVE_TILE, x + 2, y == 3 ? 3 : 0);

    switch (letter) {
    case 'P':
    case 'R':
        if (y < 4) {
            return nine;
        }
        if (y == 4) {
            return title_obj_pixel(COPYRIGHT_NINE_TILE, x, 7);
        }
        return x == 0 || (letter == 'R' && x == y - 4) ? ADVANCE_LIGHT : 0;
    case 'E':
        return y == 0 || y == 3 || y == 7 ? five_bar : x == 0 ? ADVANCE_LIGHT : 0;
    case 'S':
        if (y == 0 || y == 6 || y == 7) {
            return nine;
        }
        if (y == 3) {
            return title_obj_pixel(COPYRIGHT_NINE_TILE, x, 7);
        }
        return x == (y < 3 ? 0u : 3u) ? ADVANCE_LIGHT : 0;
    case 'T':
        return y == 0 ? five_bar : x == 1 ? ADVANCE_LIGHT : 0;
    case 'A':
        return y == 0 ? nine : y == 4 || x == 0 || x == 3 ? ADVANCE_LIGHT : 0;
    default:
        return 0;
    }
}

static void build_prompt_pixels(void)
{
    static const char text[] = "PRESS START";
    uint8_t (*const pixels)[112] = workspace->advance_pixels;
    unsigned cursor = 0;
    unsigned letter;
    unsigned x;
    unsigned y;

    memset(pixels, 0, sizeof workspace->advance_pixels);
    for (letter = 0; letter < sizeof text - 1; ++letter) {
        if (text[letter] == ' ') {
            cursor += PROMPT_SPACE;
            continue;
        }
        for (y = 0; y < PROMPT_HEIGHT; ++y) {
            for (x = 0; x < PROMPT_GLYPH_WIDTH; ++x) {
                pixels[y][cursor + x] = (uint8_t)prompt_pixel(text[letter], x, y);
            }
        }
        cursor += PROMPT_PITCH;
    }
}

static int prompt_visible(const CtTitleIntro *title)
{
    unsigned first = ADVANCE_PALETTE * 16 + ADVANCE_LIGHT;

    if (title->mode == 7 || title->l.squareHi <= title->l.squareLo || title->l.bri != 15 ||
        differs((const uint8_t *)title->slide, (const uint8_t *)title->tgt, sizeof title->slide) ||
        title->l.cgram[first] != ctTitlePal0[first] ||
        title->l.cgram[first + 1] != ctTitlePal0[first + 1]) {
        prompt_start_frame = -1;
        return 0;
    }
    if (prompt_start_frame < 0) {
        prompt_start_frame = title->frame;
    }
    return (title->frame - prompt_start_frame) % (PROMPT_BLINK_FRAMES * 2) < PROMPT_BLINK_FRAMES;
}

/* One pixel of the original SQUARE logo, x from its left edge. */
static unsigned logo_pixel(unsigned x, unsigned y)
{
    return title_obj_pixel(logo_tiles[x / 8], x % 8, y);
}

static void copy_logo_letter(const LogoLetter *letter, unsigned left)
{
    uint8_t (*const pixels)[112] = workspace->advance_pixels;
    unsigned origin = letter->first[ADVANCE_HEIGHT - 1];
    unsigned x;
    unsigned y;

    for (y = 0; y < ADVANCE_HEIGHT; ++y) {
        if (letter->first[y] < origin) {
            origin = letter->first[y];
        }
    }
    for (y = 0; y < ADVANCE_HEIGHT; ++y) {
        uint8_t *row = &pixels[y][left - origin];
        unsigned last = letter->last[y];
        unsigned stretch = letter->stretch[y];

        for (x = letter->first[y]; x < last; ++x) {
            row[x] = (uint8_t)logo_pixel(x, y);
        }
        for (x = last; x < last + stretch; ++x) {
            row[x] = ADVANCE_LIGHT;
        }
        row[last + stretch] = (uint8_t)logo_pixel(last, y);
    }
}

static void copy_drawn_letter(const char (*art)[ADVANCE_DRAWN_COLUMNS + 1], unsigned left)
{
    uint8_t (*const pixels)[112] = workspace->advance_pixels;
    unsigned x;
    unsigned y;

    for (y = 0; y < ADVANCE_HEIGHT; ++y) {
        for (x = 0; x < ADVANCE_DRAWN_COLUMNS; ++x) {
            if (art[y][x] != '.') {
                pixels[y][left + x] = (uint8_t)(art[y][x] - '0');
            }
        }
    }
}

static void build_advance_pixels(void)
{
    unsigned letter;

    memset(workspace->advance_pixels, 0, sizeof workspace->advance_pixels);
    for (letter = 0; letter < ADVANCE_LETTERS; ++letter) {
        const AdvanceLetter *entry = &advance_letters[letter];

        if (entry->logo) {
            copy_logo_letter(entry->logo, entry->x);
        } else {
            copy_drawn_letter(advance_drawn[entry->drawn], entry->x);
        }
    }
}

enum {
    TRIGGER_MAP_WIDTH = 32,
    TRIGGER_TILE_ROWS = 8,
    TRIGGER_STRIP_WORDS = STRIP_ROWS * TRIGGER_TILE_ROWS,
    TRIGGER_LEADING_ROWS = TRIGGER_TILE_ROWS - 1,
    TRIGGER_SOURCE_WORDS = TRIGGER_LEADING_ROWS + TRIGGER_STRIP_WORDS
};

typedef struct TriggerStage {
    uint32_t source[CT_TITLE_LOGO_COLUMNS][TRIGGER_SOURCE_WORDS];
    uint16_t map[TRIGGER_MAP_WIDTH * TRIGGER_MAP_WIDTH];
} TriggerStage;

typedef char TriggerStageFits[sizeof(TriggerStage) <= RASTER_SCRATCH_BYTES ? 1 : -1];

/* Byte compare: the latched OAM inside CtTitleIntro is not word aligned. */
static int differs(const uint8_t *a, const uint8_t *b, unsigned bytes)
{
    while (bytes--) {
        if (*a++ != *b++) {
            return 1;
        }
    }
    return 0;
}

/* Eight 8-bit pixels (word aligned, colour in the low nibble) as one 4bpp row. */
static uint32_t pack4(const uint8_t *pixels)
{
    const uint32_t *w = (const uint32_t *)pixels;
    uint32_t a = w[0] & 0x0f0f0f0fu, b = w[1] & 0x0f0f0f0fu;
    a |= a >> 4;
    b |= b >> 4;
    return (a & 0xffu) | (a >> 8 & 0xff00u) | (b & 0xffu) << 16 | (b >> 8 & 0xff00u) << 16;
}

static void load_title_obj_tiles(void)
{
    /* OBJ: the two SNES 16x16-tile name tables as rows 0-31 of the GBA 2D
       layout, each row repeated in columns 16-31 so multi-tile sprites wrap
       inside their row exactly as the SNES does. */
    enum { SOURCE_ROW_WORDS = TITLE_OBJ_SOURCE_COLUMNS * TITLE_TILE_WORDS };

    volatile uint32_t *destination = (volatile uint32_t *)TITLE_OBJ_VRAM;
    for (unsigned row = 0; row < TITLE_OBJ_TILE_ROWS; ++row) {
        const uint32_t *source = ct_title_obj_tiles + row * SOURCE_ROW_WORDS;
        platform_copy32(source, destination, SOURCE_ROW_WORDS);
        destination += SOURCE_ROW_WORDS;
        platform_copy32(source, destination, SOURCE_ROW_WORDS);
        destination += SOURCE_ROW_WORDS;
    }
}

static void load_title_background_tiles(TriggerStage *stage)
{
    uint8_t line[128] __attribute__((aligned(4)));

    /* Mode 7 pendulum: 8bpp tiles and the occupied part of the 128x128 map. */
    platform_copy32(ctTitleM7Chr, (volatile void *)(0x06000000u + AFFINE_CHAR * 0x4000u),
                    sizeof ctTitleM7Chr / 4);
    for (unsigned r = 0; r < CT_TITLE_M7_MAP_H; r++) {
        memset(line, 0, sizeof line);
        memcpy(line + CT_TITLE_M7_MAP_C0, ctTitleM7Map + r * CT_TITLE_M7_MAP_W, CT_TITLE_M7_MAP_W);
        platform_copy32(
            line,
            (volatile void *)(0x06000000u + AFFINE_SB * 0x800u + (CT_TITLE_M7_MAP_R0 + r) * 128u),
            32);
    }
    platform_copy32(ct_title_rim_tiles, VRAM32(0), sizeof ct_title_rim_tiles / sizeof(uint32_t));
    platform_copy32(ct_title_rim_map, VRAM32(RIM_SB * 0x800),
                    sizeof ct_title_rim_map / sizeof(uint32_t));

    /* The zero margins supply the blank rows for each sub-tile offset. */
    for (unsigned column = 0; column < CT_TITLE_LOGO_COLUMNS; ++column) {
        platform_copy32(ct_title_trigger_columns + column * TRIGGER_ROWS,
                        stage->source[column] + TRIGGER_LEADING_ROWS, TRIGGER_ROWS);
    }
}

void CtTitleRenderBegin(void)
{
    unsigned r, c, y;
    /* Release the demo's display raster before borrowing its scratch. */
    platform_video_blank();
    render_battle_scratch_release();
    TriggerStage *stage = raster_scratch();
    platform_fill32(0, stage, sizeof *stage / sizeof(uint32_t));
    {
        uint32_t *row = rows[row_page];
        memset(row, 0, sizeof rows[0]);
        row[0] = 0x0001;
        row[1] = 0x0008;
        row[20] = 0x00e0;
        row[21] = 16;
        g_video.raster = row;
        g_video.raster_width = 0;
    }
    platform_fill32(0, (volatile void *)0x06000000, 0x18000 / 4);
    load_title_obj_tiles();
    load_title_background_tiles(stage);
    /* The subtitle shares the original SQUARE logo's silver and red ramp. */
    {
        uint8_t (*const pixels)[112] = workspace->advance_pixels;
        build_advance_pixels();
        for (r = 0; r < 2; r++) {
            for (c = 0; c < 14; c++) {
                for (y = 0; y < 8; y++) {
                    *VRAM32((ADVANCE_TILE + r * 14 + c) * 32 + y * 4) =
                        pack4(&pixels[r * 8 + y][c * 8]);
                }
                *VRAM16(ADVANCE_SB * 0x800 + (r * 32 + c) * 2) =
                    (uint16_t)((ADVANCE_TILE + r * 14 + c) | ADVANCE_PALETTE << 12);
            }
        }
    }
    build_prompt_pixels();
    for (c = 0; c < (PROMPT_WIDTH + 7) / 8; ++c) {
        for (y = 0; y < PROMPT_HEIGHT; ++y) {
            *VRAM32((PROMPT_TILE + c) * 32 + y * 4) = pack4(&workspace->advance_pixels[y][c * 8]);
        }
        *VRAM16(PROMPT_SB * 0x800 + c * 2) = (uint16_t)((PROMPT_TILE + c) | ADVANCE_PALETTE << 12);
    }
    prompt_start_frame = -1;
    memset(strip_top, 0x80, sizeof strip_top);
    memset(strip_key, 0xff, sizeof strip_key);
    oam_mode = ~0u;
    last_bri = 0xff;
}

static int sign13(uint16_t v)
{
    int value = (int16_t)((v & 8191) << 3) >> 3;
    return value;
}

/* BG3's second row supplies TRIGGER's per-column offset. The finished tiles
   and map are queued together so the LCD never sees a half-written strip. */
static void trigger_strips(const CtTitleIntro *t)
{
    const struct CtTiLatch *latch = &t->l;
    TriggerStage *stage = raster_scratch();
    unsigned coarse_scroll = (latch->bg1h & 1023) >> 3;
    unsigned map_changed = 0;
    for (unsigned k = 1; k <= TRIGGER_MAP_WIDTH; ++k) {
        unsigned column = k & (TRIGGER_MAP_WIDTH - 1);
        unsigned source = (coarse_scroll + k) & (CT_TITLE_LOGO_COLUMNS - 1);
        unsigned word = latch->offs[TRIGGER_MAP_WIDTH +
                                    ((k - 1 + (latch->bg3h >> 3)) & (TRIGGER_MAP_WIDTH - 1))];
        unsigned offset = ((word & 0x2000) ? word : latch->bg1v) & 255;
        uint32_t key = offset | source << 8;
        if (strip_key[column] == key) {
            continue;
        }
        strip_key[column] = key;
        unsigned top = -(int)(TITLE_Y + 1 + offset) & 255;
        int first = top / TRIGGER_TILE_ROWS;
        unsigned start = TRIGGER_LEADING_ROWS - top % TRIGGER_TILE_ROWS;
        unsigned tile = STRIP_TILE + column * STRIP_ROWS;
        platform_queue_copy(stage->source[source] + start, VRAM32(tile * 32), TRIGGER_STRIP_WORDS);
        if (strip_top[column] != first) {
            if (strip_top[column] >= 0) {
                for (unsigned i = 0; i < STRIP_ROWS; ++i) {
                    unsigned old_row = (strip_top[column] + i) & (TRIGGER_MAP_WIDTH - 1);
                    stage->map[old_row * TRIGGER_MAP_WIDTH + column] = 0;
                }
            }
            for (unsigned i = 0; i < STRIP_ROWS; ++i) {
                unsigned row = (first + i) & (TRIGGER_MAP_WIDTH - 1);
                stage->map[row * TRIGGER_MAP_WIDTH + column] =
                    (uint16_t)((tile + i) | TRIGGER_PALETTE << 12);
            }
            strip_top[column] = (int8_t)first;
            map_changed = 1;
        }
    }
    if (map_changed) {
        platform_queue_copy(stage->map, VRAM32(TRIGGER_SB * 0x800),
                            sizeof stage->map / sizeof(uint32_t));
    }
}

static void sprites(const CtTitleIntro *t, int mode7)
{
    const uint8_t *o = t->l.oam, *hi = o + 512;
    unsigned i, n = 0, p,
                mode = (unsigned)mode7 | (unsigned)t->ts << 1 | (unsigned)t->l.anchorLo << 9 |
                       (unsigned)t->l.anchorHi << 17;
    unsigned square = t->l.squareLo | (unsigned)t->l.squareHi << 8;
    uint16_t *const staged = workspace->staged_oam;
    /* The settled title rarely changes OAM: convert only when it does. */
    if (mode == oam_mode && square == square_seen &&
        !differs(oam_seen, o, sizeof workspace->oam_seen)) {
        return;
    }
    oam_mode = mode;
    square_seen = square;
    memcpy(oam_seen, o, sizeof workspace->oam_seen);
    for (i = 0; i < 128; i++) {
        unsigned bits = (hi[i >> 2] >> ((i & 3) * 2)) & 3, size = (bits & 2) ? 1 : 0;
        unsigned attr = o[i * 4 + 3], tile = o[i * 4 + 2] | (attr & 1) << 8, prio = (attr >> 4) & 3,
                 gba;
        int x = o[i * 4] | (bits & 1) << 8, y = o[i * 4 + 1];
        if (x > 255) {
            x -= 512;
        }
        /* The original copyright lines and (c) 1995 SQUARE are not shown;
           "ADVANCE" (a background) takes the logo's place. */
        if ((i >= t->l.anchorLo && i < t->l.anchorHi) ||
            (i >= t->l.squareLo && i < t->l.squareHi)) {
            y = 224;
        }
        if (mode7) {
            gba = (t->ts & 16) ? 1u : (prio ? 0u : 2u);
        } else {
            gba = prio ? 1u : 2u;
        }
        staged[i * 4] = (uint16_t)((y - TITLE_Y) & 255);
        staged[i * 4 + 1] = (uint16_t)(((x - TITLE_X) & 511) | (attr & 0x40 ? 0x1000 : 0) |
                                       (attr & 0x80 ? 0x2000 : 0) | size << 14);
        staged[i * 4 + 2] =
            (uint16_t)((((tile >> 8) * 16 + ((tile >> 4) & 15)) * 32 + (tile & 15)) | gba << 10 |
                       ((attr >> 1) & 7) << 12);
        staged[i * 4 + 3] = 0;
    }
    /* Priority order, stable: see render.c for the GBA OBJ priority quirk. */
    for (p = 0; p < 4; p++) {
        for (i = 0; i < 128; i++) {
            if (((staged[i * 4 + 2] >> 10) & 3) == p) {
                memcpy(oam + n * 4, staged + i * 4, 8);
                ++n;
            }
        }
    }
    platform_queue_copy(oam, (volatile void *)0x07000000, sizeof workspace->oam / 4);
}

static void palettes(const CtTitleIntro *t, unsigned bri)
{
    unsigned i;
    uint8_t curve[32];
    if (bri == last_bri) {
        for (i = 0; i < 256 && last_cgram[i] == t->l.cgram[i]; i++) {}
        if (i == 256) {
            return;
        }
    }
    for (i = 0; i < 32; i++) {
        curve[i] = (uint8_t)((i * bri + 7) / 15);
    }
    for (i = 0; i < 256; i++) {
        unsigned c = t->l.cgram[i];
        palette[i] =
            (uint16_t)(curve[c & 31] | curve[(c >> 5) & 31] << 5 | curve[(c >> 10) & 31] << 10);
    }
    memcpy(palette + 256, palette + 128, 256);
    memcpy(last_cgram, t->l.cgram, sizeof workspace->last_cgram);
    last_bri = (uint8_t)bri;
    platform_queue_copy(palette, (volatile void *)0x05000000, sizeof workspace->palette / 4);
}

void CtTitleRender(const CtTitleIntro *t)
{
    const struct CtTiLatch *l = &t->l;
    unsigned dispcnt = 0x0001, layers = t->tm | t->ts;
    uint32_t *row = rows[row_page ^= 1];
    memset(row, 0, sizeof rows[0]);
    row[1] = 0x0008;
    row[17] = 0x00a000a0;
    row[12] = 0x0100;
    row[13] = 0x01000000;
    g_video.raster = row;
    g_video.raster_width = 0;
    if (l->bri & 128 || !(l->bri & 15)) {
        row[0] = 0x0001;
        row[20] = 0x00e0;
        row[21] = 16;
        return;
    }
    palettes(t, l->bri & 15);
    sprites(t, t->mode == 7);
    if (layers & 16) {
        dispcnt |= 0x1000;
    }
    if (t->mode == 7) {
        int a = l->m7[0], b = l->m7[1], c = l->m7[2], d = l->m7[3];
        int h = sign13(l->bg1h) - CT_TITLE_M7_X, v = sign13(l->bg1v) - CT_TITLE_M7_Y;
        h = (h & 8192) ? (h | ~1023) : (h & 1023);
        v = (v & 8192) ? (v | ~1023) : (v & 1023);
        dispcnt |= 0x0400;
        row[3] = (uint32_t)((t->ts & 16 ? 0 : 1) | AFFINE_CHAR << 2 | AFFINE_SB << 8 | 3u << 14);
        row[8] = (uint32_t)(a & 0xffff) | (uint32_t)(b & 0xffff) << 16;
        row[9] = (uint32_t)(c & 0xffff) | (uint32_t)(d & 0xffff) << 16;
        row[10] = (uint32_t)(a * (h + TITLE_X) + b * (v + TITLE_Y + 1) + CT_TITLE_M7_X * 256) &
                  0x0fffffff;
        row[11] = (uint32_t)(c * (h + TITLE_X) + d * (v + TITLE_Y + 1) + CT_TITLE_M7_Y * 256) &
                  0x0fffffff;
        /* Sprites on the sub screen are added onto the pendulum. */
        if (t->ts & 16) {
            row[20] = 0x1044 | 0x1010u << 16;
        }
    } else {
        if (t->tm & 1) {
            trigger_strips(t);
            dispcnt |= 0x0100;
        }
        if (t->tm & 2) {
            dispcnt |= 0x0200;
        }
        row[2] = (uint32_t)(1 | TRIGGER_SB << 8) | (uint32_t)(2 | RIM_SB << 8) << 16;
        row[4] = (uint32_t)((TITLE_X + (l->bg1h & 7)) & 511);
        row[5] = (uint32_t)((TITLE_X - 192) & 511) | (uint32_t)(TITLE_Y + 1) << 16;
        /* GBA mode 0 here, so BG2 is a text layer for "ADVANCE". It shows
           exactly while the original draws (c) 1995 SQUARE, in that logo's
           palette, so it fades in with it. */
        dispcnt &= ~7u;
        if (l->squareHi > l->squareLo) {
            dispcnt |= 0x0400;
            row[3] = (uint32_t)(1 | ADVANCE_SB << 8);
            row[6] = (uint32_t)((TITLE_X - ADVANCE_X) & 511) |
                     (uint32_t)((TITLE_Y - ADVANCE_Y) & 511) << 16;
        }
        if (prompt_visible(t)) {
            dispcnt |= 0x0800;
            row[3] |= (uint32_t)(1 | PROMPT_SB << 8) << 16;
            row[7] = (uint32_t)((-PROMPT_X) & 511) | (uint32_t)((-PROMPT_Y) & 511) << 16;
        }
    }
    row[0] = dispcnt;
}
