/* Merging an effect's layer with a borrowed field layer. Part of render.c. */

/* One screen tile row, in displayed pixel order. The caller has PLATFORM_WORK_RENDER loaded. */
static __attribute__((section(".work_render"), target("arm"), noinline)) uint32_t
fx_entry_row(uint16_t entry, unsigned y)
{
    const volatile uint32_t *tile = (const volatile uint32_t *)0x06000000u + (entry & 0x3FFu) * 8u;
    uint32_t row = tile[entry & 0x800u ? 7 - y : y];
    if (entry & 0x400u) {
        row = row >> 16 | row << 16;
        row = ((row & 0xFF00FF00u) >> 8) | ((row & 0x00FF00FFu) << 8);
        row = ((row & 0xF0F0F0F0u) >> 4) | ((row & 0x0F0F0F0Fu) << 4);
    }
    return row;
}

enum {
    FX_PALETTE_ROW_COLORS = 16,
    FX_PALETTE_ROWS = 16,
    FX_PALETTE_MISS = 255,
    FX_LOAN_MAP_WORDS = 1024,
    FX_LOAN_MAP_ROWS = 32,
    FX_LOAN_MAP_COLUMNS = 32,
    FX_LOAN_PAGE_WORDS = 512,
    FX_PALETTE_SCRATCH_WORD = FIELD_WAVE_AT + 2 * FIELD_WAVE_PAGE,
};

typedef struct FxPaletteMatches {
    uint16_t exact_rows[FX_PALETTE_ROWS];
    uint16_t nearest_rows[FX_PALETTE_ROWS];
    uint8_t exact[FX_PALETTE_ROWS][FX_PALETTE_ROWS][FX_PALETTE_ROW_COLORS];
    uint8_t nearest[FX_PALETTE_ROWS][FX_PALETTE_ROWS][FX_PALETTE_ROW_COLORS];
} FxPaletteMatches;

static FxPaletteMatches *fx_palette_matches;
typedef char FxLoanMapsBeforeWave[2 * FX_LOAN_MAP_WORDS <= FIELD_WAVE_AT ? 1 : -1];
typedef char
    FxLoanScratchFits[(FX_PALETTE_SCRATCH_WORD * sizeof(uint32_t) + sizeof(FxPaletteMatches) <=
                       sizeof(menu_cache))
                          ? 1
                          : -1];

/* One bit per pair rank a view shows, past the palette matches in the same scratch. */
enum {
    FX_RANK_WORDS = CT_EFFECT_PAIR_LIMIT / FX_WORD_BITS,
    FX_RANK_WORD = FX_PALETTE_SCRATCH_WORD + (sizeof(FxPaletteMatches) + 3) / 4
};

typedef char FxRankScratchFits[((FX_RANK_WORD + FX_RANK_WORDS) * 4 <= sizeof(menu_cache)) ? 1 : -1];

/* An animation replaces field tiles at the next VBlank. Composites made from them are
   drawn again a frame later (fx_pool_refresh). */
static __attribute__((noinline)) void fx_pool_tiles_changed(unsigned first, unsigned count)
{
    enum { TILE_INDEX_MASK = 0x3FF };

    unsigned tile = first;
    if (!fx_pool.count || fx_pool.video != video) {
        return;
    }
    while (tile < first + count &&
           !(fx_pool.source_tiles[tile / FX_WORD_BITS] >> (tile % FX_WORD_BITS) & 1u)) {
        ++tile;
    }
    if (tile == first + count) {
        return;
    }
    for (unsigned slot = 0; slot < fx_pool.count; slot++) {
        uint32_t key = fx_pool.key[slot];
        if ((key & TILE_INDEX_MASK) - first < count ||
            (key >> 16 & TILE_INDEX_MASK) - first < count) {
            fx_pool.pending[slot / FX_WORD_BITS] |= 1u << (slot % FX_WORD_BITS);
            fx_pool.redraw = 1;
        }
    }
}

/* The cells of a layer's ring that hold its map: the drawn view and a shake's strips. */
static void fx_layer_bounds(unsigned layer, int bounds[4])
{
    shake_cells_follow(layer, 0);
    for (unsigned side = 0; side < 4; side++) {
        bounds[side] = shake_cells[layer].held[side];
    }
}

static void fx_loan_bounds(unsigned host, unsigned receiver, int bounds[8])
{
    fx_layer_bounds(host, bounds);
    fx_layer_bounds(receiver, bounds + 4);
}

/* The row masks let a merge clear only pairs it reads. */
static uint8_t *fx_palette_cache_row(uint8_t matches[FX_PALETTE_ROW_COLORS], uint16_t *prepared,
                                     unsigned row)
{
    unsigned mask = 1u << row;
    if (!(*prepared & mask)) {
        *prepared |= (uint16_t)mask;
        memset(matches, 0, FX_PALETTE_ROW_COLORS);
    }
    return matches;
}

/* Map only the source indices a composite shows, keeping the first match
   for each colour. A row with a missing colour cannot hold the composite. */
static __attribute__((noinline, optimize("O2"))) int
fx_colours_in_row(unsigned from_row, unsigned used, unsigned row, uint8_t map[16])
{
    const uint16_t *source = ct_palette_rows[video->palette_rows[from_row]];
    const uint16_t *target = ct_palette_rows[video->palette_rows[row]];
    unsigned limit = row == VIDEO_TINT_BANK ? VIDEO_TINT_FIRST & 15u : FX_PALETTE_ROW_COLORS;
    uint8_t *matches = NULL;
    /* Scanline effects own the upper half of this row even when its source
       palette contains unused zero entries. Those entries cannot hold black. */
    if (row == from_row && (used >> limit)) {
        return 0;
    }
    if (fx_palette_matches && row != from_row) {
        matches = fx_palette_cache_row(fx_palette_matches->exact[from_row][row],
                                       &fx_palette_matches->exact_rows[from_row], row);
    }
    for (unsigned k = 1; k < FX_PALETTE_ROW_COLORS; k++) {
        if (!(used & (1u << k))) {
            continue;
        }
        unsigned index = k;
        if (row != from_row) {
            index = matches ? matches[k] : 0;
            if (!index) {
                unsigned color = source[k];
                index = 1;
                while (index < limit && target[index] != color) {
                    ++index;
                }
                if (index == limit) {
                    index = FX_PALETTE_MISS;
                }
                if (matches) {
                    matches[k] = (uint8_t)index;
                }
            }
            if (index == FX_PALETTE_MISS) {
                return 0;
            }
        }
        map[k] = (uint8_t)index;
    }
    return 1;
}

/* The colours of a row that keep their value while an effect runs: scanline effects
   own the upper half of VIDEO_TINT_BANK, and the tint and the effect's BG3 own
   row 1 from FX_TINT_COLOUR on. */
