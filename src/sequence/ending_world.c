/* The endings' world seen from above, on the GBA's own layers: BG2 is the Mode 7 ground with one
   affine row a line, and every sprite is semi-transparent, because the original adds them to the
   ground ($2131 = $05). WIN0 is the Epoch's rectangle, where they are opaque. */
#pragma GCC optimize("O2")
#include "byte_access.h"
#include "ending_assets.h"
#include "ending_canvas.h"
#include "ending_sequence.h"
#include "epoch_crash.h"
#include "mode7_lines.h"
#include "storage_packet.h"
#include <string.h>

enum {
    GROUND_TILES = 0x06000000,
    GROUND_MAP = 0x06004000,
    GROUND_MAP_BLOCK = 8,
    MAP_COLUMNS = 128,
    OBJ_TILES = 0x06010000,
    OBJ_ROW_BYTES = 32 * 32, /* a row of the two-dimensional tile map */
    SNES_ROW_BYTES = 16 * 32,
    SHIP_FIRST_ROW = 24 /* $5800: the Epoch, in the second of the SNES tile tables */
};

enum {
    VIEW_ROW_WORDS = 4, /* BG2PA..BG2Y */
    SHIP_PIXELS = 64,   /* the largest scaled Epoch, across */
    SHIP_TILE_ROWS = 8,
    SHIP_TILE_COLUMNS = SHIP_PIXELS / 8,
    ROW_WORDS_4BPP = 8
};

/* What the scaled Epoch depends on. */
typedef struct ShipView {
    uint16_t sheet, step, rows;
} ShipView;

/* What the ground's affine rows depend on, besides the matrix. */
typedef struct GroundView {
    int16_t scroll_x, scroll_y, centre_x, centre_y;
    int16_t top;
} GroundView;

typedef struct EndingWorld {
    uint32_t rows[2][VIDEO_RASTER_LINES][VIEW_ROW_WORDS];
    uint32_t ship[ENDING_SHIP_ROWS][ENDING_SHIP_BYTES / ENDING_SHIP_ROWS / 4];
    uint32_t ship_tiles[SHIP_TILE_ROWS * SHIP_TILE_COLUMNS * ROW_WORDS_4BPP];
    GroundView ground;
    ShipView ship_next, ship_shown;
    uint8_t row_page;
    uint8_t matrix_new, turned; /* the lines' matrix changed; one matrix serves them all */
    uint8_t forest;             /* the second map is loaded */
    uint8_t ship_new;
    uint32_t packet[];
} EndingWorld;

typedef char WorldFits
    [(sizeof(EndingWorld) + ENDING_GROUND_TILE_BYTES <= ENDING_SCENE_BYTES) ? 1 : -1];

static EndingWorld *world(void)
{
    return ending_scene_memory();
}

/* The original frames each view for 224 lines. These keep its subject inside the GBA's 160, and
   change only while the screen is dark. */
static EndingView fair_view(unsigned clock)
{
    static const struct {
        uint16_t until;
        uint8_t top;
    } views[] = {{182, 25}, {1451, 48}, {2637, 16}};

    int top = 51;
    for (unsigned i = sizeof views / sizeof *views; i-- > 0;) {
        if (clock < views[i].until) {
            top = views[i].top;
        }
    }
    return (EndingView){top, top, ENDING_CROP_X};
}

/* FF2A. The balloons and their passengers are 150 lines tall and hang below the staff pages: the
   view sinks to them as they rise, and the pages move beside them. */
