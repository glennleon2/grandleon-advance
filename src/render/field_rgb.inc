/* Field color math can need a different second operand at every pixel.
   Expand affected text planes to 8bpp so original and mixed colors can
   share a tile, even when all four background slots are occupied. */
#include <stddef.h>

enum {
    FIELD_RGB_TILES = 272,
    FIELD_RGB_HASH = 512,
    FIELD_RGB_SPRITES = 16,
    FIELD_RGB_OPERANDS = 12
};

typedef struct {
    const OamInfo *part;
    const uint16_t *ids;
    const uint32_t *masked;
    uint8_t across, bank, priority;
} FieldRgbObject;

typedef struct {
    const uint16_t *tiles;
    uint16_t before[3], after[2];
    uint8_t index, actor;
} FieldRgbSprite;

typedef struct {
    FieldRgbSprite pieces[FIELD_RGB_SPRITES];
    uint16_t raw[256], output[256];
    uint16_t banks;
    uint8_t count, first, last, valid;
} FieldRgbSprites;

typedef struct {
    const CtGbaScene *video;
    const CtGbaBg *layout;
    int scroll[4][2];
    unsigned tile_revision, source_flags;
    uint16_t fixed, mode, evy;
    uint16_t layer_rows[4];
    unsigned main, sub, target, reserved, direct;
} FieldRgbKey;

typedef struct {
    uint32_t art[FIELD_RGB_TILES][16];
    uint16_t map[4][1024], palette[256], tile_lookup[FIELD_RGB_HASH];
    uint32_t variant[FIELD_RGB_HASH];
    uint32_t animated[1024];
    uint8_t color_lookup[FIELD_RGB_HASH], translated[2][256];
    uint16_t previous_palette[256], previous_window[160], previous_phases[BG_ANIMATIONS];
    uint16_t tile_count, next_color;
    uint32_t palette_dependencies[8];
    uint32_t conflicting_inputs[8];
    uint32_t animated_dependencies[32];
    uint16_t mix_origin[256];
    FieldRgbSprites sprites;
    FieldRgbSprite current_sprites[FIELD_RGB_SPRITES];
    FieldRgbObject objects[FIELD_RGB_OPERANDS];
    uint8_t object_lookup[FIELD_RGB_HASH];
    FieldRgbKey key;
} FieldRgbScratch;

typedef char FieldRgbScratchFits[sizeof(FieldRgbScratch) <= sizeof(menu_cache) ? 1 : -1];

typedef struct {
    FieldRgbScratch *scratch;
    const uint16_t *source_palette;
    const uint16_t *window, *previous_window;
    const int8_t *wave;
    int wave_top;
    unsigned wave_layer;
    int scroll[4][2], left, right, top, bottom;
    uint16_t fixed;
    unsigned sub, mode, evy, reserved, next_color, tile_count, tile_limit, object_count, direct;
    /* Every mixed pixel's sub-screen operand is the pixel itself
       (field_rgb_self_operand). */
    unsigned self;
} FieldRgb;

volatile uint32_t g_field_rgb_profile[4]; /* cycles, tiles, palette cursor, outcome */

static int __attribute__((optimize("O2"))) field_rgb_same(const void *a, const void *b,
                                                          unsigned bytes)
{
    typedef uint16_t AliasHalfword __attribute__((may_alias));
    const AliasHalfword *left = a, *right = b;
    for (unsigned i = 0; i < bytes / 2; i++) {
        if (left[i] != right[i]) {
            return 0;
        }
    }
    return 1;
}

static inline __attribute__((always_inline)) void
field_rgb_remember(const uint16_t *palette, uint8_t *lookup, unsigned index)
{
    unsigned color = palette[index], slot = (color * 3931u) & (FIELD_RGB_HASH - 1);
    while (lookup[slot]) {
        if (palette[lookup[slot]] == color) {
            return;
        }
        slot = (slot + 1) & (FIELD_RGB_HASH - 1);
    }
    lookup[slot] = (uint8_t)index;
}

/* field_rgb_remember for colours 1-15 of each palette row in rows (bit n = row n), in
   index order. A call per colour, testing all 256, cost 24,000 cycles for 15 rows. */
static void __attribute__((noinline, optimize("O2")))
field_rgb_remember_rows(const uint16_t *palette, uint8_t *lookup, unsigned rows)
{
    for (unsigned row = 0; row < 16; row++) {
        if (!(rows & (1u << row))) {
            continue;
        }
        for (unsigned index = row * 16 + 1; index < row * 16 + 16; index++) {
            field_rgb_remember(palette, lookup, index);
        }
    }
}

static unsigned __attribute__((optimize("O2"))) field_rgb_index(uint16_t *palette, uint8_t *lookup,
                                                                unsigned reserved, unsigned *next,
                                                                unsigned color)
{
    unsigned slot = (color * 3931u) & (FIELD_RGB_HASH - 1), index;
    while ((index = lookup[slot])) {
        if (palette[index] == color) {
            return index;
        }
        slot = (slot + 1) & (FIELD_RGB_HASH - 1);
    }
    index = *next;
    while (index < 256 && (reserved & (1u << (index >> 4)))) {
        index = (index | 15u) + 1;
    }
    if (index == 256) {
        return 0;
    }
    *next = index + 1;
    palette[index] = (uint16_t)color;
    lookup[slot] = (uint8_t)index;
    return index;
}

static inline unsigned field_rgb_color(FieldRgb *b, unsigned color)
{
    return field_rgb_index(b->scratch->palette, b->scratch->color_lookup, b->reserved,
                           &b->next_color, color);
}

static void field_rgb_depends(FieldRgb *b, unsigned index)
{
    if (index < 256) {
        b->scratch->palette_dependencies[index >> 5] |= 1u << (index & 31);
    }
}

static void field_rgb_mix_origin(FieldRgb *b, unsigned index, unsigned source, unsigned sub)
{
    if (!index || !b->direct || sub >= 256) {
        return;
    }
    FieldRgbScratch *s = b->scratch;
    unsigned pair = (source << 8) | sub, previous = s->mix_origin[index];
    if (!previous) {
        s->mix_origin[index] = (uint16_t)pair;
        return;
    }
    if (previous == pair) {
        return;
    }
    unsigned inputs[] = {source, sub, previous >> 8, previous & 255};
    for (unsigned i = 0; i < 4; i++) {
        if (inputs[i]) {
            s->conflicting_inputs[inputs[i] >> 5] |= 1u << (inputs[i] & 31);
        }
    }
}

static int field_rgb_palette_mask_matches(const FieldRgbScratch *s, const uint16_t *palette,
                                          const uint32_t *mask)
{
    for (unsigned bank = 0; bank < 8; bank++) {
        unsigned bits = mask[bank];
        for (unsigned color = bank * 32; bits; bits >>= 1, ++color) {
            if ((bits & 1) && s->previous_palette[color] != palette[color]) {
                return 0;
            }
        }
    }
    return 1;
}

static int field_rgb_palette_matches(const FieldRgbScratch *s, const uint16_t *palette)
{
    if (!s->key.direct) {
        return field_rgb_same(s->previous_palette, palette, sizeof s->previous_palette);
    }
    return field_rgb_palette_mask_matches(s, palette, s->palette_dependencies);
}

static unsigned field_rgb_brightness(unsigned color, unsigned evy)
{
    unsigned r = color & 31, g = (color >> 5) & 31, b = color >> 10;
    return (r - ((r * evy) >> 4)) | ((g - ((g * evy) >> 4)) << 5) | ((b - ((b * evy) >> 4)) << 10);
}

/* Update palette-cycle colors without touching tiles if their indices can
   still represent every contributing pair. When two distinct pairs used
   one index and can now diverge, rebuild only through the normal path. */
static int field_rgb_palette_refresh(FieldRgb *b)
{
    FieldRgbScratch *s = b->scratch;
    if (!s->key.direct ||
        !field_rgb_palette_mask_matches(s, b->source_palette, s->conflicting_inputs)) {
        return 0;
    }
    for (unsigned i = 1; i < 256; i++) {
        if (s->mix_origin[i]) {
            unsigned source = s->mix_origin[i] >> 8, sub = s->mix_origin[i] & 255;
            uint16_t operand = sub ? b->source_palette[sub] : CT_TINT_TRANSPARENT;
            unsigned value =
                color_tint_subscreen(b->source_palette[source], operand, b->fixed, b->mode);
            value = field_rgb_brightness(value, b->evy);
            if ((s->key.reserved & (1u << (i >> 4))) && value != faded[i]) {
                return 0;
            }
            s->palette[i] = (uint16_t)value;
        }
    }
    memset(s->color_lookup, 0, sizeof s->color_lookup);
    for (unsigned i = 1; i < 256; i++) {
        unsigned reserved = s->key.reserved & (1u << (i >> 4));
        if (reserved) {
            s->palette[i] = faded[i];
        }
        if (reserved ? (i & 15) != 0 : i < s->next_color) {
            field_rgb_remember(s->palette, s->color_lookup, i);
        }
    }
    memcpy(s->previous_palette, b->source_palette, sizeof s->previous_palette);
    return 1;
}

