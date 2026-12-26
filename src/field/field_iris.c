/* Adapted from the MIT-licensed BelthasarProject C3/0077 port (ct_vm.c),
   pinned at 9dcdf6261fa1b85ad282bfa82222350008633032. The unusual carry flow
   belongs to the original ROM: replacing it with sqrt(r*r-y*y) shifts edges.
   No emulated WRAM is required. See docs/telepod-route-notes.md. */
#include "field_iris.h"
#include <string.h>

/* The world's lights build two circles a frame. */
#pragma GCC optimize("O2")

enum { SOURCE_BASE = 0x17c8 };

typedef struct IrisTable {
    uint16_t *visible;
    uint16_t negative[256];
} IrisTable;

static void store(IrisTable *table, uint16_t address, uint16_t value)
{
    int row = (int16_t)(uint16_t)(address - SOURCE_BASE) / 2;
    if (row >= 0 && row < FIELD_IRIS_LINES) {
        table->visible[row] = value;
    } else if (row < 0 && row >= -256) {
        table->negative[row + 256] = value;
    }
}

static uint16_t load(const IrisTable *table, uint16_t address)
{
    int row = (int16_t)(uint16_t)(address - SOURCE_BASE) / 2;
    if (row >= 0 && row < FIELD_IRIS_LINES) {
        return table->visible[row];
    }
    if (row < 0 && row >= -256) {
        return table->negative[row + 256];
    }
    return 0x0001;
}

static uint16_t add(uint16_t a, uint16_t b, unsigned *carry)
{
    uint32_t result = (uint32_t)a + b + *carry;
    *carry = result >> 16;
    return (uint16_t)result;
}

static uint16_t subtract(uint16_t a, uint16_t b, unsigned *carry)
{
    uint32_t result = (uint32_t)a - b - (1u - *carry);
    *carry = (result & 0x10000u) ? 0u : 1u;
    return (uint16_t)result;
}

static uint16_t shift(uint16_t a, unsigned *carry)
{
    *carry = a >> 15;
    return (uint16_t)(a << 1);
}

static uint16_t right_edge(uint16_t a, unsigned *carry)
{
    *carry = a >= 255;
    return ((uint16_t)(a - 255) & 0x8000u) ? a : 255;
}