static unsigned fx_steady_colours(unsigned row)
{
    if (row == VIDEO_TINT_BANK) {
        return VIDEO_TINT_FIRST & 15u;
    }
    return row == FX_TINT_COLOUR / FX_PALETTE_ROW_COLORS ? FX_TINT_COLOUR % FX_PALETTE_ROW_COLORS
                                                         : FX_PALETTE_ROW_COLORS;
}

/* The nearest RGB555 colour by summed channel distance, keeping the first
   palette index on a tie. A colour already in its own row stays itself. */
static __attribute__((noinline, optimize("O2"), target("arm"))) void
fx_colours_near(unsigned from_row, unsigned used, unsigned row, uint8_t map[16])
{
    enum { CHANNEL_MASK = 31, GREEN_SHIFT = 5, BLUE_SHIFT = 10 };

    const uint16_t *source = ct_palette_rows[video->palette_rows[from_row]];
    const uint16_t *target = ct_palette_rows[video->palette_rows[row]];
    unsigned limit = fx_steady_colours(row);
    unsigned own = row != from_row ? 0 : row == VIDEO_TINT_BANK ? limit : FX_PALETTE_ROW_COLORS;
    uint8_t *matches = NULL;
    if (fx_palette_matches) {
        matches = fx_palette_cache_row(fx_palette_matches->nearest[from_row][row],
                                       &fx_palette_matches->nearest_rows[from_row], row);
    }
    for (unsigned k = 1; k < FX_PALETTE_ROW_COLORS; k++) {
        if (!(used & (1u << k))) {
            continue;
        }
        if (k < own) {
            map[k] = (uint8_t)k;
            continue;
        }
        if (matches && matches[k]) {
            map[k] = matches[k];
            continue;
        }
        unsigned color = source[k];
        int red = color & CHANNEL_MASK;
        int green = (color >> GREEN_SHIFT) & CHANNEL_MASK;
        int blue = (color >> BLUE_SHIFT) & CHANNEL_MASK;
        unsigned best = ~0u;
        unsigned index = 1;
        for (unsigned j = 1; j < limit; j++) {
            unsigned entry = target[j];
            int dr = (int)(entry & CHANNEL_MASK) - red;
            int dg = (int)((entry >> GREEN_SHIFT) & CHANNEL_MASK) - green;
            int db = (int)((entry >> BLUE_SHIFT) & CHANNEL_MASK) - blue;
            unsigned distance =
                (unsigned)((dr < 0 ? -dr : dr) + (dg < 0 ? -dg : dg) + (db < 0 ? -db : db));
            if (distance < best) {
                best = distance;
                index = j;
            }
        }
        if (matches) {
            matches[k] = (uint8_t)index;
        }
        map[k] = (uint8_t)index;
    }
}

/* Whether every pixel of the entry's 4bpp tile is opaque: no word holds a zero nibble. */
static __attribute__((section(".work_render"), target("arm"), noinline)) int
fx_tile_opaque(uint16_t entry)
{
    const volatile uint32_t *tile = (const volatile uint32_t *)0x06000000u + (entry & 0x3FFu) * 8u;
    unsigned y;
    for (y = 0; y < 8; y++) {
        uint32_t v = tile[y];
        if ((v - 0x11111111u) & ~v & 0x88888888u) {
            return 0;
        }
    }
    return 1;
}

/* The room's prepared pair values, or null for a room without them. */
static const CtEffectPairs *fx_effect_pairs(void)
{
    unsigned index = original_video_index();
    return index < CT_OPENING_SCENE_COUNT && ct_effect_pairs[index].count ? ct_effect_pairs + index
                                                                          : NULL;
}

/* The prepared value of a pair's key, or -1: a script's map edit can overlap cells the
   room's own maps never do. */
static inline __attribute__((always_inline)) int fx_effect_pair(const CtEffectPairs *pairs,
                                                               uint32_t key)
{
    unsigned low = 0;
    unsigned high = pairs ? pairs->count : 0;
    while (low < high) {
        unsigned middle = (low + high) >> 1;
        if (pairs->keys[middle] < key) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }
    return pairs && low < pairs->count && pairs->keys[low] == key ? pairs->values[low] : -1;
}

/* The same from fast RAM, for the merge; the caller has PLATFORM_WORK_RENDER loaded. */
static __attribute__((section(".work_render"), noinline)) int
fx_merge_pair(const CtEffectPairs *pairs, uint32_t key)
{
    return fx_effect_pair(pairs, key);
}

/* Where the colours of `from_row` lie in the prepared `row`: colour k's index is nibble k
   of the two words. Null when each keeps its own index. `memo` holds the last answer,
   since neighbouring cells mostly share their rows. */
typedef struct {
    const CtEffectPairs *pairs;
    const uint32_t *words;
    unsigned rows;
} FxColourMemo;

static const uint32_t *fx_prepared_colours(FxColourMemo *memo, const CtEffectPairs *pairs,
                                           unsigned from_row, unsigned row)
{
    unsigned rows = from_row << 4 | row;

    if (memo->pairs == pairs && memo->rows == rows) {
        return memo->words;
    }
    memo->pairs = pairs;
    memo->rows = rows;
    memo->words = NULL;
    if (from_row != row || row == VIDEO_TINT_BANK) {
        for (unsigned k = 0; k < pairs->map_count; k++) {
            if (pairs->maps[k].rows == rows) {
                memo->words = ct_effect_colour_maps[pairs->maps[k].map];
                break;
            }
        }
    }
    return memo->words;
}

/* The palette row for a pair without a prepared one, with each cell's colours mapped
   into it: the front cell's row, the back's, or any other that holds them all; with no
   such row, the front's row and the nearest colours there. FX_PALETTE_MISS when the
   front cell hides the back one wholly. */
static __attribute__((noinline)) unsigned
fx_composite_search(uint16_t front, uint16_t back, uint8_t front_map[16], uint8_t back_map[16])
{
    unsigned front_row = front >> 12, back_row = back >> 12;
    unsigned front_used = 0, back_used = 0;
    for (unsigned y = 0; y < 8; y++) {
        uint32_t front_pixels = fx_entry_row(front, y);
        uint32_t back_pixels = fx_entry_row(back, y);
        for (unsigned x = 0; x < 8; x++) {
            if (front_pixels & 15) {
                front_used |= 1u << (front_pixels & 15);
            } else if (back_pixels & 15) {
                back_used |= 1u << (back_pixels & 15);
            }
            front_pixels >>= 4;
            back_pixels >>= 4;
        }
    }
    if (!back_used) {
        return FX_PALETTE_MISS;
    }
    for (unsigned k = 0; k < FX_PALETTE_ROWS + 2; k++) {
        unsigned row = k == 0 ? front_row : k == 1 ? back_row : k - 2;
        if (fx_colours_in_row(front_row, front_used, row, front_map) &&
            fx_colours_in_row(back_row, back_used, row, back_map)) {
            return row;
        }
    }
    fx_colours_near(front_row, front_used, front_row, front_map);
    fx_colours_near(back_row, back_used, front_row, back_map);
    return front_row;
}

