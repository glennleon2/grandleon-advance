#pragma GCC optimize("O2")
/* The effect programs' window rasterizer, native: the shapes CT draws its
   beams, bolts, cones and rings with, as per-line spans of the two PPU
   windows. Laws from BelthasarProject 9dcdf626 src/battle/battle.c (MIT,
   third_party/belthasar), addresses the cartridge's. The quad (D1/F9AF),
   triangle (CD/367C, CD/3952) and segment (CD/2466) fills follow the ROM's
   8.8 edge walks; the shape placers (CD/35A5, CD/352D, CD/347D, CD/33D9) and
   the half-plane (CE/EA7E) keep the ROM's row tables but are simplified at
   the clipping edges. */
#include "battle_program.h"
#include "battle_script.h"
#include "event_vm.h"
#include "platform.h"
#include <string.h>
#include "battle_window_rows.h"

typedef uint8_t Line[4];

static Line *draw_buffer(CtBattleProgram *p)
{
    return p->win[p->clock & 1];
}

/* CD/3C00: CE:F48E[a] times signed w, the 8x8 product's high byte. */
static int fx_trig(unsigned a, unsigned w)
{
    int t = ct_battle_bank_ce[0xF48E + (a & 255)],
        wm = (w & 0x80) ? (-(int)w) & 255 : (int)(w & 255), v = (t * wm) >> 8;
    return (((a & 0x80) != 0) != ((w & 0x80) != 0) ? -v : v) & 255;
}

/* CE/E7CF: the direction of (x1,y1) -> (x2,y2) on C0:F300. */
static unsigned fx_angle(int x1, int y1, int x2, int y2)
{
    int a = x1 & 7, d27, s28, d29, s2A, m48, m4A, t;
    x1 = (x1 - a) & 255;
    x2 = (x2 - a) & 255;
    a = y1 & 7;
    y1 = (y1 - a) & 255;
    y2 = (y2 - a) & 255;
    d27 = (x1 - x2) & 255;
    s28 = x1 < x2 ? 255 : 0;
    d29 = (y1 - y2) & 255;
    s2A = y1 < y2 ? 255 : 0;
    m48 = ((d27 ^ s28) - s28) & 255;
    m4A = ((d29 ^ s2A) - s2A) & 255;
    if (m48 & 4) {
        m48 += 8;
    }
    if (m4A & 4) {
        m4A += 8;
    }
    t = event_mover_table[(((m4A & 0xFFF8) << 2) + (m48 >> 3)) & 0x3FF];
    if (!(s28 & 0x80)) {
        return (unsigned)((s2A & 0x80) ? (0x80 - t) : (0x80 + t)) & 255;
    }
    return (unsigned)((s2A & 0x80) ? t : -t) & 255;
}

/* D1/F972: an edge's 8.8 x-step. */
static __attribute__((section(".iwram"), target("arm"), noinline)) int fx_slope(int end, int start,
                                                                                int height)
{
    unsigned distance = (unsigned)(end >= start ? end - start : start - end) & 255;
    unsigned step = 0xffff;
    if (height) {
        unsigned numerator = distance << 8;
        unsigned divisor = (unsigned)height;
        /* Both operands are bytes. The estimate is at most one below the exact
           quotient; its correction retains D1/F972's truncation and carry. */
        step = numerator * ct_battle_window_reciprocal[divisor] >> 16;
        step += numerator - step * divisor >= divisor;
    }
    return (int)(end >= start ? step : -step) & 0xffff;
}

static inline __attribute__((always_inline)) void put(Line *b, int line, unsigned pair, unsigned l,
                                                      unsigned r)
{
    if (line >= 0 && line < 224) {
        b[line][pair * 2] = (uint8_t)l;
        b[line][pair * 2 + 1] = (uint8_t)r;
    }
}

/* Three sections of the two edge walks, carry chained as the ROM's ADCs. */
static BATTLE_HOT void walk_rows(Line *buffer, unsigned pair, int line, const int *counts,
                                 const int *first_steps, const int *second_steps, int sections,
                                 int first_x, int second_x)
{
    for (int section = 0; section < sections; section++) {
        int carry = 0;
        for (int row = 0; row < counts[section]; row++, line++) {
            int value = first_x + first_steps[section] + carry;
            carry = value >> 16;
            first_x = value & 0xffff;
            value = second_x + second_steps[section] + carry;
            carry = value >> 16;
            second_x = value & 0xffff;
            put(buffer, line, pair, (unsigned)first_x >> 8, (unsigned)second_x >> 8);
        }
    }
}

static void walk(Line *buffer, unsigned pair, int line, const int *counts, const int *first_steps,
                 const int *second_steps, int sections, int first_x, int second_x)
{
    platform_work_bank(PLATFORM_WORK_BATTLE);
    walk_rows(buffer, pair, line, counts, first_steps, second_steps, sections, first_x, second_x);
}

/* D1/F9AF: a quad's four corners into window n & 1. */
static void raster_quad(CtBattleProgram *p, unsigned n, int *px, int *py)
{
    int mode, s03, s05, s07, s09, cnt[3], sa[3], sb[3], X, Y, pass, k;
#define SWAP(i, j)      \
    do {                \
        int t_ = px[i]; \
        px[i] = px[j];  \
        px[j] = t_;     \
        t_ = py[i];     \
        py[i] = py[j];  \
        py[j] = t_;     \
    } while (0)
    for (pass = 0; pass < 4; pass++) {
        for (k = 0; k < 3; k++) {
            if (py[k] >= py[k + 1]) {
                SWAP(k, k + 1);
            }
        }
    }
    if (py[0] == py[1]) {
        if (px[0] >= px[1]) {
            SWAP(0, 1);
        }
        if (px[2] >= px[3]) {
            SWAP(2, 3);
        }
        mode = 0;
    } else if (px[2] < px[1]) {
        mode = 1;
    } else {
        SWAP(1, 2);
        mode = 2;
    }
#undef SWAP
    s03 = fx_slope(px[2], px[0], (py[2] - py[0]) & 255);
    s05 = fx_slope(px[3], px[2], (py[3] - py[2]) & 255);
    s07 = fx_slope(px[1], px[0], (py[1] - py[0]) & 255);
    s09 = fx_slope(px[3], px[1], (py[3] - py[1]) & 255);
    if (mode == 0) {
        cnt[0] = (py[2] - py[1]) & 255;
        sa[0] = s03;
        sb[0] = s09;
        cnt[1] = cnt[2] = 0;
        sa[1] = sa[2] = sb[1] = sb[2] = 0;
        X = px[0] << 8;
        Y = px[1] << 8;
    } else if (mode == 1) {
        cnt[0] = (py[1] - py[0]) & 255;
        sa[0] = s03;
        sb[0] = s07;
        cnt[1] = (py[2] - py[1]) & 255;
        sa[1] = s03;
        sb[1] = s09;
        cnt[2] = (py[3] - py[2]) & 255;
        sa[2] = s05;
        sb[2] = s09;
        X = Y = px[0] << 8;
    } else {
        cnt[0] = (py[2] - py[0]) & 255;
        sa[0] = s03;
        sb[0] = s07;
        cnt[1] = (py[1] - py[2]) & 255;
        sa[1] = s05;
        sb[1] = s07;
        cnt[2] = (py[3] - py[1]) & 255;
        sa[2] = s05;
        sb[2] = s09;
        X = Y = px[0] << 8;
    }
    walk(draw_buffer(p), n & 1, py[0], cnt, sa, sb, 3, X, Y);
}

