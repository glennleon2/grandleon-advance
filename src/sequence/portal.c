/* FF9B on the GBA's own layers: the original's two scripts run on the shared C3 interpreter, and
   the tasks they start are written out here by their source address. */
#pragma GCC optimize("O2")
#include "portal.h"
#include "byte_access.h"
#include "ending_assets.h"
#include "raster_scratch.h"
#include "field_iris.h"
#include "opening_animation.h"
#include "platform.h"
#include "render.h"
#include <string.h>

#define PORTAL_HOT __attribute__((section(".fast_portal"), target("arm"), noinline))

enum {
    LOW_BYTES = 0x7A00, /* the scripts' addresses reach $7E:78FF */
    OVERLAY_BASE = 0x3000,
    PAGE_A = 0x0A00,
    PAGE_B = 0x0B00,
    /* Direct-page variables the scripts write with F1. */
    MOSAIC_PERIOD = 0x49,
    MOSAIC_LEFT = 0x4A,
    ROLLING = 0x4B,
    MOSAIC_SIZE = 0x4C,
    MOSAIC_RANDOM = 0xFF,
    MOSAIC_LAST = 0x4D,
    CLOCK = 0x08,
    BRIGHTNESS = 0x038D,
    FULL_BRIGHTNESS = 15
};

enum {
    CENTRE_X = 0x80,
    CENTRE_Y = 0x70,
    MAP_CELLS = 32,
    TURNED_ROWS = 27,
    LINES = CTA_SCREEN_H,
    ROOM_COLOURS = 256,
    TRAVELLERS = 4, /* the party, then Magus, who only stands in the middle */
    ORBITING = 3,
    TRAVELLER_TILES = 64,
    HIDDEN_SPRITE = 0x200
};

/* VRAM beside the room's characters, which fill the first two blocks. */
enum {
    WHIRL_TILES = 0x06008000,
    WHIRL_CHAR_BLOCK = 2,
    WHIRL_SCREEN = 27,
    STILL_SCREEN = 28,
    TURNED_SCREEN = 29,
    TRAVELLER_VRAM = 0x06010000,
    WHIRL_PALETTE = 1,
    WHIRL_COLOUR = 21, /* CGRAM $15-$17 */
    WHIRL_COLOURS = 3
};

/* The picture's rows change BG3's scroll, then the affine words nothing reads, then the windows. */
enum { ROW_FIRST = 7, ROW_WORDS = 10, ROW_WINDOWS = 9 };

/* A record of $7E:0051: one character on his way round. */
typedef struct Traveller {
    const CtOpeningAnim *animation;
    uint16_t sprite; /* in ct_opening_sprites */
    uint16_t angle;  /* $5B: 1,024 to a turn */
    uint16_t frame, shown;
    uint8_t distance; /* $5D */
    uint8_t x, y;     /* $54, $55 */
    uint8_t facing, listed_facing, step, left, started, present;
} Traveller;

typedef struct Portal {
    uint8_t low[LOW_BYTES];
    uint16_t still[MAP_CELLS * MAP_CELLS];
    uint16_t oam[128 * 4];
    uint16_t colours[ROOM_COLOURS + TRAVELLERS * 16];
    uint16_t palette[2 * ROOM_COLOURS];
    uint32_t registers[VIDEO_RASTER_WORDS];
    uint16_t room_circle[FIELD_IRIS_LINES], whirl_circle[FIELD_IRIS_LINES];
    uint16_t wave[FIELD_IRIS_LINES];
    Traveller travellers[TRAVELLERS];
    uint16_t spin;       /* $A9 */
    uint16_t wave_phase; /* $4F */
    int16_t cosine, sine; /* $1F, $21 */
    uint16_t origin_x, origin_y; /* $27, $29 */
    uint8_t upload_next; /* $AD */
    uint8_t room_radius, whirl_radius; /* $3D, $3F */
    uint8_t mosaic;      /* $2106's size */
    uint8_t inside_only; /* $2125 = $0C: the characters show in the whirl alone */
    uint8_t room_still, room_turned; /* always one GBA layer each */
    uint8_t shown_brightness, page, ready;
    int8_t left, top; /* the SNES sprite pixel at the picture's corner */
} Portal;