/* A colour map as fx_prepared_colours gives it. */
static void fx_pack_colours(const uint8_t map[FX_PALETTE_ROW_COLORS], uint32_t words[2])
{
    words[0] = words[1] = 0;
    for (unsigned k = 1; k < FX_PALETTE_ROW_COLORS; k++) {
        words[k >> 3] |= (uint32_t)map[k] << ((k & 7) * 4);
    }
}

/* A tile row's pixels through a colour map; clear pixels stay clear. */
static inline __attribute__((always_inline)) uint32_t fx_map_pixels(uint32_t pixels,
                                                                    const uint32_t words[2])
{
    uint32_t mapped = 0;

    for (unsigned shift = 0; pixels; shift += 4, pixels >>= 4) {
        unsigned pixel = pixels & 15;
        if (pixel) {
            mapped |= (words[pixel >> 3] >> ((pixel & 7) * 4) & 15u) << shift;
        }
    }
    return mapped;
}

/* Write the front cell's pixels over the back's, each through its colour map; a null map
   keeps every index. Tiles repeat rows, so the last mapped one is kept. The caller has
   PLATFORM_WORK_RENDER loaded. */
static __attribute__((section(".work_render"), target("arm"), noinline, optimize("O2"))) void
fx_composite_pixels(volatile uint32_t *tile, uint16_t front, uint16_t back,
                    const uint32_t *front_words, const uint32_t *back_words)
{
    enum { NIBBLE_LOW_BITS = 0x11111111 };

    uint32_t front_last = 0, front_mapped = 0, back_last = 0, back_mapped = 0;

    for (unsigned y = 0; y < 8; y++) {
        uint32_t over = fx_entry_row(front, y);
        uint32_t filled = over | over >> 1;
        filled = (filled | filled >> 2) & NIBBLE_LOW_BITS;
        uint32_t under = fx_entry_row(back, y) & ~(filled * 15u);
        if (front_words) {
            if (over != front_last) {
                front_last = over;
                front_mapped = fx_map_pixels(over, front_words);
            }
            over = front_mapped;
        }
        if (back_words) {
            if (under != back_last) {
                back_last = under;
                back_mapped = fx_map_pixels(under, back_words);
            }
            under = back_mapped;
        }
        tile[y] = over | under;
    }
}

/* Draw a pair's composite into pool slot `slot`: its palette row, or FX_PALETTE_MISS
   when the back cell shows nothing. `prepared` is the pair's value, or -1. The slot is
   one no map shows yet, or one whose source tiles changed, so it is written at once. */
static unsigned fx_composite_draw(unsigned slot, uint32_t key, const CtEffectPairs *pairs,
                                  int prepared)
{
    static FxColourMemo front_memo, back_memo;

    uint16_t front = (uint16_t)(key >> 16), back = (uint16_t)key;
    volatile uint32_t *tile = (volatile uint32_t *)0x06000000u + (fx_pool.base + slot) * 8u;

    if (prepared >= 0) {
        unsigned row = (unsigned)prepared & CT_EFFECT_PAIR_ROW;
        fx_composite_pixels(tile, front, back,
                            fx_prepared_colours(&front_memo, pairs, front >> 12, row),
                            fx_prepared_colours(&back_memo, pairs, back >> 12, row));
        return row;
    }
    uint8_t front_map[FX_PALETTE_ROW_COLORS] = {0}, back_map[FX_PALETTE_ROW_COLORS] = {0};
    uint32_t front_words[2], back_words[2];
    unsigned row = fx_composite_search(front, back, front_map, back_map);
    if (row != FX_PALETTE_MISS) {
        fx_pack_colours(front_map, front_words);
        fx_pack_colours(back_map, back_words);
        fx_composite_pixels(tile, front, back, front_words, back_words);
    }
    return row;
}

static void fx_pool_clear(void)
{
    fx_pool.count = 0;
    fx_pool.spent = 0;
    fx_pool.panned = 0;
    fx_pool.redraw = 0;
    memset(fx_pool.chain, FX_POOL_END, sizeof(fx_pool.chain));
    memset(fx_pool.source_tiles, 0, sizeof(fx_pool.source_tiles));
    memset(fx_pool.stale, 0, sizeof(fx_pool.stale));
    memset(fx_pool.pending, 0, sizeof(fx_pool.pending));
    fx_loan_end(&fx_loans[FX_LOAN_BG3]);
    fx_loan_end(&fx_loans[FX_LOAN_TINT]);
}

/* Whether the composites of views the camera has left may crowd out this view's. */
static int fx_pool_crowded(void)
{
    return fx_pool.panned && fx_pool.base + fx_pool.count >= fx_pool.limit;
}

/* The tiles the pool may use, up to the lowest screen block taken. Composites made
   elsewhere, or past the new end, are all made again. */
static void fx_pool_range(unsigned base, unsigned limit)
{
    if (limit > base + FX_POOL_TILES) {
        limit = base + FX_POOL_TILES;
    }
    if (limit < base) {
        limit = base;
    }
    if (fx_pool.video != video || fx_pool.base != base || base + fx_pool.count > limit) {
        fx_pool_clear();
        fx_pool.video = video;
        fx_pool.base = (uint16_t)base;
    }
    fx_pool.limit = (uint16_t)limit;
}

/* Draw again the composites whose animated tiles changed, in spare scanlines. */
static void fx_pool_refresh(void)
{
    enum { MIN_SCANLINES = 60 };

    if (!fx_pool.redraw || fx_pool.video != video) {
        return;
    }
    const CtEffectPairs *pairs = fx_effect_pairs();
    uint32_t waiting = 0;
    platform_work_bank(PLATFORM_WORK_RENDER);
    for (unsigned word = 0; word < FX_POOL_TILES / FX_WORD_BITS; word++) {
        for (unsigned slot = word * FX_WORD_BITS; fx_pool.stale[word]; slot++) {
            uint32_t bit = 1u << (slot % FX_WORD_BITS);
            if (!(fx_pool.stale[word] & bit)) {
                continue;
            }
            if (platform_lines_left() < MIN_SCANLINES) {
                return;
            }
            fx_pool.stale[word] &= ~bit;
            int prepared = fx_merge_pair(pairs, fx_pool.key[slot]);
            if (prepared >= 0) {
                fx_composite_draw(slot, fx_pool.key[slot], pairs, prepared);
            }
        }
        fx_pool.stale[word] = fx_pool.pending[word];
        fx_pool.pending[word] = 0;
        waiting |= fx_pool.stale[word];
    }
    fx_pool.redraw = waiting != 0;
}