/* CD/2466: the segment from point y/2 to the next at half-width $5D8E. */
static void quad_tail(CtBattleProgram *p, unsigned n, unsigned y, const uint8_t *pts,
                      const uint8_t *st)
{
    unsigned w = st[0x0E], a45 = (p->angle - 0x40) & 255, a47 = (a45 + 0x80) & 255;
    int c[4], px[4], py[4];
    int x1 = pts[y % 12], y1 = pts[(y + 1) % 12], x2 = pts[(y + 2) % 12], y2 = pts[(y + 3) % 12];
    c[0] = fx_trig(a45 + 0x40, w);
    c[1] = fx_trig(a45, w);
    c[2] = fx_trig(a47 + 0x40, w);
    c[3] = fx_trig(a47, w);
    px[0] = (x1 + c[0]) & 255;
    py[0] = (y1 + c[1]) & 255;
    px[1] = (x1 + c[2]) & 255;
    py[1] = (y1 + c[3]) & 255;
    px[2] = (x2 + c[0]) & 255;
    py[2] = (y2 + c[1]) & 255;
    px[3] = (x2 + c[2]) & 255;
    py[3] = (y2 + c[3]) & 255;
    raster_quad(p, n, px, py);
}

static void clamp_points(uint8_t *pts, unsigned from) /* CD/2433 / CD/2436 */
{
    unsigned j;
    for (j = 0; j < 4; j++) {
        unsigned at = (from + j) % 12, v = pts[at], hi = (j & 1) ? 0xD4 : 0xF8;
        pts[at] = (uint8_t)(v < 8 ? 8 : v >= hi ? hi : v);
    }
}

/* CD/367C, and CD/3952 (wedge): the right triangle on hypotenuse 0-1 plus
   the band above it from line 0. */
/* The first `count` rows of a window, all with the span (left, right). The rows' other
   window lies between them, so the halfwords are stored one by one, eight a turn. */
static void fill_rows(Line *buffer, unsigned pair, unsigned count, unsigned left, unsigned right)
{
    enum { WINDOW_LINES = 224, ROW = sizeof(Line) / sizeof(uint16_t), ROWS_PER_TURN = 8 };

    uint16_t *row = (uint16_t *)(void *)buffer + pair;
    const uint16_t span = (uint16_t)((left & 0xFF) | (right & 0xFF) << 8);

    if (count > WINDOW_LINES) {
        count = WINDOW_LINES;
    }
    for (; count >= ROWS_PER_TURN; count -= ROWS_PER_TURN) {
        row[0] = span;
        row[ROW] = span;
        row[2 * ROW] = span;
        row[3 * ROW] = span;
        row[4 * ROW] = span;
        row[5 * ROW] = span;
        row[6 * ROW] = span;
        row[7 * ROW] = span;
        row += ROWS_PER_TURN * ROW;
    }
    while (count--) {
        *row = span;
        row += ROW;
    }
}

static void raster_tri(CtBattleProgram *p, unsigned window, uint8_t v[6], int wedge)
{
    Line *b = draw_buffer(p);
    int cnt[2], sa[2], sb[2], X, Y;
#define TSW(i, j)                                     \
    do {                                              \
        uint8_t a_ = v[2 * (i)], b_ = v[2 * (i) + 1]; \
        v[2 * (i)] = v[2 * (j)];                      \
        v[2 * (i) + 1] = v[2 * (j) + 1];              \
        v[2 * (j)] = a_;                              \
        v[2 * (j) + 1] = b_;                          \
    } while (0)
    if (wedge) {
        if (v[1] < v[3]) {
            v[5] = v[1];
            v[4] = v[2];
        } else {
            v[5] = v[3];
            v[4] = v[0];
        }
    }
    if (v[1] >= v[3]) {
        TSW(0, 1);
    }
    if (v[3] >= v[5]) {
        TSW(1, 2);
    }
    if (v[1] >= v[3]) {
        TSW(0, 1);
    }
    sa[1] = sb[1] = 0;
    cnt[1] = 0;
    if (v[1] == v[3]) {
        if (v[0] >= v[2]) {
            TSW(0, 1);
        }
        sa[0] = fx_slope(v[4], v[0], (v[5] - v[1]) & 255);
        sb[0] = fx_slope(v[4], v[2], (v[5] - v[3]) & 255);
        cnt[0] = (v[5] - v[1]) & 255;
        X = v[0] << 8;
        Y = v[2] << 8;
    } else {
        if (v[2] >= v[4]) {
            TSW(1, 2);
        }
        if (v[3] == v[5]) {
            sa[0] = fx_slope(v[2], v[0], (v[3] - v[1]) & 255);
            sb[0] = fx_slope(v[4], v[0], (v[5] - v[1]) & 255);
            cnt[0] = (v[5] - v[1]) & 255;
        } else {
            int s03 = fx_slope(v[2], v[0], (v[3] - v[1]) & 255),
                s05 = fx_slope(v[4], v[0], (v[5] - v[1]) & 255);
            int g0 = v[2] < v[0], g1 = v[4] < v[0];
            if (g1 == g0 && s03 >= s05) {
                int t = s03;
                TSW(1, 2);
                s03 = s05;
                s05 = t;
            }
            if (wedge || v[5] >= v[3]) {
                cnt[0] = (v[3] - v[1]) & 255;
                cnt[1] = (v[5] - v[3]) & 255;
                sa[0] = s03;
                sb[0] = s05;
                sa[1] = fx_slope(v[4], v[2], (v[5] - v[3]) & 255);
                sb[1] = s05;
            } else {
                cnt[0] = (v[5] - v[1]) & 255;
                cnt[1] = (v[3] - v[5]) & 255;
                sa[0] = s03;
                sb[0] = s05;
                sa[1] = s03;
                sb[1] = fx_slope(v[2], v[4], (v[3] - v[5]) & 255);
            }
        }
        X = Y = v[0] << 8;
    }
#undef TSW
    if (wedge) {
        fill_rows(b, window, v[1], (unsigned)X >> 8, (unsigned)Y >> 8);
    }
    walk(b, window, v[1], cnt, sa, sb, 2, X, Y);
}