static unsigned field_rgb_translate(FieldRgb *b, unsigned source, unsigned fixed)
{
    if (!fixed && b->direct) {
        return source;
    }
    uint8_t *known = b->scratch->translated[fixed] + source;
    if (!*known) {
        unsigned color = faded[source];
        if (fixed) {
            /* With a self operand every mixed pixel adds its own colour, so
               the mix is kept per palette entry like a fixed-colour tint. */
            uint16_t own = b->source_palette[source];
            field_rgb_depends(b, source);
            color = b->self ? color_tint_mix(own, own, b->mode)
                            : color_tint_subscreen(own, CT_TINT_TRANSPARENT, b->fixed, b->mode);
            color = field_rgb_brightness(color, b->evy);
        }
        *known = (uint8_t)field_rgb_color(b, color);
        if (fixed && *known && (b->reserved & (1u << (*known >> 4)))) {
            field_rgb_depends(b, *known);
        }
        if (fixed) {
            field_rgb_mix_origin(b, *known, source, b->self ? source : 0);
        }
    }
    return *known;
}

static inline uint32_t field_rgb_row(FieldRgbScratch *s, unsigned entry, unsigned y)
{
    unsigned tile = entry & 1023;
    unsigned animation = s->animated[tile];
    if (animation) {
        s->animated_dependencies[tile >> 5] |= 1u << (tile & 31);
    }
    const volatile uint32_t *art =
        (const volatile uint32_t *)(animation ? (0x08000000u | (animation & 0x1ffffffu))
                                              : (0x06000000u + tile * 32));
    uint32_t row = art[entry & 0x800 ? 7 - y : y];
    if (entry & 0x400) {
        row = ((row & 0xf0f0f0f0u) >> 4) | ((row & 0x0f0f0f0fu) << 4);
        row = ((row & 0xff00ff00u) >> 8) | ((row & 0x00ff00ffu) << 8);
        row = (row >> 16) | (row << 16);
    }
    return row;
}

static inline uint32_t field_rgb_present_bytes(uint32_t bytes)
{
    return (((((bytes & 0x7f7f7f7fu) + 0x7f7f7f7fu) | bytes) & 0x80808080u) >> 7) * 255;
}

static inline uint32_t field_rgb_expand(unsigned pixels, unsigned palette)
{
    unsigned bytes = (pixels | (pixels << 8)) & 0x00ff00ffu;
    bytes = (bytes | (bytes << 4)) & 0x0f0f0f0fu;
    return bytes | ((palette * 0x01010101u) & field_rgb_present_bytes(bytes));
}

static inline __attribute__((always_inline)) void
field_rgb_source_row(const FieldRgb *b, unsigned i, int x, int y, uint32_t out[2])
{
    int sx = x + b->scroll[i][0], sy = y + b->scroll[i][1];
    if (b->wave && i == b->wave_layer) {
        sx += b->wave[field_wave_line(y + b->wave_top)];
    }
    unsigned col = (sx >> 3) & 31, phase = sx & 7;
    const volatile uint16_t *map = BG_SCREEN(i) + 32 * ((sy >> 3) & 31);
    uint32_t samples[4] = {0, 0, 0, 0};
    for (unsigned j = 0; j < (phase ? 2u : 1u); j++) {
        unsigned entry = map[(col + j) & 31];
        if (!(entry & 1023)) {
            continue;
        }
        unsigned raw = field_rgb_row(b->scratch, entry, sy & 7), bank = (entry >> 12) << 4;
        samples[j * 2] = field_rgb_expand(raw & 65535, bank);
        samples[j * 2 + 1] = field_rgb_expand(raw >> 16, bank);
    }
    unsigned start = phase >> 2, shift = (phase & 3) * 8;
    for (unsigned j = 0; j < 2; j++) {
        uint32_t word = samples[start + j] >> shift;
        if (shift) {
            word |= samples[start + j + 1] << (32 - shift);
        }
        out[j] |= word & ~field_rgb_present_bytes(out[j]);
    }
}

static void field_rgb_sub_row(const FieldRgb *b, int x, int y, uint32_t out[2])
{
    for (unsigned i = 0; i < layer_count; i++) {
        if (b->sub & (1u << i)) {
            field_rgb_source_row(b, i, x, y, out);
        }
    }
}

static int field_rgb_object_info(FieldRgbObject *object, unsigned i)
{
    const OamInfo *part = oam_info + i;
    unsigned attr = oam[i * 4 + 2], tile = attr & 1023;
    unsigned mask_base = obj_tile_end - MASK_TILES;
    object->part = part;
    object->across = (uint8_t)((part->x1 - part->x0) / 8);
    object->bank = (uint8_t)((attr >> 12) << 4);
    object->priority = (uint8_t)((attr >> 10) & 3);
    unsigned tiles = (unsigned)(part->y1 - part->y0) / 8 * object->across;
    object->masked = 0;
    object->ids = 0;
    if (tile >= mask_base && tile + tiles <= mask_base + mask_used) {
        object->masked = mask_staging + (tile - mask_base) * 8;
    } else if ((uintptr_t)part->mask & 1u) {
        object->masked = (const uint32_t *)((uintptr_t)part->mask & ~(uintptr_t)1);
    } else {
        object->ids = field_obj_tile_ids(tile, tiles);
    }
    return object->masked || object->ids;
}

static int field_rgb_intersects(const FieldRgb *b, const OamInfo *part)
{
    return part->x0 < b->right && part->x1 > b->left && part->y0 < b->bottom && part->y1 > b->top;
}

static int field_rgb_objects(FieldRgb *b, const WorldState *w)
{
    for (unsigned i = 0; i < oam_count; i++) {
        const OamInfo *part = oam_info + i;
        if (part->actor >= w->events.actor_count || !field_rgb_intersects(b, part)) {
            continue;
        }
        if (b->object_count == FIELD_RGB_OPERANDS) {
            return 0;
        }
        if (!field_rgb_object_info(b->scratch->objects + b->object_count, i)) {
            return 0;
        }
        ++b->object_count;
    }
    return 1;
}

static unsigned field_rgb_object_operand(const FieldRgb *b, int x, int y, unsigned *priority)
{
    for (unsigned i = 0; i < b->object_count; i++) {
        const FieldRgbObject *o = b->scratch->objects + i;
        const OamInfo *p = o->part;
        if (x < p->x0 || x >= p->x1 || y < p->y0 || y >= p->y1) {
            continue;
        }
        unsigned px = (unsigned)(x - p->x0), py = (unsigned)(y - p->y0);
        unsigned tile = (py >> 3) * o->across + (px >> 3);
        const uint32_t *rows =
            o->masked ? o->masked + tile * 8 : ct_obj_tile_pool + o->ids[tile] * 8;
        unsigned color = (rows[py & 7] >> ((px & 7) * 4)) & 15;
        if (color) {
            *priority = o->priority;
            return 256u + o->bank + color;
        }
    }
    return 0;
}

/* Index zero is transparent. An opaque index whose CGRAM word is black
   still reaches the half-add or subtract path. */
static unsigned __attribute__((optimize("O2"))) field_rgb_operand(const FieldRgb *b, int x, int y)
{
    unsigned obj_priority = 4;
    unsigned object = b->object_count ? field_rgb_object_operand(b, x, y, &obj_priority) : 0;
    for (unsigned layers = b->sub; layers; layers &= layers - 1) {
        unsigned i = 0;
        while (!(layers & (1u << i))) {
            ++i;
        }
        if (object && obj_priority <= (g_video.bgcnt[i] & 3)) {
            return object;
        }
        int sx = x + b->scroll[i][0], sy = y + b->scroll[i][1];
        unsigned entry = BG_SCREEN(i)[32 * ((sy >> 3) & 31) + ((sx >> 3) & 31)];
        if (!(entry & 1023)) {
            continue;
        }
        unsigned index =
            (field_rgb_row(b->scratch, entry, (unsigned)sy & 7) >> ((sx & 7) * 4)) & 15;
        if (index) {
            return ((entry >> 12) << 4) | index;
        }
    }
    return object;
}

static unsigned __attribute__((optimize("O2"))) field_rgb_store(FieldRgb *b, const uint32_t *art)
{
    FieldRgbScratch *s = b->scratch;
    unsigned hash = 0, tile;
    for (unsigned i = 0; i < 16; i++) {
        hash = (hash ^ art[i]) * 16777619u;
    }
    unsigned slot = (hash ^ (hash >> 16)) & (FIELD_RGB_HASH - 1);
    while ((tile = s->tile_lookup[slot])) {
        const uint32_t *existing = s->art[tile];
        unsigned i = 0;
        while (i < 16 && existing[i] == art[i]) {
            ++i;
        }
        if (i == 16) {
            return tile;
        }
        slot = (slot + 1) & (FIELD_RGB_HASH - 1);
    }
    if (b->tile_count == b->tile_limit) {
        return 0;
    }
    field_rgb_wave_valid = 0;
    tile = b->tile_count++;
    memcpy(s->art[tile], art, 64);
    s->tile_lookup[slot] = (uint16_t)tile;
    return tile;
}