/* A tile showing `front` over `back`, from the pool. Its palette row and colours are
   the prepared ones (effect_pairs.h): a row holding every colour it shows, or the row
   nearest to them. The front cell shows alone when no tile is left, or when the view
   needs the tile for a pair that shows more (fx_loan_rank). A front tile with no
   transparent pixel hides the back wholly and takes no slot, so the slots go to the
   cells that show both (Cathedral wall corners lost theirs). It lies in the field bank,
   which every frame that lends a layer has loaded; the arena's stage lends none. */
static __attribute__((noinline, optimize("O2"), section(".fast_field"))) uint16_t
fx_composite(const FxLoan *loan, uint16_t front, uint16_t back)
{
    enum { TILE_INDEX_MASK = 0x3FF };

    uint32_t key = (uint32_t)front << 16 | back;
    uint8_t *chain =
        fx_pool.chain + ((front ^ front >> 6 ^ back ^ back >> 5) & (FX_POOL_CHAINS - 1));
    for (unsigned slot = *chain; slot != FX_POOL_END; slot = fx_pool.next[slot]) {
        if (fx_pool.key[slot] == key) {
            return (uint16_t)((fx_pool.base + slot) | fx_pool.row[slot] << 12);
        }
    }
    if (fx_tile_opaque(front)) {
        return front;
    }
    const CtEffectPairs *pairs = fx_effect_pairs();
    int prepared = fx_merge_pair(pairs, key);
    unsigned slot = fx_pool.count;
    if ((prepared >= 0 && (unsigned)prepared >> CT_EFFECT_PAIR_RANK_SHIFT < loan->least_rank) ||
        fx_pool.base + slot >= fx_pool.limit) {
        return front;
    }
    unsigned row = fx_composite_draw(slot, key, pairs, prepared);
    if (row == FX_PALETTE_MISS) {
        return front;
    }
    fx_pool.key[slot] = key;
    fx_pool.row[slot] = (uint8_t)row;
    fx_pool.next[slot] = *chain;
    *chain = (uint8_t)slot;
    fx_pool.count = (uint8_t)(slot + 1);
    fx_pool.source_tiles[(front & TILE_INDEX_MASK) / FX_WORD_BITS] |= 1u << (front % FX_WORD_BITS);
    fx_pool.source_tiles[(back & TILE_INDEX_MASK) / FX_WORD_BITS] |= 1u << (back % FX_WORD_BITS);
    if (g_background_animation_debug[2]) {
        /* Its source tiles may be among those still waiting for VBlank. */
        fx_pool.pending[slot / FX_WORD_BITS] |= 1u << (slot % FX_WORD_BITS);
        fx_pool.redraw = 1;
    }
    return (uint16_t)((fx_pool.base + slot) | row << 12);
}

/* One loan's merged map: the receiver shows its own cells and the lent layer's, in
   spare screen block `screen` (above the field's tiles), so the field's own rings stay
   intact for when the effect ends. Rebuilt only when either ring or the map changes. */
/* The field rings are read synchronously; neither IRQ nor queued DMA uses this bank. */
static __attribute__((section(".work_render"), target("arm"), noinline)) void
fx_loan_merge_cells(const FxLoan *loan, unsigned host, unsigned receiver, unsigned host_front,
                    uint32_t rows, uint32_t columns, uint16_t *merged, unsigned first, unsigned end,
                    unsigned first_column, unsigned end_column)
{
    const volatile uint32_t *front_map =
        (const volatile uint32_t *)field_screen(host_front ? host : receiver);
    const volatile uint32_t *back_map =
        (const volatile uint32_t *)field_screen(host_front ? receiver : host);
    uint32_t *output = (uint32_t *)(void *)merged;
    for (unsigned row = first; row < end; row++) {
        uint32_t visible = rows & (1u << row) ? columns : 0;
        for (unsigned column = first_column; column < end_column; column += 2) {
            unsigned index = row * 16 + column / 2;
            uint32_t front = front_map[index];
            uint32_t back = back_map[index];
            uint32_t pair = front;
            if ((back & 0x3ff) && !(front & 0x3ff)) {
                pair = (pair & 0xFFFF0000u) | (back & 0xFFFF);
            } else if ((back & 0x3ff) && (visible & (1u << column))) {
                pair = (pair & 0xFFFF0000u) | fx_composite(loan, (uint16_t)front, (uint16_t)back);
            }
            if ((back & 0x03FF0000u) && !(front & 0x03FF0000u)) {
                pair = (pair & 0xFFFF) | (back & 0xFFFF0000u);
            } else if ((back & 0x03FF0000u) && (visible & (2u << column))) {
                pair = (pair & 0xFFFF) |
                       (uint32_t)fx_composite(loan, (uint16_t)(front >> 16), (uint16_t)(back >> 16))
                           << 16;
            }
            output[index] = pair;
        }
    }
}

/* Use the original water ring as a mask, including the strips revealed by pans.
   Only the loan page changes. The unmerged field retains its original rows. */
static void fx_river_cells(uint16_t *merged, unsigned first, unsigned end, unsigned stride)
{
    enum { TILE = 0x3FF, ROW_SHIFT = 12, ENTRY = 0xFFF };

    const volatile uint16_t *water = field_screen(FX_RIVER_WATER);
    for (unsigned base = first; base < end; base += stride) {
        for (unsigned i = base; i < base + 2; ++i) {
            if ((water[i] & TILE) && (merged[i] >> ROW_SHIFT) == FX_ROCK_ROW) {
                merged[i] = (uint16_t)((merged[i] & ENTRY) | (FX_WET_ROW << ROW_SHIFT));
            }
        }
    }
}

/* Whether a view of these layers can need more composites than there are spare tiles. */
static int fx_loan_short(unsigned host, unsigned receiver)
{
    const CtEffectPairs *pairs = fx_effect_pairs();
    unsigned spare = fx_pool.limit - fx_pool.base - fx_pool.count;

    if (!pairs || pairs->peak <= spare) {
        return 0;
    }
    fx_layer_cells();
    return fx_cells_lost(host, receiver) > spare;
}

/* Decide which pairs keep a composite before a loan's first map is built. A view that
   can need more composites than there are spare tiles gives them to the pairs whose
   back cells show most, so what drops out is dark or a few pixels. The choice stands
   for the whole loan: cells must not come and go as the camera moves. */