void field_iris_build_mode(uint16_t lines[FIELD_IRIS_LINES], uint8_t center_x, uint8_t center_y,
                           uint8_t radius, uint8_t mode)
{
    IrisTable table;
    uint16_t a, x = radius, y = 0, f0, f2, f4, f6, middle;
    unsigned carry = 0, i;
    table.visible = lines;
    if (!(mode & 0x80)) {
        for (i = 0; i < FIELD_IRIS_LINES; i++) {
            lines[i] = 0x0001;
        }
    }
    for (i = 0; i < 256; i++) {
        table.negative[i] = 0x0001;
    }
    if (!radius) {
        return;
    }

    a = shift(radius, &carry);
    f2 = subtract(3, a, &carry);
    a = shift(center_y, &carry);
    carry = 0;
    middle = f4 = add(a, SOURCE_BASE, &carry);
    carry = f4 & 1u; /* C3/00C3 LSR A; the address is even. */
    f6 = (uint16_t)(f4 >> 1);
    for (;;) {
        uint16_t address, left, right;
        f0 = x;
        a = subtract(f6, f0, &carry);
        address = shift(a, &carry);
        a = add((uint16_t)(0u - y), center_x, &carry);
        left = (a & 0x8000u) ? 0 : a;
        a = add(y, center_x, &carry);
        right = right_edge(a, &carry);
        store(&table, address, (uint16_t)((left & 255u) | (right << 8)));

        x = f0;
        f0 = y;
        y = f4 = (uint16_t)(f4 - 2);
        a = add((uint16_t)(0u - x), center_x, &carry);
        left = (a & 0x8000u) ? 0 : a;
        carry = 0;
        a = add(x, center_x, &carry);
        right = right_edge(a, &carry);
        store(&table, y, (uint16_t)((left & 255u) | (right << 8)));
        y = f0;
        if (f2 & 0x8000u) {
            a = shift(y, &carry);
            a = shift(a, &carry);
            a = add(a, 6, &carry);
        } else {
            a = y;
            f0 = x;
            x = (uint16_t)(x - 1);
            a = subtract(a, f0, &carry);
            a = shift(a, &carry);
            a = shift(a, &carry);
            a = add(a, 10, &carry);
        }
        f2 = add(a, f2, &carry);
        f0 = y;
        y = (uint16_t)(y + 1);
        a = (uint16_t)(x - f0);
        carry = x >= f0;
        if (a & 0x8000u) {
            break;
        }
    }
    /* C3/0177 mirrors the upper half, including its centre row. Keep the
       ROM's strict fill tests: top==1 and bottom==223 retain their edge. */
    x = y = middle;
    if ((mode & 0x7f) == 1) {
        /* C3/0153..0175: colour windows mirror every second upper row.
           The lower half is half as tall, including its strict fill edge. */
        for (i = 0; i < ((unsigned)radius + 1) / 2; i++) {
            x = (uint16_t)(x - 4);
            store(&table, y, load(&table, x));
            y = (uint16_t)(y + 2);
        }
    } else {
        for (i = 0; i <= (unsigned)radius; i++) {
            x = (uint16_t)(x - 2);
            store(&table, y, load(&table, x));
            y = (uint16_t)(y + 2);
        }
    }
    /* C3/0185's high mode bit preserves previous rows outside the newly
       drawn aperture. FF9E uses80 for its growing/holding/shrinking pulse. */
    if (mode & 0x80) {
        return;
    }
    if ((unsigned)center_y + ((mode & 0x7f) == 1 ? radius / 2 : radius) < 223) {
        for (i = (unsigned)center_y + ((mode & 0x7f) == 1 ? radius / 2 : radius);
             i < FIELD_IRIS_LINES; i++) {
            lines[i] = 0x0001;
        }
    }
    if ((int)center_y - radius > 1) {
        for (i = 0; i < FIELD_IRIS_LINES && i < (unsigned)(center_y - radius); i++) {
            lines[i] = 0x0001;
        }
    }
}

void field_iris_build(uint16_t lines[FIELD_IRIS_LINES], uint8_t center_x, uint8_t center_y,
                      uint8_t radius)
{
    field_iris_build_mode(lines, center_x, center_y, radius, 0);
}

void field_wipe_step(uint8_t edges[FIELD_IRIS_LINES], int closing, uint8_t seed,
                     const uint8_t random[256])
{
    unsigned count = 0, delta = 0, carry = closing != 0, high = 0;
    for (unsigned y = 0; y < FIELD_IRIS_LINES; y++) {
        if (!count) {
            seed = random[seed];
            count = high + (seed & 31) + 3 + carry;
            seed = random[seed];
            delta = (seed & 3) + 8;
            carry = 0;
        }
        int edge = (int)edges[y] + (closing ? -(int)delta - 1 + (int)carry : (int)(delta + carry));
        /* On underflow C3/02CD loads the direct page with TDC. Its
           high byte survives into the next TAY and extends that run. */
        if (edge < 0) {
            edge = 0;
            high = 0x300;
        }
        if (edge > 255) {
            edge = 255;
        }
        edges[y] = (uint8_t)edge;
        --count;
        carry = 0; /* CPX sets carry only after the last row. */
    }
}

void field_wipe_build(uint16_t lines[161], const uint8_t edges[FIELD_IRIS_LINES], unsigned kind)
{
    for (unsigned y = 0; y < 160; y++) {
        /* Window 2 hides the inclusive SNES span. Keep its complement,
           cropped to the same 8,32 origin as the other field windows. */
        int edge = edges[y + 32] + (int)(kind & 1) - 8;
        if (edge < 0) {
            edge = 0;
        }
        if (edge > 240) {
            edge = 240;
        }
        lines[y] = (uint16_t)((kind & 1) ? (edge < 240 ? (edge << 8) | 240 : 0) : edge);
    }
    lines[160] = 0;
}