static EndingView credits_view(unsigned clock)
{
    enum { PAGE_TOP = 16, BALLOONS_TOP = 62, BESIDE_BALLOONS = ENDING_CROP_X - 88 };

    enum { FADE_IN = 178, BALLOONS_RISE = 2104, RISE_REFRESHES = 296, FROM_ABOVE = 4544 };

    if (clock < FADE_IN) {
        return (EndingView){25, 25, ENDING_CROP_X};
    }
    if (clock < BALLOONS_RISE) {
        return (EndingView){PAGE_TOP, PAGE_TOP, ENDING_CROP_X};
    }
    if (clock >= FROM_ABOVE) {
        return (EndingView){24, 52, ENDING_CROP_X};
    }
    unsigned risen = clock - BALLOONS_RISE;
    risen = risen > RISE_REFRESHES ? RISE_REFRESHES : risen;
    int top = PAGE_TOP + (int)((BALLOONS_TOP - PAGE_TOP) * risen / RISE_REFRESHES);
    return (EndingView){top, PAGE_TOP, BESIDE_BALLOONS};
}

static EndingView world_view(const EndingCanvas *c)
{
    enum { CREDITS = 0x2A, FAIR = 0x2B };

    if (c->operand == CREDITS) {
        return credits_view(c->clock);
    }
    if (c->operand == FAIR) {
        return fair_view(c->clock);
    }
    return (EndingView){48, 48, ENDING_CROP_X}; /* FF2E, FF2F */
}

/* The first SNES line shown. */
static int view_top(const EndingCanvas *c)
{
    return world_view(c).top;
}

/* ------------------------------------------------------------- loading -- */
static int load_ground(uint8_t *packet)
{
    if (!ct_storage_unpack(packet, ENDING_GROUND_TILE_BYTES, ct_ending_ground_packet)) {
        return 0;
    }
    ending_load_part(packet, GROUND_TILES, ENDING_GROUND_TILE_BYTES);
    return 1;
}

static void load_sprites(const uint8_t *tiles)
{
    for (unsigned row = 0; row < ENDING_WORLD_SPRITE_BYTES / SNES_ROW_BYTES; row++) {
        tiles = ending_load_part(tiles, OBJ_TILES + row * OBJ_ROW_BYTES, SNES_ROW_BYTES);
    }
}

/* $7E:37CA, 8752: the map fills the left half of the plane, character 0 the rest. */
static int load_map_and_sprites(uint8_t *packet)
{
    if (!ct_storage_unpack(packet, ENDING_GROUND_MAP_BYTES + ENDING_WORLD_SPRITE_BYTES,
                           ct_ending_world_packet)) {
        return 0;
    }
    const uint8_t *part = packet;
    for (unsigned row = 0; row < ENDING_GROUND_MAP_BYTES / ENDING_GROUND_ROW_BYTES; row++) {
        part = ending_load_part(part, GROUND_MAP + row * MAP_COLUMNS, ENDING_GROUND_ROW_BYTES);
    }
    load_sprites(part);
    return 1;
}

static int load_ship_and_letters(EndingWorld *s)
{
    if (!ct_storage_unpack(s->ship, ENDING_SHIP_BYTES, ct_ending_ship_packet)) {
        return 0;
    }
    ending_load_letters(s->packet);
    return 1;
}

int ending_world_load(unsigned step)
{
    EndingWorld *s = world();
    switch (step) {
    case 0:
        memset(s, 0, sizeof *s);
        return load_ground((uint8_t *)s->packet);
    case 1:
        return load_map_and_sprites((uint8_t *)s->packet);
    default:
        return load_ship_and_letters(s);
    }
}

/* ------------------------------------------- the original's setup data -- */
/* $7E:868F: the staff letters' colours in the palette's last row. */
static void letter_colours(uint8_t *w)
{
    store16(w + 0x21E2, 0x77BD);
    store16(w + 0x21E4, 0x4631);
    store16(w + 0x21E6, 0x1CE7);
}

int ending_world_setup(uint8_t *w, const CtRaceIo *io)
{
    static const uint16_t sets[4] = {0x2000, 0xC995, 0xCA95, 0xCB95};
    const uint8_t *colours = (const uint8_t *)world()->packet;
    (void)io;
    if (!ct_storage_unpack(world()->packet, ENDING_WORLD_PALETTE_BYTES,
                           ct_ending_world_palette_packet)) {
        return -1;
    }
    for (unsigned i = 0; i < 4; i++) {
        memcpy(w + sets[i], colours, ENDING_WORLD_COLOUR_BYTES);
        colours += ENDING_WORLD_COLOUR_BYTES;
    }
    memcpy(w + 0x2100, colours, 64);
    letter_colours(w);
    store16(w + 0x2000, 0);
    memcpy(w + 0x2180, colours + 64, 96);
    memcpy(w + 0x2200, w + 0x2000, ENDING_CGRAM_COLOURS * 2); /* 869E JSR $38AF */
    return 1;
}