static __attribute__((section(".work_mask"), target("arm"), noinline, optimize("O2"))) void
fx_loan_rank(FxLoan *loan, unsigned host, unsigned receiver, unsigned host_front)
{
    const CtEffectPairs *pairs = fx_effect_pairs();
    const volatile uint16_t *front_map = field_screen(host_front ? host : receiver);
    const volatile uint16_t *back_map = field_screen(host_front ? receiver : host);
    uint32_t *shown = menu_cache + FX_RANK_WORD;
    unsigned spare = fx_pool.limit - fx_pool.base - fx_pool.count;

    memset(shown, 0, FX_RANK_WORDS * sizeof(*shown));
    for (unsigned row = 0; row < FX_LOAN_MAP_ROWS; row++) {
        uint32_t cells = fx_cell_bits[host][row] & fx_cell_bits[receiver][row];
        for (unsigned bit = 0; cells; bit++, cells >>= 1) {
            if (!(cells & 1u)) {
                continue;
            }
            unsigned cell = row * FX_LOAN_MAP_COLUMNS + fx_cell_column(bit);
            int value = fx_effect_pair(pairs, (uint32_t)front_map[cell] << 16 | back_map[cell]);
            if (value >= 0) {
                unsigned rank = (unsigned)value >> CT_EFFECT_PAIR_RANK_SHIFT;
                shown[rank / FX_WORD_BITS] |= 1u << (rank % FX_WORD_BITS);
            }
        }
    }
    for (unsigned rank = pairs->count; rank-- > 0;) {
        if (!(shown[rank / FX_WORD_BITS] >> (rank % FX_WORD_BITS) & 1u)) {
            continue;
        }
        if (!spare--) {
            loan->least_rank = (uint16_t)(rank + 1);
            return;
        }
    }
}

/* The loans' merged maps lie in FieldRgbScratch.art, and a fight's palette matches
   and warm state over the wave cache and FieldRgbScratch.animated, so what field RGB
   kept there is gone. Field RGB draws only outside fights. */
static void fx_loans_take_scratch(int fight)
{
    field_rgb_loaded = 0;
    if (fight) {
        field_rgb_wave_valid = 0;
    }
}

/* Give a loan its layers: the receiver for `host` that leaves out the other loan's
   layers. Returns 0 when no layer can take the lent cells. */
static int fx_loan_layers(FxLoan *loan, unsigned host, unsigned other_host, unsigned other_receiver)
{
    if (fx_lights_kept && other_receiver == FX_NO_LAYER && fx_room_lights) {
        other_receiver = fx_first_light(); /* A light's layer takes no other's cells. */
    }
    if (loan->host != host || loan->video != video || loan->receiver == other_host ||
        loan->receiver == other_receiver) {
        int exact;
        fx_layer_cells();
        fx_loan_end(loan);
        loan->host = (uint8_t)host;
        loan->receiver = (uint8_t)fx_loan_receiver(host, other_host, other_receiver, NULL, &exact);
        loan->exact = (uint8_t)exact;
        loan->video = video;
    }
    return loan->receiver != FX_NO_LAYER &&
           fx_receiver_fits(host, loan->receiver, other_host, loan->exact);
}

/* Start the merged map again, on the other page, when the map or either ring changed. */
static void fx_loan_track(FxLoan *loan, const WorldState *w)
{
    int bounds[8];
    unsigned same = 0;
    fx_loan_bounds(loan->host, loan->receiver, bounds);
    while (same < 8 && bounds[same] == loan->bounds[same]) {
        ++same;
    }
    if (same == 8 && loan->revision == w->tile_revision &&
        (loan->ranked || loan->row || loan->column)) {
        return;
    }
    memcpy(loan->bounds, bounds, sizeof(bounds));
    loan->revision = w->tile_revision;
    loan->row = loan->column = 0;
    loan->again = loan->again_in = loan->again_columns = 0;
    loan->sent = 0;
    loan->ranked = loan->valid; /* A map on screen keeps its rank while the view moves. */
    loan->page ^= 1;
}

static uint32_t *fx_loan_page(const FxLoan *loan)
{
    return menu_cache + (loan == &fx_loans[FX_LOAN_TINT] ? FX_LOAN_MAP_WORDS : 0) +
           loan->page * FX_LOAN_PAGE_WORDS;
}

/* The lower priority number is drawn in front, then the lower-numbered layer. */
static unsigned fx_loan_host_front(const FxLoan *loan)
{
    unsigned host = fx_layer_priority(loan->host), receiver = fx_layer_priority(loan->receiver);

    return host < receiver || (host == receiver && loan->host < loan->receiver);
}

/* The ring columns or rows a span of cells covers. */
static uint32_t fx_loan_span(int first, int end)
{
    uint32_t span = 0;

    for (int cell = first; cell < end; cell++) {
        span |= 1u << ((unsigned)cell & (FX_LOAN_MAP_ROWS - 1));
    }
    return span;
}

/* Composite tiles of one merge share their palette matches. Battle scratch starts past
   the queued loan maps and the field's raster pages. */
static void fx_loan_matches_begin(const WorldState *w)
{
    if (w->battle.phase) {
        fx_palette_matches = (FxPaletteMatches *)(void *)(menu_cache + FX_PALETTE_SCRATCH_WORD);
        memset(fx_palette_matches->exact_rows, 0, sizeof(fx_palette_matches->exact_rows));
        memset(fx_palette_matches->nearest_rows, 0, sizeof(fx_palette_matches->nearest_rows));
    }
}

static int fx_loan_built(const FxLoan *loan)
{
    return loan->row == FX_LOAN_MAP_ROWS && !(loan->again | loan->again_in);
}

/* Merge up to `count` columns of the loan's next row: the first pass over the map, then
   the cells that pans uncovered in it. */
static void fx_loan_step(FxLoan *loan, uint16_t *merged, uint32_t rows, uint32_t columns,
                         unsigned count)
{
    int first_pass = loan->row < FX_LOAN_MAP_ROWS;
    unsigned row =
        first_pass ? loan->row : (unsigned)__builtin_ctz(loan->again | loan->again_in);
    uint32_t bit = 1u << row;
    int whole = first_pass || (loan->again & bit);
    unsigned column = loan->column;

    while (!whole && column < FX_LOAN_MAP_COLUMNS && !(loan->again_columns >> column & 3u)) {
        column += 2;
    }
    unsigned end = column + (whole ? count : 2);
    if (end > FX_LOAN_MAP_COLUMNS) {
        end = FX_LOAN_MAP_COLUMNS;
    }
    if (column < end) {
        fx_loan_merge_cells(loan, loan->host, loan->receiver, fx_loan_host_front(loan), rows,
                            columns, merged, row, row + 1, column, end);
        if (fx_river_bed && loan->receiver == FX_RIVER_FLOOR) {
            unsigned base = row * FX_LOAN_MAP_COLUMNS;
            fx_river_cells(merged, base + column, base + end, 2);
        }
    }
    loan->column = (uint8_t)end;
    if (end < FX_LOAN_MAP_COLUMNS) {
        return;
    }
    loan->column = 0;
    if (first_pass) {
        ++loan->row;
        return;
    }
    loan->again &= ~bit;
    loan->again_in &= ~bit;
    if (!loan->again_in) {
        loan->again_columns = 0;
    }
}

