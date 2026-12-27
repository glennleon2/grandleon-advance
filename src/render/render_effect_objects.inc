/* Battle effect sprites, and the field layers effects borrow. Part of render.c. */

static __attribute__((noinline)) int fx_active(const WorldState *w)
{
    const CtBattleScript *s = &w->battle.script;
    return w->battle.phase && w->battle.action && w->battle.choreographed == 2 && s->on &&
           s->fx_packet != 0xFF;
}

/* The pool entry a code was last seen in, by its low bits: a frame's cells look up the
   same few codes many times, and the scan over every entry is most of their cost. */
enum { FX_CELL_CODES = 512 };

static uint8_t fx_cell_hint[FX_CELL_CODES];

static int fx_cell(const CtBattleScript *s, unsigned code)
{
    uint32_t key =
        0x40000000u | (uint32_t)s->sheets[0] << 18 | (uint32_t)s->sheets[1] << 10 | (code & 0x3FF);
    unsigned k;
    int fresh, base = obj_reserve(key, 4, fx_cell_hint + (code & (FX_CELL_CODES - 1)), &fresh);
    if (base < 0 || !fresh) {
        return base;
    }

    enum { FIRST_FX_TILE = 0xC0, FX_SHEET_TILES = 32, FX_FIRST_GROUP = 128, FX_TILE_COUNT = 192 };

    unsigned first_sheet = s->sheets[0];
    unsigned second_sheet = s->sheets[1] - FX_FIRST_GROUP / FX_SHEET_TILES;
    for (k = 0; k < 4;) {
        unsigned at = code - FIRST_FX_TILE + (k & 1) + (k >> 1) * 16;
        if (at >= FX_TILE_COUNT) {
            ++k;
            continue;
        }
        unsigned sheet = (at < FX_FIRST_GROUP ? first_sheet : second_sheet) + at / FX_SHEET_TILES;
        unsigned column = at & (FX_SHEET_TILES - 1);
        const uint16_t *tiles = ct_battle_fx_sheet_tiles[sheet & 255] + column;
        volatile void *target = OBJ_TILES + (base + k) * 32;
        /* Each cell row uses adjacent source entries unless it crosses a sheet. */
        if (!(k & 1) && column + 1 < FX_SHEET_TILES) {
            platform_queue_tiles(tiles, ct_battle_fx_tile_pool[0], target, 2);
            k += 2;
        } else {
            platform_queue_copy(ct_battle_fx_tile_pool[*tiles], target, 8);
            ++k;
        }
    }
    ++obj_uploads;
    return base;
}

static int stage_flame_spot(int *x, int *y);
static void stage_place_fx(const WorldState *w, unsigned index, int box_x, int box_y, int *x,
                           int *y);
static int stage_ghost(unsigned o, const WorldState *w, int *x, int *y, int box_x, int box_y);
static uint8_t stage_ghost_age[CT_SCRIPT_OBJECTS], stage_geyser;

/* What the stage last did with each effect object: the stage frame it was drawn in, its
   arena place, the shift from there to its drawn place, and its root: the arena place of the
   flame it appeared on, or else of its centre at the foot of the column it is rising in
   (stage_place_fx). */
typedef struct {
    int16_t x, y, dx, dy, root_x, root_y;
    uint16_t frame;
    uint8_t on_flame;
} StageFxShift;

static StageFxShift stage_fx_shift[CT_SCRIPT_OBJECTS];
static uint16_t stage_fx_frame;

/* Geyser's ghosts: the flame each holds (STAGE_GHOST_NONE: not drawn) and its path's y then. */
enum { STAGE_GHOST_NONE = 0xFF };

static uint8_t stage_ghost_flame[CT_SCRIPT_OBJECTS];
static int16_t stage_ghost_y0[CT_SCRIPT_OBJECTS];
/* This fight's Geyser on the stage: window 1 becomes a cylinder standing on the floor
   disc, its sides on the disc's left and right edges and its foot the disc's front edge
   in perspective, grown with the program's radius (0..64). Replaces window 1's spans.
   The disc's edges are projected again only when the camera moves, and the foot's curve
   is a quarter-circle table (256 * sqrt(1 - (t/64)^2)) walked a line at a time, not a
   root and a division per line. */
static const uint8_t stage_quarter_circle[65] = {
    255, 255, 255, 255, 255, 255, 255, 254, 254, 253, 253, 252, 251, 251, 250, 249, 248,
    247, 246, 244, 243, 242, 240, 239, 237, 236, 234, 232, 230, 228, 226, 224, 222, 219,
    217, 214, 212, 209, 206, 203, 200, 197, 193, 190, 186, 182, 178, 174, 169, 165, 160,
    155, 149, 143, 137, 131, 124, 116, 108, 99,  89,  77,  63,  45,  0};

static inline __attribute__((always_inline)) uint32_t stage_window_span(int cx, int half)
{
    int l = cx - half, r = cx + half + 1;
    if (l < 0) {
        l = 0;
    }
    if (r > 240) {
        r = 240;
    }
    return l < r ? (uint32_t)((l << 8) | r) : 0;
}

/* keep: the bits of each line word the cylinder leaves alone (window 2's span), or 0 when
   window 2 is unused and the cylinder writes whole lines. */
static unsigned fx_win_page;
/* The inactive window page can keep a whole cylinder at the same radius.
   Zero is invalid. Other window effects invalidate the page they write. */
static uint8_t stage_geyser_radii[2];
static uint8_t stage_geyser_projected; /* cleared whenever the camera moves (stage_registers) */