typedef char PortalFits[sizeof(Portal) <= 240 * 160 + 256 ? 1 : -1];
typedef char PortalPagesFit[2 * LINES * ROW_WORDS * 4 <= RASTER_SCRATCH_BYTES ? 1 : -1];

static Portal *portal(void)
{
    return render_storage_scratch();
}

const uint8_t *portal_low(void)
{
    return portal()->low;
}

/* ------------------------------------------------------------ the arithmetic -- */
/* $7E:3465: the sine, and the carry its table compare leaves behind. */
static int sine(const CtRaceIo *io, unsigned angle, unsigned *carry)
{
    *carry = (angle & 0x3FF) >= 0x200;
    return (int16_t)CtSeqSine(io, angle);
}

/* $7E:3461. */
static int cosine(const CtRaceIo *io, unsigned angle, unsigned *carry)
{
    return sine(io, angle + 0x100, carry);
}

/* $7E:34FB, entered with the carry clear. */
static unsigned square_root(int value)
{
    unsigned root = 0;
    value -= 1;
    while (value >= 0) {
        value -= (int)root;
        if (value < 0) {
            break;
        }
        root++;
        value -= (int)root;
    }
    return root;
}

/* $7E:5872: the angle of (x, y) from the tangents at $58F8. */
static unsigned direction(const CtRaceIo *io, int x, int y)
{
    enum { TANGENTS = 0x58F8, TANGENT_WORDS = 64, RIGHT_ANGLE = 0x100 };

    const uint8_t *tangents = io->overlay + (TANGENTS - OVERLAY_BASE);
    int left = x < 0, up = y < 0;
    unsigned across = (unsigned)(left ? -x : x), down = (unsigned)(up ? -y : y);
    if (across <= 1) {
        return up ? RIGHT_ANGLE : 3 * RIGHT_ANGLE;
    }
    unsigned quotient = (down << 8) / (across - 1), entry = 1;
    while (entry < TANGENT_WORDS && quotient >= load16(tangents + entry * 2)) {
        entry++;
    }
    unsigned angle = (entry - 1) * 4;
    if (left != up) {
        return (up ? 2u : 4u) * RIGHT_ANGLE - angle;
    }
    return up ? angle : angle + 2 * RIGHT_ANGLE;
}

/* ----------------------------------------------------------- the characters -- */
/* $7E:7642: the walk each character turns with. */
static const uint8_t walks[7] = {0x41, 0x35, 0x22, 0x34, 0x03, 0x00, 0x3C};

/* $7E:7649: his place on the circle round the middle. */
static void place_on_circle(Traveller *t, const CtRaceIo *io)
{
    int x = t->x - CENTRE_X, y = t->y - CENTRE_Y;
    t->angle = (uint16_t)direction(io, x, y);
    t->distance = (uint8_t)square_root(x * x + y * y);
}

/* The colours the room gave him, with those of his weapon. */
static void take_colours(uint16_t *out, const EventVm *vm, const EventActor *actor, unsigned sprite)
{
    const uint16_t *colours = actor && actor->palette < vm->palette_count
                                  ? vm->palettes[actor->palette].colors
                                  : ct_gba_sprites[sprite].palette;
    memcpy(out, colours, 16 * sizeof *out);
}

static const EventActor *shown_actor(const EventVm *vm, unsigned id)
{
    for (unsigned i = 0; i < vm->actor_count; i++) {
        const EventActor *a = vm->actors + i;
        if (a->sprite == id && a->defined && a->visible && !a->dead && a->positioned) {
            return a;
        }
    }
    return 0;
}

/* $7E:74F5. The original keeps the places of the last battle's formation, where everyone still
   stands; here they are read from the room. */