/* Merge a loan's remaining cells: all of them, or with `reserve` only while that many
   scanlines are left. */
static __attribute__((noinline)) void fx_loan_build(FxLoan *loan, const WorldState *w,
                                                    unsigned reserve)
{
    enum { MERGE_COLUMNS_PER_STEP = 2, RANK_SCANLINES = 84 };

    unsigned host = loan->host, receiver = loan->receiver;
    unsigned host_front = fx_loan_host_front(loan);
    uint16_t *merged = (uint16_t *)(void *)fx_loan_page(loan);
    /* Composites only where the ring shows its map: the other cells are stale. */
    uint32_t columns = fx_loan_span(loan->bounds[4], loan->bounds[6]);
    uint32_t rows = fx_loan_span(loan->bounds[5], loan->bounds[7]);
    fx_loans_take_scratch(w->battle.phase != 0);
    if (!loan->ranked) {
        loan->least_rank = 0;
        if (w->battle.phase && fx_loan_short(host, receiver)) {
            if (reserve && platform_lines_left() < RANK_SCANLINES) {
                return;
            }
            platform_work_bank(PLATFORM_WORK_MASK);
            fx_loan_rank(loan, host, receiver, host_front);
        }
        loan->ranked = 1;
    }
    fx_loan_matches_begin(w);
    platform_work_bank(PLATFORM_WORK_RENDER);
    while (!fx_loan_built(loan) && (!reserve || platform_lines_left() >= reserve)) {
        fx_loan_step(loan, merged, rows, columns,
                     reserve ? MERGE_COLUMNS_PER_STEP : FX_LOAN_MAP_COLUMNS);
    }
    fx_palette_matches = NULL;
}

/* A pan uncovers a strip or two of the rings. A map on screen merges those alone, in place:
   the last frame's copy of its page has reached VRAM by now. One still in preparation only notes which finished rows to merge
   again, so a camera that keeps moving does not start it over. Returns 0 when the whole
   map has to be merged. */
static __attribute__((noinline)) int fx_loan_pan(FxLoan *loan, const WorldState *w)
{
    enum { MOST_STRIPS = 6 };

    int bounds[8];

    if (!loan->ranked || loan->revision != w->tile_revision ||
        (loan->least_rank && !loan->valid)) {
        return 0;
    }
    fx_loan_bounds(loan->host, loan->receiver, bounds);
    int moved = 0;
    for (unsigned side = 0; side < 4; side++) {
        if (bounds[side] != bounds[side + 4]) {
            return 0;
        }
        moved |= bounds[side] ^ loan->bounds[side];
    }
    if (!moved) {
        return 1;
    }
    uint32_t columns = fx_loan_span(bounds[0], bounds[2]), rows = fx_loan_span(bounds[1], bounds[3]);
    uint32_t new_columns = 0, new_rows = 0;
    for (int cell = bounds[0]; cell < bounds[2]; cell++) {
        if (cell < loan->bounds[0] || cell >= loan->bounds[2]) {
            new_columns |= 1u << ((unsigned)cell & (FX_LOAN_MAP_COLUMNS - 1));
        }
    }
    for (int cell = bounds[1]; cell < bounds[3]; cell++) {
        if (cell < loan->bounds[1] || cell >= loan->bounds[3]) {
            new_rows |= 1u << ((unsigned)cell & (FX_LOAN_MAP_ROWS - 1));
        }
    }
    if (popcount32(new_columns) + popcount32(new_rows) > MOST_STRIPS) {
        return 0;
    }
    if (!(new_columns | new_rows)) {
        memcpy(loan->bounds, bounds, sizeof(bounds)); /* The view only shrank. */
        return 1;
    }
    fx_pool.panned = 1;
    memcpy(loan->bounds, bounds, sizeof(bounds));
    if (!loan->valid) {
        uint32_t done = loan->row < FX_LOAN_MAP_ROWS ? (1u << loan->row) - 1 : 0xFFFFFFFFu;
        loan->again |= done & new_rows;
        if (new_columns) {
            loan->again_in |= done & rows;
            loan->again_columns |= new_columns;
        }
        loan->column = 0; /* The row in work starts again. */
        return 1;
    }
    unsigned host_front = fx_loan_host_front(loan);
    loan->sent = 0;
    uint16_t *merged = (uint16_t *)(void *)fx_loan_page(loan);
    fx_loans_take_scratch(w->battle.phase != 0);
    fx_loan_matches_begin(w);
    platform_work_bank(PLATFORM_WORK_RENDER);
    for (unsigned column = 0; column < FX_LOAN_MAP_COLUMNS; column += 2) {
        if (new_columns >> column & 3u) {
            fx_loan_merge_cells(loan, loan->host, loan->receiver, host_front, rows, columns, merged,
                                0, FX_LOAN_MAP_ROWS, column, column + 2);
            if (fx_river_bed && loan->receiver == FX_RIVER_FLOOR) {
                fx_river_cells(merged, column, FX_LOAN_MAP_WORDS, FX_LOAN_MAP_COLUMNS);
            }
        }
    }
    for (unsigned row = 0; row < FX_LOAN_MAP_ROWS; row++) {
        if (new_rows >> row & 1u) {
            fx_loan_merge_cells(loan, loan->host, loan->receiver, host_front, rows, columns, merged,
                                row, row + 1, 0, FX_LOAN_MAP_COLUMNS);
            if (fx_river_bed && loan->receiver == FX_RIVER_FLOOR) {
                unsigned base = row * FX_LOAN_MAP_COLUMNS;
                fx_river_cells(merged, base, base + FX_LOAN_MAP_COLUMNS, 2);
            }
        }
    }
    fx_palette_matches = NULL;
    return 1;
}

