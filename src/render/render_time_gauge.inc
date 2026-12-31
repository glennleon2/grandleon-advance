/* The Epoch's time gauge (world_gauge.inc, C2:6A34).

   The original shows Mode 7 BG1 scrolled to (-128,-112) about (0,0), its
   matrix changing every line (C2:6F85's swirl: A = D = C2:225A(t), B = C =
   C2:225E(t + $80), t growing 4 a line), and the dial and labels as OBJs.
   Colour math adds the fixed colour (15,15,15) to BG1 and the OBJs inside
   colour window 1, the needle C2:6CC1 draws per line.

   GBA: mode 1. The plane is affine BG2, 8bpp tiles at character block 0 and
   its 32x32 cells at screen 2; the original repeats those cells 4x4 over its
   1024-pixel plane, so the 256-pixel GBA plane wraps onto the same picture.
   BG0 is a solid layer of the fixed colour (BG palette 255, tile $40),
   shown only inside window 0 above the plane and OBJs, and added to the
   layer below it at full weight: the original sum. HBlank DMA writes each
   line's matrix, reference point and window from the time tunnel's raster
   pages. The view is the world's crop of the SNES screen. The OBJs keep
   the original 2D tile layout. */
enum {
    /* The 240x160 view of the 256x224 screen: the dial's centre ($84,$70)
       lands at (124,84), and every OBJ the gauge draws (x 70-226, y 40-176
       on the SNES) stays inside it. */
    GAUGE_CROP_X = 8,
    GAUGE_CROP_Y = 28,
    GAUGE_PLANE_HOFS = -128,
    GAUGE_PLANE_VOFS = -112,
    GAUGE_PLANE_SCREEN = 2,
    GAUGE_FILL_SCREEN = 3,
    GAUGE_FILL_TILE = 0x40,
    GAUGE_FILL_PALETTE = 15,
    GAUGE_FILL_COLOUR = 255,
    GAUGE_FIXED_COLOUR = 15 | 15 << 5 | 15 << 10,
    GAUGE_PLANE_CNT = 2 | GAUGE_PLANE_SCREEN << 8 | 0x2000 | 1 << 14,
    GAUGE_FILL_CNT = GAUGE_FILL_SCREEN << 8,
    GAUGE_DISPCNT = 1 | 0x0100 | 0x0400 | 0x1000 | 0x2000,
    GAUGE_WININ = 0x01 | 0x04 | 0x10 | 0x20,
    GAUGE_WINOUT = 0x04 | 0x10,
    GAUGE_BLDCNT = 0x01 | 0x40 | (0x04 | 0x10) << 8,
    GAUGE_BLDALPHA = 0x1010,
    GAUGE_SNES_TILE_ROW = 16,
    GAUGE_GBA_TILE_ROW = 32,
    GAUGE_OBJ_PRIORITY = 1,
    GAUGE_OBJ_UNDER_PLANE = 3
};

/* The original's 2D OBJ layout: SNES tile t at GBA tile (t/16)*32 + t%16. */
static unsigned gauge_obj_tile(unsigned tile)
{
    return tile / GAUGE_SNES_TILE_ROW * GAUGE_GBA_TILE_ROW + tile % GAUGE_SNES_TILE_ROW;
}

static void gauge_load_controls(void);

static void gauge_load_vram(void)
{
    unsigned t;
    platform_video_blank();
    platform_copy32(ct_world_gauge_plane_chars, (volatile void *)0x06000000, 512);
    platform_fill32(0xFFFFFFFFu, (volatile void *)(0x06000000u + GAUGE_FILL_TILE * 32u), 8);
    platform_copy32(ct_world_gauge_plane_map,
                    (volatile void *)(0x06000000u + GAUGE_PLANE_SCREEN * 0x800u), 256);
    platform_fill32((uint32_t)(GAUGE_FILL_TILE | GAUGE_FILL_PALETTE << 12) * 0x10001u,
                    (volatile void *)(0x06000000u + GAUGE_FILL_SCREEN * 0x800u), 512);
    for (t = 0; t < CT_WORLD_GAUGE_OBJ_TILES; t++) {
        platform_copy32(ct_world_gauge_obj_tiles + t * 8, OBJ_TILES + gauge_obj_tile(t) * 32u, 8);
    }
    gauge_load_controls();
}