static void travellers_begin(Portal *p, const EventVm *vm, int camera_x, int camera_y,
                             const CtRaceIo *io)
{
    enum { SAVED_SEATS = 0x2980, MAGUS = 6, MAGUS_Y = CENTRE_Y - 1, MAGUS_X = 0x78, MEMBERS = 7 };

    for (unsigned i = 0; i < TRAVELLERS; i++) {
        Traveller *t = p->travellers + i;
        unsigned id = i < ORBITING ? vm->system[SAVED_SEATS + i] : MAGUS;
        const EventActor *actor = id < MEMBERS ? shown_actor(vm, id) : 0;
        if (id >= MEMBERS || (!actor && i < ORBITING)) {
            continue;
        }
        t->present = 1;
        t->sprite = ct_opening_sprite_indices[id];
        t->animation = ct_opening_animation(ct_opening_sprites + t->sprite, walks[id]);
        t->x = (uint8_t)(actor ? actor->x - camera_x : MAGUS_X);
        t->y = (uint8_t)(actor ? actor->y - camera_y : MAGUS_Y);
        t->facing = actor && i < ORBITING ? actor->facing & 3 : 0;
        t->frame = t->animation->frames[t->facing];
        t->shown = 0xFFFF;
        place_on_circle(t, io);
        take_colours(p->colours + ROOM_COLOURS + i * 16, vm, actor, t->sprite);
    }
}

/* $7E:76BC: his next place, and the way he faces there. */
static void orbit(Portal *p, Traveller *t, const CtRaceIo *io)
{
    static const uint8_t facings[4] = {3, 1, 2, 0}; /* 771D */
    unsigned angle = p->spin + t->angle, carry;
    int distance = (int8_t)t->distance;
    t->facing = facings[(angle + 0x80) >> 8 & 3];
    int across = cosine(io, angle, &carry) * distance;
    t->x = (uint8_t)((across >> 8) + CENTRE_X + (int)carry);
    int down = sine(io, angle, &carry) * distance;
    t->y = (uint8_t)((down >> 8) + CENTRE_Y + (int)carry);
}

/* $7E:7316. Under $80 the distance shrinks to nothing, then trembles between -1 and 0. */
static void draw_in(Traveller *t)
{
    if (t->distance != 0x80) {
        t->distance = (uint8_t)(t->distance + (t->distance > 0x80 ? 1 : -1));
    }
}

/* $7E:77AE. A new facing first runs the old one's list out, a step each refresh. */
static void animate(Traveller *t)
{
    const CtOpeningAnim *list = t->animation;
    if (t->started && t->facing == t->listed_facing && --t->left) {
        return;
    }
    if (!t->started || t->step >= list->count) {
        t->started = 1;
        t->listed_facing = t->facing;
        t->step = 0;
    }
    t->frame = list->frames[t->step * 4 + t->listed_facing];
    t->left = list->durations[t->step];
    t->step++;
}

static void upload(Portal *p, unsigned index)
{
    const Traveller *t = p->travellers + index;
    const CtGbaSprite *g = ct_gba_sprites + t->sprite;
    unsigned first = g->tile_start[t->shown], count = g->tile_start[t->shown + 1] - first;
    count = count > TRAVELLER_TILES ? TRAVELLER_TILES : count;
    platform_queue_tiles(ct_obj_tile_indices[t->sprite] + first, g->tiles,
                         (volatile uint8_t *)TRAVELLER_VRAM + index * TRAVELLER_TILES * 32, count);
}

/* $7E:7721's first half: at most one new pose a refresh, in turn. */
static void next_pose(Portal *p)
{
    for (unsigned tries = 0; tries < TRAVELLERS; tries++) {
        unsigned index = p->upload_next;
        Traveller *t = p->travellers + index;
        p->upload_next = (uint8_t)((index + 1) % TRAVELLERS);
        if (t->present && t->frame != t->shown) {
            t->shown = t->frame;
            upload(p, index);
            return;
        }
    }
}

