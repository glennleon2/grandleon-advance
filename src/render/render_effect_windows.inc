/* Battle effect sprites behind the field, and the effects' windows. Part of render.c. */

/* The eight 4bpp pixels of a row, mirrored. */
static inline __attribute__((always_inline)) uint32_t fx_row_mirrored(uint32_t row)
{
    row = __builtin_bswap32(row);
    return (row >> 4 & 0x0F0F0F0Fu) | (row & 0x0F0F0F0Fu) << 4;
}

/* Bit 0 of each 4bpp pixel that is not transparent. */
static inline __attribute__((always_inline)) uint32_t fx_row_pixels(uint32_t row)
{
    row |= row >> 2;
    row |= row >> 1;
    return row & 0x11111111u;
}

/* Whether an OBJ has a coloured pixel under one of a field cell's: `left`, `top` is the
   cell's corner from the OBJ's. A doubled OBJ is taken as solid. */
static inline __attribute__((always_inline)) int
fx_obj_under_cell(const uint16_t *attr, unsigned entry, unsigned bgcnt, int left, int top)
{
    enum { CELL = 8, FLIP_X = 0x400, FLIP_Y = 0x800, OBJ_FLIP_X = 0x1000, OBJ_FLIP_Y = 0x2000 };

    enum { AFFINE = 0x100, DEEP_COLOUR = 0x80, DEEP_OBJ = 0x2000 };

    const uint32_t *cell =
        (const uint32_t *)(0x06000000u + (bgcnt >> 2 & 3u) * 0x4000u) + (entry & 0x3FF) * CELL;
    if ((attr[0] & (AFFINE | DEEP_OBJ)) || (bgcnt & DEEP_COLOUR)) {
        uint32_t filled = 0;
        for (int row = 0; row < CELL; row++) {
            filled |= cell[row];
        }
        return filled != 0;
    }
    unsigned shape = attr[0] >> 14, size = attr[1] >> 14;
    int width = obj_w[shape][size], height = obj_h[shape][size];
    /* The cell is mirrored in the OBJ's own columns, and shifted across two of its tiles. */
    int mirrored = !(entry & FLIP_X) != !(attr[1] & OBJ_FLIP_X);
    if (attr[1] & OBJ_FLIP_X) {
        left = width - CELL - left;
    }
    int column = left >> 3;
    unsigned shift = (unsigned)(left & 7) * 4;
    int first_tile = column >= 0 && column * CELL < width;
    int second_tile = shift && (column + 1) * CELL < width;
    const uint32_t *tiles =
        (const uint32_t *)0x06010000u + (attr[2] & 0x3FF) * CELL + column * CELL;
    /* Only the rows of the cell that the OBJ reaches. */
    int row = top < 0 ? -top : 0, end = height - top < CELL ? height - top : CELL;
    unsigned cell_flip = entry & FLIP_Y ? CELL - 1 : 0;
    /* Heights are powers of two. */
    int obj_flip = attr[1] & OBJ_FLIP_Y ? height - 1 : 0;
    for (; row < end; row++) {
        uint32_t pixels = cell[(unsigned)row ^ cell_flip];
        if (!pixels) {
            continue;
        }
        int y = (top + row) ^ obj_flip;
        const uint32_t *line = tiles + (y >> 3) * width + (y & 7);
        uint32_t under = first_tile ? line[0] >> shift : 0;
        if (second_tile) {
            under |= line[CELL] << (32 - shift);
        }
        if (under &&
            (fx_row_pixels(under) & fx_row_pixels(mirrored ? fx_row_mirrored(pixels) : pixels))) {
            return 1;
        }
    }
    return 0;
}

/* Whether a field layer drawn in front of this OBJ (a lower priority number; equal
   priority puts the OBJ in front) covers a pixel of it. `skip`: the layer an effect's
   BG3 holds. The tint's own layer is skipped too, and the room's lights kept beside an
   effect: they add to what is under them and hide nothing. */