/* The controls, as OBJs: A and B with their actions at the foot of the screen,
   and Select's at its top while the needle rests on 1999 A.D. Their tiles fill
   the columns of the 2D OBJ layout that the gauge's 16-tile rows leave free. */
static const char gauge_warp_label[] = "Warp";
static const char gauge_cancel_label[] = "Cancel";
static const char gauge_visit_label[] = "Explore 1999 A.D.";

enum {
    GAUGE_TEXT_COLUMN = 16,
    GAUGE_VISIT_TILES = 16,
    GAUGE_WARP_TILES = 4,
    GAUGE_CANCEL_TILES = 8,
    /* OBJ tile rows: the visit label, the two short ones, A and B, Select. */
    GAUGE_VISIT_ROW = 0,
    GAUGE_SHORT_ROW = 2,
    GAUGE_ICON_ROW = 4,
    GAUGE_WIDE_ROW = 6,
    GAUGE_TEXT_PALETTE = 7,
    GAUGE_TEXT_FIRST_COLOUR = 13,
    GAUGE_TEXT_COLOURS = 3,
    GAUGE_BUTTON_PALETTE = 8,
    GAUGE_LABEL_Y = 144,
    GAUGE_BUTTON_Y = 141,
    GAUGE_VISIT_Y = 3,
    GAUGE_SELECT_Y = 4,
    GAUGE_EDGE = 6,
    GAUGE_LABEL_GAP = 17,
    GAUGE_SELECT_GAP = 26
};

static uint32_t gauge_label_row(const char *label, unsigned tile_x, unsigned y)
{
    uint32_t bits = 0;
    int left = -(int)(tile_x * 8);
    for (const char *c = label; *c; c++) {
        unsigned glyph = (unsigned)*c - 32;
        uint32_t pixels = ct_world_label_font[glyph][y];
        for (int column = 0; column < CT_WORLD_LABEL_COLUMNS; column++, pixels >>= 2) {
            int x = left + column;
            if ((pixels & 3) && x >= 0 && x < 8) {
                bits |= (GAUGE_TEXT_FIRST_COLOUR - 1 + (pixels & 3)) << (x * 4);
            }
        }
        left += ct_world_label_advance[glyph];
    }
    return bits;
}

static unsigned gauge_label_width(const char *label)
{
    unsigned width = 0;
    for (const char *c = label; *c; c++) {
        width += ct_world_label_advance[(unsigned)*c - 32];
    }
    return width;
}

static volatile void *gauge_free_tile(unsigned row, unsigned column)
{
    return OBJ_TILES + (row * GAUGE_GBA_TILE_ROW + GAUGE_TEXT_COLUMN + column) * 32u;
}

static void gauge_load_label(const char *label, unsigned row, unsigned column, unsigned tiles)
{
    for (unsigned t = 0; t < tiles * 2; t++) {
        uint32_t tile[8];
        for (unsigned y = 0; y < 8; y++) {
            unsigned line = t / tiles * 8 + y;
            tile[y] = line < CT_WORLD_LABEL_ROWS ? gauge_label_row(label, t % tiles, line) : 0;
        }
        platform_copy32(tile, gauge_free_tile(row + t / tiles, column + t % tiles), 8);
    }
}

/* A picture of one byte a pixel as 4bpp tiles. */
static void gauge_load_picture(const uint8_t *image, unsigned width, unsigned height, unsigned row,
                               unsigned column)
{
    for (unsigned t = 0; t < width / 8 * (height / 8); t++) {
        uint32_t tile[8];
        unsigned tx = t % (width / 8), ty = t / (width / 8);
        for (unsigned y = 0; y < 8; y++) {
            const uint8_t *source = image + (ty * 8 + y) * width + tx * 8;
            tile[y] = 0;
            for (unsigned x = 0; x < 8; x++) {
                tile[y] |= (uint32_t)source[x] << (x * 4);
            }
        }
        platform_copy32(tile, gauge_free_tile(row + ty, column + tx), 8);
    }
}

