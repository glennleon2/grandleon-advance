/* Adapted from the MIT BelthasarProject move.c caption family, pinned at
   9dcdf6261fa1b85ad282bfa82222350008633032; original C0/274D,3E84. */
#include "field_caption.h"
#include "byte_access.h"
#include <string.h>

int field_caption_command(EventVm *v, unsigned op, const uint8_t *p)
{
    uint8_t *m = v->system;
    switch (op) {
    case 0x29:
        if ((p[0] & 0x7f) >= FIELD_CAPTION_RECORDS) {
            return 0;
        }
        m[0x1d36] |= 4;
        m[0x1d35] |= 4;
        m[0x1d39] = m[0x1d3a] = 0;
        m[0xbe9] = (uint8_t)(p[0] & 0x80 ? 2 : 1);
        m[0x1d9] = p[0] & 0x7f;
        m[0x1dd] = p[0] & 0x7f;
        store16(m + 0xbe1, field_caption_offsets[p[0] & 0x7f]);
        return 1;
    case 0x2a:
    case 0x2b:
    case 0x32:
        m[0x154] |= (uint8_t)(op == 0x2a ? 4 : op == 0x2b ? 8 : 16);
        return 2;
    case 0x2c:
        m[0x1d3f] = m[0x1d40] = 0;
        store16(m + 0x1d8f, p[0] * 8);
        store16(m + 0x1d91, p[1] * 8);
        return 2;
    case 0x2f:
        m[0xbe3] = p[0];
        m[0xbe4] = p[1];
        return 1;
    default:
        return 0;
    }
}

void field_caption_reset(FieldCaption *c)
{
    /* Runs on every scene entry: the IWRAM word fill, not a byte loop. */
    memset(c->tiles, 0, sizeof(c->tiles));
    memset(c->line, 0, sizeof(c->line));
    c->enabled = 0;
    c->revision = 0;
}

void field_caption_effect(FieldCaption *c, const EventEffect *effect)
{
    if (effect->opcode == 0x29) {
        c->enabled = 1;
    }
}

static void next_line(uint8_t *m, unsigned cursor)
{
    unsigned col = m[0xbe3] & 31, row = m[0xbe4] & 63;
    store16(m + 0xbe1, (cursor + 1) & 65535);
    store16(m + 0x1d9, col);
    store16(m + 0xbe5, 0x7000 + row * 32 + col);
    store16(m + 0xbe7, 64 - col * 2);
    ++m[0xbe4];
    m[0x146] |= 0x20;
}

void field_caption_tick(FieldCaption *c, EventVm *v)
{
    uint8_t *m = v->system;
    unsigned flags = m[0x154], i;
    if (flags & 0x1c) {
        if (flags & 0x10) {
            unsigned cursor = m[0xbe1] | m[0xbe2] << 8, w = 0;
            for (i = 0; i < FIELD_CAPTION_COLUMNS; i++) {
                c->line[i] = 0;
            }
            for (;;) {
                unsigned ch = cursor < field_caption_text_size ? field_caption_text[cursor] : 0x80;
                if (ch & 0x80) {
                    m[0x154] &= (uint8_t)~0x10;
                    next_line(m, cursor);
                    ++m[0xbe4];
                    break;
                }
                if (ch == '/') {
                    next_line(m, cursor);
                    break;
                }
                /* The verified source catalog never exceeds32 cells. Keep
                   malformed data bounded instead of corrupting host state. */
                if (w < FIELD_CAPTION_COLUMNS) {
                    c->line[w] = (uint8_t)(ch == ' ' ? 0 : ch == '.' ? 0x1b : ch - 0x40);
                }
                ++w;
                cursor = (cursor + 1) & 65535;
            }
        } else {
            m[0x146] |= (uint8_t)((flags & 12) << 1);
            m[0x154] &= (uint8_t)~12;
        }
    }
    /* NMI priority matters: clearing both pages consumes two frames; a
       pending text line waits for them and is not silently committed early. */
    flags = m[0x146];
    if (flags && flags <= 4) {
        return;
    }
    if (flags & 8) {
        for (i = 0; i < 1024; i++) {
            c->tiles[i] = 0;
        }
        m[0x146] &= (uint8_t)~8;
        ++c->revision;
    } else if (flags & 16) {
        for (i = 1024; i < FIELD_CAPTION_TILES; i++) {
            c->tiles[i] = 0;
        }
        m[0x146] &= (uint8_t)~16;
        ++c->revision;
    } else if (flags & 32) {
        unsigned address = m[0xbe5] | m[0xbe6] << 8, bytes = m[0xbe7] | m[0xbe8] << 8;
        unsigned cells = bytes / 2;
        if (cells > FIELD_CAPTION_COLUMNS) {
            cells = FIELD_CAPTION_COLUMNS;
        }
        for (i = 0; i < cells; i++) {
            if (address + i >= 0x7000 && address + i < 0x7800) {
                c->tiles[address + i - 0x7000] = c->line[i];
            }
        }
        m[0x146] &= (uint8_t)~32;
        ++c->revision;
    }
}