static __attribute__((target("arm"), noinline, optimize("O2"))) void
stage_geyser_window(uint32_t *row, uint32_t *lines, unsigned radius, uint32_t keep)
{
    static int16_t projected[4];
    int cx, cy, a, b, i;
    { /* The disc's edges move only with the camera. */
        const CtStageCamera *c = &stage_camera;
        if (!stage_geyser_projected || c->moved) {
            int lx, ly, rx, ry, fx, fy;
            (void)stage_project_disc(c, -STAGE_DISC / 2, 0, &lx, &ly);
            (void)stage_project_disc(c, STAGE_DISC / 2, 0, &rx, &ry);
            (void)stage_project_disc(c, 0, 0, &cx, &cy);
            (void)stage_project_disc(c, 0, STAGE_DISC / 2, &fx, &fy);
            projected[0] = (int16_t)((lx + rx) / 2);
            projected[1] = (int16_t)cy;
            projected[2] = (int16_t)((rx - lx) / 2);
            projected[3] = (int16_t)(fy - cy);
            stage_geyser_projected = 1;
            stage_geyser_radii[0] = stage_geyser_radii[1] = 0;
        }
    }
    if (radius > 64) {
        radius = 64;
    }
    cx = projected[0];
    cy = projected[1];
    a = projected[2] * (int)radius / 64;
    b = projected[3] * (int)radius / 64;
    { /* Three runs: the column (to the disc's centre row), the foot's curve, nothing. */
        uint32_t side = stage_window_span(cx, a), *to = lines;
        unsigned step = b > 0 ? (64u << 16) / (unsigned)b : 0, at = 0;
        int top = a > 0 ? (cy < BATTLE_FIELD_H - 1 ? cy : BATTLE_FIELD_H - 1) : -1,
            foot = a > 0 && b > 0 ? cy + b - 1 : top, n;
        if (foot > BATTLE_FIELD_H - 1) {
            foot = BATTLE_FIELD_H - 1;
        }
        row[16] = (row[16] & keep) | (top >= 0 ? side : 0);
        if (!keep) {
            unsigned radius_key = radius + 1;
            if (stage_geyser_radii[fx_win_page] == radius_key) {
                return;
            }
            stage_geyser_radii[fx_win_page] = (uint8_t)radius_key;
        }
        i = 1;
        if (top > 0 && !keep) {
            platform_fill32(side, to, (unsigned)top);
            i += top;
            to += top;
        } else {
            for (; i <= top; ++i, ++to) {
                *to = (*to & keep) | side;
            }
        }
        for (n = i > cy ? i - cy : 1, at = (unsigned)(n - 1) * step; i <= foot; i++, n++, to++) {
            at += step;
            *to =
                (*to & keep) |
                stage_window_span(
                    cx, (a * (int)stage_quarter_circle[at >> 16 > 64 ? 64 : at >> 16] + 128) >> 8);
        }
        if (i < 161 && !keep) {
            platform_fill32(0, to, (unsigned)(161 - i));
        } else {
            for (; i < 161; ++i, ++to) {
                *to &= keep;
            }
        }
    }
}

/* An effect object's actor tag: its SNES priority, and whether its OBJ palette (0-3)
   keeps it out of colour math. */
enum { FX_OBJ_TAG = 0xF0, FX_OBJ_UNLIT = 4 };

static __attribute__((noinline)) void draw_fx_cells(const CtBattleScript *script,
                                                    const uint8_t *cells, unsigned count,
                                                    int origin_x, int origin_y, unsigned attributes)
{
    for (unsigned cell = 0; cell < count; ++cell, cells += 4) {
        unsigned attr = (cells[3] & 0xcf) | attributes;
        int tile = fx_cell(script, cells[2] | (attr & 1) << 8);
        if (tile < 0) {
            break;
        }
        unsigned first = oam_count;
        unsigned tag = FX_OBJ_TAG | (attr >> 4 & 3) | (attr & 8 ? 0 : FX_OBJ_UNLIT);
        oam_add(origin_x + (int8_t)cells[0], origin_y + (int8_t)cells[1], 1, (unsigned)tile, 1, 15,
                tag, 0, 0);
        if (oam_count != first) {
            oam[first * 4 + 1] |=
                (uint16_t)((attr & 0x40 ? 0x1000 : 0) | (attr & 0x80 ? 0x2000 : 0));
        }
    }
}

/* CD/2BFC draws the frame at $4500 from the effect program's second slot. */
static void frog_effect_objects(const WorldState *w, const CtBattleFxPacket *packet)
{
    const CtBattleScript *script = &w->battle.script;
    const CtProgramSlot *slot = &script->program.slot[CT_PROGRAM_FROG_OBJ_SLOT];
    int x = w->battle.arena_x - w->camera_x + slot->anchor_x + slot->ofs_x;
    int y = w->battle.arena_y - w->camera_y + slot->anchor_y + slot->ofs_y;

    enum { FROG_OBJ_FRAME = 0, FROG_OBJ_PRIORITY = 0x30 };

    draw_fx_cells(script, ct_battle_fx_cells[packet->first + packet->start[FROG_OBJ_FRAME]],
                  packet->count[FROG_OBJ_FRAME], x, y, FROG_OBJ_PRIORITY);
}

/* Cell offsets are immutable within an effect packet. Repeated objects and
   later visits to the same frame share its centre instead of scanning its
   cells again. Actor positions and projection remain live. */
static int16_t fx_frame_centres[32][2];
static uint32_t fx_frame_centres_valid;
static uint8_t fx_frame_centres_packet;