/* CD/3189: shape record k (kind; radius, x, y = regs[k], [2+k], [4+k])
   into window k & 1: CD/31AA's midpoint octant, the row tables (31FE,
   3273 every other lower row, 3337 doubled widths) and the placers.
   The rows' half-widths depend only on the radius, so they come from a table of every
   radius (tools/checks/gen_circle_rows.py, checked against the walk): a wide shape doubles each,
   an every-other-row shape keeps rows 0, 2, 4... below the centre. The centre is applied
   as the rows are placed, clamped as CD/31FE does. */
/* A row's span as the halfword its two bytes make (left, then right), clamped as CD/31FE. */
static inline __attribute__((always_inline)) unsigned row_span(int cx, int hw)
{
    int l = cx - hw, r = hw + cx;
    if (l < 0) {
        l = 0;
    }
    if (r > 255) {
        r = 255;
    }
    return (unsigned)l | (unsigned)r << 8;
}

static inline __attribute__((always_inline)) void put_span(uint16_t *at, int line, unsigned v)
{
    if ((unsigned)line < 224u) {
        at[line * 2] = (uint16_t)v;
    }
}

static uint8_t host_shapes;

void battle_window_host_shapes(unsigned mask)
{
    host_shapes = (uint8_t)mask;
}

/* Each buffer's shape records as drawn (radius, kind, x, y per window; radius 0 none): the
   buffer shown may be one drawn before the records last changed. */
static uint8_t shape_drawn[2][2][4];

enum { SHAPE_FLAT = 1, SHAPE_COLUMN, SHAPE_TALL, SHAPE_WIDE, SHAPE_TALL_WIDE };

static BATTLE_HOT void shape_rows_draw(CtBattleProgram *program, unsigned record)
{
    enum { WINDOW_LINES = 224 };

    unsigned window = record & 1;
    uint16_t *rows = (uint16_t *)(void *)draw_buffer(program) + window;
    unsigned page = program->clock & 1;
    int radius = program->regs[window] & 0x7f;
    int shape = program->shape_kind[window] & 0x7f;
    int center_x = program->regs[2 + window];
    int center_y = program->regs[4 + window];
    int wide = shape == SHAPE_WIDE || shape == SHAPE_TALL_WIDE;
    int step = shape == SHAPE_FLAT || shape == SHAPE_COLUMN ? 2 : 1;
    const uint8_t *upper;
    int upper_count, lower_count;
    int line;

    shape_drawn[page][window][0] = 0;
    if ((host_shapes >> window & 1) || !radius || shape > SHAPE_TALL_WIDE) {
        return;
    }
    upper = circle_rows + circle_row_at[radius];
    upper_count = circle_row_at[radius + 1] - circle_row_at[radius];
    /* The row stride is one or two; this is the exact ceiling quotient. */
    lower_count = (upper_count + step - 1) >> (step == 2);
    shape_drawn[page][window][0] = (uint8_t)radius;
    shape_drawn[page][window][1] = (uint8_t)shape;
    shape_drawn[page][window][2] = (uint8_t)center_x;
    shape_drawn[page][window][3] = (uint8_t)center_y;
#define HW(n) (upper[n] << wide)
    if (shape == SHAPE_TALL || shape == SHAPE_TALL_WIDE) {
        line = center_y - 2 * upper_count;
        for (int i = upper_count - 1; i >= 0; i--, line += 2) {
            unsigned span = row_span(center_x, HW(i));
            put_span(rows, line, span);
            put_span(rows, line + 1, span);
        }
        for (int i = 0; i < lower_count; i++, line += 2) {
            unsigned span = row_span(center_x, HW(i * step));
            put_span(rows, line, span);
            put_span(rows, line + 1, span);
        }
        return;
    }
    int upper_end = center_y < WINDOW_LINES ? center_y : WINDOW_LINES;
    if (shape == SHAPE_COLUMN) {
        /* CD/34F1 fills the upper rows with the centre span. */
        unsigned span = row_span(center_x, HW(0));
        for (int y = 0; y < upper_end; ++y) {
            rows[y * 2] = (uint16_t)span;
        }
    } else {
        int top = center_y - upper_count;
        for (int y = top < 0 ? 0 : top; y < upper_end; ++y) {
            rows[y * 2] = (uint16_t)row_span(center_x, HW(center_y - y - 1));
        }
    }
    int lower_end = center_y + lower_count;
    if (lower_end > WINDOW_LINES) {
        lower_end = WINDOW_LINES;
    }
    for (int y = center_y; y < lower_end; ++y) {
        rows[y * 2] = (uint16_t)row_span(center_x, HW((y - center_y) * step));
    }
#undef HW
}

static void shape_draw(CtBattleProgram *p, unsigned k)
{
    platform_work_bank(PLATFORM_WORK_BATTLE);
    shape_rows_draw(p, k);
}

/* A shape row's half-width on `line` of window w's current record, -1 if the record does
   not reach that line (the same walk as shape_draw). */
typedef struct ShapeRows {
    const uint8_t *up; /* the radius's half-widths, centre row first */
    int16_t nu;        /* rows above the centre */
    uint8_t step, wide, shape, cy;
} ShapeRows;

static inline __attribute__((always_inline)) void shape_rows(ShapeRows *s, const uint8_t drawn[4])
{
    int r = drawn[0], shape = drawn[1];
    s->up = circle_rows + circle_row_at[r];
    s->nu = (int16_t)(circle_row_at[r + 1] - circle_row_at[r]);
    s->step = (uint8_t)(shape == 1 || shape == 2 ? 2 : 1);
    s->wide = (uint8_t)(shape == 4 || shape == 5);
    s->shape = (uint8_t)shape;
    s->cy = drawn[3];
}

/* The ROM half-widths decrease from the centre toward the tip. */
static inline int shape_edge_rows(const ShapeRows *shape, int threshold)
{
    int count = 0, end = shape->nu;
    while (count < end) {
        int middle = (count + end) / 2;
        if ((shape->up[middle] << shape->wide) >= threshold) {
            count = middle + 1;
        } else {
            end = middle;
        }
    }
    return count;
}