static void place_sprites(Portal *p)
{
    enum { PIECE_SIZE = 3 };

    unsigned used = 0;
    for (unsigned i = 0; i < TRAVELLERS; i++) {
        const Traveller *t = p->travellers + i;
        if (!t->present) {
            continue;
        }
        const CtOpeningSprite *s = ct_opening_sprites + t->sprite;
        const CtGbaSprite *g = ct_gba_sprites + t->sprite;
        int left = t->x - s->anchor_x - p->left, top = t->y - s->anchor_y - p->top;
        const CtGbaPiece *piece = g->pieces + g->piece_start[t->shown];
        const CtGbaPiece *end = g->pieces + g->piece_start[t->shown + 1];
        for (; piece < end && used < 128; piece++) {
            int x = left + piece->x, y = top + piece->y;
            if (x <= -64 || x >= CTA_SCREEN_W || y <= -64 || y >= CTA_SCREEN_H) {
                continue;
            }
            uint16_t *out = p->oam + used++ * 4;
            out[0] = (uint16_t)((y & 0xFF) | (piece->attr >> 2 & PIECE_SIZE) << 14);
            out[1] = (uint16_t)((x & 0x1FF) | (piece->attr & PIECE_SIZE) << 14);
            out[2] = (uint16_t)((i * TRAVELLER_TILES + piece->tile) | i << 12);
        }
    }
    while (used < 128) {
        p->oam[used++ * 4] = HIDDEN_SPRITE;
    }
}

/* ----------------------------------------------------------------- the tasks -- */
/* $7E:737E: $2106 from the size the script keeps, or a new one of four every fourth refresh. */
static void set_mosaic(Portal *p)
{
    enum { TRIES = 16 };

    uint8_t *w = p->low, size = w[MOSAIC_SIZE];
    if (size != MOSAIC_RANDOM) {
        p->mosaic = size & 15;
        return;
    }
    if (w[CLOCK] & 3) {
        return;
    }
    uint8_t value = 0;
    int carry = 0;
    for (unsigned i = 0; i < TRIES; i++) {
        value = (uint8_t)((CtSeqRng02DD8(w, value, &carry, 0) & 0x30) + 0x20 + carry);
        if (value != w[MOSAIC_LAST]) {
            break;
        }
    }
    w[MOSAIC_LAST] = value;
    p->mosaic = value >> 4;
}

/* $7E:7193: the opening's mosaic grows a step each period and starts over at eight. */
static void step_mosaic(uint8_t *w)
{
    if (!--w[MOSAIC_LEFT]) {
        w[MOSAIC_LEFT] = w[MOSAIC_PERIOD];
        w[MOSAIC_SIZE] = (w[MOSAIC_SIZE] + 1) & 7;
    }
}

/* $7E:73C6: the turned layer's matrix from script A's scale, angle and origin. */
static void turn_room(Portal *p, const CtRaceIo *io)
{
    const uint8_t *a = p->low + PAGE_A;
    unsigned carry, scale = a[0] >> 2;
    int across = cosine(io, load16(a + 10), &carry), down = sine(io, load16(a + 10), &carry);
    int x = (int)((unsigned)(across < 0 ? -across : across) * scale >> 3);
    int y = (int)((unsigned)(down < 0 ? -down : down) * scale >> 3);
    p->cosine = (int16_t)(across < 0 ? -x : x);
    p->sine = (int16_t)(down < 0 ? -y : y);
    p->origin_x = load16(a + 2);
    p->origin_y = load16(a + 4);
}

/* $7E:7325: the two windows, the room's and the whirl's. */
static void draw_circles(Portal *p)
{
    const uint8_t *b = p->low + PAGE_B;
    if (b[12] != p->room_radius) {
        p->room_radius = b[12];
        field_iris_build(p->room_circle, CENTRE_X, CENTRE_Y, p->room_radius);
    }
    if (b[0] != p->whirl_radius) {
        p->whirl_radius = b[0];
        field_iris_build(p->whirl_circle, CENTRE_X, CENTRE_Y, p->whirl_radius);
    }
}