static __attribute__((noinline, optimize("O2"))) void
fx_frame_centre(unsigned packet, unsigned frame, const uint8_t *cells, unsigned count, int *x,
                int *y)
{
    enum { SINGLE_CELL_FRAME = 0x20, EFFECT_CELL_SIZE = 16 };

    if (frame & SINGLE_CELL_FRAME) {
        *x = EFFECT_CELL_SIZE / 2;
        *y = EFFECT_CELL_SIZE / 2;
        return;
    }
    if (packet != fx_frame_centres_packet) {
        fx_frame_centres_packet = (uint8_t)packet;
        fx_frame_centres_valid = 0;
    }
    if (!(fx_frame_centres_valid & (1u << frame))) {
        int left = 127, top = 127, right = -128, bottom = -128;
        for (unsigned cell = 0; cell < count; cell++) {
            int cell_x = (int8_t)cells[cell * 4];
            int cell_y = (int8_t)cells[cell * 4 + 1];
            if (cell_x < left) {
                left = cell_x;
            }
            if (cell_y < top) {
                top = cell_y;
            }
            if (cell_x + EFFECT_CELL_SIZE > right) {
                right = cell_x + EFFECT_CELL_SIZE;
            }
            if (cell_y + EFFECT_CELL_SIZE > bottom) {
                bottom = cell_y + EFFECT_CELL_SIZE;
            }
        }
        fx_frame_centres[frame][0] = (int16_t)((left + right) / 2);
        fx_frame_centres[frame][1] = (int16_t)((top + bottom) / 2);
        fx_frame_centres_valid |= 1u << frame;
    }
    *x = fx_frame_centres[frame][0];
    *y = fx_frame_centres[frame][1];
}

static inline __attribute__((always_inline)) void battle_script_effects_body(const WorldState *w,
                                                                             unsigned front)
{
    const CtBattle *b = &w->battle;
    const CtBattleScript *s = &b->script;
    const CtBattleFxPacket *pk;
    int o;
    if (!fx_active(w) || s->show) {
        return;
    }
    pk = ct_battle_fx_packets + s->fx_packet;
    if (effect_palette != 4 || fx_palette_rev != s->fx_palette_rev) {
        memcpy(palette + 256 + 15 * 16, s->fx_palette, 32);
        palette_dirty = 1;
        effect_palette = 4;
        fx_palette_rev = s->fx_palette_rev;
    }
    if (front && s->program.frog_objects) {
        frog_effect_objects(w, pk);
    }
    for (o = 0; o < CT_SCRIPT_OBJECTS; o++) {
        const CtScriptObject *e = s->object + o;
        unsigned f = e->frame & 0x3F, n;
        const uint8_t *cell;
        uint8_t one[4];
        if (!e->visible || !e->dwell || e->attach == 0xFF) {
            stage_ghost_age[o] = 0;
            continue;
        }
        if ((e->place != 0x40) != (front != 0)) {
            continue;
        }
        /* A Geyser ghost with no flame of its own is not drawn: nothing to work out. */
        if (stage_on && stage_geyser && stage_ghost_age[o] &&
            stage_ghost_flame[o] == STAGE_GHOST_NONE) {
            continue;
        }
        if (f & 0x20) { /* C1/48B3: one-cell frames, D1:50A2 */
            unsigned i = f & 15;
            one[0] = one[1] = 0;
            one[2] = ct_battle_bank_d1[0x50A2 + i * 6];
            one[3] = ct_battle_bank_d1[0x50A3 + i * 6];
            cell = one;
            n = 1;
        } else {
            if (f >= pk->frames) {
                continue;
            }
            cell = ct_battle_fx_cells[pk->first + pk->start[f]];
            n = pk->count[f];
        }
        /* The frame's cells as a box: a 16x16 OBJ each, at its offset from the origin. Its
           centre is what the stage places: on a combatant, or for Geyser on a flame. */
        int box_x = 0, box_y = 0;
        if (stage_on && n) {
            if (n == 1) {
                box_x = (int8_t)cell[0] + 8;
                box_y = (int8_t)cell[1] + 8;
            } else {
                fx_frame_centre(s->fx_packet, f, cell, n, &box_x, &box_y);
            }
        }
        /* The sprite stays rigid: the stage projects one point for all its cells. That is
           the box's centre, so a large frame is placed by the combatant it covers rather
           than the one nearest its corner; Water's 64x64 burst on Magus, whose corner lies
           beyond his reach in the flat arena, otherwise fell on Crono below him. */
        int ox = b->arena_x + (int16_t)(e->x + e->dx), oy = b->arena_y + (int16_t)(e->y + e->dy);
        if (stage_on && stage_geyser && n) {
            /* A ghost is placed by its flame and its path's own vertical motion, so it is
               projected only to choose the flame. */
            if (!stage_ghost((unsigned)o, w, &ox, &oy, box_x, box_y)) {
                stage_ghost_age[o] = 1;
                continue;
            }
        } else if (!stage_on) {
            field_to_screen(w, &ox, &oy);
        } else {
            stage_place_fx(w, (unsigned)o, box_x, box_y, &ox, &oy);
        }
        unsigned first_cell = oam_count;
        draw_fx_cells(s, cell, n, ox, oy, e->attr);
        for (; !stage_on && first_cell < oam_count; first_cell++) {
            oam_info[first_cell].mx = e->attach; /* fx_obj_order's owner */
        }
        if (stage_on && stage_geyser) {
            stage_ghost_age[o] = 1;
        }
    }
}

/* Every fight's copy, from the cartridge, and the stage's, from its IWRAM bank. */
static __attribute__((noinline)) void battle_script_effects(const WorldState *w, unsigned front)
{
    battle_script_effects_body(w, front);
}

static STAGE_HOT void battle_script_effects_stage(const WorldState *w, unsigned front)
{
    battle_script_effects_body(w, front);
}