/* Resolve CD/31FE rows where the shape crosses the SNES edge but falls
   short of the host edge. A later opcode may have replaced the shape,
   so check the actual PPU bytes before recovering its endpoints. */
__attribute__((optimize("O2"), target("arm"))) int
battle_window_true_edges(const CtBattleProgram *p, int16_t (*out)[4], int first, int last,
                         int viewport_left)
{
    enum { VIEW_WIDTH = 240, SNES_LAST_COLUMN = 255 };

    int left_side = viewport_left < 0;
    ShapeRows rows[2];
    const uint8_t (*buf)[4] = (const uint8_t (*)[4])p->win[p->clock & 1];
    unsigned w, any = 0, reach = 0;
    int line;
    /* CD/31FE starts with the widest row, and even doubled radii fit a byte. */
    for (w = 0; w < 2; w++) {
        const uint8_t *drawn = shape_drawn[p->clock & 1][w];
        int widest;
        if (!drawn[0]) {
            continue;
        }
        shape_rows(rows + w, drawn);
        widest = rows[w].up[0] << rows[w].wide;
        if (left_side ? drawn[2] - widest <= 0 : drawn[2] + widest >= 255) {
            reach |= 1u << w;
        }
    }
    if (!reach || first >= last) {
        return 0;
    }

    enum { NO_EDGE_PAIR = 0x80008000u };

    if ((uintptr_t)out & (sizeof(uint32_t) - 1)) {
        for (line = first; line < last; ++line) {
            for (unsigned edge = 0; edge < 4; ++edge) {
                out[line][edge] = BATTLE_EDGE_NONE;
            }
        }
    } else {
        platform_fill32(NO_EDGE_PAIR, out[first], (unsigned)(last - first) * 2);
    }
    for (w = 0; w < 2; w++) {
        const uint8_t *drawn = shape_drawn[p->clock & 1][w];
        int cx = drawn[2];
        if (!(reach & (1u << w))) {
            continue;
        }
        const ShapeRows *shape = rows + w;
        int threshold = left_side ? cx : SNES_LAST_COLUMN - cx;
        int viewport_threshold =
            left_side ? cx - viewport_left : viewport_left + VIEW_WIDTH - 1 - cx;
        int count = shape_edge_rows(shape, threshold);
        int full = shape_edge_rows(shape, viewport_threshold);
        int tall = shape->shape == SHAPE_TALL || shape->shape == SHAPE_TALL_WIDE;
        int every_other = shape->step == 2;
        int top = shape->shape == SHAPE_COLUMN ? 0 : shape->cy - (count << tall);
        int bottom = shape->cy + (((count + shape->step - 1) >> every_other) << tall);
        int full_top = shape->shape == SHAPE_COLUMN && full ? 0 : shape->cy - (full << tall);
        int full_bottom = shape->cy + (((full + shape->step - 1) >> every_other) << tall);
        int end_line = last < bottom ? last : bottom;
        for (line = top < first ? first : top; line < end_line; ++line) {
            /* A span that reaches the host edge already clips to the pinned pixel. */
            if (line >= full_top && line < full_bottom) {
                line = full_bottom - 1;
                continue;
            }
            int delta = line - shape->cy;
            unsigned index;
            if (delta < 0) {
                index = shape->shape == SHAPE_COLUMN ? 0 : (unsigned)(-delta - 1) >> tall;
            } else {
                index = ((unsigned)delta >> tall) << (shape->step == 2);
            }
            int width = shape->up[index] << shape->wide;
            int left = cx - width;
            int right = cx + width;
            if (buf[line][2 * w] != (unsigned)(left < 0 ? 0 : left) ||
                buf[line][2 * w + 1] != (unsigned)(right > 255 ? 255 : right)) {
                continue;
            }
            out[line][2 * w] = (int16_t)left;
            out[line][2 * w + 1] = (int16_t)right;
            any = 1;
        }
    }
    return (int)any;
}

/* CE/EA7E (op 97): the half of the screen on one side of the line from
   (80,70) through the rim point CE:F28E[angle]. */
/* In IWRAM: lightning runs it twice a frame over every line. */
static __attribute__((noinline, section(".iwram"), target("arm"))) void
half_plane(CtBattleProgram *p, unsigned pair, unsigned ang)
{
    enum { WINDOW_LINES = 224, LINES_PER_WORD = 2 };

    const uint32_t *source = ct_battle_half_planes[ang & 255];
    uint16_t *destination = (uint16_t *)(void *)draw_buffer(p) + pair;

    for (unsigned line = 0; line < WINDOW_LINES; line += LINES_PER_WORD) {
        uint32_t spans = *source++;
        destination[0] = (uint16_t)spans;
        destination[2] = (uint16_t)(spans >> 16);
        destination += 4;
    }
}

/* ---- the 3-D objects (CD/2660-28D2, CD/1E27-1F4D, CD/2173, CD/3C8F) ---- */
#define O(a) p->obj3d[((a) - 0xCAD4) & 0x3F]

static int tbl(unsigned a)
{
    return ct_battle_bank_ce[(0xF48E + (a & 255)) & 0xFFFF];
}

static int radial(unsigned a, unsigned r) /* CD/3D90 */
{
    int v = ((tbl(a) >> 1) * (int)(r & 255)) >> 8;
    return ((a & 0x80) ? -v : v) & 255;
}

static int proj(unsigned a, unsigned r, unsigned z) /* CD/3DC3 */
{
    int m = ((tbl(a) >> 1) * (int)(z & 255)) >> 8, v = (m * tbl(r)) >> 8;
    return ((a & 0x80) ? -v : v) & 255;
}

static __attribute__((section(".work_battle"), noinline)) int rotmul(unsigned angle, unsigned value)
{
    int product = tbl(angle) * (int8_t)(uint8_t)value;
    if (angle & 0x80) {
        product = -product;
    }
    /* CD/3C58 truncates the magnitude before applying its sign. Bias a
       negative product before the arithmetic shift to retain truncation to zero. */
    product += product < 0 ? 255 : 0;
    return (product >> 8) & 255;
}