/* $7E:73AA: the whirl's scroll climbs a line each refresh and a new one enters below. */
static void move_wave(Portal *p, const CtRaceIo *io)
{
    unsigned carry;
    memmove(p->wave, p->wave + 1, sizeof p->wave - sizeof *p->wave);
    p->wave_phase = (uint16_t)(p->wave_phase + load16(p->low + PAGE_B + 16));
    p->wave[FIELD_IRIS_LINES - 1] = (uint16_t)(sine(io, p->wave_phase, &carry) >> 2);
}

/* $7E:7286, called by script A: one of four ways to turn next. The table allows for the two bytes
   the interpreter steps over afterwards. */
static int choose_turn(uint8_t *w, unsigned page, unsigned target, const CtRaceIo *io)
{
    enum { CHOOSE = 0x7286, TURNS = 0x729C, SEED = 0x039B, RANDOM = 0xFE00 };

    if (target != CHOOSE) {
        return -1;
    }
    if (w[ROLLING]) {
        w[SEED]++;
        unsigned turn = CtSeqRomByte(io, RANDOM + w[SEED]) & 6;
        store16(w + page + 0x20, load16(w + TURNS + turn));
    }
    return 0;
}

static unsigned run_task(uint8_t *w, unsigned slot, unsigned task, const CtRaceIo *io)
{
    Portal *p = portal();
    switch (task) {
    case 0x3749:
        (void)CtSeqScript(w, PAGE_A, io, choose_turn);
        break;
    case 0x3754:
        (void)CtSeqScript(w, PAGE_B, io, choose_turn);
        break;
    case 0x34E3:
        return CtSeqTaskFade(w, slot, task, io);
    case 0x7193:
        step_mosaic(w);
        break;
    case 0x72FF:
        for (unsigned i = 0; i < TRAVELLERS; i++) {
            draw_in(p->travellers + i);
        }
        break;
    case 0x7325:
        draw_circles(p);
        break;
    case 0x737E:
        set_mosaic(p);
        break;
    case 0x73AA:
        move_wave(p, io);
        break;
    case 0x73C6:
        turn_room(p, io);
        break;
    case 0x76A5:
        p->spin = (uint16_t)(p->spin + load16(w + PAGE_B + 4));
        for (unsigned i = 0; i < ORBITING; i++) {
            orbit(p, p->travellers + i, io);
        }
        break;
    case 0x7721:
        next_pose(p);
        place_sprites(p);
        for (unsigned i = 0; i < TRAVELLERS; i++) {
            if (p->travellers[i].present) {
                animate(p->travellers + i);
            }
        }
        break;
    default:
        CtSeqFault(io, task, CT_SEQ_FAULT_TASK);
        break;
    }
    return task;
}

/* The source's uploads. Only the whirl's colours, $7E:78AB, are a step of the picture. */
static unsigned run_hook(uint8_t *w, unsigned slot, unsigned hook, const CtRaceIo *io)
{
    (void)slot;
    switch (hook) {
    case 0x380B: /* OAM */
    case 0x3843:
    case 0x388B: /* CGRAM */
    case 0x783C: /* the turned map */
    case 0x7868: /* a pose */
        break;
    case 0x78AB:
        if (!(w[CLOCK] & 7)) {
            uint16_t *c = portal()->colours + WHIRL_COLOUR, first = c[0];
            c[0] = c[1];
            c[1] = c[2];
            c[2] = first;
            portal()->shown_brightness = 0xFF;
        }
        break;
    default:
        CtSeqFault(io, hook, CT_SEQ_FAULT_VISUAL);
        break;
    }
    return hook;
}

/* ----------------------------------------------------------------- the picture -- */
/* $7E:7441: every cell of the turned layer takes the cell its matrix points at. The original's
   additions chain their carries, and so do these. */