static inline __attribute__((always_inline)) unsigned field_rgb_mask(unsigned span, int x)
{
    int left = (int)(span >> 8) - x, right = (int)(span & 255) - x;
    if (left < 0) {
        left = 0;
    }
    if (right > 8) {
        right = 8;
    }
    return left < right ? ((1u << right) - 1) ^ ((1u << left) - 1) : 0;
}

/* Mixed sprites keep their OAM position and priority. Like the fixed-only
   edge path, 8bpp lets one piece select different palette rows per pixel. */
/* OBJ pixels mixed with a wavy sub screen, kept from frame to frame. The sub screen
   under the OBJs itself changes every frame (the Ocean Palace water drifts and waves,
   and its map does not repeat), so each mixed row still samples it; what is kept is:
   Pairs: the index an OBJ colour and a sub-screen colour mix to, and the OBJ rows no
   OBJ uses where the mixes were allocated (field_rgb_index). A pair is dropped when a
   colour it read changes (the water's own colours cycle every 32 frames) or, for a
   transparent sub-screen pixel, the fixed colour does (a ramping beam); the others
   hold while the blend mode and the OBJ rows in use stay. Dropped pairs leave their
   mixes allocated, which the same colours reuse; past FIELD_RGB_WAVE_NEXT_LIMIT the
   allocation starts again.
   Pieces: an OBJ piece's unmixed rows stay in its mask staging while it takes the
   same tiles in the same staging slot at the same place under the same window.
   Both hold only while the previous update mixed the same layer. They live in
   menu_cache after the wave raster's pages, scratch only the composed backgrounds use
   (field_rgb_store and field_rgb_reset clear them). */
enum {
    FIELD_RGB_WAVE_NEXT_LIMIT = 224,
    FIELD_RGB_WAVE_PAIRS = 256,
    FIELD_RGB_WAVE_COLOURS = 64,
    FIELD_RGB_WAVE_PIECES = 16,
    FIELD_RGB_WAVE_PROBES = 8,
};

typedef struct {
    uint32_t piece_keys[FIELD_RGB_WAVE_PIECES], piece_next[FIELD_RGB_WAVE_PIECES];
    uint16_t pair_keys[FIELD_RGB_WAVE_PAIRS], kept_keys[FIELD_RGB_WAVE_PAIRS];
    uint8_t pair_mixes[FIELD_RGB_WAVE_PAIRS], kept_mixes[FIELD_RGB_WAVE_PAIRS];
    uint16_t colour_at[FIELD_RGB_WAVE_COLOURS], colour_was[FIELD_RGB_WAVE_COLOURS];
    uint16_t mixed[256];
    uint32_t serial, tint, banks;
    uint16_t next;
    /* The bytes come last, so every array above stays word aligned for memcpy. */
    uint8_t layer, colours, pieces, pieces_next;
} FieldRgbWaveCache;

typedef char FieldRgbWaveMixedAligned[offsetof(FieldRgbWaveCache, mixed) % 4 == 0 ? 1 : -1];
#define FIELD_RGB_WAVE_CACHE_AT ((FIELD_WAVE_AT + 2 * FIELD_WAVE_PAGE) * 4)
typedef char FieldRgbWaveCacheFits[FIELD_RGB_WAVE_CACHE_AT + sizeof(FieldRgbWaveCache) <=
                                           offsetof(FieldRgbScratch, animated)
                                       ? 1
                                       : -1];

static int field_rgb_wave_refresh(FieldRgbWaveCache *c, int fixed_moved);

/* A colour (0-511, as in faded) a pair being kept was mixed from. A pair that cannot
   be recorded empties the pairs at the next frame (colours past the list). */
static void field_rgb_wave_depends(FieldRgbWaveCache *c, unsigned at)
{
    for (unsigned i = 0; i < c->colours && i < FIELD_RGB_WAVE_COLOURS; ++i) {
        if (c->colour_at[i] == at) {
            return;
        }
    }
    if (c->colours < FIELD_RGB_WAVE_COLOURS) {
        c->colour_at[c->colours] = (uint16_t)at;
        c->colour_was[c->colours] = faded[at];
    }
    if (c->colours <= FIELD_RGB_WAVE_COLOURS) {
        ++c->colours;
    }
}

/* Whether the previous update mixed this wave layer and nothing has used the scratch since. */
static int field_rgb_wave_continues(unsigned layer)
{
    const FieldRgbWaveCache *c =
        (const FieldRgbWaveCache *)(const void *)((const uint8_t *)menu_cache +
                                                  FIELD_RGB_WAVE_CACHE_AT);
    return field_rgb_wave_valid && c->serial + 1 == g_present_debug[0] && c->layer == layer;
}

/* This frame's cache, or 0 when the mix samples more than the one wave layer. Returns
   whether its pairs (and the OBJ rows they allocated) still hold in *pairs_held. */
static FieldRgbWaveCache *field_rgb_wave_cache(const FieldRgb *b, unsigned used, int *pairs_held)
{
    FieldRgbWaveCache *c =
        (FieldRgbWaveCache *)(void *)((uint8_t *)menu_cache + FIELD_RGB_WAVE_CACHE_AT);
    *pairs_held = 0;
    if (!b->wave || b->object_count || b->sub != 1u << b->wave_layer) {
        return 0;
    }
    uint32_t tint = b->fixed | (uint32_t)b->mode << 16 | (uint32_t)b->evy << 24;
    int continued = field_rgb_wave_continues(b->wave_layer);
    if (!continued) {
        c->pieces = 0;
        c->layer = (uint8_t)b->wave_layer;
    } else {
        /* Last update's pieces are the ones whose staging may still hold. */
        memcpy(c->piece_keys, c->piece_next, sizeof c->piece_keys);
        c->pieces = c->pieces_next;
    }
    /* Only the fixed colour (bits 0-15) moving keeps the mode and brightness. */
    int fixed_moved = c->tint != tint && (c->tint >> 16) == (tint >> 16);
    if (continued && (c->tint == tint || fixed_moved) && c->banks == used &&
        c->next <= FIELD_RGB_WAVE_NEXT_LIMIT && field_rgb_wave_refresh(c, fixed_moved)) {
        *pairs_held = 1;
        c->tint = tint;
    } else {
        memset(c->pair_mixes, 0, sizeof c->pair_mixes);
        c->colours = 0;
        c->tint = tint;
        c->banks = used;
    }
    c->pieces_next = 0;
    c->serial = g_present_debug[0];
    field_rgb_wave_valid = 1;
    return c;
}

/* Whether this piece's unmixed rows are still in its staging from the last update,
   and records it for the next. The key covers its tiles, place, OBJ row, staging slot
   and the window's lines over it. Masked (dissolving or cut) pieces are not kept. */
static int field_rgb_wave_piece_kept(FieldRgbWaveCache *c, const FieldRgbObject *o,
                                     const uint16_t *window, unsigned first)
{
    const OamInfo *part = o->part;
    uint32_t key = 2166136261u;
    if (o->masked) {
        return 0;
    }
    key = (key ^ (uint32_t)(uintptr_t)o->ids) * 16777619u;
    key = (key ^ ((uint32_t)(uint16_t)part->x0 | (uint32_t)(uint16_t)part->y0 << 16)) * 16777619u;
    key = (key ^ ((uint32_t)(uint16_t)part->x1 | (uint32_t)(uint16_t)part->y1 << 16)) * 16777619u;
    key = (key ^ (o->bank | first << 8)) * 16777619u;
    for (int y = part->y0; y < part->y1; ++y) {
        if ((unsigned)y < 160) {
            key = (key ^ window[y]) * 16777619u;
        }
    }
    if (c->pieces_next < FIELD_RGB_WAVE_PIECES) {
        c->piece_next[c->pieces_next++] = key;
    }
    for (unsigned i = 0; i < c->pieces; ++i) {
        if (c->piece_keys[i] == key) {
            return 1;
        }
    }
    return 0;
}

/* The kept mix of OBJ colour index (0-255) over sub-screen colour sub, or 0. */
static inline __attribute__((always_inline)) unsigned
field_rgb_wave_pair(const FieldRgbWaveCache *c, unsigned key)
{
    unsigned slot = ((key * 40503u) >> 8) & (FIELD_RGB_WAVE_PAIRS - 1);
    for (unsigned probe = 0; probe < FIELD_RGB_WAVE_PROBES; ++probe) {
        if (!c->pair_mixes[slot]) {
            return 0;
        }
        if (c->pair_keys[slot] == key) {
            return c->pair_mixes[slot];
        }
        slot = (slot + 1) & (FIELD_RGB_WAVE_PAIRS - 1);
    }
    return 0;
}