/* Show a loan's merged map in `screen`, building what fx_prepare_loans has not. */
static __attribute__((noinline)) void fx_loan_merge(FxLoan *loan, const WorldState *w,
                                                    unsigned host, unsigned other_host,
                                                    unsigned other_receiver, unsigned screen)
{
    if (!fx_loan_layers(loan, host, other_host, other_receiver)) {
        loan->valid = 0;
        return;
    }
    if (!fx_loan_pan(loan, w)) {
        fx_loan_track(loan, w);
    }
    if (!fx_loan_built(loan)) {
        fx_loan_build(loan, w, 0);
    }
    if (!loan->sent || loan->screen != screen) {
        platform_queue_copy(fx_loan_page(loan), (volatile void *)(0x06000000u + screen * 0x800u),
                            FX_LOAN_PAGE_WORDS);
        loan->screen = (uint8_t)screen;
        loan->sent = 1;
    }
    loan->valid = 1;
    g_video.bgcnt[loan->receiver] =
        (uint16_t)((g_video.bgcnt[loan->receiver] & ~0x1f00u) | (screen << 8));
}

/* Whether the running effect's tint will want the screen block below the field's maps
   while its picture shows. The tint's map is written while the frame is drawn, so no
   merged map may be on screen there. */
static int fx_tint_screen_wanted(const WorldState *w, unsigned tiles)
{
    return w->battle.phase && w->battle.script.on && layer_count == FX_FIELD_LAYERS &&
           (fx_effect_layers(&w->battle.script.program) & FX_USES_TOGETHER) &&
           tiles <= FX_TINT_FIELD_SCREEN * FX_SCREEN_TILES;
}

enum { FX_LOAN_SINGLE_SCREEN = 14, FX_LOAN_COMBINED_SCREEN = 13 };

/* Dense fields keep the spare character slots for composites. Their loans use
   the physical field-map rings, whose source maps stay in the field-wave scratch. */
static unsigned fx_loan_tile_limit(const CtBattleProgram *program)
{
    unsigned screen = fx_effect_layers(program) & FX_USES_TOGETHER
                          ? FX_LOAN_COMBINED_SCREEN
                          : FX_LOAN_SINGLE_SCREEN;

    return screen * FX_SCREEN_TILES;
}

/* Field layers lent this frame to the effect's BG3 and to a windowed tint. The tint's
   own map holds screen 15 while it shows; each merged map takes the next screen block
   down, and the tiles between the field's last and the lowest of those blocks hold
   the loans' composites. The pages are menu_cache words, unused in a fight off the
   stage. */
static __attribute__((noinline)) void fx_field_loans(const WorldState *w)
{
    const CtBattleScript *script = &w->battle.script;
    const CtBattleProgram *program = &script->program;
    unsigned picture = fx_bg_host;
    unsigned top = 15, bg3_screen = 0, tint_screen = 0, tiles;
    /* fx_window_registers shows the tint layer under these same conditions, and
       field_quad_registers shows a field colour window's. */
    unsigned tint =
        fx_tint_layer && fx_tint_index < layer_count &&
        (field_tint_window ||
         (w->battle.phase && w->battle.action && w->battle.choreographed == 2 && script->on &&
          program->windows && (program->w12sel | program->w34sel | (program->wobjsel & 0xF0))));
    /* Lightning II's tint leads and outlasts its picture. Keep the same merged
       riverbed across both edges without changing the two effects' priority. */
    if (fx_river_bed && tint && fx_tint_index == FX_RIVER_WATER && picture == FX_NO_LAYER) {
        picture = FX_RIVER_LOW_BG1;
    }
    unsigned bg3 = picture < layer_count;
    if (stage_on || !video || w->scene->world_map || w->caption.enabled || w->iris_active) {
        bg3 = tint = 0;
    }
    tiles = video ? fx_field_tiles() : 0;
    if (tint ? fx_tint_screen == top : bg3 && fx_tint_screen_wanted(w, tiles)) {
        --top;
    }
    unsigned borrow_maps = w->battle.phase && tiles >= fx_loan_tile_limit(program);
    if (!borrow_maps && bg3 && top * 64u >= tiles) {
        bg3_screen = top--;
    }
    if (!borrow_maps && tint && top * 64u >= tiles) {
        tint_screen = top--;
    }
    if (borrow_maps) {
        if (bg3 && !(fx_hidden_layers & (1u << picture))) {
            fx_field_map_borrow(picture);
            bg3_screen = FX_FIELD_MAP_FIRST + picture;
        }
    }
    if (!w->battle.phase) {
        fx_loan_plan_effect = FX_LOAN_PLAN_NONE;
    }
    /* A hidden layer lends nothing: its cells are not shown in a fight anyway. */
    if (bg3 && ((fx_hidden_layers >> picture) & 1u)) {
        bg3_screen = 0;
    }
    if (tint && ((fx_hidden_layers >> fx_tint_index) & 1u)) {
        tint_screen = 0;
    }
    /* A dense field keeps its spare tiles by lending the receiver's map below. */
    unsigned tint_borrows =
        borrow_maps && tint && !(fx_hidden_layers & (1u << fx_tint_index));
    if (bg3_screen || tint_screen || tint_borrows) {
        if (fx_pool.spent && fx_loan_plan_effect == FX_LOAN_PLAN_NONE) {
            fx_pool_clear();
        }
        fx_pool_range(tiles, (top + 1) * FX_SCREEN_TILES);
    }
    /* The composites of a loan that ends belong to the previous frame until its
       replacement is presented. */
    for (unsigned k = FX_LOAN_BG3; k <= FX_LOAN_TINT; k++) {
        if (fx_loans[k].valid &&
            !(k == FX_LOAN_BG3 ? bg3_screen : (tint_screen || tint_borrows))) {
            fx_loan_plan_wait = 1;
            fx_loan_end(&fx_loans[k]);
            fx_pool.spent = !bg3_screen && !tint_screen && !tint_borrows;
        }
    }
    if (bg3_screen) {
        fx_loan_merge(&fx_loans[FX_LOAN_BG3], w, picture,
                      tint_screen ? fx_tint_index : FX_NO_LAYER,
                      fx_loan_receiver_shown(FX_LOAN_TINT), bg3_screen);
        if (picture != fx_bg_host && fx_loans[FX_LOAN_BG3].valid) {
            g_video.dispcnt &= (uint16_t)~(1u << (picture + 8));
        }
    }
    if (tint_borrows) {
        platform_work_bank(PLATFORM_WORK_RENDER);
        unsigned receiver = fx_loan_receiver(fx_tint_index, picture,
                                             fx_loan_receiver_shown(FX_LOAN_BG3), NULL, NULL);
        if (receiver < layer_count) {
            fx_field_map_borrow(receiver);
            tint_screen = FX_FIELD_MAP_FIRST + receiver;
        }
    }
    if (tint_screen) {
        fx_loan_merge(&fx_loans[FX_LOAN_TINT], w, fx_tint_index,
                      bg3_screen ? picture : FX_NO_LAYER, fx_loan_receiver_shown(FX_LOAN_BG3),
                      tint_screen);
    }
}