/* The effect programs' BG3 layer (CD/0F8F-1003's load, CD/0607's block
   uploads, CD/06B4's scroll), shown on the arena's front GBA layer while the
   program's TM has BG3. The four 2bpp sheets (CD/11E4: CF:8000 + X*64 words
   over CF:0000's tiles) go to char block 2 as 4bpp twice: tiles 0-255 with
   SNES palette 6 at nibbles 8-11 and 256-511 with palette 7 at 12-15 of GBA
   BG palette 1, so CGRAM 24-31 keep their places. Its 32 x 32 map of 16x16
   tiles is a 64 x 64 map of 8x8 ones in screen blocks 24-27, a quadrant each. */
enum { FX_BG_SCREEN = 24 };

#define FX_BG_CHARS ((volatile uint32_t *)0x06008000u)
static uint16_t fx_bg_key = 0xffff, fx_bg_frames;
static uint8_t fx_bg_host = 0xff;
static CtTint fx_tint;
static uint8_t fx_tint_on, fx_tint_targets, fx_tint_layer, fx_tint_layer_shown;
static uint8_t fx_tint_tile_valid;
/* field_tint_window: the tint layer shows a field FE/FF97 colour window, not a
   battle program's. fx_tint_blend: the layer's colour and BLDALPHA. */
static uint8_t field_tint_window;
static CtTintLayer fx_tint_blend;

/* A windowed tint is a real layer, exact and clipped by the same windows:
   GBA BG3 is one solid colour (CGRAM 23) and blending it at 16/16 adds channel
   by channel, saturating, as the SNES does; 8/8 is the half form. A four-layer
   arena lends its front layer while the tint shows, as it does for BG3, with the
   map in screen 15 above the arena's tiles when they leave it free. Subtraction
   blends a fitted colour at a fitted EVB (color_tint_layer), which keeps the hue
   that BLDY loses. */
enum { FX_TINT_COLOUR = 23, FX_TINT_TILE = 511 };

/* An effect (its BG3, or a windowed tint) borrows a whole GBA layer. The lent
   layer's field cells are kept by merging them into a receiving field layer
   (fx_field_loans), through a spare screen block. The receiver must draw at the same
   priority and scroll with it, with no other layer of that priority between them, so
   every cell keeps its place against the actors and the other layers, as on the SNES,
   where the effect leaves the field's layers alone. Where both fill a cell, a
   composite tile holds the front cell's pixels over the back's. The layer and
   receiver that leave fewest cells to chance are chosen; a layer with no receiver
   loses its cells while the effect runs. Cells are counted over the visible part of
   each ring, once, as a loan starts. */
enum { FX_NO_LAYER = 0xff };

typedef struct FxLoan {
    uint8_t host, receiver, valid, page, screen;
    uint8_t exact;
    uint8_t row, column; /* The next map cell to merge; row FX_LOAN_MAP_ROWS when built. */
    uint8_t sent;        /* The map built is the one in the screen block. */
    uint8_t ranked;      /* least_rank is settled for this view. */
    uint16_t least_rank; /* Pairs ranked below this get no composite (fx_loan_rank). */
    const CtGbaScene *video;
    uint32_t revision;
    /* What a pan has uncovered in the merged rows: whole rows, and columns of others. */
    uint32_t again, again_in, again_columns;
    int bounds[8];
} FxLoan;

static FxLoan fx_loans[2] = {{.host = FX_NO_LAYER, .receiver = FX_NO_LAYER},
                             {.host = FX_NO_LAYER, .receiver = FX_NO_LAYER}};

/* The composite tiles of both loans, from the field's last tile up. Slot k is tile
   base + k. A pair's composite is the same whichever loan asks, so they share one. */
enum {
    FX_POOL_TILES = 128,
    FX_POOL_CHAINS = 64,
    FX_POOL_END = 0xff,
    FX_WORD_BITS = 32,
    FX_BG_TILES = 1024
};

typedef struct FxPool {
    uint32_t key[FX_POOL_TILES]; /* front << 16 | back */
    uint32_t source_tiles[FX_BG_TILES / FX_WORD_BITS];
    uint32_t stale[FX_POOL_TILES / FX_WORD_BITS];   /* A source tile changed: draw again now, */
    uint32_t pending[FX_POOL_TILES / FX_WORD_BITS]; /* or once this frame's uploads have landed. */
    const CtGbaScene *video;
    uint16_t base, limit;
    uint8_t row[FX_POOL_TILES];
    uint8_t next[FX_POOL_TILES], chain[FX_POOL_CHAINS];
    uint8_t count, spent;
    uint8_t redraw; /* Some tile is stale or pending. */
    uint8_t panned; /* It holds composites of views the camera has left. */
} FxPool;

static FxPool fx_pool;

enum { FX_LOAN_BG3, FX_LOAN_TINT };

enum { FX_FIELD_LAYERS = 4, FX_COUNT_COLUMNS = FX_FIELD_LAYERS + 1 };

/* The occupied visible cells of each ring row: even columns in the low half of the word,
   odd ones in the high half, as fx_row_cells packs them (fx_cell_column). */
static uint32_t fx_cell_bits[FX_FIELD_LAYERS][32];
static unsigned fx_cell_column(unsigned bit)
{
    return (bit & 15) * 2 + (bit >> 4);
}

static uint16_t fx_cell_counts[FX_FIELD_LAYERS][FX_COUNT_COLUMNS];
static uint32_t fx_cell_counts_valid, fx_cell_stamp;
static const CtGbaScene *fx_cell_video;
static const CtGbaBg *fx_cell_layers;
static uint8_t fx_cell_layer_count;
static int fx_cell_bounds[4][4];

/* What the loans being prepared were planned for (fx_prepare_loans). */
enum { FX_LOAN_PLAN_NONE = 0xffff };

static uint16_t fx_loan_plan_effect = FX_LOAN_PLAN_NONE;
static uint8_t fx_loan_plan_wait, fx_loan_plan_done, fx_loan_plan_shown;
static uint32_t fx_loan_plan_revision;
static int16_t fx_loan_plan_camera[2];