/* $7E:3448 & 3: one of the four paths a shooting star can take ($9C4E). */
static void new_star(uint8_t *w, unsigned star, const CtRaceIo *io)
{
    unsigned path = 0xA60A;
    if (!load16(w + 0x9F)) {
        unsigned draw = ++w[0x039B];
        path = load16(w + 0x9C4E + (CtSeqRomByte(io, 0xFE00 + draw) & 3) * 2);
    }
    store16(w + 0x8F + star, path);
    store16(w + 0x87 + star, 1);
}

int ending_world_arrive(uint8_t *w, const CtRaceIo *io)
{
    new_star(w, 0, io); /* 9BB8 */
    store16(w + 0x97, 0x7080);
    new_star(w, 2, io);
    store16(w + 0x99, 0x60A0);
    return 1;
}

/* $7E:9BF9: two shooting stars, each a script of frame counts and sprite lists. */
static void shooting_stars(uint8_t *w, const CtRaceIo *io)
{
    enum { COUNT = 0x87, SCRIPT = 0x8F, PLACE = 0x97 };

    for (unsigned star = 0; star < 4; star += 2) {
        unsigned left = (load16(w + COUNT + star) - 1) & 0xFFFF;
        while (!left) {
            unsigned next = load16(w + SCRIPT + star) + 2;
            left = w[next & 0xFFFF];
            if (left) {
                store16(w + SCRIPT + star, next + 1);
            } else {
                new_star(w, star, io);
            }
        }
        store16(w + COUNT + star, left);
        store16(w + 0x15, load16(w + PLACE + star));
        store16(w + 0x17, load16(w + PLACE + star + 1));
        ending_sprite_list(w, load16(w + load16(w + SCRIPT + star)), 0); /* 9C24 */
    }
}

/* $7E:87DD: the Epoch's sheet lies in the display's memory; its row of colours goes to both the
   base palette and the shown one. */
static int ship_colours(uint8_t *w)
{
    uint8_t *colours = (uint8_t *)world()->packet;
    if (!ct_storage_unpack(colours, ENDING_WORLD_PALETTE_BYTES, ct_ending_world_palette_packet)) {
        return -1;
    }
    colours += ENDING_WORLD_PALETTE_BYTES - ENDING_PALETTE_ROW_BYTES;
    memcpy(w + 0x2100, colours, ENDING_PALETTE_ROW_BYTES);
    memcpy(w + 0x2300, colours, ENDING_PALETTE_ROW_BYTES);
    return 1;
}

int ending_world_reload(void)
{
    EndingWorld *s = world();
    /* 87AD, 37A6: a 64x64 map repeated in both directions. */
    if (!ct_storage_unpack(s->packet, ENDING_FOREST_MAP_BYTES, ct_ending_forest_packet)) {
        return 0;
    }
    ending_load_part((const uint8_t *)s->packet, GROUND_MAP, ENDING_FOREST_MAP_BYTES);
    s->forest = s->matrix_new = 1;
    return 1;
}

int ending_world_call(EndingCanvas *c, uint8_t *w, unsigned address, unsigned page)
{
    enum { SHIP_THREAD = 0x8930, FOREST_LOAD_REFRESHES = 12 };

    (void)page;
    store16(w + 0x3024, SHIP_THREAD);
    if (address == 0x8790) {
        memcpy(w + 0x2200, w + 0x2000, ENDING_CGRAM_COLOURS * 2); /* 87A1 JSR $38AF */
        w[0x4562] = 5;                                            /* 87A4 */
        if (!c->opening) {
            c->reload = FOREST_LOAD_REFRESHES;
            c->load_due = 1;
        } else if (!ending_world_reload()) {
            return -1;
        }
    }
    store16(w + 0x37, 0x0A00); /* 882D */
    return ship_colours(w);
}