static void field_rgb_wave_keep_pair(FieldRgbWaveCache *c, unsigned key, unsigned mixed);

/* Drops the pairs that read a colour which changed (0-511, as in faded) or, when
   fixed_moved, that mixed with the fixed colour (sub-screen index 0), and keeps the
   rest. Returns 0 when the colours read could not all be recorded. */
static int field_rgb_wave_refresh(FieldRgbWaveCache *c, int fixed_moved)
{
    uint32_t moved[512 / 32] = {0};
    unsigned any = fixed_moved;
    if (c->colours > FIELD_RGB_WAVE_COLOURS) {
        return 0;
    }
    for (unsigned i = 0; i < c->colours; ++i) {
        unsigned at = c->colour_at[i];
        if (faded[at] != c->colour_was[i]) {
            moved[at >> 5] |= 1u << (at & 31);
            c->colour_was[i] = faded[at];
            any = 1;
        }
    }
    if (!any) {
        return 1;
    }
    memcpy(c->kept_keys, c->pair_keys, sizeof c->kept_keys);
    memcpy(c->kept_mixes, c->pair_mixes, sizeof c->kept_mixes);
    memset(c->pair_mixes, 0, sizeof c->pair_mixes);
    for (unsigned i = 0; i < FIELD_RGB_WAVE_PAIRS; ++i) {
        unsigned key = c->kept_keys[i], sub = key >> 8, obj = 256 + (key & 255);
        if (!c->kept_mixes[i] ||
            (sub ? (moved[sub >> 5] >> (sub & 31)) & 1u : (unsigned)fixed_moved) ||
            ((moved[obj >> 5] >> (obj & 31)) & 1)) {
            continue;
        }
        field_rgb_wave_keep_pair(c, key, c->kept_mixes[i]);
    }
    return 1;
}

static void field_rgb_wave_keep_pair(FieldRgbWaveCache *c, unsigned key, unsigned mixed)
{
    unsigned slot = ((key * 40503u) >> 8) & (FIELD_RGB_WAVE_PAIRS - 1);
    for (unsigned probe = 0; probe < FIELD_RGB_WAVE_PROBES; ++probe) {
        if (!c->pair_mixes[slot]) {
            c->pair_keys[slot] = (uint16_t)key;
            c->pair_mixes[slot] = (uint8_t)mixed;
            return;
        }
        slot = (slot + 1) & (FIELD_RGB_WAVE_PAIRS - 1);
    }
}

/* One OBJ row piece (eight pixels) over the wavy sub screen, as ARM code from the wave
   work bank: samples the wave layer under it (field_rgb_source_row) and maps each pixel
   inside the window through the piece's direct table (sub-screen colours below 32) or
   the kept pairs. Writes the row's two 8bpp words and returns FIELD_RGB_WAVE_CHANGED when
   a pixel took another colour; returns FIELD_RGB_WAVE_UNMIXED, writing nothing, when a
   pixel's pair has never been mixed, and the caller mixes the row itself. */
enum { FIELD_RGB_WAVE_CHANGED = 1, FIELD_RGB_WAVE_UNMIXED = 2 };

static __attribute__((section(".work_wave"), target("arm"), noinline, optimize("O2"))) unsigned
field_rgb_wave_row(const FieldRgb *b, const FieldRgbWaveCache *cache, uint8_t *direct, int x, int y,
                   uint32_t bits, unsigned mask, unsigned bank, uint32_t *out)
{
    uint32_t operands[2] = {0, 0}, words[2];
    unsigned changed = 0;
    field_rgb_source_row(b, b->wave_layer, x, y, operands);
    for (unsigned half = 0; half < 2; half++) {
        uint32_t word = 0;
        for (unsigned col = half * 4; col < half * 4 + 4; col++, bits >>= 4) {
            unsigned n = bits & 15, index = n ? bank + n : 0;
            if (n && (mask & (1u << col))) {
                unsigned sub = (operands[half] >> ((col & 3) * 8)) & 255;
                unsigned mapped = sub < 32 ? direct[(sub << 4) | n] : 0;
                if (!mapped) {
                    mapped = field_rgb_wave_pair(cache, sub << 8 | index);
                    if (!mapped) {
                        return FIELD_RGB_WAVE_UNMIXED;
                    }
                    if (sub < 32) {
                        direct[(sub << 4) | n] = (uint8_t)mapped;
                    }
                }
                changed |= mapped != index;
                index = mapped;
            }
            word |= index << ((col & 3) * 8);
        }
        words[half] = word;
    }
    out[0] = words[0];
    out[1] = words[1];
    return changed ? FIELD_RGB_WAVE_CHANGED : 0;
}

/* A piece's rows from row r, column tx on (start = r << 8 | tx), each through
   field_rgb_wave_row, as the cartridge loop in field_rgb_object_mix walks them. Returns
   where it stopped: the first row piece with an unmixed pair, or row_to << 8 when done. */
static __attribute__((section(".work_wave"), target("arm"), noinline, optimize("O2"))) unsigned
field_rgb_wave_rows(const FieldRgb *b, const FieldRgbWaveCache *cache, uint8_t *direct,
                    const FieldRgbObject *o, uint32_t *art, unsigned start, unsigned row_to,
                    unsigned *changed)
{
    const OamInfo *part = o->part;
    unsigned tx = start & 255;
    for (unsigned r = start >> 8; r < row_to; r++, tx = 0) {
        int y = part->y0 + (int)r;
        unsigned span = (unsigned)y < 160 ? b->window[y] : 0;
        for (; tx < o->across; tx++) {
            int x = part->x0 + (int)tx * 8;
            if (x >= b->right || x + 8 <= b->left) {
                continue;
            }
            unsigned row = r & 7, tile = (r >> 3) * o->across + tx;
            const uint32_t *source =
                o->masked ? o->masked + tile * 8 : ct_obj_tile_pool + o->ids[tile] * 8;
            unsigned mask = field_rgb_mask(span, x);
            uint32_t bits = source[row];
            if (!(bits & nibble8[mask])) {
                continue;
            }
            unsigned mixed = field_rgb_wave_row(b, cache, direct, x, y, bits, mask, o->bank,
                                                art + tile * 16 + row * 2);
            if (mixed & FIELD_RGB_WAVE_UNMIXED) {
                return r << 8 | tx;
            }
            *changed |= mixed;
        }
    }
    return row_to << 8;
}