/* The scanlines the preparation leaves for the rest of the frame and a page of sound. */
enum { FX_LOAN_RESERVE = 104 };

/* Build one coming loan as far as this frame's spare scanlines allow; returns whether
   it is ready. A loan already on screen, or a host that lends nothing, is. */
static int fx_prepare_loan(FxLoan *loan, const WorldState *w, unsigned host, unsigned other_host,
                           unsigned other_receiver)
{
    if (loan->valid || host >= layer_count || (fx_hidden_layers >> host & 1u) ||
        !fx_loan_layers(loan, host, other_host, other_receiver)) {
        return 1;
    }
    if (!fx_loan_pan(loan, w)) {
        fx_loan_track(loan, w);
    }
    if (!fx_loan_built(loan)) {
        fx_loan_build(loan, w, FX_LOAN_RESERVE);
    }
    return fx_loan_built(loan);
}

/* The layer a loan lends, or FX_NO_LAYER when the fight hides that layer anyway. */
static unsigned fx_lent_layer(unsigned host)
{
    return host < layer_count && !(fx_hidden_layers >> host & 1u) ? host : FX_NO_LAYER;
}

/* The loans a room of four layers will need, chosen as fx_tint_layer_place and
   fx_bg_registers will choose them. */
static int fx_prepare_four_layers(const WorldState *w, unsigned uses)
{
    FxLoan *bg3 = &fx_loans[FX_LOAN_BG3], *tint = &fx_loans[FX_LOAN_TINT];
    if (uses == FX_USES_BG3) {
        return fx_prepare_loan(bg3, w, fx_loan_choose(FX_NO_LAYER, FX_NO_LAYER), FX_NO_LAYER,
                               FX_NO_LAYER);
    }
    if (uses == FX_USES_TINT) {
        return fx_prepare_loan(tint, w, fx_loan_choose(FX_NO_LAYER, FX_NO_LAYER), FX_NO_LAYER,
                               FX_NO_LAYER);
    }
    unsigned tint_first = uses & FX_USES_TINT_FIRST;
    FxLoan *first = tint_first ? tint : bg3, *second = tint_first ? bg3 : tint;
    unsigned shown = tint_first ? (fx_tint_layer ? fx_tint_index : FX_NO_LAYER) : fx_bg_host;
    unsigned host = shown < layer_count ? shown : fx_loan_choose(FX_NO_LAYER, FX_NO_LAYER);
    if (!fx_prepare_loan(first, w, host, FX_NO_LAYER, FX_NO_LAYER)) {
        return 0;
    }
    if (!(uses & FX_USES_TOGETHER)) {
        return fx_prepare_loan(second, w, fx_loan_choose(FX_NO_LAYER, FX_NO_LAYER), FX_NO_LAYER,
                               FX_NO_LAYER);
    }
    unsigned lent = fx_lent_layer(host);
    unsigned receiver = lent == FX_NO_LAYER ? FX_NO_LAYER : first->receiver;
    return fx_prepare_loan(second, w, fx_loan_choose(host, receiver), lent, receiver);
}

/* Prepare the running effect's loans before it shows them, so the frame that does only
   queues finished maps. Nothing on screen changes: the pool's new tiles are in no map
   yet, and a wrong guess is built again when the loan starts. */
static void fx_prepare_loans(const WorldState *w)
{
    const CtBattleScript *script = &w->battle.script;
    if (fx_loan_plan_wait) {
        fx_loan_plan_wait = 0;
        return;
    }
    if (w->battle.phase != BATTLE_RUNNING || !w->battle.action || !script->on || !video ||
        stage_on || w->caption.enabled || w->iris_active) {
        fx_loan_plan_effect = FX_LOAN_PLAN_NONE;
        return;
    }
    unsigned shown = fx_tint_layer | (unsigned)(fx_bg_host != FX_NO_LAYER) << 1;
    if (fx_loan_plan_effect == script->program.fx && fx_loan_plan_done &&
        fx_loan_plan_shown == shown && fx_loan_plan_revision == drawn_revision &&
        fx_loan_plan_camera[0] == w->camera_x && fx_loan_plan_camera[1] == w->camera_y) {
        return;
    }
    unsigned uses = fx_effect_layers(&script->program);
    unsigned together = uses & FX_USES_TOGETHER;
    if (!uses ||
        (layer_count < FX_FIELD_LAYERS && (!together || layer_count < FX_FIELD_LAYERS - 1))) {
        return; /* The hardware has a layer free for each. */
    }
    if (platform_lines_left() < FX_LOAN_RESERVE) {
        return;
    }
    unsigned tiles = fx_field_tiles();
    unsigned limit = fx_loan_tile_limit(&script->program);
    if (tiles >= limit) {
        limit = (FX_TINT_FIELD_SCREEN + (tiles > FX_TINT_FIELD_SCREEN * FX_SCREEN_TILES)) *
                FX_SCREEN_TILES;
    }
    if (fx_loan_plan_effect != script->program.fx) {
        if (!fx_loans[FX_LOAN_BG3].valid && !fx_loans[FX_LOAN_TINT].valid) {
            fx_pool_clear();
        }
        fx_loan_plan_effect = script->program.fx;
    }
    if (!fx_loans[FX_LOAN_BG3].valid && !fx_loans[FX_LOAN_TINT].valid) {
        if (fx_pool_crowded()) {
            fx_pool_clear();
        }
        fx_pool_range(tiles, limit);
    }
    fx_loan_plan_shown = (uint8_t)shown;
    fx_loan_plan_revision = drawn_revision;
    fx_loan_plan_camera[0] = w->camera_x;
    fx_loan_plan_camera[1] = w->camera_y;
    if (layer_count < FX_FIELD_LAYERS) {
        /* The tint takes the free layer; the effect's BG3 has to borrow. */
        unsigned host = fx_loan_choose(FX_FIELD_LAYERS - 1, FX_NO_LAYER);
        fx_loan_plan_done =
            (uint8_t)fx_prepare_loan(&fx_loans[FX_LOAN_BG3], w, host, FX_NO_LAYER, FX_NO_LAYER);
    } else {
        fx_loan_plan_done = (uint8_t)fx_prepare_four_layers(w, uses);
    }
    if (fx_pool_crowded()) {
        fx_loan_plan_done = 0;
    }
}

/* The loans' work for a frame's spare scanlines. Animated composites on screen come first,
   but those of a map still in preparation wait until it is merged. */
static __attribute__((noinline)) void fx_loans_warm(const WorldState *w)
{
    int shown = fx_loans[FX_LOAN_BG3].valid || fx_loans[FX_LOAN_TINT].valid;

    if (shown) {
        fx_pool_refresh();
    }
    fx_prepare_loans(w);
    if (!shown) {
        fx_pool_refresh();
    }
}