/* ------------------------------------------------------------ the Epoch -- */
void ending_world_thread(uint8_t *w)
{
    enum { UPLOAD_READY = 0x21, NEAR = 0x7B, SHEET = 0x4E, SMALL = 0x80, SMALLEST = 0x100 };

    enum { FAR_LIST = 0x88B9, NEAR_LIST = 0x88DA };

    EndingWorld *s = world();
    if (load16(w + UPLOAD_READY)) {
        return;
    }
    unsigned near_view = load16(w + NEAR), step = load16(w + 0x0B00) & 0x1FF;
    s->ship_next.rows = near_view ? 32 : 16;
    s->ship_next.step = (uint16_t)step;
    s->ship_next.sheet = (uint16_t)load16(w + SHEET);
    store16(w + 0x27, step);
    store16(w + 0x56, step);
    store16(w + 0x4C, step ? 0x800 / step : 0); /* half the scaled size */
    unsigned extent = step < SMALL ? 0 : step < SMALLEST ? 1 : 2;
    /* The sprites a view this size needs, plus one. */
    static const uint8_t far_counts[3] = {9, 3, 2}, near_counts[3] = {17, 5, 2};
    if (w[NEAR]) {
        w[NEAR_LIST] = near_counts[extent];
    } else {
        w[FAR_LIST] = far_counts[extent];
    }
    store16(w + UPLOAD_READY, 1);
}

/* The sheet's row for one of the script's addresses. $3ED3 also keeps headings 17 to 3 mirrored,
   from $5600 up. */
static unsigned ship_sheet_row(unsigned sheet, int *mirrored)
{
    enum { SHEET = 0x0A00, MIRRORS = 0x5600, LAST_HEADING = 17, HEADING_BYTES = 0x400 };

    unsigned heading;
    *mirrored = sheet >= MIRRORS;
    if (*mirrored) {
        heading = LAST_HEADING - (sheet - MIRRORS) / HEADING_BYTES;
    } else {
        heading = (sheet - SHEET) / HEADING_BYTES;
    }
    return heading * 16;
}

/* Scale one heading to `lines` rows of 64 pixels: pixel x is the sheet's at x + 1 steps of
   1/128. $3ED3's mirrored rows start with one empty column. */
ENDING_FAST static void scale_ship(uint32_t *tiles, const uint32_t (*sheet)[4],
                                   const ShipView *view, unsigned lines, int mirrored)
{
    enum { SHEET_WIDTH = 32, EMPTY = 0xFF };

    uint8_t column[SHIP_PIXELS];
    unsigned step = view->step, columns = 0, last_row = ~0u;
    for (unsigned at = step >> 7; columns < SHIP_PIXELS && at < SHEET_WIDTH;) {
        column[columns++] = (uint8_t)(!mirrored ? at : at ? SHEET_WIDTH - at : EMPTY);
        at = (columns + 1) * step >> 7;
    }
    unsigned shown_tiles = (columns + 7) / 8;
    while (columns < shown_tiles * 8) {
        column[columns++] = EMPTY;
    }
    for (unsigned y = 0; y < lines; y++) {
        uint32_t *beside = tiles + y / 8 * SHIP_TILE_COLUMNS * ROW_WORDS_4BPP + y % 8;
        for (unsigned tile = shown_tiles; tile < SHIP_TILE_COLUMNS; tile++) {
            beside[tile * ROW_WORDS_4BPP] = 0;
        }
    }
    for (unsigned y = 0; y < lines; y++) {
        unsigned row = (y + 1) * step >> 7;
        uint32_t *out = tiles + y / 8 * SHIP_TILE_COLUMNS * ROW_WORDS_4BPP + y % 8;
        if (row >= view->rows) {
            for (unsigned tile = 0; tile < shown_tiles; tile++) {
                out[tile * ROW_WORDS_4BPP] = 0;
            }
            continue;
        }
        if (row == last_row) {
            const uint32_t *above =
                tiles + (y - 1) / 8 * SHIP_TILE_COLUMNS * ROW_WORDS_4BPP + (y - 1) % 8;
            for (unsigned tile = 0; tile < shown_tiles; tile++) {
                out[tile * ROW_WORDS_4BPP] = above[tile * ROW_WORDS_4BPP];
            }
            continue;
        }
        last_row = row;
        const uint32_t *in = sheet[row];
        const uint8_t *at = column;
        for (unsigned tile = 0; tile < shown_tiles; tile++, out += ROW_WORDS_4BPP) {
            uint32_t pixels = 0;
            for (unsigned x = 0; x < 32; x += 4) {
                unsigned from = *at++;
                if (from != EMPTY) {
                    pixels |= (in[from >> 3] >> (from & 7) * 4 & 15) << x;
                }
            }
            *out = pixels;
        }
    }
}