static inline __attribute__((always_inline)) int fx_obj_behind_field_body(const uint16_t *attr,
                                                                          unsigned skip)
{
    enum {
        DOUBLED = 0x200,
        HIDDEN_MASK = 0x300,
        HIDDEN = 0x200,
        SCREEN_WIDTH = 240,
        SCREEN_HEIGHT = 160
    };

    unsigned shape = attr[0] >> 14, size = attr[1] >> 14;
    unsigned scale = attr[0] & DOUBLED ? 2 : 1, priority = attr[2] >> 10 & 3;
    if (shape == 3 || (attr[0] & HIDDEN_MASK) == HIDDEN) {
        return 0;
    }
    int x = attr[1] & 511, y = attr[0] & 255;
    x -= x >= SCREEN_WIDTH ? 512 : 0;
    y -= y >= SCREEN_HEIGHT ? 256 : 0;
    int width = obj_w[shape][size] * (int)scale, height = obj_h[shape][size] * (int)scale;
    unsigned layers = g_video.dispcnt >> 8 & ((1u << layer_count) - 1);
    if (skip < layer_count) {
        layers &= ~(1u << skip);
    }
    if (fx_tint_layer) {
        layers &= ~(1u << fx_tint_index);
    }
    if (fx_lights_kept) {
        layers &= ~(fx_room_lights & video->bldcnt);
    }
    for (unsigned i = 0; layers; i++, layers >>= 1) {
        unsigned bgcnt = g_video.bgcnt[i];
        if (!(layers & 1u) || (bgcnt & 3) >= priority) {
            continue;
        }
        const uint16_t *map = (const uint16_t *)(0x06000000u + (bgcnt >> 8 & 31) * 0x800u);
        int sx = g_video.scroll[i][0], sy = g_video.scroll[i][1];
        for (int cy = (y + sy) >> 3; cy <= (y + height - 1 + sy) >> 3; cy++) {
            for (int cx = (x + sx) >> 3; cx <= (x + width - 1 + sx) >> 3; cx++) {
                unsigned entry = map[((unsigned)cy & 31) * 32 + ((unsigned)cx & 31)];
                if ((entry & 0x3FF) &&
                    fx_obj_under_cell(attr, entry, bgcnt, cx * 8 - sx - x, cy * 8 - sy - y)) {
                    return 1;
                }
            }
        }
    }
    return 0;
}

static __attribute__((noinline, optimize("O2"), section(".fast_field"), target("arm"))) int
fx_obj_behind_field_fast(const uint16_t *attr, unsigned skip)
{
    return fx_obj_behind_field_body(attr, skip);
}

static __attribute__((noinline)) int fx_obj_behind_field_stage(const uint16_t *attr, unsigned skip)
{
    return fx_obj_behind_field_body(attr, skip);
}

/* The field bank's copy is not loaded while the stage draws. */
static int fx_obj_behind_field(const uint16_t *attr, unsigned skip)
{
    return stage_on ? fx_obj_behind_field_stage(attr, skip) : fx_obj_behind_field_fast(attr, skip);
}

/* The programs' two PPU windows as GBA WIN0 (W1) and WIN1 (W2), streamed
   per line by the HBlank raster. Each GBA region (inside W1, inside W2 only,
   outside) takes the arena, BG3 and colour math by the SNES rules for that
   region (W12SEL/W34SEL/WOBJSEL enables and inversions, WBGLOG/WOBJLOG,
   TMW masks, CGWSEL's colour window). Fixed-colour addition (COLDATA) is
   GBA brightening by its strongest channel, subtraction darkening. */
static uint32_t fx_win_rows[2][VIDEO_RASTER_WORDS], fx_win_lines[2][161];

/* Whether the effect's BG3 has a filled cell under this OBJ's box. An empty 16x16 entry
   is tile EE with its three neighbours. */