PORTAL_HOT static void turn_map(const Portal *p, const uint16_t *source, uint16_t *out)
{
    unsigned c = (uint16_t)p->cosine, s = (uint16_t)p->sine, minus_s = (uint16_t)-p->sine;
    unsigned x = ((p->origin_x << 4) + c + 1 - minus_s) << 5;
    unsigned y = (((p->origin_y << 4) + minus_s) & 0xFFFF) + c + 1;
    unsigned carry = y >> 12 & 1;
    x = -x & 0xFFFF;
    y = -(y << 4) & 0xFFFF;
    unsigned step_x = c << 1 & 0xFFFF, row_x = s << 1 & 0xFFFF;
    for (unsigned rows = TURNED_ROWS; rows--;) {
        y += c + carry;
        carry = y >> 16;
        y &= 0xFFFF;
        x += row_x + carry;
        carry = x >> 16;
        x &= 0xFFFF;
        unsigned cell_x = x, cell_y = y;
        for (unsigned cells = MAP_CELLS; cells--;) {
            cell_y += minus_s + carry;
            carry = cell_y >> 16;
            cell_y &= 0xFFFF;
            cell_x += step_x + carry;
            carry = cell_x >> 16;
            cell_x &= 0xFFFF;
            /* A byte offset: 64 to a row, and the carry can only fill the bit it drops. */
            unsigned at = ((cell_x >> 8) + (cell_y >> 8) * 64 + carry) & 0x7FE;
            *out++ = source[at >> 1];
            carry = 0;
        }
    }
}

/* A circle's line as WIN0H's edges: the source's are inclusive, and left past right is none. */
static inline __attribute__((always_inline)) unsigned window_edges(unsigned line, int crop)
{
    int left = (int)(line & 0xFF) - crop, right = (int)(line >> 8) + 1 - crop;
    left = left < 0 ? 0 : left;
    right = right > CTA_SCREEN_W ? CTA_SCREEN_W : right;
    return left < right ? (unsigned)(left << 8 | right) : 0;
}

/* The SNES line at the picture's top; its layers and windows start a line below its sprites. */
static inline __attribute__((always_inline)) unsigned first_line(const Portal *p)
{
    return (unsigned)p->top + 1;
}

/* Rows 0 to 159; row 0 goes to `first`, the rest where DMA0 reads them. */
PORTAL_HOT static void build_rows(const Portal *p, uint32_t *first, uint32_t *rows)
{
    uint32_t *out = first;
    unsigned top = first_line(p);
    for (unsigned line = 0; line < LINES; line++) {
        unsigned source = line + top;
        unsigned scroll = p->wave[source];
        out[0] = ((scroll + (unsigned)p->left) & 0x1FF) |
                 ((scroll + top) & 0x1FF) << 16;
        out[ROW_WINDOWS] = window_edges(p->whirl_circle[source], p->left) |
                           window_edges(p->room_circle[source], p->left) << 16;
        out = line ? out + ROW_WORDS : rows;
    }
}

/* The colours at the script's brightness. */
PORTAL_HOT static void shade_colours(uint16_t *out, const uint16_t *in, unsigned count,
                                     unsigned brightness)
{
    enum { ROUND = 7 };

    uint32_t scale = brightness * 0x1112; /* sixteenths of 65,536, a little over n / 15 */
    while (count--) {
        unsigned colour = *in++;
        unsigned red = ((colour & 31) * scale + ROUND * 0x1000) >> 16;
        unsigned green = ((colour >> 5 & 31) * scale + ROUND * 0x1000) >> 16;
        unsigned blue = ((colour >> 10 & 31) * scale + ROUND * 0x1000) >> 16;
        *out++ = (uint16_t)(red | green << 5 | blue << 10);
    }
}

/* The whirl is in front inside its circle; the room's second layer is halved with the turned
   first one, which shows within its own. */