static int same_ship(const ShipView *a, const ShipView *b)
{
    return a->sheet == b->sheet && a->step == b->step && a->rows == b->rows;
}

/* $7E:89C0: the scaled Epoch goes to its tiles. */
static void upload_ship(EndingWorld *s, uint8_t *w)
{
    if (!w[0x21]) {
        return;
    }
    w[0x21] = 0;
    int mirrored;
    unsigned row = ship_sheet_row(s->ship_next.sheet, &mirrored);
    if (!s->ship_next.step || row + s->ship_next.rows > ENDING_SHIP_ROWS ||
        same_ship(&s->ship_next, &s->ship_shown)) {
        return;
    }
    s->ship_shown = s->ship_next;
    /* 8938, 8944: 32 lines, or 64 of the near view. */
    scale_ship(s->ship_tiles, s->ship + row, &s->ship_shown, s->ship_next.rows * 2, mirrored);
    s->ship_new = 1;
}

/* $7E:8850: the Epoch's sprites, and the rectangle around them for the window's HDMA list. */
static void place_ship(uint8_t *w)
{
    enum { FAR_LIST = 0x88B9, NEAR_LIST = 0x88DA, RIGHT_EDGE = 0xFF };

    unsigned size = w[0x4C];
    uint8_t y = (uint8_t)(w[0x0B04] - (size >> 1)), x = (uint8_t)(w[0x0B02] - size);
    unsigned right = x + 0x40u;
    w[0x15] = x;
    w[0x16] = 0;
    w[0x17] = y;
    w[0x18] = 0;
    w[0x9070] = y >> 1;
    w[0x9073] = (uint8_t)((y >> 1) + (y & 1));
    w[0x9077] = w[0x907A] = x;
    w[0x9078] = w[0x907B] = (uint8_t)(right > RIGHT_EDGE ? RIGHT_EDGE : right);
    w[0x9076] = w[0x9079] = w[0x7B] ? 0x20 : 0x10;
    epoch_crash_oam_list(w, w[0x7B] ? NEAR_LIST : FAR_LIST);
}

/* ----------------------------------------------------------- the ground -- */
/* $7E:357B's loop, in the endings' IWRAM frame bank. */
ENDING_FAST static void matrix_lines(uint8_t *w, const MatrixLines *m)
{
    mode7_lines_run(w, m);
}

/* $7E:9ABD: one matrix for the whole screen, or every line's again after page A's scale, angle,
   first line or distance changed. */