static int __attribute__((optimize("O2"))) field_rgb_object_mix(FieldRgb *b, unsigned i,
                                                                uint8_t *lookup, unsigned used,
                                                                unsigned *next,
                                                                FieldRgbWaveCache *cache)
{
    FieldRgbObject o;
    if (!field_rgb_object_info(&o, i)) {
        return 0;
    }
    unsigned down = (unsigned)(o.part->y1 - o.part->y0) / 8, tiles = down * o.across;
    unsigned base = obj_tile_end - MASK_TILES, first = (base + mask_used + 1) & ~1u;
    if (first + tiles * 2 > obj_tile_end) {
        return 0;
    }
    uint32_t *art = mask_staging + (first - base) * 8;
    unsigned changed = 0;
    uint8_t fallback[16] = {0};
    /* BG3 uses CGRAM 0..31. A piece keeps one OBJ row, so each pair
       encountered in the wave needs only one RGB calculation. */
    uint8_t *wave_colors = b->wave ? (uint8_t *)b->scratch->translated : 0;
    if (wave_colors) {
        memset(wave_colors, 0, sizeof b->scratch->translated);
    }
    /* Only rows and tiles that meet the window's box can mix: they go first, and
       the piece's other rows (plain 8bpp expansions) are written only when
       something changed. Outside the box a row's mask is empty either way. */
    int row_from = b->top - o.part->y0, row_to = b->bottom - o.part->y0;
    if (row_from < 0) {
        row_from = 0;
    }
    if (row_to > (int)(down * 8)) {
        row_to = (int)(down * 8);
    }
    /* With the kept pairs the rows go through the wave bank. This loop mixes a row piece
       holding a pair never mixed (where field_rgb_wave_rows stops) and hands the rest of
       the piece back to the bank. */
    unsigned resume = (unsigned)row_from << 8;
bank:
    if (cache && (int)(resume >> 8) < row_to) {
        resume =
            field_rgb_wave_rows(b, cache, wave_colors, &o, art, resume, (unsigned)row_to, &changed);
    }
    for (int r = (int)(resume >> 8); r < row_to; r++) {
        for (unsigned tx = r == (int)(resume >> 8) ? resume & 255 : 0; tx < o.across; tx++) {
            int x = o.part->x0 + (int)tx * 8;
            if (x >= b->right || x + 8 <= b->left) {
                continue;
            }
            unsigned row = (unsigned)r & 7, tile = ((unsigned)r >> 3) * o.across + tx;
            const uint32_t *source =
                o.masked ? o.masked + tile * 8 : ct_obj_tile_pool + o.ids[tile] * 8;
            {
                int y = o.part->y0 + r;
                unsigned mask = (unsigned)y < 160 ? field_rgb_mask(b->window[y], x) : 0;
                uint32_t bits = source[row];
                if (!(bits & nibble8[mask])) {
                    continue;
                }
                if (cache) {
                    unsigned mixed = field_rgb_wave_row(b, cache, wave_colors, x, y, bits, mask,
                                                        o.bank, art + tile * 16 + row * 2);
                    if (!(mixed & FIELD_RGB_WAVE_UNMIXED)) {
                        changed |= mixed;
                        continue;
                    }
                }
                uint32_t operands[2] = {0, 0};
                if (mask && b->sub && !b->object_count && !b->self) {
                    field_rgb_sub_row(b, x, y, operands);
                }
                for (unsigned half = 0; half < 2; half++) {
                    uint32_t word = 0;
                    for (unsigned col = half * 4; col < half * 4 + 4; col++, bits >>= 4) {
                        unsigned n = bits & 15, index = n ? o.bank + n : 0;
                        if (n && (mask & (1u << col))) {
                            /* A self operand depends only on the colour, so it shares
                               the no-operand cache below. */
                            unsigned sub = b->self ? 0
                                           : b->object_count
                                               ? field_rgb_operand(b, x + (int)col, y)
                                               : ((operands[half] >> ((col & 3) * 8)) & 255);
                            unsigned pair = (sub << 4) | n, key = sub << 8 | index;
                            unsigned mapped = sub ? 0 : fallback[n];
                            if (wave_colors && sub < 32) {
                                mapped = wave_colors[pair];
                            }
                            if (!mapped && cache) {
                                mapped = field_rgb_wave_pair(cache, key);
                                if (mapped && wave_colors && sub < 32) {
                                    wave_colors[pair] = (uint8_t)mapped;
                                }
                            }
                            if (!mapped) {
                                uint16_t operand = sub       ? b->source_palette[sub]
                                                   : b->self ? b->source_palette[256 + index]
                                                             : CT_TINT_TRANSPARENT;
                                unsigned color = color_tint_subscreen(
                                    b->source_palette[256 + index], operand, b->fixed, b->mode);
                                color = field_rgb_brightness(color, b->evy);
                                mapped =
                                    color == faded[256 + index]
                                        ? index
                                        : field_rgb_index(faded + 256, lookup, used, next, color);
                                if (!mapped) {
                                    return 0;
                                }
                                if (cache) {
                                    if (sub) {
                                        field_rgb_wave_depends(cache, sub);
                                    }
                                    field_rgb_wave_depends(cache, 256 + index);
                                    field_rgb_wave_keep_pair(cache, key, mapped);
                                }
                                if (wave_colors && sub < 32) {
                                    wave_colors[pair] = (uint8_t)mapped;
                                }
                                if (!sub) {
                                    fallback[n] = (uint8_t)mapped;
                                }
                            }
                            changed |= mapped != index;
                            index = mapped;
                        }
                        word |= index << ((col & 3) * 8);
                    }
                    art[tile * 16 + row * 2 + half] = word;
                }
                if (cache) {
                    resume =
                        tx + 1 < o.across ? (unsigned)r << 8 | (tx + 1) : (unsigned)(r + 1) << 8;
                    goto bank;
                }
            }
        }
    }
    if (!changed) {
        return 0;
    }
    if (!cache || !field_rgb_wave_piece_kept(cache, &o, b->window, first)) {
        for (unsigned tile = 0; tile < tiles; tile++) {
            const uint32_t *source =
                o.masked ? o.masked + tile * 8 : ct_obj_tile_pool + o.ids[tile] * 8;
            int x = o.part->x0 + (int)(tile % o.across) * 8,
                top = o.part->y0 + (int)(tile / o.across) * 8;
            for (unsigned row = 0; row < 8; row++) {
                int y = top + (int)row;
                unsigned mask = (unsigned)y < 160 ? field_rgb_mask(b->window[y], x) : 0;
                uint32_t bits = source[row];
                if (bits & nibble8[mask]) {
                    continue;
                }
                art[tile * 16 + row * 2] = field_rgb_expand(bits & 65535, o.bank);
                art[tile * 16 + row * 2 + 1] = field_rgb_expand(bits >> 16, o.bank);
            }
        }
    }
    platform_queue_copy(art, OBJ_TILES + first * 32, tiles * 16);
    mask_used = first - base + tiles * 2;
    oam[i * 4] |= 0x2000;
    oam[i * 4 + 2] = (uint16_t)((oam[i * 4 + 2] & 0x0c00) | first);
    return 1;
}

/* An OBJ piece the wave shading mixes: in the window's box, one the SNES adds to, and
   not left to the GBA's own blend (semi-transparent, field_wave_blend_objects). */
static int field_rgb_wave_mixes(const FieldRgb *b, const WorldState *w, unsigned i)
{
    enum { OBJ_SEMI_TRANSPARENT = 0x0400 };

    return field_rgb_intersects(b, oam_info + i) && !(oam[i * 4] & OBJ_SEMI_TRANSPARENT) &&
           field_obj_tint_eligible(&w->events, oam_info[i].actor);
}

static void __attribute__((noinline)) field_rgb_shade_objects(FieldRgb *b, const WorldState *w)
{
    const uint8_t *s = w->events.system;
    unsigned used = 0, next = 1, changed = 0;
    uint8_t *lookup = b->scratch->object_lookup;
    if (!(s[0xbd8] && (s[0xbe0] & s[0xbd7] & 0x10))) {
        return;
    }
    unsigned i = 0;
    while (i < oam_count && !field_rgb_wave_mixes(b, w, i)) {
        ++i;
    }
    if (i == oam_count) {
        return;
    }
    if (!b->evy && !b->object_count && !b->self) {
        int has_operand = 0;
        for (unsigned n = i; n < oam_count && !has_operand; n++) {
            const OamInfo *part = oam_info + n;
            if (!field_rgb_wave_mixes(b, w, n)) {
                continue;
            }
            int top = part->y0 > b->top ? part->y0 : b->top,
                bottom = part->y1 < b->bottom ? part->y1 : b->bottom;
            for (int y = top; y < bottom && !has_operand; y++) {
                for (int x = part->x0; x < part->x1; x += 8) {
                    if (!field_rgb_mask(b->window[y], x)) {
                        continue;
                    }
                    uint32_t operands[2] = {0, 0};
                    field_rgb_sub_row(b, x, y, operands);
                    if (operands[0] || operands[1]) {
                        has_operand = 1;
                        break;
                    }
                }
            }
        }
        if (!has_operand) {
            if (b->fixed) {
                CtTint tint = {(uint8_t)(b->fixed & 31), (uint8_t)((b->fixed >> 5) & 31),
                               (uint8_t)(b->fixed >> 10), (uint8_t)(b->mode >> 7), 0};
                field_tint_objects(w, &tint, b->window, 0);
            }
            return;
        }
    }
    for (unsigned i = 0; i < oam_count; i++) {
        used |= 1u << (oam[i * 4 + 2] >> 12);
    }
    int pairs_held;
    FieldRgbWaveCache *cache = field_rgb_wave_cache(b, used, &pairs_held);
    if (pairs_held) {
        /* The kept pairs' mixes go back into the OBJ rows no OBJ uses, where an
           earlier update allocated them (field_rgb_index). */
        next = cache->next;
        for (unsigned bank = 0; bank < 16; bank++) {
            if (!(used & (1u << bank))) {
                memcpy(faded + 256 + bank * 16, cache->mixed + bank * 16, 32);
            }
        }
    } else {
        memset(lookup, 0, FIELD_RGB_HASH);
        field_rgb_remember_rows(faded + 256, lookup, used);
    }
    if (cache) {
        platform_work_bank(PLATFORM_WORK_WAVE);
    }
    for (unsigned i = 0; i < oam_count; i++) {
        if (field_rgb_wave_mixes(b, w, i)) {
            changed |= (unsigned)field_rgb_object_mix(b, i, lookup, used, &next, cache);
        }
    }
    if (cache) {
        cache->next = (uint16_t)next;
        memcpy(cache->mixed, faded + 256, sizeof cache->mixed);
    }
    if (changed) {
        platform_queue_copy(faded + 256, (volatile void *)0x05000200u, 128);
        palette_dirty = 1;
    }
}

/* The alternate OBJ tiles remain resident in the ordinary mask area.
   Reuse them while the source frames, OAM layout, palette and aperture
   are identical. Priority-cut pieces still go through the live path. */