static int fx_obj_behind_effect(const uint16_t *obj)
{
    enum {
        EMPTY_TILES = 0xEE,
        SCREEN_CELLS = 32,
        MAP_CELLS = 64,
        MAP_PIXELS = 512,
        SCREEN_WORDS = 1024
    };

    unsigned shape = obj[0] >> 14, size = obj[1] >> 14;
    if (shape == 3) {
        return 0;
    }
    int x = obj[1] & 511, y = obj[0] & 255;
    x -= x >= 240 ? 512 : 0;
    y -= y >= 160 ? 256 : 0;
    unsigned left = (unsigned)(x + g_video.scroll[fx_bg_host][0]) % MAP_PIXELS;
    unsigned top = (unsigned)(y + g_video.scroll[fx_bg_host][1]) % MAP_PIXELS;
    const volatile uint16_t *map = (const volatile uint16_t *)(0x06000000u + FX_BG_SCREEN * 0x800u);
    for (unsigned row = top / 8; row <= (top + obj_h[shape][size] - 1) / 8; row++) {
        for (unsigned column = left / 8; column <= (left + obj_w[shape][size] - 1) / 8; column++) {
            unsigned cell_y = row % MAP_CELLS, cell_x = column % MAP_CELLS;
            unsigned screen = cell_y / SCREEN_CELLS * 2 + cell_x / SCREEN_CELLS;
            unsigned tile = map[screen * SCREEN_WORDS + cell_y % SCREEN_CELLS * SCREEN_CELLS +
                                cell_x % SCREEN_CELLS];
            if ((tile & EMPTY_TILES) != EMPTY_TILES) {
                return 1;
            }
        }
    }
    return 0;
}

static int fx_win_state(unsigned sel, unsigned logic, int t1, int t2)
{
    int en1 = (sel >> 1) & 1, inv1 = sel & 1, en2 = (sel >> 3) & 1, inv2 = (sel >> 2) & 1;
    if (!en1 && !en2) {
        return 0;
    }
    if (en1 && !en2) {
        return inv1 ? !t1 : t1;
    }
    if (!en1 && en2) {
        return inv2 ? !t2 : t2;
    }
    if (inv1) {
        t1 = !t1;
    }
    if (inv2) {
        t2 = !t2;
    }
    switch (logic & 3) {
    case 0:
        return t1 || t2;
    case 1:
        return t1 && t2;
    case 2:
        return t1 != t2;
    default:
        return t1 == t2;
    }
}

/* The window spans, line by line: in IWRAM, as it runs every frame a program draws
   windows. `clip`: the first line no window reaches; the caller clears those after it. */
/* Line 0 and the HBlank lines are contiguous. A line is one read and one write, its four
   edges kept in registers (two-element arrays had gone through the stack; Barrier
   change's fan, an XOR ring, had cost 19,000 cycles a frame), and the lines past the SNES
   screen's 224 are cleared without a test per line. */