static void ground_matrix(uint8_t *w, const CtRaceIo *io)
{
    static const uint8_t inputs[4] = {0x00, 0x0A, 0x0C, 0x10};
    unsigned changed = 0;
    if (load16(w + 0x7B)) {
        CtSeqMatrix56B4(w, io);
        return;
    }
    for (unsigned i = 0; i < 4; i++) {
        unsigned value = load16(w + 0x0A00 + inputs[i]);
        changed |= value ^ load16(w + 0x0A30 + i * 2);
        store16(w + 0x0A30 + i * 2, value);
    }
    if (!changed) {
        return;
    }
    MatrixLines lines;
    mode7_lines_begin(w, io, &lines);
    lines.y = ((load16(w + 0x0A0C) - 1) << 2) & 0xFFFF; /* 9B46 */
    lines.x = load16(w + 0x0A10);
    lines.limit = load16(w + 0x3637);
    lines.step = 1; /* 3634 INX / NOP */
    if (!load16(w + 0x0A0C)) {
        /* From first line 0 the original starts a line above the picture, outside the table. */
        lines.y = 0;
        lines.x += lines.step;
    }
    if (!mode7_lines_fit(&lines)) {
        CtSeqFault(io, 0x9B46, CT_SEQ_FAULT_VISUAL);
        return;
    }
    matrix_lines(w, &lines);
    world()->matrix_new = 1;
}

/* The affine words of every shown line, from the matrix words at $F100 and $F488. */
ENDING_FAST static void
ground_rows(uint32_t (*rows)[VIEW_ROW_WORDS], const uint8_t *w, const GroundView *view)
{
    const int16_t *ab = (const int16_t *)(const void *)(w + 0xF100) + view->top * 2;
    const int16_t *cd = (const int16_t *)(const void *)(w + 0xF488) + view->top * 2;
    int dx = ENDING_CROP_X + view->scroll_x - view->centre_x;
    int dy = view->top + 1 + view->scroll_y - view->centre_y;
    int x = view->centre_x * 256, y = view->centre_y * 256;
    for (unsigned line = 0; line < ENDING_SHOWN_LINES; line++, ab += 2, cd += 2, dy++) {
        rows[line][0] = (uint16_t)ab[0];
        rows[line][1] = (uint16_t)cd[0];
        rows[line][2] = (uint32_t)(ab[0] * dx + ab[1] * dy + x);
        rows[line][3] = (uint32_t)(cd[0] * dx + cd[1] * dy + y);
    }
    /* HBlank DMA also reads a row after the last shown line. */
    for (unsigned i = 0; i < VIEW_ROW_WORDS; i++) {
        rows[ENDING_SHOWN_LINES][i] = rows[ENDING_SHOWN_LINES - 1][i];
    }
}

static GroundView ground_view(const uint8_t *w, unsigned scroll, unsigned centre, int top)
{
    GroundView view = {ending_signed13(load16(w + scroll)), ending_signed13(load16(w + scroll + 2)),
                       ending_signed13(load16(w + centre)), ending_signed13(load16(w + centre + 2)),
                       (int16_t)top};
    return view;
}

static int same_view(const GroundView *a, const GroundView *b)
{
    return a->scroll_x == b->scroll_x && a->scroll_y == b->scroll_y &&
           a->centre_x == b->centre_x && a->centre_y == b->centre_y && a->top == b->top;
}

/* 9DC0: one matrix ($0A14) for the whole screen: the GBA steps the lines itself. */
static void turned_ground(EndingCanvas *c, uint8_t *w, int top)
{
    enum { HALF_SCREEN = 0x80 };

    unsigned centre = load16(w + 0x0A02) + HALF_SCREEN;
    store16(w + 0x0A06, centre);
    store16(w + 0x0A08, load16(w + 0x0A04) + HALF_SCREEN + (centre >> 16));
    EndingPlane plane = {(int16_t)load16(w + 0x0A14),
                         (int16_t)load16(w + 0x0A16),
                         (int16_t)load16(w + 0x0A18),
                         (int16_t)load16(w + 0x0A1A),
                         load16(w + 0x0A02),
                         load16(w + 0x0A04),
                         load16(w + 0x0A06),
                         load16(w + 0x0A08)};
    ending_show_plane(c, &plane, top);
    world()->turned = 1;
}

/* $7E:9DBC: the plane's centre and scroll. The rows come from the matrix as it stands at the
   original's NMI, before this refresh's tasks change it. */