enum {
    CELL_PIXELS = 8,
    WORD_GAP = 5, /* blank columns between two words' ink */
    PERIOD = 27,  /* cells 1..26 are A..Z */
    TILE_WORDS = FIELD_CAPTION_TILE_WORDS,
};

typedef struct CaptionPen {
    uint16_t *row; /* the line's map entries */
    FieldCaptionTiles *set;
    unsigned x;
    uint32_t tile[TILE_WORDS];
} CaptionPen;

void field_caption_tiles_begin(FieldCaptionTiles *set, uint32_t *tiles)
{
    memset(set, 0, sizeof(*set));
    set->tiles = tiles;
    set->count = 1;
}

static int same_tile(const uint32_t *a, const uint32_t *b)
{
    unsigned i;
    for (i = 0; i < TILE_WORDS; i++) {
        if (a[i] != b[i]) {
            return 0;
        }
    }
    return 1;
}

/* The tile's number in the set, added if it is new; 0 when the set is full. */
static unsigned tile_number(FieldCaptionTiles *set, const uint32_t tile[TILE_WORDS])
{
    uint32_t mix = tile[0] ^ tile[1] >> 1 ^ tile[2] >> 2 ^ tile[3] >> 3 ^ tile[4] << 1 ^
                   tile[5] << 2 ^ tile[6] << 3;
    uint8_t *link = &set->first[(mix ^ mix >> 9 ^ mix >> 18) % FIELD_CAPTION_TILE_CHAINS];
    unsigned number;
    for (number = *link; number; number = set->next[number]) {
        if (same_tile(set->tiles + number * TILE_WORDS, tile)) {
            return number;
        }
    }
    if (set->count == FIELD_CAPTION_VIDEO_TILES) {
        return 0;
    }
    number = set->count++;
    memcpy(set->tiles + number * TILE_WORDS, tile, TILE_WORDS * sizeof(*tile));
    set->next[number] = *link;
    *link = (uint8_t)number;
    return number;
}

/* Store the tile the pen has been drawing and leave the pen's tile clear. */
static void pen_store(CaptionPen *pen, unsigned column)
{
    uint32_t inked = 0;
    unsigned i;
    for (i = 0; i < TILE_WORDS; i++) {
        inked |= pen->tile[i];
    }
    if (inked) {
        pen->row[column] = (uint16_t)tile_number(pen->set, pen->tile);
        memset(pen->tile, 0, sizeof(pen->tile));
    }
}

/* Draw a letter at the pen. Its rows are at most five pixels wide, so they
   reach into one more tile at most. */
static void pen_letter(CaptionPen *pen, const FieldCaptionLetter *letter)
{
    unsigned shift = pen->x % CELL_PIXELS * 4;
    unsigned column = pen->x / CELL_PIXELS;
    unsigned i;
    for (i = 0; i < FIELD_CAPTION_LETTER_ROWS; i++) {
        pen->tile[i] |= letter->rows[i] << shift;
    }
    pen->x += letter->advance;
    if (pen->x / CELL_PIXELS == column) {
        return;
    }
    pen_store(pen, column);
    if (shift) {
        for (i = 0; i < FIELD_CAPTION_LETTER_ROWS; i++) {
            pen->tile[i] = letter->rows[i] >> (32 - shift);
        }
    }
}

static void pen_move(CaptionPen *pen, unsigned x)
{
    if (pen->x / CELL_PIXELS != x / CELL_PIXELS) {
        pen_store(pen, pen->x / CELL_PIXELS);
    }
    pen->x = x;
}

int field_caption_heading_plural(const uint8_t *cells, unsigned column)
{
    static const uint8_t word[] = {'G' - '@', 'R' - '@', 'A' - '@', 'P' - '@',
                                   'H' - '@', 'I' - '@', 'C' - '@'};
    enum { LAST = sizeof(word) - 1 };

    if (column < LAST || !bytes_equal(cells + column - LAST, word, sizeof(word))) {
        return 0;
    }
    for (unsigned next = column + 1; next < FIELD_CAPTION_COLUMNS; next++) {
        if (cells[next]) {
            return 0;
        }
    }
    return 1;
}

void field_caption_compose(const FieldCaption *caption, unsigned row, uint16_t *map,
                           FieldCaptionTiles *set)
{
    CaptionPen pen = {.row = map + row * FIELD_CAPTION_COLUMNS, .set = set};
    const uint8_t *cells = caption->tiles + row * FIELD_CAPTION_COLUMNS;
    unsigned blanks = 2;
    unsigned column;
    for (column = 0; column < FIELD_CAPTION_COLUMNS; column++) {
        unsigned cell = cells[column];
        if (!cell || cell > PERIOD) {
            blanks++;
            continue;
        }
        if (blanks == 1) {
            pen_move(&pen, pen.x + WORD_GAP - 1);
        } else if (blanks) {
            pen_move(&pen, column * CELL_PIXELS);
        }
        pen_letter(&pen, &field_caption_letters[cell - 1]);
        if (field_caption_heading_plural(cells, column)) {
            pen_letter(&pen, &field_caption_letters['S' - 'A']);
        }
        blanks = 0;
    }
    pen_store(&pen, pen.x / CELL_PIXELS);
}