static inline __attribute__((always_inline)) void
fx_window_lines_body(const uint8_t (*buf)[4], int ox, int oy, unsigned mode, uint32_t *lines,
                     unsigned clip, const int16_t (*wide)[4])
{
    enum { VIEW_RIGHT = 240, SNES_RIGHT = 255 };

    const uint32_t *edges = (const uint32_t *)(const void *)buf;
    unsigned i, first = oy < 0 ? (unsigned)-oy : 0, last = oy > 224 ? 0 : (unsigned)(224 - oy);
    uint32_t previous_edges = 0, span = 0;

    if (first > clip) {
        first = clip;
    }
    if (last > clip) {
        last = clip;
    }
    if (last < first) {
        last = first;
    }
    for (i = 0; i < first; i++) {
        lines[i] = 0;
    }
    if (first < last) {
        previous_edges = ~edges[first + oy];
    }
    for (; i < last; i++) {
        uint32_t e = edges[i + oy];
        /* Rows with the same edges have the same span, unless the true ends may differ. */
        if (e == previous_edges && !wide) {
            lines[i] = span;
            continue;
        }
        previous_edges = e;
        unsigned l0 = e & 255, r0 = (e >> 8) & 255, l1 = (e >> 16) & 255, r1 = e >> 24;
        int a0 = 0, z0 = 0, a1 = 0, z1 = 0;
        /* An edge at the SNES screen's own edge stays at ours whatever the camera. The
           stage's view runs past the SNES screen: a shape row clamped at its edge (wide,
           battle_window_true_edges) keeps its true end, not the screen's. An empty row
           stays empty even so. */
        if (l0 <= r0) {
            a0 = l0 ? (int)l0 - ox : 0;
            z0 = r0 == SNES_RIGHT ? VIEW_RIGHT : (int)r0 - ox + 1;
            if (wide && wide[i + oy][0] != BATTLE_EDGE_NONE) {
                a0 = wide[i + oy][0] - ox;
                z0 = wide[i + oy][1] - ox + 1;
            }
        }
        if (l1 <= r1) {
            a1 = l1 ? (int)l1 - ox : 0;
            z1 = r1 == SNES_RIGHT ? VIEW_RIGHT : (int)r1 - ox + 1;
            if (wide && wide[i + oy][2] != BATTLE_EDGE_NONE) {
                a1 = wide[i + oy][2] - ox;
                z1 = wide[i + oy][3] - ox + 1;
            }
        }
        if (__builtin_expect(mode == 2, 0)) {
            __asm__ volatile("" : "+r"(a0));
            if (a0 < z0 && a1 < z1 && a0 < z1 && a1 < z0) {
                /* Overlapping: the two ends of the symmetric difference. */
                int s0 = a0 < a1 ? a0 : a1, e0 = a0 < a1 ? a1 : a0;
                int s1 = z0 < z1 ? z0 : z1, e1 = z0 < z1 ? z1 : z0;
                a0 = s0;
                z0 = e0;
                a1 = s1;
                z1 = e1;
            }
        }
        span = 0;
        if (a0 < z0) {
            a0 = a0 < 0 ? 0 : a0;
            z0 = z0 > VIEW_RIGHT ? VIEW_RIGHT : z0;
            span = a0 < z0 ? (uint32_t)(a0 << 8 | z0) : 0;
        }
        if (a1 < z1) {
            a1 = a1 < 0 ? 0 : a1;
            z1 = z1 > VIEW_RIGHT ? VIEW_RIGHT : z1;
            span |= a1 < z1 ? (uint32_t)(a1 << 8 | z1) << 16 : 0;
        }
        if (mode == 1) {
            span = span >> 16 | span << 16;
        }
        lines[i] = span;
    }
    for (; i < clip; i++) {
        lines[i] = 0;
    }
}

static __attribute__((noinline, section(".fast_field"), target("arm"))) void
fx_window_lines(const uint8_t (*buf)[4], int ox, int oy, unsigned mode, uint32_t *lines,
                unsigned clip, const int16_t (*wide)[4])
{
    (void)wide;
    fx_window_lines_body(buf, ox, oy, mode, lines, clip, 0);
}

static __attribute__((noinline, section(".fast_stage"), target("arm"))) void
fx_window_lines_stage(const uint8_t (*buf)[4], int ox, int oy, unsigned mode, uint32_t *lines,
                      unsigned clip, const int16_t (*wide)[4])
{
    fx_window_lines_body(buf, ox, oy, mode, lines, clip, wide);
}

/* 1 when every line's W1 span lies within W2's, 2 when W2 lies within W1, else 0: over
   the SNES lines on screen, [first, last), a line a word, in IWRAM (Thumb: the ARM build
   would fill IWRAM to the byte): it runs every frame a program draws two windows (Dark
   Matter: about 13,000 cycles from ROM). */