static void place_ground(EndingCanvas *c, uint8_t *w)
{
    EndingWorld *s = world();
    int top = view_top(c);
    if (w[0x7B]) {
        turned_ground(c, w, top);
        return;
    }
    store16(w + 0x1404, load16(w + 0x1400));
    store16(w + 0x1406, load16(w + 0x1402));
    store16(w + 0x140C, 0u - load16(w + 0x0A0A));
    store16(w + 0x140E, 0x27u - load16(w + 0x0A0C));
    GroundView view = ground_view(w, 0x1404, 0x1408, top);
    s->turned = 0;
    if (!s->matrix_new && same_view(&view, &s->ground)) {
        return;
    }
    s->matrix_new = 0;
    s->ground = view;
    s->row_page ^= 1;
    ground_rows(s->rows[s->row_page], w, &view);
}

/* $7E:9080: the lines where the horizon's HDMA lists change. */
static void place_horizon(uint8_t *w)
{
    static const uint16_t before[4] = {0x902F, 0x904D, 0x9043, 0x452B};
    static const uint16_t after[4] = {0x9032, 0x9050, 0x9046, 0x452E};
    unsigned line = w[0x0A0C];
    for (unsigned i = 0; i < 4; i++) {
        w[before[i]] = (uint8_t)(line >> 1);
        w[after[i]] = (uint8_t)((line >> 1) + (line & 1));
    }
}

/* $7E:9AF3: the viewpoint circles page A's position at page B's distance. */
static void orbit(uint8_t *w, const CtRaceIo *io)
{
    enum { PAGE = 0x0A00, QUARTER_TURN = 0x100 };

    unsigned angle = load16(w + PAGE + 0x0A), distance = load16(w + 0x0B0C);
    store16(w + PAGE + 0x1E, distance);
    store16(w + PAGE + 0xF0, CtSeqSine(io, angle + QUARTER_TURN));
    store16(w + PAGE + 0xF2, distance);
    CtSeqMul33D6(w, PAGE);
    store16(w + 0x1412, load16(w + PAGE + 0xF5));
    store16(w + PAGE + 0xF0, CtSeqSine(io, angle));
    store16(w + PAGE + 0xF2, distance);
    CtSeqMul33D6(w, PAGE);
    store16(w + 0x1410, load16(w + PAGE + 0xF5));
    unsigned x = load16(w + PAGE + 2) + load16(w + 0x1410);
    unsigned y = load16(w + PAGE + 4) + load16(w + 0x1412);
    store16(w + 0x1400, x);
    store16(w + 0x1408, x + 0x80);
    store16(w + 0x1402, y);
    store16(w + 0x140A, y + 0xE0);
}

/* ------------------------------------------------------------- dispatch -- */
int ending_world_hook(EndingCanvas *c, uint8_t *w, unsigned address, const CtRaceIo *io)
{
    switch (address) {
    case 0x380B: {
        c->clock++;
        EndingView view = world_view(c);
        ending_place_sprites(c, w, &view, ENDING_SEMI_TRANSPARENT);
        return 1;
    }
    case 0x9DBC:
        place_ground(c, w);
        return 1;
    case 0x9080:
        place_horizon(w);
        return 1;
    case 0x9AF3:
        orbit(w, io);
        return 1;
    case 0x89C0:
        upload_ship(world(), w);
        return 1;
    case 0x8850:
        place_ship(w);
        return 1;
    case 0x9CE2:
        return ending_balloon_load(world()->packet, w[0xA3] & 3) ? 1 : -1;
    case 0x3176: /* an RTS */
        return 1;
    default:
        return -1;
    }
}

int ending_world_task(uint8_t *w, unsigned address, const CtRaceIo *io)
{
    if (address == 0x9ABD) {
        ground_matrix(w, io);
        return 1;
    }
    if (address == 0x8850) {
        place_ship(w);
        return 1;
    }
    if (address == 0x9BF9) {
        shooting_stars(w, io);
        return 1;
    }
    return -1;
}