static void set_registers(Portal *p)
{
    enum {
        STILL = 2, /* BG1 */
        TURNED = 4,
        WHIRL = 8,
        SPRITES = 0x10,
        MATH = 0x20,
        OBJ_LINEAR = 0x40,
        BOTH_WINDOWS = 0x6000,
        HALVES = 8 | 8 << 8,
        BLEND = 0x40,
        MOSAIC_ON = 0x40
    };

    uint32_t *r = p->registers;
    unsigned outside = p->inside_only ? 0 : SPRITES;
    uint32_t place = (uint32_t)p->left | first_line(p) << 16;
    r[0] = OBJ_LINEAR | BOTH_WINDOWS | (STILL | TURNED | WHIRL | SPRITES) << 8;
    r[1] = 8;
    r[2] = (uint32_t)(STILL_SCREEN << 8 | 2) << 16;
    r[3] = (TURNED_SCREEN << 8 | MOSAIC_ON | 3) |
           (uint32_t)(WHIRL_SCREEN << 8 | WHIRL_CHAR_BLOCK << 2) << 16;
    r[5] = r[6] = place;
    r[17] = CTA_SCREEN_H | CTA_SCREEN_H << 16;
    r[18] = (WHIRL | SPRITES) | (STILL | TURNED | MATH | outside) << 8 |
            (STILL | MATH | outside) << 16;
    r[19] = p->mosaic * 0x11u;
    r[20] = BLEND | STILL | TURNED << 8 | (uint32_t)HALVES << 16;
    r[21] = 0;
}

static uint32_t screen_block(unsigned block)
{
    return 0x06000000u + block * 0x800u;
}

/* Everything the first picture needs, queued with its registers so the room stays until then. */
static void load_first_picture(Portal *p)
{
    uint16_t *cells = (uint16_t *)raster_scratch() + LINES * ROW_WORDS * 2 * 2;
    for (unsigned i = 0; i < MAP_CELLS * MAP_CELLS; i++) {
        cells[i] = (uint16_t)((i / MAP_CELLS & 1) * 2 + (i & 1) + (WHIRL_PALETTE << 12));
    }
    platform_queue_copy(ct_portal_whirl_tiles, (volatile void *)WHIRL_TILES,
                        PORTAL_WHIRL_BYTES / 4);
    platform_queue_copy(cells, (volatile void *)(uintptr_t)screen_block(WHIRL_SCREEN), 512);
    platform_queue_copy(p->still, (volatile void *)(uintptr_t)screen_block(STILL_SCREEN), 512);
    for (unsigned i = 0; i < TRAVELLERS; i++) {
        if (p->travellers[i].present) {
            upload(p, i);
        }
    }
}

void portal_render(void)
{
    Portal *p = portal();
    uint8_t *w = p->low;
    if (!p->ready) {
        return;
    }
    platform_frame_bank(PLATFORM_BANK_PORTAL);
    if (p->ready == 1) {
        load_first_picture(p);
        p->ready = 2;
    }
    p->page ^= 1;
    uint32_t *rows = (uint32_t *)raster_scratch() + p->page * LINES * ROW_WORDS;
    uint16_t *turned = (uint16_t *)(w + 0x1400);
    turn_map(p, (const uint16_t *)(w + 0x0C00), turned);
    set_registers(p);
    build_rows(p, p->registers + ROW_FIRST, rows);
    g_video.raster = p->registers;
    g_video.raster_lines = rows;
    g_video.raster_first = ROW_FIRST;
    g_video.raster_width = ROW_WORDS;
    platform_queue_copy(turned, (volatile void *)(uintptr_t)screen_block(TURNED_SCREEN),
                        TURNED_ROWS * MAP_CELLS / 2);
    platform_queue_copy(p->oam, (volatile void *)0x07000000, sizeof p->oam / 4);
    if (w[BRIGHTNESS] != p->shown_brightness) {
        p->shown_brightness = w[BRIGHTNESS];
        unsigned brightness = w[BRIGHTNESS] & 15;
        shade_colours(p->palette, p->colours, ROOM_COLOURS + TRAVELLERS * 16, brightness);
        platform_queue_copy(p->palette, (volatile void *)0x05000000, sizeof p->palette / 4);
    }
}

/* ------------------------------------------------------------------- the frame -- */
static int no_visual(void *ctx, uint8_t *low, unsigned kind, unsigned address, unsigned slot)
{
    (void)ctx;
    (void)low;
    (void)kind;
    (void)address;
    (void)slot;
    return 0;
}