static void gauge_load_controls(void)
{
    gauge_load_label(gauge_visit_label, GAUGE_VISIT_ROW, 0, GAUGE_VISIT_TILES);
    gauge_load_label(gauge_warp_label, GAUGE_SHORT_ROW, 0, GAUGE_WARP_TILES);
    gauge_load_label(gauge_cancel_label, GAUGE_SHORT_ROW, GAUGE_WARP_TILES, GAUGE_CANCEL_TILES);
    for (unsigned i = 0; i < 4; i++) {
        gauge_load_picture(ct_button_icons[CT_BUTTON_A * 2 + i], CT_MENU_ICON_SIZE,
                           CT_MENU_ICON_SIZE, GAUGE_ICON_ROW, i * 2);
    }
    for (unsigned i = 0; i < 2; i++) {
        gauge_load_picture(ct_wide_buttons[(CT_BUTTON_SELECT - CT_BUTTON_ICONS) * 2 + i],
                           CT_WIDE_BUTTON_W, CT_WIDE_BUTTON_H, GAUGE_WIDE_ROW, i * 4);
    }
}

enum {
    GAUGE_OBJ_WIDE = 0x4000,
    GAUGE_OBJ_16 = 0x4000,
    GAUGE_OBJ_32X16 = 0x8000,
    GAUGE_OBJ_32X8 = 0x4000
};

static unsigned gauge_obj(unsigned n, int x, int y, unsigned shape, unsigned size, unsigned tile,
                          unsigned colours)
{
    uint16_t *e = oam_sorted + n * 4;
    if (n >= 128) {
        return n;
    }
    e[0] = (uint16_t)((unsigned)y | shape);
    e[1] = (uint16_t)((unsigned)x | size);
    e[2] = (uint16_t)(tile | colours << 12);
    e[3] = 0;
    return n + 1;
}

static unsigned gauge_label_sprites(unsigned n, int x, int y, unsigned row, unsigned column,
                                    unsigned tiles)
{
    for (unsigned t = 0; t < tiles; t += 4) {
        n = gauge_obj(n, x + (int)t * 8, y, GAUGE_OBJ_WIDE, GAUGE_OBJ_32X16,
                      row * GAUGE_GBA_TILE_ROW + GAUGE_TEXT_COLUMN + column + t,
                      GAUGE_TEXT_PALETTE);
    }
    return n;
}

static unsigned gauge_button_sprite(unsigned n, unsigned button, int x)
{
    unsigned column = (button * 2 + (button_pressed[button] != 0)) * 2;
    return gauge_obj(n, x, GAUGE_BUTTON_Y - button_lift(button), 0, GAUGE_OBJ_16,
                     GAUGE_ICON_ROW * GAUGE_GBA_TILE_ROW + GAUGE_TEXT_COLUMN + column,
                     GAUGE_BUTTON_PALETTE);
}

static unsigned gauge_control_sprites(unsigned n, int visit)
{
    int cancel_x = 240 - GAUGE_EDGE - (int)gauge_label_width(gauge_cancel_label) - GAUGE_LABEL_GAP;
    n = gauge_button_sprite(n, CT_BUTTON_A, GAUGE_EDGE);
    n = gauge_label_sprites(n, GAUGE_EDGE + GAUGE_LABEL_GAP, GAUGE_LABEL_Y, GAUGE_SHORT_ROW, 0,
                            GAUGE_WARP_TILES);
    n = gauge_button_sprite(n, CT_BUTTON_B, cancel_x);
    n = gauge_label_sprites(n, cancel_x + GAUGE_LABEL_GAP, GAUGE_LABEL_Y, GAUGE_SHORT_ROW,
                            GAUGE_WARP_TILES, GAUGE_CANCEL_TILES);
    if (visit) {
        unsigned pressed = button_pressed[CT_BUTTON_SELECT] != 0;
        int x =
            (WINDOW_BITMAP_WIDTH - GAUGE_SELECT_GAP - (int)gauge_label_width(gauge_visit_label)) /
            2;
        n = gauge_obj(n, x, GAUGE_SELECT_Y - button_lift(CT_BUTTON_SELECT), GAUGE_OBJ_WIDE,
                      GAUGE_OBJ_32X8,
                      GAUGE_WIDE_ROW * GAUGE_GBA_TILE_ROW + GAUGE_TEXT_COLUMN + pressed * 4,
                      GAUGE_BUTTON_PALETTE);
        n = gauge_label_sprites(n, x + GAUGE_SELECT_GAP, GAUGE_VISIT_Y, GAUGE_VISIT_ROW, 0,
                                GAUGE_VISIT_TILES);
    }
    return n;
}