static void __attribute__((noinline)) field_rgb_mixed_objects(FieldRgb *b, const WorldState *w,
                                                              int reuse)
{
    FieldRgbSprites *cache = &b->scratch->sprites;
    FieldRgbSprite *parts = b->scratch->current_sprites;
    unsigned count = 0, banks = 0, first = mask_used;
    int cacheable = 1;
    const uint8_t *s = w->events.system;
    if (!(s[0xbd8] && (s[0xbe0] & s[0xbd7] & 0x10))) {
        cache->valid = 0;
        return;
    }
    for (unsigned i = 0; i < oam_count; i++) {
        banks |= 1u << (oam[i * 4 + 2] >> 12);
        if (!field_rgb_intersects(b, oam_info + i) ||
            !field_obj_tint_eligible(&w->events, oam_info[i].actor)) {
            continue;
        }
        FieldRgbObject object;
        if (count == FIELD_RGB_SPRITES || !field_rgb_object_info(&object, i) || object.masked) {
            cacheable = 0;
            break;
        }
        FieldRgbSprite *part = parts + count++;
        part->tiles = object.ids;
        part->index = (uint8_t)i;
        part->actor = oam_info[i].actor;
        memcpy(part->before, oam + i * 4, sizeof part->before);
    }
    if (!count && cacheable) {
        cache->valid = 0;
        return;
    }
    if (reuse && cacheable && cache->valid && cache->count == count && cache->banks == banks &&
        cache->first == first && field_rgb_same(cache->raw, faded + 256, sizeof cache->raw)) {
        unsigned i;
        for (i = 0; i < count; i++) {
            const FieldRgbSprite *old = cache->pieces + i, *part = parts + i;
            if (old->tiles != part->tiles || old->index != part->index ||
                old->actor != part->actor ||
                !field_rgb_same(old->before, part->before, sizeof old->before)) {
                break;
            }
        }
        if (i == count) {
            for (i = 0; i < count; i++) {
                const FieldRgbSprite *part = cache->pieces + i;
                oam[part->index * 4] = part->after[0];
                oam[part->index * 4 + 2] = part->after[1];
            }
            mask_used = cache->last;
            memcpy(faded + 256, cache->output, sizeof cache->output);
            platform_queue_copy(faded + 256, (volatile void *)0x05000200u, 128);
            palette_dirty = 1;
            return;
        }
    }
    cache->valid = 0;
    if (cacheable) {
        memcpy(cache->raw, faded + 256, sizeof cache->raw);
    }
    field_rgb_shade_objects(b, w);
    if (!cacheable) {
        return;
    }
    for (unsigned i = 0; i < count; i++) {
        FieldRgbSprite *part = parts + i;
        part->after[0] = oam[part->index * 4];
        part->after[1] = oam[part->index * 4 + 2];
    }
    memcpy(cache->pieces, parts, count * sizeof parts[0]);
    memcpy(cache->output, faded + 256, sizeof cache->output);
    cache->count = (uint8_t)count;
    cache->banks = (uint16_t)banks;
    cache->first = (uint8_t)first;
    cache->last = (uint8_t)mask_used;
    cache->valid = 1;
}

/* Whole tinted or untinted cells use one variant per source entry.
   Boundary cells are expanded in display order, with math on their own
   eight scanlines. A mixed cell samples the separate subscreen stack. */
static int __attribute__((optimize("O2"))) field_rgb_cell(FieldRgb *b, unsigned entry, int x, int y,
                                                          unsigned previous_entry)
{
    uint8_t cover[8] = {0};
    uint32_t art[16];
    unsigned any = 0, all = 255, flip = 0, slot = 0, key = 0;
    if (!(entry & 1023)) {
        return 0;
    }
    if (x < b->right && x + 8 > b->left && y < b->bottom && y + 8 > b->top) {
        for (int row = 0; row < 8; row++) {
            if ((unsigned)(y + row) >= 160) {
                continue;
            }
            cover[row] = (uint8_t)field_rgb_mask(b->window[y + row], x);
            any |= cover[row];
        }
        for (unsigned row = 0; row < 8; row++) {
            all &= cover[row];
        }
    } else {
        all = 0;
    }
    if (!any || (all == 255 && (!b->sub || b->self) && !b->object_count)) {
        unsigned phase = b->scratch->animated[entry & 1023] >> 25;
        key = (entry & 0xf3ffu) | (all == 255 ? 0x10000u : 0) | ((phase & 63) << 17);
        slot = ((key * 2654435761u) >> 23) & (FIELD_RGB_HASH - 1);
        unsigned probes = 0;
        while (b->scratch->variant[slot] && probes++ < FIELD_RGB_HASH) {
            unsigned previous = b->scratch->variant[slot];
            if ((previous & 0x7fffff) == key) {
                return (int)((previous >> 23) | (entry & 0xc00));
            }
            slot = (slot + 1) & (FIELD_RGB_HASH - 1);
        }
        if (probes >= FIELD_RGB_HASH) {
            key = 0;
        }
        flip = entry & 0xc00;
        entry &= ~0xc00u;
    } else if (b->previous_window) {
        unsigned row;
        for (row = 0; row < 8; row++) {
            unsigned line = (unsigned)(y + (int)row);
            if (line < 160 && b->window[line] != b->previous_window[line] &&
                cover[row] != field_rgb_mask(b->previous_window[line], x)) {
                break;
            }
        }
        if (row == 8) {
            return (int)previous_entry;
        }
    }
    unsigned bank = (entry >> 12) << 4;
    for (unsigned row = 0; row < 8; row++) {
        uint32_t bits = field_rgb_row(b->scratch, entry, row);
        if (!cover[row] && b->direct) {
            art[row * 2] = field_rgb_expand(bits & 65535, bank);
            art[row * 2 + 1] = field_rgb_expand(bits >> 16, bank);
            continue;
        }
        uint32_t operands[2] = {0, 0};
        if (cover[row] && b->sub && !b->object_count && !b->self) {
            field_rgb_sub_row(b, x, y + (int)row, operands);
        }
        for (unsigned half = 0; half < 2; half++) {
            uint32_t word = 0;
            for (unsigned col = half * 4; col < half * 4 + 4; col++, bits >>= 4) {
                unsigned pixel = bits & 15, index = 0;
                if (pixel) {
                    unsigned source = bank | pixel;
                    unsigned tint = !!(cover[row] & (1u << col)), sub = 0;
                    if (tint && !b->self) {
                        sub = b->object_count ? field_rgb_operand(b, x + (int)col, y + (int)row)
                                              : ((operands[half] >> ((col & 3) * 8)) & 255);
                    }
                    if (sub) {
                        field_rgb_depends(b, source);
                        field_rgb_depends(b, sub);
                        unsigned color = color_tint_mix(b->source_palette[source],
                                                        b->source_palette[sub], b->mode);
                        index = field_rgb_color(b, field_rgb_brightness(color, b->evy));
                        if (index && (b->reserved & (1u << (index >> 4)))) {
                            field_rgb_depends(b, index);
                        }
                        field_rgb_mix_origin(b, index, source, sub);
                    } else {
                        index = !tint && b->direct ? source : b->scratch->translated[tint][source];
                        if (!index) {
                            index = field_rgb_translate(b, source, tint);
                        }
                    }
                    if (!index) {
                        return -1;
                    }
                }
                word |= index << ((col & 3) * 8);
            }
            art[row * 2 + half] = word;
        }
    }
    unsigned tile = field_rgb_store(b, art);
    if (!tile) {
        return -1;
    }
    if (key) {
        b->scratch->variant[slot] = key | (tile << 23);
    }
    return (int)(tile | flip);
}

static int __attribute__((optimize("O2"))) field_rgb_maps(FieldRgb *b, unsigned target)
{
    FieldRgbScratch *s = b->scratch;
    for (unsigned i = 0; i < layer_count; i++) {
        if (target & (1u << i)) {
            const volatile uint16_t *source = BG_SCREEN(i);
            for (int cy = drawn_y0[i]; cy < drawn_y1[i]; cy++) {
                unsigned row = 32 * (cy & 31);
                int y = cy * 8 - b->scroll[i][1];
                if (b->direct && (y >= b->bottom || y + 8 <= b->top)) {
                    continue;
                }
                for (int cx = drawn_x0[i]; cx < drawn_x1[i]; cx++) {
                    unsigned at = row + (cx & 31);
                    int entry =
                        field_rgb_cell(b, source[at], cx * 8 - b->scroll[i][0], y, s->map[i][at]);
                    if (entry < 0) {
                        return 0;
                    }
                    s->map[i][at] = (uint16_t)entry;
                }
            }
        }
    }
    return 1;
}

static void field_rgb_animations(FieldRgbScratch *s)
{
    memset(s->animated, 0, sizeof s->animated);
    for (unsigned i = 0; i < video->animation_count && i < BG_ANIMATIONS; i++) {
        const CtGbaAnim *a = video->animations + i;
        unsigned frame = background_phases[i];
        if (frame >= a->frame_count) {
            continue;
        }
        const uint32_t *words = a->tiles + frame * a->tile_count * 8;
        for (unsigned t = 0; t < a->tile_count; t++) {
            /* All field art lives in the 32 MiB cartridge aperture. The
               spare high bits retain the frame identity for tile variants. */
            unsigned offset = (uint32_t)(uintptr_t)(words + t * 8) & 0x1ffffffu;
            s->animated[a->destinations[t]] = offset | (((frame & 63) + 1) << 25);
        }
    }
}