/* CD/3C8F: ($CB06,$CB08,$CB0A) turned by b about y, a about x, c about z. */
static __attribute__((section(".work_battle"), noinline)) void
rotate(CtBattleProgram *p, unsigned a, unsigned b, unsigned c)
{
    unsigned x = O(0xCB06), y = O(0xCB08), z = O(0xCB0A), y1;
    int t;
    t = rotmul(b + 0x40, x);
    O(0xCAFE) = (uint8_t)(rotmul(b, z) + t);
    t = rotmul(b, (-(int)x) & 255);
    O(0xCB02) = (uint8_t)(rotmul(b + 0x40, z) + t);
    t = rotmul(a, O(0xCB02));
    O(0xCB00) = (uint8_t)(rotmul(a + 0x40, y) - t);
    t = rotmul(a, y);
    O(0xCB02) = (uint8_t)(rotmul(a + 0x40, O(0xCB02)) + t);
    y1 = O(0xCB00);
    t = rotmul(c, O(0xCAFE));
    O(0xCB00) = (uint8_t)(rotmul(c + 0x40, y1) + t);
    t = rotmul(c, y1);
    O(0xCAFE) = (uint8_t)(rotmul(c + 0x40, O(0xCAFE)) - t);
}

static void project(CtBattleProgram *p, unsigned o) /* CD/28D2 */
{
    unsigned i;
    for (i = 0; i < 3; i++) {
        O(0xCAEC + 4 * i + o) =
            (uint8_t)(proj(O(0xCAE4 + 2 * i + o) + 0x40, O(0xCAE2 + o), O(0xCADA + 2 * i + o)) +
                      O(0xCAD6 + o));
    }
    for (i = 0; i < 3; i++) {
        O(0xCAEA + 4 * i + o) =
            (uint8_t)(proj(O(0xCAE4 + 2 * i + o), O(0xCAE0 + o), O(0xCADA + 2 * i + o)) +
                      O(0xCAD4 + o));
    }
}

static unsigned scale(unsigned v, unsigned c, unsigned sc) /* CD/211B */
{
    int d = (int)v - (int)c, m = ((d < 0 ? -d : d) * (int)(sc & 255)) >> 8;
    return (unsigned)(d < 0 ? (int)c - m : (int)c + m) & 255;
}

/* CD/2173 (op AE, and BA/BE's tail): object w's triangle pulled toward its
   origin by the scale $CAFC, filled into window w. */
/* The host may shrink an object's triangle further toward its origin (the Magus stage, whose
   field is shorter than the SNES screen): the same pull, so it costs nothing and fills fewer lines.
 */
static uint8_t model_shrink;

void battle_window_model_shrink(unsigned k)
{
    model_shrink = (uint8_t)k;
}

static void shrink_tri(const CtBattleProgram *p, unsigned w, uint8_t v[6])
{
    unsigned i, cx = O(0xCAD4 + w), cy = O(0xCAD6 + w);
    if (!model_shrink) {
        return;
    }
    for (i = 0; i < 3; i++) {
        v[2 * i] = (uint8_t)scale(v[2 * i], cx, model_shrink);
        v[2 * i + 1] = (uint8_t)scale(v[2 * i + 1], cy, model_shrink);
    }
}

static void scaled_tri(CtBattleProgram *p, unsigned w)
{
    unsigned sc = O(0xCAFC + w), cx = O(0xCAD4 + w), cy = O(0xCAD6 + w), i;
    uint8_t v[6];
    for (i = 0; i < 3; i++) {
        v[2 * i] = (uint8_t)scale(O(0xCAEA + 4 * i + w), cx, sc);
        v[2 * i + 1] = (uint8_t)scale(O(0xCAEC + 4 * i + w), cy, sc);
    }
    shrink_tri(p, w, v);
    raster_tri(p, w, v, 0);
    p->model = (uint8_t)(1 + w);
}

/* CD/1EAA: a spin model's three vertices (D1:EC5F[m + i*4] = x, y, z, z
   raised by zoff) rotated by object o's angles, at its origin. */
static void spin(CtBattleProgram *p, unsigned o, unsigned m, unsigned zoff)
{
    unsigned i;
    platform_work_bank(PLATFORM_WORK_BATTLE);
    for (i = 0; i < 3; i++) {
        unsigned t = 0xEC5F + ((i * 4 + m) & 255);
        O(0xCB06) = d1(t);
        O(0xCB08) = d1(t + 1);
        O(0xCB0A) = (uint8_t)(d1(t + 2) + zoff);
        rotate(p, O(0xCAF6 + o), O(0xCAF8 + o), O(0xCAFA + o));
        O(0xCAEA + 4 * i + o) = (uint8_t)(O(0xCAFE) + O(0xCAD4 + o));
        O(0xCAEC + 4 * i + o) = (uint8_t)(O(0xCB00) + O(0xCAD6 + o));
    }
    scaled_tri(p, o & 1);
}