/* The occupied cells of a ring row, in fx_cell_bits' order. A ten-bit tile index is nonzero
   exactly when adding 1023 sets bit ten, and both halfword lanes stay below 2048. Each word
   enters at bits 15 and 31 and moves down one place for every word after it. */
static inline __attribute__((always_inline)) uint32_t fx_row_cells(const volatile uint32_t *entries)
{
    const uint32_t indices = 0x03FF03FFu, carries = 0x04000400u;
    const volatile uint32_t *end = entries + 16;
    uint32_t occupied = 0;

    do {
        uint32_t present = ((*entries++ & indices) + indices) & carries;
        occupied = present << 5 | occupied >> 1;
    } while (entries != end);
    return occupied;
}

static void fx_cell_bounds_note(unsigned layer)
{
    fx_cell_bounds[layer][0] = drawn_x0[layer];
    fx_cell_bounds[layer][1] = drawn_y0[layer];
    fx_cell_bounds[layer][2] = drawn_x1[layer];
    fx_cell_bounds[layer][3] = drawn_y1[layer];
}

/* The ring columns under map columns from..to, in fx_cell_bits' order. */
static inline __attribute__((always_inline)) uint32_t fx_cell_columns(int from, int to)
{
    uint32_t columns = 0;

    for (int column = from; column < to; column++) {
        columns |= 1u << (((unsigned)column >> 1 & 15) | ((unsigned)column & 1) << 4);
    }
    return columns;
}

static __attribute__((section(".work_render"), target("arm"), noinline)) void
fx_layer_cells_fill(void)
{
    /* Separate loan screens leave the field rings intact. Their occupancy
       changes only with the map revision or the visible ring bounds. */
    for (unsigned layer = 0; layer < layer_count; layer++) {
        const volatile uint32_t *map = (const volatile uint32_t *)field_screen(layer);
        uint32_t columns = fx_cell_columns(drawn_x0[layer], drawn_x1[layer]);
        memset(fx_cell_bits[layer], 0, sizeof(fx_cell_bits[layer]));
        for (int row = drawn_y0[layer]; row < drawn_y1[layer]; row++) {
            unsigned ring_row = (unsigned)row & 31;
            fx_cell_bits[layer][ring_row] = fx_row_cells(map + ring_row * 16) & columns;
        }
    }
    fx_cell_counts_valid = 0;
    for (unsigned layer = 0; layer < layer_count; layer++) {
        fx_cell_bounds_note(layer);
    }
    fx_cell_stamp = drawn_revision;
    fx_cell_video = video;
    fx_cell_layers = field_layers;
    fx_cell_layer_count = layer_count;
}

/* The occupied cells of map columns from..to in one ring row, in fx_cell_bits' order. */
static uint32_t fx_column_cells(const volatile uint16_t *entries, int from, int to)
{
    enum { TILE_INDEX = 0x3ff };
    uint32_t occupied = 0;

    for (int column = from; column < to; column++) {
        if (entries[(unsigned)column & 31] & TILE_INDEX) {
            occupied |= fx_cell_columns(column, column + 1);
        }
    }
    return occupied;
}

/* A pan keeps the cells still in view and reads only the uncovered ones. Returns 0 where
   none stay, or where the view is wide enough to show a ring column twice. */
static int fx_layer_cells_pan(unsigned layer)
{
    enum { RING_CELLS = 32 };
    const int *was = fx_cell_bounds[layer];
    int x0 = drawn_x0[layer], y0 = drawn_y0[layer], x1 = drawn_x1[layer], y1 = drawn_y1[layer];
    int left = x0 > was[0] ? x0 : was[0], right = x1 < was[2] ? x1 : was[2];
    const volatile uint16_t *map = field_screen(layer);
    uint32_t kept = fx_cell_columns(left, right), columns = fx_cell_columns(x0, x1);

    if (left >= right || was[1] >= y1 || was[3] <= y0 || x1 - x0 > RING_CELLS ||
        was[2] - was[0] > RING_CELLS) {
        return 0;
    }
    for (int row = was[1]; row < was[3]; row++) {
        if (row < y0 || row >= y1) {
            fx_cell_bits[layer][(unsigned)row & 31] = 0;
        }
    }
    for (int row = y0; row < y1; row++) {
        const volatile uint16_t *entries = map + ((unsigned)row & 31) * RING_CELLS;
        uint32_t *bits = &fx_cell_bits[layer][(unsigned)row & 31];
        if (row < was[1] || row >= was[3]) {
            *bits = fx_row_cells((const volatile uint32_t *)entries) & columns;
        } else if (kept != columns) {
            *bits = (*bits & kept) | fx_column_cells(entries, x0, left) |
                    fx_column_cells(entries, right, x1);
        }
    }
    fx_cell_bounds_note(layer);
    fx_cell_counts_valid = 0;
    return 1;
}

static int fx_cell_bounds_current(unsigned layer)
{
    return fx_cell_bounds[layer][0] == drawn_x0[layer] &&
           fx_cell_bounds[layer][1] == drawn_y0[layer] &&
           fx_cell_bounds[layer][2] == drawn_x1[layer] &&
           fx_cell_bounds[layer][3] == drawn_y1[layer];
}

static void fx_layer_cells(void)
{
    platform_work_bank(PLATFORM_WORK_RENDER);
    if (fx_cell_stamp == drawn_revision && fx_cell_video == video &&
        fx_cell_layers == field_layers && fx_cell_layer_count == layer_count) {
        unsigned layer = 0;
        while (layer < layer_count &&
               (fx_cell_bounds_current(layer) || fx_layer_cells_pan(layer))) {
            ++layer;
        }
        if (layer == layer_count) {
            return;
        }
    }
    fx_layer_cells_fill();
}