/* The wavy BG3 can blend with the floor in hardware. For an OBJ the GBA
   would see the intervening main-screen floor as the second operand, so
   sample the same wavy subscreen here for eligible OBJ palette slots. */
static void field_rgb_wave_objects(const WorldState *w, const CtTint *tint, const uint16_t *lines,
                                   unsigned sub)
{
    const uint8_t *s = w->events.system;
    FieldRgb b = {0};
    int8_t wave[16];
    if (!(s[0xbe0] & s[0xbd7] & 0x10)) {
        return;
    }
    b.scratch = (FieldRgbScratch *)(void *)menu_cache;
    b.source_palette = faded;
    b.window = lines;
    b.left = 240;
    b.top = 160;
    for (unsigned y = 0; y < 160; y++) {
        if (lines[y]) {
            int left = lines[y] >> 8, right = lines[y] & 255;
            if (left < b.left) {
                b.left = left;
            }
            if (right > b.right) {
                b.right = right;
            }
            if (b.top == 160) {
                b.top = (int)y;
            }
            b.bottom = (int)y + 1;
        }
    }
    if (b.top == 160) {
        return;
    }
    b.fixed = (uint16_t)(tint->r | tint->g << 5 | tint->b << 10);
    b.sub = sub;
    b.mode = s[0xbe0];
    for (unsigned i = 0; i < layer_count; i++) {
        if (sub & (1u << i)) {
            b.scroll[i][0] = background_position(w, i, 0);
            b.scroll[i][1] = background_position(w, i, 1);
            if (field_wave_layer(w, i)) {
                b.wave = wave;
                b.wave_layer = i;
                b.wave_top = field_wave_offsets(w, i, wave);
            }
        }
    }
    if (!b.wave) {
        return;
    }
    /* With no tile animation the table stays empty; the previous update left it so. */
    if (video->animation_count || !field_rgb_wave_continues(b.wave_layer)) {
        field_rgb_animations(b.scratch);
    }
    field_rgb_shade_objects(&b, w);
}

static int field_rgb_same_animated_art(const FieldRgbScratch *s)
{
    for (unsigned i = 0; i < video->animation_count && i < BG_ANIMATIONS; i++) {
        if (s->previous_phases[i] == background_phases[i]) {
            continue;
        }
        const CtGbaAnim *a = video->animations + i;
        for (unsigned j = 0; j < a->tile_count; j++) {
            unsigned tile = a->destinations[j];
            if (s->animated_dependencies[tile >> 5] & (1u << (tile & 31))) {
                return 0;
            }
        }
    }
    return 1;
}

static void field_rgb_reset(FieldRgb *b)
{
    FieldRgbScratch *s = b->scratch;
    b->previous_window = 0;
    b->next_color = 1;
    b->tile_count = 1;
    field_rgb_wave_valid = 0;
    /* The art overwrites the layer loans' merged maps: they merge again when next lent. */
    fx_loan_end(&fx_loans[FX_LOAN_BG3]);
    fx_loan_end(&fx_loans[FX_LOAN_TINT]);
    memset(s->art[0], 0, 64);
    memset(s->tile_lookup, 0, sizeof s->tile_lookup);
    memset(s->variant, 0, sizeof s->variant);
    memset(s->color_lookup, 0, sizeof s->color_lookup);
    memset(s->translated, 0, sizeof s->translated);
    memset(s->palette_dependencies, 0, sizeof s->palette_dependencies);
    memset(s->conflicting_inputs, 0, sizeof s->conflicting_inputs);
    memset(s->mix_origin, 0, sizeof s->mix_origin);
    memset(s->animated_dependencies, 0, sizeof s->animated_dependencies);
    memcpy(s->palette, faded, sizeof s->palette);
    field_rgb_remember_rows(s->palette, s->color_lookup, b->reserved);
    field_rgb_animations(s);
}

static void field_rgb_commit(FieldRgbScratch *s, unsigned main, unsigned target, unsigned copies,
                             int upload)
{
    unsigned screen = 28 - copies;
    for (unsigned i = 0; i < layer_count; i++) {
        if (target & (1u << i)) {
            if (upload) {
                platform_queue_copy(s->map[i], (volatile void *)(0x06000000u + screen * 0x800u),
                                    512);
            }
            g_video.bgcnt[i] = (uint16_t)((g_video.bgcnt[i] & 3) | 0x88 | (screen << 8));
            ++screen;
        }
    }
    uint16_t backdrop = faded[0];
    for (unsigned bank = 0; bank < 16; bank++) {
        if (!(s->key.reserved & (1u << bank))) {
            memcpy(faded + bank * 16, s->palette + bank * 16, 32);
        }
    }
    faded[0] = backdrop;
    platform_queue_copy(faded, (volatile void *)0x05000000u, 128);
    palette_dirty = 1;
    g_video.dispcnt &= (uint16_t)(0xf0ff | (main << 8));
}

/* Where the whole scanline is outside the aperture, keep the ordinary
   4bpp map. That leaves the 8bpp atlas to cover only the affected rows.
   Gate and weather rasters are exclusive with this field effect. */
static void field_rgb_raster(const uint16_t *window)
{
    const FieldRgbScratch *s = (const FieldRgbScratch *)(const void *)menu_cache;
    uint16_t ordinary[4];
    if (!s->key.direct) {
        return;
    }
    for (unsigned i = 0; i < 4; i++) {
        ordinary[i] = (s->key.target & (1u << i))
                          ? (uint16_t)((g_video.bgcnt[i] & 3) | ((28 + i) << 8))
                          : g_video.bgcnt[i];
    }
    uint32_t original[2] = {ordinary[0] | (uint32_t)ordinary[1] << 16,
                            ordinary[2] | (uint32_t)ordinary[3] << 16};
    uint32_t converted[2] = {g_video.bgcnt[0] | (uint32_t)g_video.bgcnt[1] << 16,
                             g_video.bgcnt[2] | (uint32_t)g_video.bgcnt[3] << 16};
    wave_page ^= 1;
    uint32_t *row = wave_rows[wave_page], *lines = &gate_lines[wave_page][0][0];
    text_raster_row(row);
    row[2] = window[0] ? converted[0] : original[0];
    row[3] = window[0] ? converted[1] : original[1];
    for (unsigned y = 1; y <= 160; y++) {
        lines[(y - 1) * 2] = window[y] ? converted[0] : original[0];
        lines[(y - 1) * 2 + 1] = window[y] ? converted[1] : original[1];
    }
    g_video.raster = row;
    g_video.raster_lines = lines;
    g_video.raster_first = 2;
    g_video.raster_width = 2;
}

static int field_rgb_touches(const FieldRgb *b, unsigned i)
{
    const volatile uint16_t *screen = BG_SCREEN(i);
    int x0 = (b->left + b->scroll[i][0]) >> 3, x1 = (b->right - 1 + b->scroll[i][0]) >> 3;
    int y0 = (b->top + b->scroll[i][1]) >> 3, y1 = (b->bottom - 1 + b->scroll[i][1]) >> 3;
    for (int y = y0; y <= y1; y++) {
        for (int x = x0; x <= x1; x++) {
            if (screen[32 * (y & 31) + (x & 31)] & 1023) {
                return 1;
            }
        }
    }
    return 0;
}

/* The sub screen repeats the main screen when it holds no plane the main
   screen lacks, the OBJs it holds are also on the main screen, and every
   main-screen plane it lacks is empty under the window. The SNES then adds
   each visible pixel to itself (layer priorities are the same on both
   screens), so a mixed colour depends only on its own palette entry: no
   per-pixel operand search, and the 8bpp maps stay valid while the OBJs
   move (scene 367's Epoch lift-off lights the hangar this way). */
static int field_rgb_self_operand(const FieldRgb *b, unsigned active, unsigned main, unsigned sub)
{
    enum { SOURCE_PLANES = 0x0f, SOURCE_OBJ = 0x10 };

    if (!sub || b->wave || (sub & ~main & SOURCE_PLANES) ||
        ((sub & SOURCE_OBJ) && !(main & SOURCE_OBJ))) {
        return 0;
    }
    for (unsigned i = 0; i < layer_count; i++) {
        if (active & (1u << i)) {
            unsigned planes = 1u << (field_layers[i].source[0] >> 1);
            if (layer_merged[i]) {
                planes |= 1u << (field_layers[i].source[1] >> 1);
            }
            if ((planes & main & ~sub) && field_rgb_touches(b, i)) {
                return 0;
            }
        }
    }
    return 1;
}