static int model_op(CtBattleProgram *p, unsigned op, unsigned at)
{
    unsigned b[CT_PROGRAM_MAX_OPERANDS], i, o, count;
    unsigned info = op >= CT_PROGRAM_OP_FIRST && op < CT_PROGRAM_OP_FIRST + CT_PROGRAM_OP_COUNT
                        ? ct_battle_program_ops[op - CT_PROGRAM_OP_FIRST]
                        : 0;
    if (!(info & CT_PROGRAM_OP_WINDOW)) {
        return 0;
    }
    count = (info & CT_PROGRAM_OP_LENGTH) - 1;
    for (i = 0; i < count; i++) {
        b[i] = d1(at + 1 + i);
    }
    o = b[0] & 1;
    switch (op) {
    case 0xA2: /* CD/278E: init */
        O(0xCAD4 + o) = (uint8_t)b[1];
        O(0xCAD6 + o) = (uint8_t)b[2];
        O(0xCADA + o) = O(0xCADC + o) = O(0xCADE + o) = (uint8_t)b[3];
        O(0xCAE4 + o) = 0xC0;
        O(0xCAE6 + o) = 0x15;
        O(0xCAE8 + o) = 0x6A;
        O(0xCAE0 + o) = O(0xCAE2 + o) = 0x40;
        return 1;
    case 0xA3: /* CD/2717: stepped and projected */
        O(0xCAD4 + o) += b[1];
        O(0xCAD6 + o) += b[2];
        O(0xCADA + o) += b[3];
        O(0xCADC + o) += b[3];
        O(0xCADE + o) += b[3];
        O(0xCAE0 + o) += b[4];
        O(0xCAE2 + o) += b[5];
        O(0xCAE4 + o) += b[6];
        O(0xCAE6 + o) += b[6];
        O(0xCAE8 + o) += b[6];
        project(p, o);
        return 1;
    case 0xA4: /* CD/26E0: vertex angles and radii */
        O(0xCAE4 + o) = (uint8_t)b[1];
        O(0xCAE6 + o) = (uint8_t)b[2];
        O(0xCAE8 + o) = (uint8_t)b[3];
        O(0xCADA + o) = (uint8_t)b[4];
        O(0xCADC + o) = (uint8_t)b[5];
        O(0xCADE + o) = (uint8_t)b[6];
        return 1;
    case 0xA5:
    case 0xA6: { /* CD/2690 / CD/26C0: the block saved / restored */
        uint8_t *slot = p->obj3d_saved[b[0] & 7];
        if (op == 0xA5) {
            memcpy(slot, p->obj3d, 0x2A);
        } else {
            memcpy(p->obj3d, slot, 0x2A);
        }
        return 1;
    }
    case 0xA7: /* CD/2660: rotation */
        O(0xCAF6 + o) = (uint8_t)b[1];
        O(0xCAF8 + o) = (uint8_t)b[2];
        O(0xCAFA + o) = (uint8_t)b[3];
        O(0xCAD8 + o) = 0;
        O(0xCAFC + o) = 0xFF;
        return 1;
    case 0xA8: /* CD/27CA: stepped, rotated */
        O(0xCAD4 + o) += b[1];
        O(0xCAD6 + o) += b[2];
        O(0xCAD8 + o) += b[3];
        O(0xCADA + o) += b[4];
        O(0xCADC + o) += b[4];
        O(0xCADE + o) += b[4];
        O(0xCAF6 + o) += b[5];
        O(0xCAF8 + o) += b[6];
        O(0xCAFA + o) += b[7];
        O(0xCAFC + o) += b[8];
        platform_work_bank(PLATFORM_WORK_BATTLE);
        for (i = 0; i < 3; i++) {
            unsigned r = O(0xCADA + 2 * i + o), ang = O(0xCAE4 + 2 * i + o);
            O(0xCB08) = (uint8_t)radial(ang + 0x40, r);
            O(0xCB06) = (uint8_t)radial(ang, r);
            O(0xCB0A) = O(0xCAD8 + o);
            rotate(p, O(0xCAF6 + o), O(0xCAF8 + o), O(0xCAFA + o));
            O(0xCAEA + 4 * i + o) = (uint8_t)(O(0xCAFE) + O(0xCAD4 + o));
            O(0xCAEC + 4 * i + o) = (uint8_t)(O(0xCB00) + O(0xCAD6 + o));
        }
        return 1;
    case 0xB1:
        O(0xCAFC + (b[0] & 1)) += b[1];
        return 1; /* CD/20D8 */
    case 0xBC:    /* CD/1E45 */
        O(0xCAF6 + o) += b[1];
        O(0xCAF8 + o) += b[2];
        O(0xCAFA + o) += b[3];
        O(0xCAD8 + o) += b[4];
        return 1;
    case 0xBA: /* CD/1E91: model b<<4, its angles turning */
        O(0xCAF8 + o)++;
        O(0xCAF6 + o) += 2;
        O(0xCAFA + o)++;
        spin(p, o, (b[0] << 4) & 255, 0);
        p->windows = 1;
        return 1;
    case 0xBB:
        spin(p, o, (b[0] << 4) & 255, O(0xCAD8 + o));
        p->windows = 1;
        return 1; /* CD/1E7C */
    case 0xBE:
        spin(p, o, 0x20, O(0xCAD8 + o));
        p->windows = 1;
        return 1; /* CD/1E27: model 20 */
    case 0xAE:
        scaled_tri(p, o);
        p->windows = 1;
        return 1;
    case 0xC2: /* CD/1D56: radii stepped below a cap */
        for (i = 0; i < 3; i++) {
            unsigned v = (O(0xCADA + 2 * i + o) + b[2 + i]) & 255;
            if (v < b[1]) {
                O(0xCADA + 2 * i + o) = (uint8_t)v;
            }
        }
        return 1;
    case 0xC6: /* CD/1BCE: vertex angles stepped, rotation from them */
        for (i = 0; i < 3; i++) {
            O(0xCAE4 + 2 * i + o) += b[1 + i];
        }
        O(0xCAF6 + o) = (uint8_t)(fx_trig(O(0xCAE4 + o), 0x20) + b[4]);
        O(0xCAF8 + o) = (uint8_t)(fx_trig(O(0xCAE6 + o), 0x20) + b[5]);
        O(0xCAFA + o) = (uint8_t)(fx_trig(O(0xCAE8 + o), 0x24) + b[6]);
        return 1;
    }
    return 0;
}

/* The same edges in one window (`dest` is its first row) for `rows` lines, a multiple of four. */
static __attribute__((noinline, optimize("O2"))) void
fill_window_pair(uint16_t *dest, unsigned edges, unsigned rows)
{
    enum { ROWS_PER_ITERATION = 4, WINDOW_PAIR_STRIDE = 2 };

    for (; rows; rows -= ROWS_PER_ITERATION) {
        dest[0] = (uint16_t)edges;
        dest[2] = (uint16_t)edges;
        dest[4] = (uint16_t)edges;
        dest[6] = (uint16_t)edges;
        dest += ROWS_PER_ITERATION * WINDOW_PAIR_STRIDE;
    }
}

/* CE/E000 copies a single pair, leaving the other window and the last eight rows alone. */
static __attribute__((noinline, optimize("O2"))) void carry_window_pair(uint16_t *dest,
                                                                        const uint16_t *source)
{
    enum { CARRIED_ROWS = 216, ROWS_PER_ITERATION = 4, WINDOW_PAIR_STRIDE = 2 };

    for (unsigned row = 0; row < CARRIED_ROWS; row += ROWS_PER_ITERATION) {
        dest[0] = source[0];
        dest[2] = source[2];
        dest[4] = source[4];
        dest[6] = source[6];
        dest += ROWS_PER_ITERATION * WINDOW_PAIR_STRIDE;
        source += ROWS_PER_ITERATION * WINDOW_PAIR_STRIDE;
    }
}

/* D1/EDCD, op EE: a beam through the first bound point, up to 8 pixels either side. 00
   fills window 1 down every line; any other operand fills window 2 across the lines
   beside the point. */
static void cross_beam(CtBattleProgram *p, unsigned across, const uint8_t *pts)
{
    enum { LINES = 0xD4, DOWN_REACH = 8, ACROSS_REACH = 9 };

    uint8_t *reach = p->sweep + (across ? 1 : 0);
    unsigned middle = pts[across ? 1 : 0];
    unsigned first = middle > *reach ? middle - *reach : 0;
    unsigned last = middle + *reach;
    Line *lines = draw_buffer(p);
    if (across) {
        last = last > LINES ? LINES : last;
        for (unsigned line = first; line < last; ++line) {
            lines[line][2] = 0;
            lines[line][3] = 255;
        }
    } else {
        last = last > 255 ? 255 : last;
        fill_window_pair((uint16_t *)(void *)lines, first | last << 8, LINES);
    }
    if (*reach < (across ? ACROSS_REACH : DOWN_REACH)) {
        ++*reach;
    }
}