/* C3/0EFA and1025, adapted from the same pinned MIT reconstruction.
   Only the original256-line window table is scratch; no source WRAM is
   emulated. The caller receives its224 display lines. */
__attribute__((optimize("O2"))) void field_quad_build(uint16_t lines[FIELD_IRIS_LINES],
                                                      const uint8_t xy[8])
{
    enum {
        EDGE_ROWS = 258,
        EMPTY_PAIRS = 0x00010001,
        SHIFTED_EMPTY_PAIR = 0x0100,
        EMPTY_PAIR = 1,
        BANK_END = 255
    };

    uint32_t pairs[EDGE_ROWS / 2];
    uint8_t *rows = (uint8_t *)pairs;
    unsigned i, e = 0, top = xy[1], bottom = 0, side = 0, first_up = 1;
    for (i = 0; i < EDGE_ROWS / 2; i++) {
        pairs[i] = EMPTY_PAIRS;
    }
    /* Equal Y chooses the later vertex in the source CMP/BCC chain. */
    for (i = 1; i < 4; i++) {
        if (xy[i * 2 + 1] <= top) {
            top = xy[i * 2 + 1];
            e = i;
        }
    }
    for (i = 0; i < 4; i++, e = (e + 1) & 3) {
        unsigned n = (e + 1) & 3, xa = xy[e * 2], ya = xy[e * 2 + 1], xb = xy[n * 2],
                 yb = xy[n * 2 + 1];
        uint16_t delta, dy, error, x;
        unsigned carry, left, count;
        if (yb < ya && first_up) {
            side = 1;
            bottom = ya;
            first_up = 0;
        }
        if (ya == yb) {
            /* The source's flat edge writes the same side on consecutive
               rows, rather than inventing a horizontal span. */
            unsigned lo = (uint8_t)(xa - xb) & 0x80 ? xa : xb, hi = lo == xa ? xb : xa;
            rows[ya * 2 + side] = (uint8_t)lo;
            rows[ya * 2 + side + 2] = (uint8_t)hi;
            continue;
        }
        if (yb < ya) {
            unsigned t = xa;
            xa = xb;
            xb = t;
            t = ya;
            ya = yb;
            yb = t;
        }
        dy = (uint16_t)(yb - ya);
        x = (uint16_t)xa;
        carry = xb >= xa;
        delta = (uint16_t)(xb - xa);
        left = (delta & 0x8000u) != 0;
        if (!left) {
            carry = 1;
            error = subtract(delta, dy, &carry);
        } else {
            delta = (uint16_t)(0u - delta);
            error = subtract(dy, delta, &carry);
        }
        for (count = 0; count < dy; count++) {
            uint16_t a = error;
            if (!(a & 0x8000u)) {
                do {
                    x = (uint16_t)(left ? x - 1 : x + 1);
                    a = subtract(a, dy, &carry);
                } while (!(a & 0x8000u));
            }
            error = add(a, delta, &carry);
            rows[(ya + count) * 2 + side] = (uint8_t)x;
        }
    }
    /* All-flat input never increments the source table pointer before its
       unconditional DEC. The final fill then writes the shifted0001
       pattern: 0100 in each visible word. Preserve that source edge case. */
    /* At bottom255 the source's (256-bottom-1)*2-1 wraps to FFFF.
       MVN then propagates the empty pair over the whole bank, including
       every displayed line. Keep this original clipping edge case. */
    uint16_t outside = first_up ? SHIFTED_EMPTY_PAIR : EMPTY_PAIR;
    unsigned first =
        first_up || bottom == BANK_END || top >= FIELD_IRIS_LINES ? FIELD_IRIS_LINES : top + 1;
    unsigned last = bottom > FIELD_IRIS_LINES ? FIELD_IRIS_LINES : bottom;
    for (i = 0; i < first; i++) {
        lines[i] = outside;
    }
    if (i < last) {
        memcpy(lines + i, rows + i * 2, (last - i) * sizeof(*lines));
        i = last;
    }
    for (; i < FIELD_IRIS_LINES; i++) {
        lines[i] = outside;
    }
}