static int __attribute__((noinline, optimize("O2")))
field_rgb_backgrounds(const WorldState *w, const CtTint *tint, const uint16_t *lines)
{
    const uint8_t *m = w->events.system;
    unsigned main = 0, sub = 0, target = 0, copies = 0, primary_rows = 0;
    unsigned active = (g_video.dispcnt >> 8) & 15, math = m[0xbe0];
    uint32_t started = platform_work_cycles();
    FieldRgb b = {0};
    g_field_rgb_profile[3] = 0;
    if (!video || w->scene->world_map || w->caption.enabled || w->iris_active || g_video.raster ||
        m[0x1df9] || (math & 0x20) || (m[0x119] != 15 && fx_fade_count)) {
        return 0;
    }
    b.left = 240;
    b.top = 160;
    b.window = lines;
    for (unsigned y = 0; y < 160; y++) {
        if (lines[y]) {
            int l = lines[y] >> 8, r = lines[y] & 255;
            if (l < b.left) {
                b.left = l;
            }
            if (r > b.right) {
                b.right = r;
            }
            if ((int)y < b.top) {
                b.top = (int)y;
            }
            b.bottom = (int)y + 1;
        }
    }
    if (b.top == 160) {
        return 0;
    }
    FieldRgbScratch *s = (FieldRgbScratch *)(void *)menu_cache;
    b.scratch = s;
    b.source_palette = m[0x119] == 15 ? faded : palette;
    b.fixed = (uint16_t)(tint->r | (tint->g << 5) | (tint->b << 10));
    b.mode = math;
    b.evy = 16 - m[0x119] * 16 / 15;
    FieldRgbKey key;
    memset(&key, 0, sizeof key);
    key.video = video;
    key.layout = field_layers;
    key.tile_revision = w->tile_revision;
    key.source_flags = active | ((unsigned)m[0xbd7] << 8) | ((unsigned)m[0xbd8] << 16);
    key.fixed = b.fixed;
    key.mode = (uint16_t)b.mode;
    key.evy = (uint16_t)b.evy;
    for (unsigned i = 0; i < layer_count; i++) {
        if (active & (1u << i)) {
            b.scroll[i][0] = background_position(w, i, 0);
            b.scroll[i][1] = background_position(w, i, 1);
        }
    }
    memcpy(key.scroll, b.scroll, sizeof key.scroll);
    b.self = (unsigned)field_rgb_self_operand(&b, active, m[0xbd7], m[0xbd8]);
    key.source_flags |= b.self << 24;
    if (!b.self && (m[0xbd8] & 0x10) && !field_rgb_objects(&b, w)) {
        return 0;
    }
    int same_map = field_rgb_loaded && field_rgb_same(&s->key, &key, offsetof(FieldRgbKey, fixed));
    int same_input = same_map && !b.object_count &&
                     field_rgb_same(&s->key, &key, offsetof(FieldRgbKey, layer_rows));
    int same_phases = same_input && field_rgb_same(s->previous_phases, background_phases,
                                                   sizeof s->previous_phases);
    /* Atlas tiles are keyed by their content, not their place on screen, so
       a scroll alone keeps them: only the maps are rebuilt, and window-edge
       cells are recomputed because the aperture moved across them. */
    int scrolled =
        !same_map && field_rgb_loaded && !b.object_count &&
        field_rgb_same(&s->key, &key, offsetof(FieldRgbKey, scroll)) &&
        field_rgb_same(&s->key.tile_revision, &key.tile_revision,
                       offsetof(FieldRgbKey, layer_rows) - offsetof(FieldRgbKey, tile_revision)) &&
        field_rgb_same(s->previous_phases, background_phases, sizeof s->previous_phases);
    int same_art = same_phases || (same_input && field_rgb_same_animated_art(s));
    if (same_input && !same_art) {
        for (unsigned i = 0; i < video->animation_count; i++) {
            if (video->animations[i].frame_count > 64) {
                same_input = 0;
                break;
            }
        }
    }
    int same_palette = same_input && field_rgb_same(s->previous_palette, b.source_palette,
                                                    sizeof s->previous_palette);
    if (same_input && !same_palette && !field_rgb_palette_matches(s, b.source_palette)) {
        same_input = field_rgb_palette_refresh(&b);
    }
    if (same_input && same_art &&
        field_rgb_same(s->previous_window, lines, sizeof s->previous_window)) {
        b.sub = s->key.sub;
        if (!same_phases) {
            field_rgb_animations(s);
            memcpy(s->previous_phases, background_phases, sizeof s->previous_phases);
        }
        for (unsigned layers = s->key.target; layers; layers &= layers - 1) {
            ++copies;
        }
        field_rgb_mixed_objects(&b, w, same_palette && same_phases);
        field_rgb_commit(s, s->key.main, s->key.target, copies, 0);
        if (!(m[0xbd7] & 0x10) && !event_dialogue_boxed(&w->events)) {
            g_video.dispcnt &= (uint16_t)~0x1000;
        }
        g_field_rgb_profile[0] = platform_work_cycles() - started;
        g_field_rgb_profile[3] = 2;
        return 1;
    }
    for (unsigned i = 0; i < layer_count; i++) {
        if (active & (1u << i)) {
            unsigned source = 1u << (field_layers[i].source[0] >> 1), bit = 1u << i;
            if (layer_merged[i]) {
                unsigned second = 1u << (field_layers[i].source[1] >> 1);
                if (!!(source & m[0xbd7]) != !!(second & m[0xbd7]) ||
                    !!(source & m[0xbd8]) != !!(second & m[0xbd8]) ||
                    !!(source & math) != !!(second & math)) {
                    return 0;
                }
            }
            if (source & m[0xbd7]) {
                unsigned rows = same_map ? s->key.layer_rows[i] : field_ring_palettes(i);
                key.layer_rows[i] = (uint16_t)rows;
                primary_rows |= rows;
                main |= bit;
                if ((source & math) && field_rgb_touches(&b, i)) {
                    target |= bit;
                    ++copies;
                } else {
                    b.reserved |= rows;
                }
            }
            if (source & m[0xbd8]) {
                sub |= bit;
            }
        }
    }
    if (!target) {
        return 0;
    }
    unsigned row_count = 0;
    for (unsigned rows = primary_rows; rows; rows &= rows - 1) {
        ++row_count;
    }
    b.direct = row_count <= 12;
    if (b.direct) {
        b.reserved = primary_rows;
    }
    b.sub = sub;
    key.main = main;
    key.sub = sub;
    key.target = target;
    key.reserved = b.reserved;
    key.direct = b.direct;
    b.next_color = 1;
    b.tile_count = 1;
    b.tile_limit = 384 - 32 * copies;
    if (b.tile_limit > FIELD_RGB_TILES) {
        b.tile_limit = FIELD_RGB_TILES;
    }
    int reuse = (same_input || (scrolled && s->key.direct == b.direct)) &&
                s->key.target == target && s->key.reserved == b.reserved &&
                field_rgb_same(s->previous_palette, b.source_palette, sizeof s->previous_palette);
    field_rgb_loaded = 0;
    unsigned first_tile = 0;
    if (reuse) {
        first_tile = b.tile_count = s->tile_count;
        b.next_color = s->next_color;
        if (same_art && same_input) {
            b.previous_window = s->previous_window;
        }
        if (!same_phases) {
            field_rgb_animations(s);
        }
    } else {
        field_rgb_reset(&b);
    }
    if (!field_rgb_maps(&b, target)) {
        if (!reuse) {
            goto overflow;
        }
        /* Reclaim old window-edge variants when an evolving aperture fills
           the atlas. The live VRAM still belongs to the previous frame. */
        field_rgb_reset(&b);
        first_tile = 0;
        if (!field_rgb_maps(&b, target)) {
            goto overflow;
        }
    }
    /* Commit only after every color and tile has fit. Both the native
       rings and source art remain resident for the following frame. */
    memcpy(&s->key, &key, sizeof key);
    memcpy(s->previous_palette, b.source_palette, sizeof s->previous_palette);
    memcpy(s->previous_window, lines, sizeof s->previous_window);
    memcpy(s->previous_phases, background_phases, sizeof s->previous_phases);
    s->tile_count = (uint16_t)b.tile_count;
    s->next_color = (uint16_t)b.next_color;
    if (b.tile_count > first_tile) {
        platform_queue_copy(s->art[first_tile], (volatile void *)(0x06008000u + first_tile * 64),
                            (b.tile_count - first_tile) * 16);
    }
    field_rgb_loaded = !b.object_count;
    field_rgb_mixed_objects(&b, w, 0);
    field_rgb_commit(s, main, target, copies, 1);
    if (!(m[0xbd7] & 0x10) && !event_dialogue_boxed(&w->events)) {
        g_video.dispcnt &= (uint16_t)~0x1000;
    }
    g_field_rgb_profile[0] = platform_work_cycles() - started;
    g_field_rgb_profile[1] = b.tile_count;
    g_field_rgb_profile[2] = b.next_color;
    g_field_rgb_profile[3] = 1;
    return 1;
overflow:
    g_field_rgb_profile[0] = platform_work_cycles() - started;
    g_field_rgb_profile[1] = b.tile_count;
    g_field_rgb_profile[2] = b.next_color;
    g_field_rgb_profile[3] = 3;
    return 0;
}