/* The SNES brightness ($2100) over a colour, as the tunnel applies it. */
static uint16_t gauge_dim(uint16_t colour, unsigned evy)
{
    unsigned r = colour & 31, g = (colour >> 5) & 31, b = (colour >> 10) & 31;
    return (uint16_t)((r - ((r * evy) >> 4)) | (g - ((g * evy) >> 4)) << 5 |
                      (b - ((b * evy) >> 4)) << 10);
}

/* BG: the plane's 16 colours (CGRAM row 0) and the fixed colour. OBJ:
   CGRAM rows 8-15 as the GBA's OBJ rows 0-7. */
static void gauge_palettes(const WorldAmbient *a, unsigned brightness)
{
    unsigned evy = 16 - brightness * 16 / 15, row, i;
    memset(faded, 0, sizeof faded);
    for (i = 0; i < 16; i++) {
        faded[i] = gauge_dim(a->block.palette_staging[0][i] & 0x7FFF, evy);
    }
    faded[GAUGE_FILL_COLOUR] = gauge_dim(GAUGE_FIXED_COLOUR, evy);
    for (row = 0; row < 8; row++) {
        for (i = 0; i < 16; i++) {
            faded[256 + row * 16 + i] =
                gauge_dim(a->block.palette_staging[8 + row][i] & 0x7FFF, evy);
        }
    }
    for (i = 1; i < CT_MENU_ICON_COLOURS; i++) {
        faded[256 + GAUGE_BUTTON_PALETTE * 16 + i] = gauge_dim(ct_menu_icon_palette[i], evy);
    }
    for (i = 0; i < GAUGE_TEXT_COLOURS; i++) {
        faded[256 + GAUGE_TEXT_PALETTE * 16 + GAUGE_TEXT_FIRST_COLOUR + i] =
            gauge_dim(ct_world_text_palette[1 + i], evy);
    }
    platform_queue_copy(faded, (volatile void *)0x05000000, sizeof faded / 4);
    palette_dirty = 1;
    faded_level = 0xff;
}

/* One line's Mode 7 origin term, rounded down to a multiple of 64 as the
   PPU computes it (as gate_warp_raster does). */
static int gauge_term(int factor, int value)
{
    return (factor * value) & ~63;
}

/* C2:6F85's matrix and BG1's origin on SNES line `line`, for the GBA's
   left edge (SNES x GAUGE_CROP_X). The PPU counts lines from 1. */
static void gauge_plane_line(uint32_t row[CT_GATE_WORDS], unsigned swirl, unsigned line)
{
    unsigned angle = swirl + line * 4;
    int a = world_ambient_sine(angle + 0x100), b = world_ambient_sine(angle + 0x80);
    int vline = (int)line + 1;
    int x = gauge_term(a, GAUGE_PLANE_HOFS) + gauge_term(b, GAUGE_PLANE_VOFS) +
            gauge_term(b, vline) + a * GAUGE_CROP_X;
    int y = gauge_term(b, GAUGE_PLANE_HOFS) + gauge_term(a, GAUGE_PLANE_VOFS) +
            gauge_term(a, vline) + b * GAUGE_CROP_X;
    row[0] = row[4] = (uint32_t)(a & 0xFFFF) | (uint32_t)(b & 0xFFFF) << 16;
    row[1] = row[5] = (uint32_t)(b & 0xFFFF) | (uint32_t)(a & 0xFFFF) << 16;
    row[2] = row[6] = (uint32_t)x & 0x0FFFFFFFu;
    row[3] = row[7] = (uint32_t)y & 0x0FFFFFFFu;
    row[8] = 0;
}