static __attribute__((noinline, optimize("O2"), section(".iwram"))) unsigned
fx_window_nesting(const uint8_t (*buf)[4], int first, int last)
{
    const uint32_t *line = (const uint32_t *)(const void *)buf;
    unsigned one_in_two = 1, two_in_one = 1;
    int i;
    for (i = first; i < last && (one_in_two | two_in_one); i++) {
        uint32_t v = line[i];
        unsigned l1 = v & 255, r1 = v >> 8 & 255, l2 = v >> 16 & 255, r2 = v >> 24;
        int on1 = l1 <= r1, on2 = l2 <= r2;
        if (on1 && (!on2 || l1 < l2 || r1 > r2)) {
            one_in_two = 0;
        }
        if (on2 && (!on1 || l2 < l1 || r2 > r1)) {
            two_in_one = 0;
        }
    }
    return one_in_two ? 1 : two_in_one ? 2 : 0;
}

static void stage_effect_window_lines(const CtBattleScript *script, int ox, int oy, unsigned mode,
                                      uint32_t *lines, unsigned clip);
/* window_lines: the line conversion in the caller's own bank (each copy names only its own). */
typedef void FxWindowLines(const uint8_t (*)[4], int, int, unsigned, uint32_t *, unsigned,
                           const int16_t (*)[4]);

/* Window selectors change at program operations. Geometry alone does not
   change which layers each of the four regions permits. */
static __attribute__((noinline)) void
fx_window_flags(const CtBattleProgram *program, unsigned field, unsigned host, unsigned flags[4])
{
    static uint32_t saved_keys[3];
    static unsigned saved_flags[4];
    static uint8_t valid;
    unsigned prevent = (program->cgwsel >> 4) & 3;
    uint32_t keys[3] = {program->w12sel | (uint32_t)program->w34sel << 8 |
                            (uint32_t)program->wobjsel << 16 | (uint32_t)program->wbglog << 24,
                        program->wobjlog | (uint32_t)program->tmw << 8 | prevent << 16 |
                            field << 18 | (uint32_t)(program->layers & 4) << 20 | host << 24,
                        fx_tint_layer | (uint32_t)fx_tint_index << 8 |
                            (uint32_t)stage_backdrop_tint << 16};

    if (valid && saved_keys[0] == keys[0] && saved_keys[1] == keys[1] && saved_keys[2] == keys[2]) {
        memcpy(flags, saved_flags, sizeof(saved_flags));
        return;
    }
    for (unsigned region = 0; region < 4; region++) {
        int in_first = region == 0 || region == 3;
        int in_second = region == 1 || region == 3;
        int color_window =
            fx_win_state(program->wobjsel >> 4, program->wobjlog >> 2, in_first, in_second);
        unsigned layers = 0x10;
        if (!((program->tmw & 1) &&
              fx_win_state(program->w12sel, program->wbglog, in_first, in_second))) {
            layers |= field;
        }
        if (host != 0xff && (program->layers & 4) &&
            !((program->tmw & 4) &&
              fx_win_state(program->w34sel, program->wbglog >> 4, in_first, in_second))) {
            layers |= 1u << host;
        }
        if (!(prevent == 3 || (prevent == 2 && color_window) || (prevent == 1 && !color_window))) {
            layers |= fx_tint_layer ? 0x20u | 1u << fx_tint_index : 0x20u;
        }
        if (stage_backdrop_tint && (layers & 0x20)) {
            layers &= ~field;
        }
        flags[region] = layers;
    }
    memcpy(saved_keys, keys, sizeof(keys));
    memcpy(saved_flags, flags, sizeof(saved_flags));
    valid = 1;
}

/* The reserved tile survives until the effect sheet or the next tint replaces it. */
static __attribute__((noinline)) void fx_tint_tile(void)
{
    if (fx_tint_tile_valid) {
        return;
    }
    volatile uint32_t *tile = FX_BG_CHARS + FX_TINT_TILE * 8;
    for (unsigned i = 0; i < 8; i++) {
        tile[i] = 0x77777777u;
    }
    fx_tint_tile_valid = 1;
}