/* The rows of one window for two edges that take the same 8.8 step. */
static BATTLE_HOT void beam_rows(uint16_t *row, int lines, int left, int right, int step)
{
    for (; lines > 0; lines--, row += sizeof(Line) / sizeof(*row)) {
        left += step;
        right += step;
        *row = (uint16_t)(left >> 8 | (right & 0xFF00));
    }
}

/* D1/EBFF, op F4: a beam 32 pixels wide from a swaying place at the top of the screen to
   the first bound point. Its edges run side by side, so a line needs one step; the ROM's
   chained carries (walk_rows) add 1/256 to every step but the left edge's first when the
   beam leans left. A beam that crosses the screen's edge takes the general walk. */
static void sky_beam(CtBattleProgram *p, unsigned window, const uint8_t *pts)
{
    enum { SWAY = 0x28, MIDDLE = 0xB0, WIDTH = 0x20, LINES = 224 };

    int top = (int)((unsigned)(fx_trig(p->clock, SWAY) + MIDDLE) & 255);
    int foot = (pts[0] - WIDTH / 2) & 255;
    if (top + WIDTH > 255 || foot + WIDTH > 255) {
        int px[4] = {top, (top + WIDTH) & 255, foot, (foot + WIDTH) & 255};
        int py[4] = {0, 0, pts[1], pts[1]};
        raster_quad(p, window, px, py);
        return;
    }
    int leans_left = foot < top;
    int step = fx_slope(foot, top, pts[1]) - (leans_left ? 0xFFFF : 0);
    int left = top << 8, lines = pts[1] < LINES ? pts[1] : LINES;
    platform_work_bank(PLATFORM_WORK_BATTLE);
    beam_rows((uint16_t *)(void *)draw_buffer(p) + (window & 1), lines, left - leans_left,
              left + (WIDTH << 8), step);
}

/* D1/FB72, op E8: window 1 as a band across the screen's middle line, `operand` lines
   taller each way. Op E9 (D1/FB68) moves its left edge; the right edge mirrors it. The two
   counters ($CD38, $CD39) use the beams' bytes, which no program with a band needs. */
static void middle_band(CtBattleProgram *p, unsigned operand)
{
    enum { MIDDLE_LINE = 0x6A };

    uint8_t *reach = p->sweep, left = p->sweep[1];
    *reach = (uint8_t)(*reach + operand);
    unsigned last = (uint8_t)(MIDDLE_LINE + *reach);
    for (unsigned line = (uint8_t)(MIDDLE_LINE - *reach); line < last; ++line) {
        put(draw_buffer(p), (int)line, 0, left, left ^ 0xFFu);
    }
}

/* D1/F108, op 80 0D: every edge of 128 lines moves along a sine of CD/2B69's, 64 lines
   long. On every other frame window 2 takes the opposite half of the wave. The ROM's adds
   run on with the carry of the one before. */
static void wave_edges(CtBattleProgram *p)
{
    enum {
        FIRST_LINE = 48,
        WAVE_LINES = 64,
        WAVE_LINE_ANGLE = 4,
        WAVE_REACH = 12,
        HALF_TURN = 0x80,
        EDGES = 4
    };

    unsigned turn = p->clock & 1 ? 0 : HALF_TURN;
    unsigned sum = 0;
    for (unsigned line = 0; line < WAVE_LINES; ++line) {
        unsigned first = (unsigned)fx_trig(line * WAVE_LINE_ANGLE, WAVE_REACH);
        unsigned second = (unsigned)fx_trig(line * WAVE_LINE_ANGLE + turn, WAVE_REACH);
        uint8_t *row = draw_buffer(p)[FIRST_LINE + line];
        for (unsigned wave = 0; wave < 2; ++wave) {
            for (unsigned edge = 0; edge < EDGES; ++edge) {
                sum = row[edge] + (edge < 2 ? first : second) + (sum >> 8);
                row[edge] = (uint8_t)sum;
            }
            row += WAVE_LINES * sizeof(Line);
        }
    }
}

/* Op 80's commands on the triangles' vertices, four bytes each: x and y of both objects. */
static int vertex_command(CtBattleProgram *p, unsigned command)
{
    enum {
        VERTEX_BYTES = 4,
        TIP_X = 0xC0,
        TIP_Y = 0x50,
        BEAM_TOP = 1,
        BEAM_FOOT = 0x9F,
        NARROWING = 2
    };

    uint8_t last[VERTEX_BYTES];
    switch (command) {
    case CT_PROGRAM_ROTATE_VERTICES: /* CD/2CB3: the third vertex to the front */
        memcpy(last, &O(0xCAF2), VERTEX_BYTES);
        memcpy(&O(0xCAF2), &O(0xCAEE), VERTEX_BYTES);
        memcpy(&O(0xCAEE), &O(0xCAEA), VERTEX_BYTES);
        memcpy(&O(0xCAEA), last, VERTEX_BYTES);
        return 1;
    case CT_PROGRAM_WAVE_EDGES:
        wave_edges(p);
        return 1;
    case CT_PROGRAM_BEAM_START: /* CD/2C98: a beam from the left edge to its tip */
        O(0xCAEA) = O(0xCAEE) = 0;
        O(0xCAEC) = BEAM_TOP;
        O(0xCAF0) = BEAM_FOOT;
        O(0xCAF2) = TIP_X;
        O(0xCAF4) = TIP_Y;
        return 1;
    case CT_PROGRAM_BEAM_NARROW: /* CD/2C8B */
        O(0xCAEC) += NARROWING;
        O(0xCAF0) -= NARROWING;
        return 1;
    default:
        return 0;
    }
}