/* Outside the first map the original shows character 0, open sea. The backdrop stands in for it
   with the average of that character's four colours. */
static uint16_t sea_colour(const uint16_t *palette)
{
    enum { FIRST = 40, HALVES = 0x7BDE };

    unsigned one = ((palette[FIRST] & HALVES) + (palette[FIRST + 1] & HALVES)) >> 1;
    unsigned two = ((palette[FIRST + 2] & HALVES) + (palette[FIRST + 3] & HALVES)) >> 1;
    return (uint16_t)(((one & HALVES) + (two & HALVES)) >> 1);
}

/* The Epoch's rectangle, from the HDMA list at $9070; and everything above page A's first line,
   where the original leaves Mode 7 and shows no ground. */
static void ship_window(uint32_t *r, const uint8_t *w, int top)
{
    enum { INSIDE = 0x14, OUTSIDE = 0x34, SKY = 0x30, INSIDE_SKY = 0x10 };

    int bottom = ending_opaque_window(r, w, top);
    int horizon = w[0x7B] ? 0 : w[0x0A0C] - top;
    horizon = horizon < 0 ? 0 : horizon > ENDING_SHOWN_LINES ? ENDING_SHOWN_LINES : horizon;
    r[16] |= (uint32_t)CTA_SCREEN_W << 16;
    r[17] |= (uint32_t)horizon << 16;
    r[18] = (bottom > horizon ? INSIDE : INSIDE_SKY) | SKY << 8 | (uint32_t)OUTSIDE << 16;
}

static void queue_ship(EndingWorld *s)
{
    enum { ROW_BYTES = SHIP_TILE_COLUMNS * 32 };

    /* $B574's order: a row of 16 tiles holds the Epoch's tile rows 0 and 2, the next 1 and 3. */
    for (unsigned row = 0; row < SHIP_TILE_ROWS; row++) {
        unsigned tile_row = SHIP_FIRST_ROW + (row & 4) / 2 + (row & 1);
        unsigned right = (row & 2) ? ROW_BYTES : 0;
        platform_queue_copy(
            s->ship_tiles + row * SHIP_TILE_COLUMNS * ROW_WORDS_4BPP,
            (volatile void *)(uintptr_t)(OBJ_TILES + tile_row * OBJ_ROW_BYTES + right),
            ROW_BYTES / 4);
    }
    s->ship_new = 0;
}

void ending_world_render(EndingCanvas *c, const uint8_t *w, int new_colours)
{
    enum { MODE_1 = 1, GROUND = 0x400, SPRITES = 0x1000, WINDOWS = 0x6000 };

    enum { GROUND_CONTROL = GROUND_MAP_BLOCK << 8 | 3, WHOLE_PLANE = 3 << 14 };

    enum { FOREST = 2 << 14 | 1 << 13 /* 64x64 characters, repeated */ };

    enum { ADD_TO_GROUND = 0x2400, FULL_WEIGHTS = 0x1010 };

    EndingWorld *s = world();
    uint32_t *r = c->registers, *rows = s->rows[s->row_page][0];
    if (new_colours && !s->forest) {
        c->palette[0] = sea_colour(c->palette);
    }
    if (s->ship_new) {
        queue_ship(s);
    }
    r[0] = MODE_1 | GROUND | SPRITES | WINDOWS;
    r[1] = 8;
    r[3] = GROUND_CONTROL | (s->forest ? FOREST : WHOLE_PLANE);
    ship_window(r, w, view_top(c));
    r[20] = ADD_TO_GROUND | (uint32_t)FULL_WEIGHTS << 16;
    g_video.raster = r;
    g_video.raster_width = s->turned ? 0 : VIEW_ROW_WORDS;
    g_video.raster_first = 8;
    g_video.raster_lines = rows + VIEW_ROW_WORDS;
    if (!s->turned) {
        memcpy(r + 8, rows, VIEW_ROW_WORDS * sizeof *r);
    }
}