/* Visible cells shared by this pair, or all host cells for FX_NO_LAYER. */
static __attribute__((section(".work_render"), target("arm"), noinline)) unsigned
fx_cells_lost(unsigned host, unsigned receiver)
{
    unsigned column = receiver == FX_NO_LAYER ? FX_FIELD_LAYERS : receiver;
    unsigned bit = 1u << (host * FX_COUNT_COLUMNS + column);
    unsigned lost = 0;

    if (fx_cell_counts_valid & bit) {
        return fx_cell_counts[host][column];
    }
    for (unsigned row = 0; row < 32; row++) {
        uint32_t bits = fx_cell_bits[host][row];
        if (receiver != FX_NO_LAYER) {
            bits &= fx_cell_bits[receiver][row];
        }
        if (bits) {
            lost += popcount32(bits);
        }
    }
    fx_cell_counts[host][column] = (uint16_t)lost;
    fx_cell_counts_valid |= bit;
    return lost;
}

/* Each field layer's own scroll this frame, before a loan gives its registers away. */
static uint16_t fx_field_scroll[4][2];

static int fx_same_scroll(unsigned a, unsigned b)
{
    return fx_field_scroll[a][0] == fx_field_scroll[b][0] &&
           fx_field_scroll[a][1] == fx_field_scroll[b][1];
}

static unsigned fx_layer_priority(unsigned layer)
{
    return field_layers[layer].priority & 3u;
}

/* `receiver` can show `host`'s cells exactly where they stood: same priority, same
   scroll, and no other field layer of that priority drawn between the two. */
static int fx_receiver_exact(unsigned host, unsigned receiver, unsigned skip_host)
{
    unsigned priority = fx_layer_priority(host), low = host < receiver ? host : receiver,
             high = host < receiver ? receiver : host, k;
    if (fx_layer_priority(receiver) != priority || !fx_same_scroll(host, receiver)) {
        return 0;
    }
    for (k = low + 1; k < high; k++) {
        if (k != skip_host && fx_layer_priority(k) == priority) {
            return 0;
        }
    }
    return 1;
}

/* A receiver that scrolls with `host`. One at another priority keeps the cells on
   screen but moves them past the actors; it is taken only where no exact one exists
   (12 maps), as cells shown out of place read better than cells gone. */
static int fx_receiver_fits(unsigned host, unsigned receiver, unsigned skip_host, int exact)
{
    return exact ? fx_receiver_exact(host, receiver, skip_host) : fx_same_scroll(host, receiver);
}

/* The layers an effect borrows and their order. Every effect loads at least 50 frames
   before it shows either, time enough to prepare the loans. */
enum {
    FX_USES_BG3 = 1,
    FX_USES_TINT = 2,
    FX_USES_TOGETHER = 4,  /* Both show at once... */
    FX_USES_TINT_FIRST = 8 /* ...or one after the other; the tint leads. */
};

static unsigned fx_effect_layers(const CtBattleProgram *program)
{
    switch (program->fx) {
    case 0x02: /* Lightning II */
    case 0x3F: /* Destruction Rain */
        return FX_USES_BG3 | FX_USES_TINT | FX_USES_TOGETHER | FX_USES_TINT_FIRST;
    case 0x22: /* Electrocute */
    case 0x26: /* Frog Flare */
    case 0x48: /* Megavolt */
        return FX_USES_BG3 | FX_USES_TINT | FX_USES_TOGETHER;
    case 0x1C:
    case 0x57:
        return FX_USES_BG3 | FX_USES_TINT | FX_USES_TINT_FIRST;
    case 0x08:
    case 0x0A: /* Fire Whirl */
    case 0x1A:
    case 0x24:
    case 0x25:
    case 0x59:
    case 0x6B:
        return FX_USES_TINT;
    default:
        return program->bg3 ? FX_USES_BG3 : 0;
    }
}

/* GBA layers an effect can take without moving a cell (field_battle_hidden_layers): they
   hold only the room's SNES BG3 while a fight runs, or the effect has hidden them. */
static uint8_t fx_hidden_layers;

/* The receiver that shares fewest cells with `host`, never another loan's layer:
   an exact one if any, else any that scrolls with it. `*exact` says which. */
static __attribute__((noinline)) unsigned
fx_loan_receiver(unsigned host, unsigned skip_host, unsigned skip_receiver, unsigned *lost,
                 int *exact)
{
    unsigned receiver, best = FX_NO_LAYER, least = fx_cells_lost(host, FX_NO_LAYER);
    int pass;
    for (pass = 1; pass >= 0 && best == FX_NO_LAYER; pass--) {
        for (receiver = 0; receiver < layer_count; receiver++) {
            unsigned n;
            if (receiver == host || receiver == skip_host || receiver == skip_receiver ||
                !fx_receiver_fits(host, receiver, skip_host, pass)) {
                continue;
            }
            n = fx_cells_lost(host, receiver);
            if (n < least || best == FX_NO_LAYER) {
                least = n;
                best = receiver;
            }
        }
        if (exact) {
            *exact = pass;
        }
    }
    if (lost) {
        *lost = least;
    }
    return best;
}

static void fx_loan_end(FxLoan *loan)
{
    loan->host = loan->receiver = FX_NO_LAYER;
    loan->valid = 0;
    loan->row = loan->column = 0;
    loan->again = loan->again_in = loan->again_columns = 0;
    loan->sent = 0;
    loan->ranked = 0;
}

/* The receiver of a loan on screen; one still being prepared holds no layer yet. */
static unsigned fx_loan_receiver_shown(unsigned index)
{
    return fx_loans[index].valid ? fx_loans[index].receiver : FX_NO_LAYER;
}