/* Script instruction 0B. Script B writes $2125 once, when everyone is inside the whirl. */
static void write_register(void *ctx, uint8_t reg, uint8_t value)
{
    enum { WOBJSEL = 0x25, INSIDE_WINDOW_2 = 0x0C };

    (void)ctx;
    if (reg == WOBJSEL) {
        portal()->inside_only = value == INSIDE_WINDOW_2;
    }
}

static void own_callbacks(Portal *p, CtRaceIo *io)
{
    io->ctx = p->low;
    io->visual = no_visual;
    io->ppu = write_register;
}

/* The original's view corner on one axis, on a whole cell and no more than `most` from ours. */
static int source_origin(int camera, int source, int most)
{
    int origin = source < camera - most ? camera - most : source;
    return (origin > camera ? camera : origin) & ~7;
}

int portal_begin(const WorldState *world, CtRaceIo *io)
{
    enum {
        SCRIPT_A = 0x7157,
        SCRIPT_B = 0x71A5,
        OPERAND = 0x0384,
        ROOM_MAP = 0x0C00,
        /* The crop stays on the original's 256x224 picture. */
        MOST_LEFT = 16,
        MOST_TOP = 56
    };

    Portal *p = portal();
    uint8_t *w = p->low;
    const EventVm *vm = &world->events;
    render_battle_scratch_release();
    memset(p, 0, sizeof *p);
    own_callbacks(p, io);
    int origin_x = source_origin(world->camera_x, event_source_camera(vm, 0), MOST_LEFT);
    int origin_y = source_origin(world->camera_y, event_source_camera(vm, 1), MOST_TOP);
    p->left = (int8_t)(world->camera_x - origin_x);
    p->top = (int8_t)(world->camera_y - origin_y);
    /* C3/0000 copies the program to $7E:3000; only the scripts' part is read as memory. */
    memcpy(w + OVERLAY_BASE, io->overlay, LOW_BYTES - OVERLAY_BASE);
    int column = origin_x >> 3, row = origin_y >> 3;
    render_field_plane_map(0, column, row, (uint16_t *)(w + ROOM_MAP));
    render_field_plane_map(1, column, row, p->still);
    for (unsigned i = 0; i < ROOM_COLOURS; i++) {
        p->colours[i] = REG16(0x05000000 + i * 2);
    }
    travellers_begin(p, vm, origin_x, origin_y, io);
    w[OPERAND] = 0x85;
    store16(w + 0x038E, 0x0202);
    store16(w + PAGE_A + 0x20, SCRIPT_A);
    store16(w + PAGE_B + 0x20, SCRIPT_B);
    /* 70CE and 70D1: each script starts its own task. */
    if (CtSeqScript(w, PAGE_A, io, choose_turn) < 0 || CtSeqScript(w, PAGE_B, io, choose_turn) < 0) {
        return 0;
    }
    w[0x3D] = w[0x3F] = 1;
    p->room_radius = p->whirl_radius = 1;
    field_iris_build(p->room_circle, CENTRE_X, CENTRE_Y, 0);
    field_iris_build(p->whirl_circle, CENTRE_X, CENTRE_Y, 0);
    w[BRIGHTNESS] = FULL_BRIGHTNESS;
    w[0x038C] = FULL_BRIGHTNESS;
    p->shown_brightness = 0xFF;
    for (unsigned i = 0; i < TRAVELLERS; i++) {
        p->travellers[i].shown = p->travellers[i].frame;
    }
    place_sprites(p);
    return 1;
}

int portal_frame(uint16_t joy, CtRaceIo *io)
{
    Portal *p = portal();
    own_callbacks(p, io);
    int result = CtSeqStageNmiHooks(p->low, joy, io, run_hook, run_task);
    (void)CtSeqStageSong(p->low, io);
    p->ready |= !p->ready;
    return CtSeqFailed(io) ? -1 : result;
}