static inline __attribute__((always_inline)) void
fx_window_registers_body(const WorldState *w, FxWindowLines *window_lines)
{
    const CtBattleScript *sc = &w->battle.script;
    const CtBattleProgram *p = &sc->program;
    unsigned i, host = fx_bg_host, field = 0, flags[4], bg3 = host != 0xff, fix, mode;
    int ox = w->camera_x - w->battle.arena_x - (stage_on ? stage_effect_dx : 0),
        oy = w->camera_y - w->battle.arena_y - (stage_on ? stage_effect_dy : 0);
    uint32_t *row, *lines;
    const uint8_t (*buf)[4];
    if (g_video.raster == fx_win_rows[0] || g_video.raster == fx_win_rows[1]) {
        g_video.raster = 0;
    }
    if (!(w->battle.phase && w->battle.action && w->battle.choreographed == 2 && sc->on &&
          p->windows)) {
        return;
    }
    if (!(p->w12sel | p->w34sel | (p->wobjsel & 0xF0))) {
        return;
    }
    unsigned layers = stage_on ? 4 : layer_count; /* a stage also draws its affine floor */
    for (i = 0; i < layers; i++) {
        if (i != host && !(fx_tint_layer && i == fx_tint_index)) {
            field |= 1u << i;
        }
    }
    fx_window_flags(p, field, host, flags);
    if (stage_backdrop_tint) {
        g_video.bldcnt = (uint16_t)(((p->cgadsub & 0x10) ? 0x10u : 0) |
                                    ((p->cgadsub & 4) && bg3 ? 1u << host : 0) | 0x40 | 0x2000);
        g_video.bldalpha = fx_tint.half ? 0x0808 : 0x1010;
        g_video.bldy = 0;
    }
    if (fx_tint_layer) {
        fx_tint_tile();
        g_video.dispcnt |= (uint16_t)(0x100u << fx_tint_index);
        g_video.bgcnt[fx_tint_index] = (uint16_t)((2u << 2) | ((unsigned)fx_tint_screen << 8));
        g_video.scroll[fx_tint_index][0] = g_video.scroll[fx_tint_index][1] = 0;
        g_video.bldcnt =
            (uint16_t)((1u << fx_tint_index) | 0x40 | ((0x3Fu & ~(1u << fx_tint_index)) << 8));
        g_video.bldalpha = fx_tint_blend.bldalpha;
        g_video.bldy = 0;
    }
    fix = p->fix[0];
    if (p->fix[1] > fix) {
        fix = p->fix[1];
    }
    if (p->fix[2] > fix) {
        fix = p->fix[2];
    }
    if (!fx_tint_on && !fx_tint_layer && !stage_backdrop_tint && !(fx_bg_added(p) && bg3) &&
        (p->cgadsub & 0x27) && fix) {
        unsigned targets = ((p->cgadsub & 3) ? field : 0) |
                           ((p->cgadsub & 4) && bg3 ? 1u << host : 0) | (p->cgadsub & 0x20);
        /* With BG3 off the screen there may be nothing to brighten: the room's own light
           keeps the blend. */
        if (targets) {
            g_video.bldcnt = (uint16_t)(targets | ((p->cgadsub & 0x80) ? 0xC0 : 0x80));
            g_video.bldy = (uint16_t)(fix >> 1);
        }
    }
    /* A stage has no room lights. Its own copy of this code leaves the call out. */
    if (window_lines == fx_window_lines && fx_room_lights) {
        fx_light_windows(p, flags);
    }
    /* The GBA has three regions: WIN0, WIN1 outside WIN0, and outside both. The SNES has
       four, inside both being the fourth. When that one takes W1's flags, WIN0 is W1;
       when it takes W2's, WIN0 is W2. When it takes the outside's (an XOR ring), each
       line's ring is at most two spans, which go to WIN0 and WIN1 with the same flags.
       Otherwise, when one window lies inside the other on every line (Dark Matter's white
       triangle inside its starfield), its own region is empty and it takes inside-both's. */
    if (flags[3] != flags[0] && flags[3] != flags[1] &&
        !(flags[3] == flags[2] && flags[0] == flags[1])) {
        unsigned nest = fx_window_nesting((const uint8_t (*)[4])p->win[p->clock & 1],
                                          oy < 0     ? 0
                                          : oy > 224 ? 224
                                                     : oy,
                                          oy + 161 < 0     ? 0
                                          : oy + 161 > 224 ? 224
                                                           : oy + 161);
        if (nest == 1) {
            flags[0] = flags[3];
        } else if (nest == 2) {
            flags[1] = flags[3];
        }
    }
    mode = flags[3] == flags[0]                           ? 0
           : flags[3] == flags[1]                         ? 1
           : flags[3] == flags[2] && flags[0] == flags[1] ? 2
                                                          : 0;
    if (mode == 1) {
        unsigned t = flags[0];
        flags[0] = flags[1];
        flags[1] = t;
    }
    fx_win_page ^= 1;
    row = fx_win_rows[fx_win_page];
    lines = fx_win_lines[fx_win_page];
    buf = (const uint8_t (*)[4])p->win[p->clock & 1];
    /* Geyser enables only window 1 (for BG3), which the cylinder replaces: with no select
       naming window 2, its spans would go unread, so the cylinder writes whole lines. */
    {
        unsigned whole = stage_on && stage_geyser && mode == 0 &&
                         !((p->w12sel | p->w34sel) & 0x0C) && !(p->wobjsel & 0xC0);
        if (!whole) {
            stage_geyser_radii[fx_win_page] = 0;
        }
        unsigned clip = whole ? 0 : stage_on ? BATTLE_FIELD_H : 161;
        if (window_lines == fx_window_lines_stage && clip) {
            stage_effect_window_lines(sc, ox, oy, mode, lines, clip);
        } else {
            window_lines(buf, ox, oy, mode, lines, clip, 0);
        }
        if (!whole) {
            for (i = clip; i < 161; i++) {
                lines[i] = 0;
            }
        }
        row[16] = lines[0]; /* the stage's HUD strip is outside the arena */
        if (stage_on && stage_geyser && mode == 0) {
            stage_geyser_window(row, lines + 1, p->regs[0] & 0x7F, whole ? 0 : 0xFFFF0000u);
        }
    }
    row[0] = g_video.dispcnt | 0x6000;
    row[1] = 0x0008;
    row[2] = g_video.bgcnt[0] | (uint32_t)g_video.bgcnt[1] << 16;
    row[3] = g_video.bgcnt[2] | (uint32_t)g_video.bgcnt[3] << 16;
    for (i = 0; i < 4; i++) {
        row[4 + i] = g_video.scroll[i][0] | (uint32_t)g_video.scroll[i][1] << 16;
    }
    row[8] = row[12] = 0x00000100;
    row[9] = row[13] = 0x01000000;
    row[10] = row[11] = row[14] = row[15] = 0;
    row[17] = 160u | 160u << 16;
    row[18] =
        flags[0] | (mode == 2 ? flags[0] : flags[1]) << 8 | (uint32_t)flags[2] << 16 | 0x3Fu << 24;
    row[19] = 0; /* all in the OBJ window */
    row[20] = g_video.bldcnt | (uint32_t)g_video.bldalpha << 16;
    row[21] = g_video.bldy;
    g_video.raster = row;
    g_video.raster_lines = lines + 1;
    g_video.raster_first = 16;
    g_video.raster_width = 1;
}

static __attribute__((noinline, optimize("O2"))) void fx_window_registers(const WorldState *w)
{
    fx_window_registers_body(w, fx_window_lines);
}

static __attribute__((section(".fast_stage"), noinline, optimize("O2"))) void
fx_window_registers_stage(const WorldState *w)
{
    fx_window_registers_body(w, fx_window_lines_stage);
}