/* The field layer to lend: one with an exact receiver first, then fewest cells shared
   with its receiver (or, with none, lost), then fewest cells moved. */
static __attribute__((noinline)) unsigned
fx_loan_pick(unsigned skip_host, unsigned skip_receiver)
{
    unsigned host, best = 0, least = 0xffffffffu, fewest = 0xffffffffu;
    int best_exact = -1;
    for (host = 0; host < layer_count; host++) {
        unsigned lost, filled, receiver;
        int exact;
        if (host == skip_host || host == skip_receiver) {
            continue;
        }
        receiver = fx_loan_receiver(host, skip_host, skip_receiver, &lost, &exact);
        exact = receiver != FX_NO_LAYER && exact;
        filled = fx_cells_lost(host, FX_NO_LAYER);
        if (exact > best_exact ||
            (exact == best_exact && (lost < least || (lost == least && filled < fewest)))) {
            best_exact = exact;
            least = lost;
            fewest = filled;
            best = host;
        }
    }
    return best;
}

/* The layers of room_bg3_layers this frame, and whether the running effect's picture
   leaves them alone. */
static uint8_t fx_room_lights, fx_lights_kept;

static unsigned fx_first_light(void)
{
    unsigned layer = 0;

    while (layer < FX_FIELD_LAYERS - 1 && !(fx_room_lights >> layer & 1u)) {
        ++layer;
    }
    return layer;
}

/* The field layer without lights that shares the fewest cells with another showing them
   exactly, or FX_NO_LAYER. */
static __attribute__((noinline)) unsigned fx_loan_pick_beside_lights(void)
{
    unsigned best = FX_NO_LAYER, least = 0xffffffffu;

    fx_layer_cells();
    for (unsigned host = 0; host < layer_count; host++) {
        for (unsigned receiver = 0; receiver < layer_count; receiver++) {
            if (receiver == host || ((fx_hidden_layers >> host | fx_hidden_layers >> receiver) & 1u) ||
                !fx_receiver_exact(host, receiver, FX_NO_LAYER)) {
                continue;
            }
            unsigned lost = fx_cells_lost(host, receiver) * 1024u + fx_cells_lost(host, FX_NO_LAYER);
            if (lost < least) {
                least = lost;
                best = host;
            }
        }
    }
    return best;
}

/* The layer an effect borrows: one the fight already hides costs nothing, since none of
   its cells need to move; otherwise refresh occupancy before fx_loan_pick's choice. An
   effect that keeps the room's lights lends a layer without them if it can. */
static unsigned fx_loan_choose(unsigned skip_host, unsigned skip_receiver)
{
    unsigned layer;
    if (fx_lights_kept) {
        layer = fx_loan_pick_beside_lights();
        if (layer != FX_NO_LAYER) {
            return layer;
        }
    }
    for (layer = 0; layer < layer_count; layer++) {
        if (((fx_hidden_layers >> layer) & 1u) && layer != skip_host && layer != skip_receiver) {
            return layer;
        }
    }
    fx_layer_cells();
    return fx_loan_pick(skip_host, skip_receiver);
}

/* Tiles the field holds from tile 0: its own, and the private slots its tile animations
   write, which can lie above them. A loan's screen blocks and composites start above
   both, so neither overwrites the other. */
static unsigned fx_field_tiles(void)
{
#ifdef CTA_DEVELOPER_MENU
    /* The lab reserves field tiles so effects exercise the paths with fewer free blocks. */
    if (battle_lab_reserved_tiles()) {
        return battle_lab_reserved_tiles();
    }
#endif
    static const CtGbaScene *counted;
    static uint16_t tiles;
    unsigned i, k;
    if (counted != video) {
        counted = video;
        tiles = video->tile_count;
        for (i = 0; i < video->animation_count; i++) {
            const CtGbaAnim *a = video->animations + i;
            for (k = 0; k < a->tile_count; k++) {
                if (a->destinations[k] >= tiles) {
                    tiles = (uint16_t)(a->destinations[k] + 1);
                }
            }
        }
    }
    return tiles;
}

static uint8_t fx_tint_index, fx_tint_screen;

enum {
    FX_TINT_FIELD_SCREEN = 15,
    FX_SCREEN_TILES = 64,
    FX_FIELD_MAP_FIRST = 28,
    FX_FIELD_MAP_WORDS = 512,
    FX_FIELD_MAP_COUNT = 4
};

/* Screen 15 lies over field tiles 960-1023. When the field holds them, the tint's
   map takes the effect BG3's first screen, on a layer the fight already hides, which
   lends no cells. That screen is free while the program shows no BG3 sheets and
   queues no map blocks; battle_script_bg3 still clears it when a program starts,
   so the map is refilled under each new effect key (fx_tint_map_key). */
static uint16_t fx_tint_map_key;
static uint8_t fx_tint_map_screen;
static uint8_t fx_bg_clear_pending;

static int fx_tint_layer_on_bg3_screen(const WorldState *w)
{
    const CtBattleProgram *program = &w->battle.script.program;
    unsigned layer;
    if ((ct_battle_fx_bg3_sheets[program->fx / 8] & (1u << (program->fx & 7))) ||
        program->upload_count || fx_bg_clear_pending) {
        return 0;
    }
    for (layer = 0; layer < layer_count; layer++) {
        if ((fx_hidden_layers >> layer) & 1u) {
            fx_tint_index = (uint8_t)layer;
            fx_tint_screen = FX_BG_SCREEN;
            return 1;
        }
    }
    return 0;
}