/* C2:6DB3: the needle's window, the triangle through C2:6CC1's corners.
   Each edge steps an 8.8 x by the hardware divider's slope from its top
   line to the line above its bottom; a line's window runs between its two
   edges' whole x. */
typedef struct GaugeEdge {
    uint16_t x, slope;
    uint8_t top, last, count, on;
} GaugeEdge;

static unsigned gauge_needle_edges(const uint8_t *corner, GaugeEdge edge[3])
{
    unsigned k, count = 0;
    for (k = 0; k < 3; k++) {
        unsigned next = k == 2 ? 0 : k + 1;
        unsigned x0 = corner[k * 2], y0 = corner[k * 2 + 1], x1 = corner[next * 2],
                 y1 = corner[next * 2 + 1];
        unsigned dx, height, quotient;
        int left;
        if (y0 == y1) {
            continue;
        }
        if (y1 < y0) {
            unsigned t = x0;
            x0 = x1;
            x1 = t;
            t = y0;
            y0 = y1;
            y1 = t;
        }
        --y1;
        height = (y1 - y0) & 0xFF;
        dx = (x1 - x0) & 0xFF;
        left = (dx & 0x80) != 0;
        if (left) {
            dx = (0u - dx) & 0xFF;
        }
        quotient = height ? (dx << 8) / height : 0xFFFF; /* the divider's quotient by 0 */
        edge[count].x = (uint16_t)(x0 << 8);
        edge[count].slope = (uint16_t)(left ? 0u - quotient : quotient);
        edge[count].top = (uint8_t)y0;
        edge[count].last = (uint8_t)y1;
        edge[count].count = (uint8_t)height;
        edge[count].on = 0;
        ++count;
    }
    return count;
}

static void gauge_needle_window(const uint8_t *corner, uint32_t rows[CT_GATE_LINES][CT_GATE_WORDS])
{
    GaugeEdge edge[3];
    unsigned count, k, y, first, end;
    uint16_t at[3] = {0, 0, 0};
    count = gauge_needle_edges(corner, edge);
    if (!count) {
        return;
    }
    first = edge[0].top;
    end = edge[0].last;
    for (k = 1; k < count; k++) {
        if (edge[k].top < first) {
            first = edge[k].top;
        }
        if (edge[k].last > end) {
            end = edge[k].last;
        }
    }
    for (y = first; y < end; y++) {
        unsigned used = 0, lo, hi;
        for (k = 0; k < count; k++) {
            if (edge[k].top == y) {
                ++edge[k].on;
            }
        }
        for (k = 0; k < count; k++) {
            if (!edge[k].on) {
                continue;
            }
            if (used < 3) {
                at[used] = edge[k].x;
            }
            ++used;
            edge[k].x = (uint16_t)(edge[k].x + edge[k].slope);
            if ((int8_t)--edge[k].count < 0) {
                edge[k].on = 0;
            }
        }
        lo = at[0] >> 8;
        hi = at[1] >> 8;
        if (lo >= hi) {
            unsigned t = lo;
            lo = hi;
            hi = t;
        }
        if (y >= GAUGE_CROP_Y && y < GAUGE_CROP_Y + 160u) {
            int x1 = (int)lo - GAUGE_CROP_X, x2 = (int)hi + 1 - GAUGE_CROP_X;
            if (x1 < 0) {
                x1 = 0;
            }
            if (x2 > 240) {
                x2 = 240;
            }
            unsigned g = y - GAUGE_CROP_Y;
            rows[g][8] = x1 < x2 ? (uint32_t)(x1 << 8 | x2) : 0;
            if (g == 159) {
                rows[160][8] = rows[159][8];
            }
        }
    }
}

/* C2:0D08's OAM for the gauge's records, in screen pixels. The gauge's
   OBSEL ($03) makes a record's pieces 8x8, or 16x16 when +11 bit 6 sets
   the large size: half the world's sizes. */