int battle_window_op(CtBattleProgram *p, unsigned op, unsigned at, uint8_t pts[12],
                     const uint8_t st[64])
{
    unsigned b0 = d1(at + 1), b1 = d1(at + 2), b2 = d1(at + 3), b3 = d1(at + 4), i;
    Line *b;
    switch (op) {
    case 0x80:
        return vertex_command(p, b0);
    case 0x88: /* D1/FBD2: clear, a pair off, W1 full */
        if (b0 > 3) {
            return 0;
        }

        enum { WINDOW_LINES = 224, SECOND_WINDOW = 2, FULL_WINDOW = 3 };

        b = draw_buffer(p);
        /* A line is four bytes: one word for both pairs, a halfword for one. */
        if (b0 == 0) {
            enum { OPEN_WINDOWS = 0x00ff00ffu };

            platform_fill32(OPEN_WINDOWS, b, WINDOW_LINES);
        } else {
            fill_window_pair((uint16_t *)(void *)b + (b0 == SECOND_WINDOW),
                             b0 == FULL_WINDOW ? 0xFF00 : 0x00FF, WINDOW_LINES);
        }
        p->windows = 1;
        return 1;
    case 0xB2: /* CE/E000: window k carried from the shown buffer */
    {
        uint16_t *to = (uint16_t *)(void *)draw_buffer(p);
        const uint16_t *from = (const uint16_t *)(const void *)p->win[(p->clock + 1) & 1];
        unsigned pair = b0 & 1;
        carry_window_pair(to + pair, from + pair);
        /* The shape the carried lines came from goes with them (battle_window_true_edges). */
        memcpy(shape_drawn[p->clock & 1][pair], shape_drawn[(p->clock + 1) & 1][pair], 4);
    }
        return 1;
    case 0xD9: { /* CD/19B1: the segment of points 2k, 2k+1 */
        unsigned y = (b1 * 4) % 12;
        clamp_points(pts, y);
        p->angle =
            (uint8_t)fx_angle(pts[y], pts[(y + 1) % 12], pts[(y + 2) % 12], pts[(y + 3) % 12]);
        quad_tail(p, b0, y, pts, st);
        p->windows = 1;
        return 1;
    }
    case 0xAC: /* CD/2460: pair 1's angle, segment b1 */
        clamp_points(pts, 0);
        p->angle = (uint8_t)fx_angle(pts[4], pts[5], pts[6], pts[7]);
        quad_tail(p, b0, (b1 * 4) % 12, pts, st);
        p->windows = 1;
        return 1;
    case 0xDA: { /* CD/1937: base across point 2k+1, apex 2k */
        unsigned w = st[0x0E], a45, a47, y = (b1 * 4) % 12;
        int c[4];
        uint8_t v[6];
        clamp_points(pts, 0);
        p->angle = (uint8_t)fx_angle(pts[4], pts[5], pts[6], pts[7]);
        a45 = (p->angle - 0x40) & 255;
        a47 = (a45 + 0x80) & 255;
        c[0] = fx_trig(a45 + 0x40, w);
        c[1] = fx_trig(a45, w);
        c[2] = fx_trig(a47 + 0x40, w);
        c[3] = fx_trig(a47, w);
        v[0] = (uint8_t)(pts[(y + 2) % 12] + c[0]);
        v[1] = (uint8_t)(pts[(y + 3) % 12] + c[1]);
        v[2] = (uint8_t)(pts[(y + 2) % 12] + c[2]);
        v[3] = (uint8_t)(pts[(y + 3) % 12] + c[3]);
        v[4] = pts[y];
        v[5] = pts[(y + 1) % 12];
        raster_tri(p, 0, v, 0);
        p->windows = 1;
        return 1;
    }
    case 0x8A: /* CD/2FED: a shape record */
        i = b0 & 1;
        p->shape_kind[i] = (uint8_t)(b0 >> 4);
        p->regs[2 + i] = (uint8_t)b1;
        p->regs[4 + i] = (uint8_t)b2;
        p->regs[i] = (uint8_t)b3;
        return 1;
    case 0x89: { /* CD/2FBC: a record stepped */
        unsigned y;
        i = b0 & 1;
        p->regs[2 + i] = (uint8_t)(p->regs[2 + i] + b1);
        y = (p->regs[4 + i] + b2) & 255;
        p->regs[4 + i] = (uint8_t)(y >= 0xD3 ? 0xD3 : y);
        p->regs[i] = (uint8_t)(p->regs[i] + b3);
        return 1;
    }
    case 0xAB: /* CD/24F3: a record's centre := point b & 7F */
        clamp_points(pts, 0);
        i = (b0 << 1) & 255;
        p->regs[2 + (b0 >> 7)] = pts[i % 12];
        p->regs[4 + (b0 >> 7)] = pts[(i + 1) % 12];
        return 1;
    case 0xBD:
        p->shape_kind[b0 & 1] = (uint8_t)(b0 >> 4);
        return 1;
    case 0x8B:
        shape_draw(p, b0);
        p->windows = 1;
        return 1;
    case 0xE3:
    case 0xDD:
    case 0xAF: /* CD/18DF, D1/F5CD: points 0-2; CD/20F3: the PCs' feet */
        for (i = 0; i < 3; i++) {
            const uint8_t *q = op == 0xAF ? p->pc_feet : pts;
            O(0xCAEA + 4 * i + (b0 & 1)) = q[i * 2];
            O(0xCAEC + 4 * i + (b0 & 1)) = q[i * 2 + 1];
        }
        return 1;
    case 0xA1:
    case 0xB8: { /* CD/2952 / CD/1F47 */
        uint8_t v[6];
        for (i = 0; i < 3; i++) {
            v[2 * i] = O(0xCAEA + 4 * i + (b0 & 1));
            v[2 * i + 1] = O(0xCAEC + 4 * i + (b0 & 1));
        }
        shrink_tri(p, b0 & 1, v);
        raster_tri(p, b0 & 1, v, op == 0xB8);
        p->windows = 1;
        p->model = (uint8_t)(1 + (b0 & 1));
        return 1;
    }
    case 0x97: /* CD/30BE */
        i = (b2 & 2) ? 1 : 0;
        if (b2 & 0x80) {
            p->hp_angle[i] = (uint8_t)b0;
            return 1;
        }
        p->hp_angle[i] = (uint8_t)(p->hp_angle[i] + b1);
        half_plane(p, i, p->hp_angle[i]);
        p->windows = p->radial = 1;
        return 1;
    case 0xE8:
        middle_band(p, b0);
        p->windows = 1;
        return 1;
    case 0xE9:
        p->sweep[1] = (uint8_t)(p->sweep[1] + b0);
        return 1;
    case CT_PROGRAM_OP_CROSS_BEAM:
        cross_beam(p, b0, pts);
        p->windows = 1;
        return 1;
    case CT_PROGRAM_OP_SKY_BEAM:
        sky_beam(p, b0, pts);
        p->windows = 1;
        return 1;
    case 0x94:
        p->w12sel = (uint8_t)b0;
        return 1;
    case 0x95:
        p->w34sel = (uint8_t)b0;
        return 1;
    case 0x96:
        p->wobjsel = (uint8_t)b0;
        return 1;
    case 0x98:
        p->wbglog = (uint8_t)(b0 & 0x3F);
        return 1;
    case 0x99:
        p->wobjlog = (uint8_t)b0;
        return 1;
    }
    (void)b3;
    return model_op(p, op, at);
}