static int fx_tint_layer_place(const WorldState *w)
{
    unsigned best;
    /* The stage's BG0 is free unless an effect's BG3 has it. */
    /* Screen 31 is free in the stage, on BG0. When an effect's BG3 has BG0 there is no
       layer left: BG1 holds the statue and the near pillars, which must not vanish. */
    if (stage_on) {
        fx_tint_index = 0;
        fx_tint_screen = 31;
        return fx_bg_host != 0;
    }
    if (layer_count <= 3) {
        fx_tint_index = 3;
        fx_tint_screen = 31;
        return 1;
    }
    if (fx_field_tiles() > FX_TINT_FIELD_SCREEN * FX_SCREEN_TILES) {
        if (fx_tint_layer_on_bg3_screen(w)) {
            return 1;
        }
        if (!w->battle.phase) {
            return 0;
        }
        if (!fx_tint_layer_shown) {
            fx_layer_cells();
        }
        best = fx_tint_layer_shown
                   ? fx_tint_index
                   : fx_loan_choose(fx_bg_host, fx_loan_receiver_shown(FX_LOAN_BG3));
        fx_field_map_borrow(best);
        fx_tint_index = (uint8_t)best;
        fx_tint_screen = (uint8_t)(FX_FIELD_MAP_FIRST + best);
        return 1;
    }
    if (!fx_tint_layer_shown) {
        fx_layer_cells();
    }
    best = fx_tint_layer_shown ? fx_tint_index
                               : fx_loan_choose(fx_bg_host, fx_loan_receiver_shown(FX_LOAN_BG3));
    fx_tint_index = (uint8_t)best;
    fx_tint_screen = FX_TINT_FIELD_SCREEN;
    return 1;
}

static __attribute__((noinline)) void fx_tint_layer_scan(const WorldState *w)
{
    uint16_t colour = fx_tint_blend.solid, want;
    const uint8_t *s = w->events.system;
    fx_field_map_wanted = 0;
    stage_backdrop_tint = 0;
    if (!fx_tint_layer) {
        fx_tint_tile_valid = 0;
    }
    if (!fx_tint_layer && !fx_tint_layer_shown) {
        return;
    }
    want = video ? palette_row_colour(video->palette_rows, FX_TINT_COLOUR) : 0;
    if (fx_tint_layer && !fx_tint_layer_place(w)) {
        fx_tint_layer = 0;
        stage_backdrop_tint = stage_on;
    }
    if (stage_backdrop_tint && palette[0] != colour) {
        palette[0] = colour;
        palette_dirty = 1;
    }
    if (fx_tint_layer) {
        want = colour;
    } else if (s[0x3a00 + FX_TINT_COLOUR / 8] & (1u << (FX_TINT_COLOUR & 7))) {
        want = (uint16_t)(s[0x2200 + FX_TINT_COLOUR * 2] | s[0x2201 + FX_TINT_COLOUR * 2] << 8);
    }
    if (palette[FX_TINT_COLOUR] != want || fx_tint_layer != fx_tint_layer_shown) {
        palette[FX_TINT_COLOUR] = want;
        palette_dirty = 1;
    }
    if (fx_tint_layer && (!fx_tint_layer_shown || fx_tint_map_screen != fx_tint_screen ||
                          (fx_tint_screen == FX_BG_SCREEN && fx_tint_map_key != fx_bg_key))) {
        fx_tint_map_key = fx_bg_key;
        fx_tint_map_screen = fx_tint_screen;
        fx_tint_map_upload(fx_tint_screen);
    }
    fx_tint_layer_shown = fx_tint_layer;
}

static uint8_t fx_bg_serial;

/* Colour math on the lit sprites and no arena layer (CGADSUB 10 or 14): the SNES adds
   either BG3 from the sub screen (Aura Whirl's ripple) or CD/2D4A's bands of COLDATA
   (Aura Beam's rainbow) to them. BG3 holds the picture in both cases. */
static int fx_sprite_glow(const WorldState *w)
{
    enum { ADD_SUBSCREEN = 2, BG3 = 4, MATH_OBJ = 0x10, MATH_OTHERS = 0xA3 };

    const CtBattleProgram *p = &w->battle.script.program;
    if (stage_on || (p->cgadsub & (MATH_OBJ | MATH_OTHERS)) != MATH_OBJ) {
        return 0;
    }
    return p->cgwsel & ADD_SUBSCREEN ? (p->ts & BG3) && !(p->cgadsub & BG3)
                                     : p->band_table && p->ramp_phase < CT_PROGRAM_RAMP_BANDS;
}

/* BG3 on the sub screen that CGWSEL adds to lit BG1/BG2 (Provoke's spotlight, effect 5B). */
static int fx_bg_on_subscreen(const CtBattleProgram *p)
{
    enum { ADD_SUBSCREEN = 2, BG3 = 4, MATH_FIELD = 3, SUBTRACT = 0x80 };

    return (p->cgwsel & ADD_SUBSCREEN) && (p->ts & BG3) && (p->cgadsub & MATH_FIELD) &&
           !(p->cgadsub & SUBTRACT);
}

static __attribute__((noinline)) int fx_bg_visible(const WorldState *w)
{
    const CtBattleProgram *p = &w->battle.script.program;
    return w->battle.phase && w->battle.action && w->battle.choreographed == 2 &&
           w->battle.script.on && p->bg3 &&
           ((p->layers & 4) || fx_sprite_glow(w) || (!stage_on && fx_bg_on_subscreen(p))) &&
           layer_count;
}

/* BGMODE bit 3 clear (op B0): BG3 on the main screen lies behind BG1, BG2 and the sprites. */
static int fx_bg_behind(const WorldState *w)
{
    const CtBattleProgram *p = &w->battle.script.program;
    return !stage_on && p->bg3_low && (p->layers & 4) && !fx_bg_on_subscreen(p);
}

static int fx_bg_in_front(const WorldState *w)
{
    return fx_bg_visible(w) && !fx_bg_behind(w);
}