static unsigned gauge_sprites(const WorldAmbient *a)
{
    unsigned i, k, n = 0;
    for (i = 0; i < a->sprite_count && n < 128; i++) {
        const WorldAmbientSprite *s = a->sprites + i;
        unsigned at = (unsigned)s->descriptor - 0xE000u;
        const uint8_t *d;
        if (s->descriptor < 0xE000 || at >= 0x2000) {
            continue;
        }
        d = ct_world_anim_bank + at;
        if (at + 1 + d[0] * 4u > 0x2000) {
            continue;
        }
        for (k = 0; k < d[0]; k++) {
            const uint8_t *q = d + 1 + k * 4;
            unsigned word = (unsigned)(q[2] | q[3] << 8) + (s->tile_offset & 0x3FFFu);
            unsigned row = ((s->attr >> 1) & 7) | ((word >> 9) & 7);
            unsigned priority = ((s->attr >> 4) & 3) | ((word >> 12) & 3);
            unsigned large = (s->tile_offset & 0x4000) != 0, span = large ? 16 : 8;
            int x = s->x + (int8_t)q[0] - GAUGE_CROP_X, y = s->y + (int8_t)q[1] - GAUGE_CROP_Y;
            uint16_t *e = oam_sorted + n * 4;
            if (n >= 128 || x >= 240 || y >= 160 || x + (int)span <= 0 || y + (int)span <= 0) {
                continue;
            }
            e[0] = (uint16_t)(y & 255);
            e[1] = (uint16_t)((x & 511) | large << 14 | ((word >> 14) & 1u) << 12 |
                              ((word >> 15) & 1u) << 13);
            e[2] = (uint16_t)(gauge_obj_tile(word & 511u) |
                              (priority ? GAUGE_OBJ_PRIORITY : GAUGE_OBJ_UNDER_PLANE) << 10 |
                              row << 12);
            e[3] = 0;
            ++n;
        }
    }
    return n;
}

static __attribute__((noinline)) void gauge_frame(WorldState *w)
{
    const WorldAmbient *a = &w->ambient;
    unsigned i, brightness = world_ambient_brightness(a), count;
    uint32_t (*rows)[CT_GATE_WORDS];
    field_rgb_loaded = 0;
    if (vram_mode != VRAM_GAUGE) {
        gauge_load_vram();
        vram_mode = VRAM_GAUGE;
        loaded = 0;
        last_menu = 0xff;
    }
    gauge_palettes(a, brightness);
    gate_page ^= 1;
    rows = gate_lines[gate_page];
    for (i = 0; i < CT_GATE_LINES; i++) {
        gauge_plane_line(rows[i], world_ambient_gauge_swirl(a), GAUGE_CROP_Y + (i < 160 ? i : 159));
    }
    gauge_needle_window(world_ambient_gauge_needle(a), rows);
    count = gauge_sprites(a);
    buttons_tick(w->previous_keys);
    count = gauge_control_sprites(count, world_ambient_gauge_offers_visit(a));
    for (i = count; i < 128; i++) {
        oam_sorted[i * 4] = 0x0200;
    }
    platform_queue_copy(oam_sorted, (volatile void *)0x07000000, sizeof oam_sorted / 4);
    g_video.dispcnt = brightness ? GAUGE_DISPCNT : 0;
    g_video.bgcnt[0] = GAUGE_FILL_CNT;
    g_video.bgcnt[1] = g_video.bgcnt[3] = 0;
    g_video.bgcnt[2] = GAUGE_PLANE_CNT;
    for (i = 0; i < 4; i++) {
        g_video.scroll[i][0] = g_video.scroll[i][1] = 0;
    }
    g_video.win0h = 0;
    g_video.win0v = 160;
    g_video.winin = GAUGE_WININ;
    g_video.winout = GAUGE_WINOUT;
    g_video.bldcnt = GAUGE_BLDCNT;
    g_video.bldalpha = GAUGE_BLDALPHA;
    g_video.bldy = 0;
    g_video.affine_window = brightness ? rows[0] : 0;
    g_render_profile[7] = brightness;
    g_debug[16] = 0;
}
