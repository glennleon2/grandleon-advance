/* The stage's room: floor, wall, candlestands and maps. Part of render_stage.inc. */

/* The stands' BG cells change at VBlank with the room's tile animation.
   Hash the committed tiles after an upload or when the stage maps were rebuilt. */
static __attribute__((noinline, optimize("O2"))) void stage_stands(void)
{
    unsigned k, y;
    uint32_t key = 0;
    int x0 = -stage_far_x(&stage_camera),
        y0 = (STAGE_CANDLE_ROWS - 2) * 8 - stage_statue_y(&stage_camera);
    if (!stage_stand_cells[0]) {
        return;
    }
    if (!stage_stand_key || (stage_camera.frame & 3) == 1 ||
        stage_stand_uploads != g_background_animation_debug[3]) {
        stage_stand_uploads = g_background_animation_debug[3];
        /* A queued upload is not visible until the next presentation. Keep the
           original check cadence, but only reread pixels after a committed change. */
        if (!stage_stand_key || stage_stand_committed != stage_committed_uploads) {
            stage_stand_committed = stage_committed_uploads;
            for (k = 0; k < 8; k++) {
                for (y = 0; y < 8; y++) {
                    key = key * 31u + ((const volatile uint32_t
                                            *)0x06000000u)[(stage_stand_cells[k] & 0x3FF) * 8u + y];
                }
            }
        } else {
            key = stage_stand_key;
        }
    } else {
        key = stage_stand_key;
    }
    if (key != stage_stand_key) {
        uint32_t *tiles = menu_cache + STAGE_STAND_TILE_AT;
        stage_stand_key = key;
        for (k = 0; k < 8; k++) {
            uint16_t e = stage_stand_cells[k];
            for (y = 0; y < 8; y++) {
                uint32_t v = e ? ((const volatile uint32_t *)0x06000000u)[(e & 0x3FF) * 8u +
                                                                          ((e & 0x800) ? 7 - y : y)]
                               : 0;
                if (e & 0x400) {
                    v = (v >> 16) | (v << 16);
                    v = ((v & 0xFF00FF00u) >> 8) | ((v & 0x00FF00FFu) << 8);
                    v = ((v & 0xF0F0F0F0u) >> 4) | ((v & 0x0F0F0F0Fu) << 4);
                }
                tiles[k * 8 + y] = v;
            }
        }
        platform_queue_copy(tiles, OBJ_TILES + STAGE_STAND_OBJ_TILES * 32, STAGE_STAND_TILE_WORDS);
    }
    /* 16x32 (shape 2, size 2), behind everything OAM already holds. */
    oam_add(x0 + STAGE_FAR_LEFT * 8, y0, 2 | (2 << 2), STAGE_STAND_OBJ_TILES, 2,
            STAGE_STAND_PALETTE, 0xff, 0, 0);
    oam_add(x0 + (STAGE_FAR_RIGHT - 2) * 8, y0, 2 | (2 << 2), STAGE_STAND_OBJ_TILES, 2,
            STAGE_STAND_PALETTE, 0xff, 0, 0);
}

/* The stands' colours as BG1 shows them: hazed over the backdrop by STAGE_HAZE_ALPHA
   (13/16 of the art, 3/16 of the haze), then the BLDY an effect gives the BGs. */
typedef struct StageStandColours {
    _Alignas(4) uint16_t source[16];
    _Alignas(4) uint16_t output[16];
    uint8_t bldy, bank, valid;
} StageStandColours;

static StageStandColours stage_stand_colours_cache[2];
static uint16_t stage_stand_haze[3][32];

static void stage_stand_haze_init(void)
{
    if (stage_stand_haze[0][31]) {
        return;
    }
    for (unsigned channel = 0; channel < 3; channel++) {
        unsigned shift = channel * 5;
        unsigned haze = (STAGE_HAZE_COLOUR >> shift) & 31;
        for (unsigned level = 0; level < 32; level++) {
            stage_stand_haze[channel][level] = (uint16_t)(((level * 13 + haze * 3) >> 4) << shift);
        }
    }
}

/* Whether colours 1-15 of two word-aligned rows are equal, two at a time. */
static int stage_colours_equal(const uint16_t *a, const uint16_t *b)
{
    typedef uint32_t __attribute__((may_alias)) ColourPair;
    const ColourPair *left = (const ColourPair *)(const void *)a;
    const ColourPair *right = (const ColourPair *)(const void *)b;
    uint32_t differs = (left[0] ^ right[0]) >> 16;

    for (unsigned pair = 1; pair < 8; ++pair) {
        differs |= left[pair] ^ right[pair];
    }
    return !differs;
}

static __attribute__((noinline)) void stage_stand_colours(uint16_t *to, const uint16_t *from,
                                                          unsigned bldy)
{
    StageStandColours *cache = stage_stand_colours_cache + (from == palette ? 0 : 1);
    unsigned bank = stage_stand_cells[0] >> 12;
    unsigned color;

    /* Unfaded and composed palettes are separate callers. Neither invalidates
       the other's fit, and a replaced destination only needs its cached result. */
    if (cache->valid && cache->bldy == bldy && cache->bank == bank &&
        stage_colours_equal(from + bank * 16, cache->source)) {
        if (!stage_colours_equal(to, cache->output)) {
            memcpy(to + 1, cache->output + 1, 15 * sizeof(*to));
            palette_dirty = 1;
        }
        return;
    }
    cache->bldy = (uint8_t)bldy;
    cache->bank = (uint8_t)bank;
    cache->valid = 1;
    for (color = 1; color < 16; color++) {
        unsigned value = from[bank * 16 + color];
        unsigned output = 0;
        cache->source[color] = (uint16_t)value;
        if (!bldy) {
            output = stage_stand_haze[0][value & 31] | stage_stand_haze[1][(value >> 5) & 31] |
                     stage_stand_haze[2][(value >> 10) & 31];
        } else {
            for (unsigned channel = 0; channel < 15; channel += 5) {
                unsigned level =
                    (((value >> channel) & 31) * 13 + ((STAGE_HAZE_COLOUR >> channel) & 31) * 3) >>
                    4;
                if (bldy) {
                    unsigned amount = bldy & 31;
                    level = bldy & 0x40 ? level - (level * amount >> 4)
                                        : level + ((31 - level) * amount >> 4);
                }
                output |= level << channel;
            }
        }
        cache->output[color] = (uint16_t)output;
        if (to[color] != output) {
            to[color] = (uint16_t)output;
            palette_dirty = 1;
        }
    }
}

/* The stream's first row, two pages: a late frame's VBlank restarts the stream from the
   page last presented, so the page being written must not be that one (a Geyser frame
   once caught the row half-written, its windows off, and flashed the whole screen). */
static uint32_t stage_row0[2][VIDEO_RASTER_WORDS];
static uint8_t stage_row_page;

/* The disc's cells as flat pixels, one source tile at a time. */
static __attribute__((optimize("O2"))) void stage_read_room(uint8_t *room)
{
    unsigned cx, cy, x, y;
    for (cy = 0; cy < STAGE_ROOM_H / 8; cy++) {
        for (cx = 0; cx < STAGE_ROOM_W / 8; cx++) {
            uint16_t e =
                source_entry(&sources[1][0], (int)(STAGE_ROOM_X - STAGE_ROOM_W / 2) / 8 + (int)cx,
                             (int)(STAGE_ROOM_Y - STAGE_ROOM_H / 2) / 8 + (int)cy);
            const volatile uint32_t *tile =
                (const volatile uint32_t *)0x06000000u + (e & 0x3FF) * 8u;
            unsigned bank = (e >> 12) << 4;
            for (y = 0; y < 8; y++) {
                uint32_t row = tile[(e & 0x800) ? 7 - y : y];
                uint8_t *out = room + (cy * 8 + y) * STAGE_ROOM_W + cx * 8;
                for (x = 0; x < 8; x++, row >>= 4) {
                    unsigned v = row & 15;
                    out[(e & 0x400) ? 7 - x : x] = v ? (uint8_t)(bank | v) : 0;
                }
            }
        }
    }
}

/* The disc unflattened by EPX doubling on the way up: it keeps every colour original and
   the circles round. Each texture pixel samples the doubled source at (across[u], down[v]). */
static __attribute__((noinline, optimize("O2"))) void stage_build_floor(void)
{
    /* Scratch, in order: the room's pixels, the map, eight rows of the disc. The source
       column and row of a texture pixel and each row's half-width are stepped as they are
       needed: kept as tables they were 880 bytes of stack under render_frame, which
       reached past the stack's 1,536 into the IWRAM code bank. */
    uint8_t *room = (uint8_t *)menu_cache, *map = room + STAGE_ROOM_W * STAGE_ROOM_H;
    uint8_t *band = map + 1024;
    uint32_t bytes[16];
    unsigned y, cx, cy, next = 1, radius = STAGE_DISC / 2;
    stage_read_room(room);
    memset(map, 0, 1024);
    platform_fill32(0, (volatile void *)STAGE_CHARS, 16);
    /* Each disc row's half-width inside the circle (du*du+dv*dv < r*r), then one cell row of
       pixels at a time into scratch after the map: no per-pixel circle test or multiply. */
    {
        for (cy = 0; cy < STAGE_CELLS; cy++) {
            for (y = 0; y < 8; y++) {
                unsigned v = cy * 8 + y, sy = v * STAGE_ROOM_H * 2 / STAGE_DISC, ry = sy >> 1, half,
                         lo, hi, u, sx, step;
                int dv = (int)v - (int)radius, w = (int)radius;
                while (w > 0 && (w - 1) * (w - 1) + dv * dv >= (int)(radius * radius)) {
                    --w;
                }
                half = (unsigned)w; /* inside: |u-radius| <= w-1, so u in [radius-w+1, radius+w) */
                lo = half ? radius + 1 - half : radius;
                hi = radius + half;
                const uint8_t *row = room + ry * STAGE_ROOM_W, *up = ry ? row - STAGE_ROOM_W : row,
                              *dn = ry + 1 < STAGE_ROOM_H ? row + STAGE_ROOM_W : row;
                const uint8_t *vert = (sy & 1) ? dn : up;
                uint8_t *o = band + y * STAGE_DISC;
                for (u = 0; u < lo; u++) {
                    o[u] = 0;
                }
                /* sx = u * 2 * STAGE_ROOM_W / STAGE_DISC, carried with its remainder. */
                sx = lo * STAGE_ROOM_W * 2 / STAGE_DISC;
                step = lo * STAGE_ROOM_W * 2 % STAGE_DISC;
                for (; u < hi; u++, step += STAGE_ROOM_W * 2) {
                    unsigned rx;
                    while (step >= STAGE_DISC) {
                        step -= STAGE_DISC;
                        ++sx;
                    }
                    rx = sx >> 1;
                    uint8_t p = row[rx], a = up[rx], d = dn[rx], c = rx ? row[rx - 1] : p,
                            bb = rx + 1 < STAGE_ROOM_W ? row[rx + 1] : p;
                    uint8_t side = (sx & 1) ? bb : c;
                    o[u] = (a != d && c != bb && side == vert[rx]) ? side : p;
                }
                for (; u < STAGE_DISC; u++) {
                    o[u] = 0;
                }
            }
            for (cx = 0; cx < STAGE_CELLS; cx++) {
                uint32_t *out = bytes, used = 0;
                for (y = 0; y < 8; y++) {
                    const uint8_t *s = band + y * STAGE_DISC + cx * 8;
                    uint32_t w0 = (uint32_t)s[0] | (uint32_t)s[1] << 8 | (uint32_t)s[2] << 16 |
                                  (uint32_t)s[3] << 24;
                    uint32_t w1 = (uint32_t)s[4] | (uint32_t)s[5] << 8 | (uint32_t)s[6] << 16 |
                                  (uint32_t)s[7] << 24;
                    out[y * 2] = w0;
                    out[y * 2 + 1] = w1;
                    used |= w0 | w1;
                }
                if (!used || next > 255) {
                    continue;
                }
                platform_copy32(bytes, (volatile void *)(STAGE_CHARS + next * 16), 16);
                map[(cy + STAGE_FIRST_CELL) * 32 + cx + STAGE_FIRST_CELL] = (uint8_t)next++;
            }
        }
    }
    platform_copy32(map, (volatile void *)(0x06000000u + STAGE_SCREEN * 0x800u), 256);
}

static uint16_t stage_front_entry(int cx, int cy)
{
    uint16_t e = source_entry(&sources[0][0], cx, cy);
    if (layer_merged[0]) {
        uint16_t b = source_entry(&sources[0][1], cx, cy);
        if (!e) {
            e = b;
        } else if (b) {
            e = composite(e, b);
        }
    }
    return e;
}

static uint16_t stage_back_entry(int cx, int cy)
{
    uint16_t e = source_entry(&sources[1][0], cx, cy);
    return e ? e : source_entry(&sources[2][0], cx, cy);
}

static int stage_is_far(int cx, int cy)
{
    return cx >= STAGE_FAR_LEFT && cx < STAGE_FAR_RIGHT && cy < STAGE_FAR_BOTTOM;
}

/* The wall in 8bpp, without the statue's opening. Affine maps have no flips or
   palettes, so each distinct tile+flip+palette takes a tile of its own. The map holds
   the art from the middle pair's arches down to the bases. The innermost pillars keep
   their high bases, the room's furthest, and stand 3 pixels nearer the statue; the middle
   pair's inner pillars (cells 6-7) stand 2 pixels further out, narrowing their arch. Their shaft
   runs to row 14, then their base (rows 16-17) follows, beside the candlestands' feet. The middle
   pair's shaft keeps one block (row 11) above their base, which then ends just above the nearest
   flames. */
/* Pillars drawn shifted by pixels: the pair's first source cell, and where it moves
   (screen pixels, + right). */
static const int8_t stage_shifted[4][2] = {{8, 3}, {20, -3}, {6, -2}, {22, 2}};

static int stage_is_shifted(unsigned cx)
{
    return (cx >= 6 && cx <= 9) || (cx >= 20 && cx <= 23);
}

/* The middle pairs' cells, from their outer pillar to their inner one. */
static int stage_is_middle(unsigned cx)
{
    return (cx >= 2 && cx <= 7) || (cx >= 22 && cx <= 27);
}

/* Wall rows the innermost pillars give their shaft (room rows 6 on); their base follows. */
enum { STAGE_INNER_SHAFT = 8 };

static int stage_wall_source(unsigned row, unsigned cx)
{
    /* The innermost pillars, a cell shorter again: shaft rows 6-13, then the base (16-17). */
    if (cx == 8 || cx == 9 || cx == 20 || cx == 21) {
        return row < STAGE_INNER_SHAFT ? STAGE_ARCH_FIRST + (int)row
                                       : STAGE_BASE_FIRST + (int)row - STAGE_INNER_SHAFT;
    }
    if (row < STAGE_ARCH_CELLS) {
        return STAGE_ARCH_FIRST + (int)row;
    }
    return row == STAGE_ARCH_CELLS ? STAGE_ARCH_FIRST + STAGE_ARCH_CELLS
                                   : STAGE_BASE_FIRST + (int)row - STAGE_ARCH_CELLS - 1;
}

/* Tiles the wall used, of STAGE_WALL_LAST-STAGE_WALL_BLANK. */
static volatile uint8_t stage_wall_tiles, stage_wall_missed;

/* The wall map's pixels as 8bpp, decoded once per load into menu_cache scratch (the
   raster pages are not in use yet): the redrawn cells below read each pixel several times. */
enum { STAGE_WALL_IMAGE_AT = 4096, STAGE_WALL_IMAGE_W = 256 };

static uint8_t *stage_wall_image;

static __attribute__((noinline, optimize("O2"))) void stage_wall_image_fill(uint16_t floor)
{
    unsigned row, sc, py, px;
    stage_wall_image = (uint8_t *)menu_cache + STAGE_WALL_IMAGE_AT;
    for (row = 0; row < STAGE_WALL_CELLS; row++) {
        for (sc = 2; sc < 28; sc = sc == 9 ? 20 : sc + 1) {
            int wy = stage_wall_source(row, sc);
            uint16_t e = stage_back_entry((int)sc, wy);
            uint8_t *out = stage_wall_image + row * 8 * STAGE_WALL_IMAGE_W + sc * 8;
            const volatile uint32_t *tile =
                (const volatile uint32_t *)0x06000000u + (e & 0x3FF) * 8u;
            unsigned bank = (unsigned)(e >> 12) << 4;
            /* As below: the disc's top rows are on the floor. */
            if (!e || e == floor ||
                (wy * 8 >= STAGE_ROOM_Y - STAGE_ROOM_H / 2 &&
                 (int)sc * 8 >= STAGE_ROOM_X - STAGE_ROOM_W / 2 &&
                 (int)sc * 8 < STAGE_ROOM_X + STAGE_ROOM_W / 2)) {
                for (py = 0; py < 8; py++) {
                    for (px = 0; px < 8; px++) {
                        out[py * STAGE_WALL_IMAGE_W + px] = 0;
                    }
                }
                continue;
            }
            for (py = 0; py < 8; py++) {
                uint32_t bits = tile[(e & 0x800) ? 7 - py : py];
                uint8_t *o = out + py * STAGE_WALL_IMAGE_W;
                if (e & 0x400) {
                    for (px = 8; px--; bits >>= 4) {
                        unsigned v = bits & 15;
                        o[px] = v ? (uint8_t)(bank | v) : 0;
                    }
                } else {
                    for (px = 0; px < 8; px++, bits >>= 4) {
                        unsigned v = bits & 15;
                        o[px] = v ? (uint8_t)(bank | v) : 0;
                    }
                }
            }
        }
    }
}

/* Tile dedupe for the wall: a made tile k (char STAGE_WALL_BLANK+1+k) is found by a
   hash of its pixel words, then compared word for word in VRAM. */
static inline __attribute__((always_inline)) uint32_t stage_wall_sum(const uint32_t *bytes)
{
    uint32_t s = 0;
    unsigned y;
    for (y = 0; y < 16; y++) {
        s = (s << 5 | s >> 27) ^ bytes[y];
    }
    return s;
}

static inline __attribute__((always_inline)) unsigned
stage_wall_find(const uint32_t *bytes, const uint32_t *sums, const uint8_t *bucket,
                const uint8_t *chain, unsigned n)
{
    uint32_t s = stage_wall_sum(bytes);
    unsigned k = bucket[s & 63], y;
    for (; k; k = chain[k - 1]) {
        const volatile uint32_t *made =
            (const volatile uint32_t *)0x06000000u + (STAGE_WALL_BLANK + k) * 16u;
        if (sums[k - 1] != s) {
            continue;
        }
        for (y = 0; y < 16 && made[y] == bytes[y]; y++)
            ;
        if (y == 16) {
            return k - 1;
        }
    }
    return n;
}

static inline __attribute__((always_inline)) void
stage_wall_add(const uint32_t *bytes, uint32_t *sums, uint8_t *bucket, uint8_t *chain, unsigned n)
{
    uint32_t s = stage_wall_sum(bytes);
    sums[n] = s;
    chain[n] = bucket[s & 63];
    bucket[s & 63] = (uint8_t)(n + 1);
}

static __attribute__((noinline, optimize("O2"))) void stage_build_wall(uint16_t floor)
{
    uint8_t *map = (uint8_t *)menu_cache;
    uint16_t *keys = (uint16_t *)(void *)(map + 1024);
    uint32_t bytes[16];
    unsigned cx, cy, n = 0, x, y, k;
    /* Made tiles by a hash of their pixels: 64 buckets of chained slots (k+1, 0 ends). */
    uint32_t *sums = (uint32_t *)(void *)(map + 1536);
    uint8_t *bucket = map + 2048, *chain = map + 2112;
    /* Each screen column's source column in a shifted pillar, -1 for none: the pairs
       do not overlap, so at most one covers a column. */
    int16_t *shift_src = (int16_t *)(void *)(map + 2368);
    platform_fill32(0, (volatile void *)(0x06000000u + STAGE_WALL_BLANK * 64u), 16);
    memset(map, STAGE_WALL_BLANK, 1024);
    memset(bucket, 0, 64);
    for (x = 0; x < 256; x++) {
        int src = -1;
        unsigned g;
        for (g = 0; g < 4 && src < 0; g++) {
            int from = stage_shifted[g][0], sx = (int)x - stage_shifted[g][1];
            if (sx >= from * 8 && sx < from * 8 + 16) {
                src = sx;
            }
        }
        shift_src[x] = (int16_t)src;
    }
    stage_wall_missed = 0;
    stage_wall_image_fill(floor);
    /* The middle pairs' arch comes down to the near pillars' capitals in the room, its outer
       edge stepping in over the wall's first row (the shaft's outer two columns dark there).
       The near pillars stand elsewhere here, so that step shows at the screen's top: the
       moulding below carries on up instead. Cells 2 and 27 are redrawn from this image. */
    for (y = 0; y < 8; y++) {
        for (x = 0; x < 2; x++) {
            uint8_t *row = stage_wall_image + y * STAGE_WALL_IMAGE_W,
                    *below = row + 8 * STAGE_WALL_IMAGE_W;
            row[222 + x] = below[222 + x];
            row[16 + x] = below[16 + x];
        }
    }
    for (cy = STAGE_WALL_CELLS; cy--;) {
        for (cx = 0; cx < 32; cx++) {
            int wy = stage_wall_source(cy, cx);
            uint16_t e = stage_back_entry((int)cx, wy);
            uint8_t tile_id;
            if (stage_is_shifted(cx) || stage_is_middle(cx) || !e || e == floor ||
                stage_is_far((int)cx, wy) || cx <= STAGE_WALL_OUTER_LEFT ||
                cx >= STAGE_WALL_OUTER_RIGHT) {
                continue;
            }
            /* The disc's top rows are on the floor, not the wall. */
            if (wy * 8 >= STAGE_ROOM_Y - STAGE_ROOM_H / 2 &&
                (int)cx * 8 >= STAGE_ROOM_X - STAGE_ROOM_W / 2 &&
                (int)cx * 8 < STAGE_ROOM_X + STAGE_ROOM_W / 2) {
                continue;
            }
            for (k = 0; k < n && keys[k] != e; k++)
                ;
            if (k == n) {
                const volatile uint32_t *tile =
                    (const volatile uint32_t *)0x06000000u + (e & 0x3FF) * 8u;
                uint8_t *out = (uint8_t *)bytes;
                unsigned bank = (e >> 12) << 4;
                uint32_t any = 0;
                for (y = 0; y < 8; y++) {
                    uint32_t row = tile[(e & 0x800) ? 7 - y : y];
                    any |= row;
                    for (x = 0; x < 8; x++, row >>= 4) {
                        unsigned v = row & 15;
                        out[y * 8 + ((e & 0x400) ? 7 - x : x)] = v ? (uint8_t)(bank | v) : 0;
                    }
                }
                if (!any) {
                    continue; /* nothing drawn: the blank tile */
                }
                /* The wall has room for 111 tiles: another entry with the same pixels shares. */
                k = stage_wall_find(bytes, sums, bucket, chain, n);
                if (k == n) {
                    if (STAGE_WALL_BLANK + 1 + n > STAGE_WALL_LAST) {
                        stage_wall_missed++;
                        continue;
                    }
                    stage_wall_add(bytes, sums, bucket, chain, n);
                    keys[n++] = e;
                    platform_copy32(
                        bytes, (volatile void *)(0x06000000u + (STAGE_WALL_BLANK + n) * 64u), 16);
                }
            }
            tile_id = (uint8_t)(STAGE_WALL_BLANK + 1 + k);
            map[cy * 32 + cx] = tile_id;
        }
    }
    /* The redrawn cells (2-10, 19-27): the shifted pillars over the middle pairs' cells,
       then for 10 and 19 what the wall already had. A tile of its own unless an equal
       one exists. */
    for (cy = 0; cy < STAGE_WALL_CELLS; cy++) {
        for (cx = 2; cx < 28; cx = cx == 10 ? 19 : cx + 1) {
            uint8_t *out = (uint8_t *)bytes;
            unsigned drawn = 0;
            const volatile uint8_t *under =
                (const volatile uint8_t *)0x06000000u + map[cy * 32 + cx] * 64u;
            unsigned middle = stage_is_middle(cx) && !stage_is_shifted(cx),
                     inner = cx >= 10 && cx < 20;
            for (y = 0; y < 8; y++) {
                const uint8_t *image = stage_wall_image + (cy * 8 + y) * STAGE_WALL_IMAGE_W;
                for (x = 0; x < 8; x++) {
                    unsigned v = 0, at = cx * 8 + x;
                    int src = shift_src[at];
                    if (src >= 0) {
                        v = image[src];
                    }
                    if (!v && middle) {
                        v = image[at];
                    }
                    if (!v && inner) {
                        v = under[y * 8 + x];
                    }
                    drawn |= v;
                    out[y * 8 + x] = (uint8_t)v;
                }
            }
            if (!drawn) {
                continue;
            }
            k = stage_wall_find(bytes, sums, bucket, chain, n);
            if (k == n) {
                if (STAGE_WALL_BLANK + 1 + n > STAGE_WALL_LAST) {
                    stage_wall_missed++;
                    continue;
                }
                stage_wall_add(bytes, sums, bucket, chain, n);
                keys[n++] = 0;
                platform_copy32(bytes,
                                (volatile void *)(0x06000000u + (STAGE_WALL_BLANK + n) * 64u), 16);
            }
            map[cy * 32 + cx] = (uint8_t)(STAGE_WALL_BLANK + 1 + k);
        }
    }
    stage_wall_tiles = (uint8_t)n;
    platform_copy32(map, (volatile void *)(0x06000000u + STAGE_WALL_SCREEN * 0x800u), 256);
}

/* The centre candlestand stands further back than its neighbours, so it is redrawn
   smaller, standing on the same spot. It shares its tiles and palette with the statue;
   its gold and its bright candle flames are what tell them apart. The flames' orange fails
   the gold test (the statue has reds too), so an orange pixel counts when it touches the
   stand from above or beside: the candle tips. */
static int stage_is_gold(unsigned v)
{
    unsigned c = palette[STAGE_STAND_BANK * 16u + v], red = c & 31, green = (c >> 5) & 31,
             blue = (c >> 10) & 31;
    return v && ((green * 4 >= red * 3 && blue < green) || red >= 24);
}

static int stage_is_flame(unsigned v)
{
    unsigned c = palette[STAGE_STAND_BANK * 16u + v], red = c & 31, green = (c >> 5) & 31;
    return v && red >= 16 && green * 2 >= red;
}

enum { STAGE_STAND_MARK = 0x10 };

static void stage_shrink_stand(void)
{
    volatile uint16_t *far = BG_SCREEN(1);
    /* In the scratch below the raster pages: the stack here is small. */
    uint8_t (*art)[STAGE_STAND_W] =
        (uint8_t (*)[STAGE_STAND_W])(void *)((uint8_t *)menu_cache + 4096);
    unsigned cx, cy, x, y, dark = 1, darkest = 0xffff, slot = STAGE_STAND_TILES;
    /* What the old stand's pixels become: the bank's nearest colour to the floor. */
    {
        uint16_t floor = source_entry(&sources[1][0], 4, 26);
        const volatile uint32_t *tile =
            (const volatile uint32_t *)0x06000000u + (floor & 0x3FF) * 8u;
        unsigned f = palette[(floor >> 12) * 16u + (tile[0] & 15)];
        for (x = 1; x < 16; x++) {
            unsigned c = palette[STAGE_STAND_BANK * 16u + x], k, gap = 0;
            for (k = 0; k < 15; k += 5) {
                int d = (int)((c >> k) & 31) - (int)((f >> k) & 31);
                gap += (unsigned)(d * d);
            }
            if (gap < darkest) {
                darkest = gap;
                dark = x;
            }
        }
    }
    for (cy = 0; cy < STAGE_STAND_H / 8; cy++) {
        for (cx = 0; cx < STAGE_STAND_W / 8; cx++) {
            uint16_t e = far[(STAGE_STAND_TOP + cy) * 32 + STAGE_STAND_LEFT + cx];
            const volatile uint32_t *tile =
                (const volatile uint32_t *)0x06000000u + (e & 0x3FF) * 8u;
            for (y = 0; y < 8; y++) {
                uint32_t row = tile[y];
                for (x = 0; x < 8; x++, row >>= 4) {
                    art[cy * 8 + ((e & 0x800) ? 7 - y : y)][cx * 8 + ((e & 0x400) ? 7 - x : x)] =
                        (e >> 12) == STAGE_STAND_BANK ? (uint8_t)(row & 15) : 0;
                }
            }
        }
    }
    /* Mark the stand's pixels: gold, then flame orange touching them (two passes, so a
       flame two pixels tall comes along). */
    for (y = 0; y < STAGE_STAND_H; y++) {
        for (x = 0; x < STAGE_STAND_W; x++) {
            if (stage_is_gold(art[y][x])) {
                art[y][x] |= STAGE_STAND_MARK;
            }
        }
    }
    {
        unsigned pass;
        for (pass = 0; pass < 2; pass++) {
            for (y = STAGE_STAND_H - 1; y--;) {
                for (x = 0; x < STAGE_STAND_W; x++) {
                    unsigned near = 0, k;
                    if ((art[y][x] & STAGE_STAND_MARK) || !stage_is_flame(art[y][x] & 15)) {
                        continue;
                    }
                    for (k = 0; k < 3; k++) {
                        unsigned nx = x + k - 1;
                        if (nx < STAGE_STAND_W && (art[y + 1][nx] & STAGE_STAND_MARK)) {
                            near = 1;
                        }
                    }
                    if (x && (art[y][x - 1] & STAGE_STAND_MARK)) {
                        near = 1;
                    }
                    if (x + 1 < STAGE_STAND_W && (art[y][x + 1] & STAGE_STAND_MARK)) {
                        near = 1;
                    }
                    if (near) {
                        art[y][x] |= STAGE_STAND_MARK;
                    }
                }
            }
        }
    }
    for (cy = 0; cy < STAGE_STAND_H / 8; cy++) {
        for (cx = 0; cx < STAGE_STAND_W / 8; cx++) {
            volatile uint16_t *cell = far + (STAGE_STAND_TOP + cy) * 32 + STAGE_STAND_LEFT + cx;
            uint32_t tile[8];
            if ((*cell >> 12) != STAGE_STAND_BANK) {
                continue;
            }
            for (y = 0; y < 8; y++) {
                uint32_t row = 0;
                for (x = 0; x < 8; x++) {
                    int px = (int)(cx * 8 + x), py = (int)(cy * 8 + y);
                    int sx = STAGE_STAND_W / 2 +
                             ((px - STAGE_STAND_W / 2) * STAGE_STAND_INVERSE >> 8),
                        sy = STAGE_STAND_H +
                             ((py + STAGE_STAND_RAISE - STAGE_STAND_H) * STAGE_STAND_INVERSE >> 8);
                    unsigned v = art[py][px] & 15;
                    if (art[py][px] & STAGE_STAND_MARK) {
                        v = dark;
                    }
                    if (sx >= 0 && sx < STAGE_STAND_W && sy >= 0 && sy < STAGE_STAND_H &&
                        (art[sy][sx] & STAGE_STAND_MARK)) {
                        v = art[sy][sx] & 15u;
                    }
                    row |= (uint32_t)v << (x * 4);
                }
                tile[y] = row;
            }
            platform_copy32(tile, (volatile void *)(0x06000000u + slot * 32u), 8);
            *cell = (uint16_t)(slot | (STAGE_STAND_BANK << 12));
            ++slot;
        }
    }
}

/* The statue's flames and candle posts have transparent pixels, and the backdrop behind
   them is one colour effects cannot fade. So they are copied opaque, on the floor's
   nearest colour in their own palette, into free tiles of BG1. */
static uint16_t stage_lit_entry[STAGE_LIT_CELLS];
static uint32_t stage_lit_keys[STAGE_LIT_CELLS];
static uint32_t stage_lit_uploads, stage_lit_animated;
static uint8_t stage_lit_slot[STAGE_LIT_CELLS], stage_lit_fills[STAGE_LIT_CELLS], stage_lit_count;

static unsigned stage_lit_fill(uint16_t e)
{
    uint16_t floor = source_entry(&sources[1][0], 4, 26);
    const volatile uint32_t *floor_tile =
        (const volatile uint32_t *)0x06000000u + (floor & 0x3FF) * 8u;
    unsigned f = palette[(floor >> 12) * 16u + (floor_tile[0] & 15)], bank = (e >> 12) * 16u,
             fill = 1, best = 0xffff, x, k;
    for (x = 1; x < 16; x++) {
        unsigned c = palette[bank + x], gap = 0;
        for (k = 0; k < 15; k += 5) {
            int d = (int)((c >> k) & 31) - (int)((f >> k) & 31);
            gap += (unsigned)(d * d);
        }
        if (gap < best) {
            best = gap;
            fill = x;
        }
    }
    return fill;
}

enum { STAGE_TILE_INDEX = 0x3ff, STAGE_TILE_FLIPS = 0xc00 };

enum {
    STAGE_LIT_WORDS = 8,
    STAGE_LIT_ANIM_FRAMES = 4,
    STAGE_LIT_ANIM_NONE = 255,
    STAGE_LIT_SLOTS = STAGE_SHIFT_FIRST - STAGE_LIT_TILES
};

typedef struct StageLitFrames {
    uint32_t pixels[STAGE_LIT_ANIM_FRAMES][STAGE_LIT_WORDS];
    uint8_t animation, cell, rendered, ready;
} StageLitFrames;

typedef char
    StageLitFramesFit[sizeof(StageLitFrames) * STAGE_LIT_SLOTS <= STAGE_EDGES_AT * 4 ? 1 : -1];

static StageLitFrames *stage_lit_frames(void)
{
    return (StageLitFrames *)(void *)menu_cache;
}

/* The area below the true edges is available once the stage maps are built.
   Only a tile with one room animation writer can use its committed phase. */
static void stage_lit_bind_frames(void)
{
    stage_lit_animated = 0;
    for (unsigned slot = 0; slot < stage_lit_count; ++slot) {
        StageLitFrames *frames = stage_lit_frames() + slot;
        frames->animation = STAGE_LIT_ANIM_NONE;
        frames->rendered = STAGE_LIT_ANIM_NONE;
        frames->ready = 0;
        unsigned tile = stage_lit_entry[slot] & STAGE_TILE_INDEX;
        unsigned matches = 0;
        for (unsigned index = 0; index < video->animation_count && index < BG_ANIMATIONS; ++index) {
            const CtGbaAnim *animation = video->animations + index;
            for (unsigned cell = 0; cell < animation->tile_count; ++cell) {
                if (animation->destinations[cell] == tile) {
                    ++matches;
                    if (animation->frame_count <= STAGE_LIT_ANIM_FRAMES) {
                        frames->animation = (uint8_t)index;
                        frames->cell = (uint8_t)cell;
                    }
                }
            }
        }
        if (matches) {
            stage_lit_animated |= 1u << slot;
        }
        if (matches != 1) {
            frames->animation = STAGE_LIT_ANIM_NONE;
        }
    }
}

static void stage_lit_make_tile(uint32_t out[STAGE_LIT_WORDS], const volatile uint32_t *tile,
                                unsigned fill)
{
    for (unsigned y = 0; y < STAGE_LIT_WORDS; ++y) {
        uint32_t value = tile[y];
        uint32_t empty = ~(value | value >> 1 | value >> 2 | value >> 3) & 0x11111111u;
        out[y] = value | empty * fill;
    }
}

static volatile uint32_t *stage_lit_chars(unsigned slot)
{
    return (volatile uint32_t *)0x06000000u + slot * STAGE_LIT_WORDS;
}

static void stage_lit_tile(unsigned slot, uint16_t entry, unsigned fill)
{
    const volatile uint32_t *tile =
        (const volatile uint32_t *)0x06000000u + (entry & STAGE_TILE_INDEX) * STAGE_LIT_WORDS;
    uint32_t out[STAGE_LIT_WORDS];
    stage_lit_make_tile(out, tile, fill);
    platform_copy32(out, stage_lit_chars(slot), STAGE_LIT_WORDS);
}

static int stage_lit_from_phase(unsigned k)
{
    StageLitFrames *frames = stage_lit_frames() + k;
    unsigned index = frames->animation;
    if (index == STAGE_LIT_ANIM_NONE) {
        return 0;
    }
    /* Use the phase just queued for the source tile so its opaque copy
       can commit in the same VBlank. */
    unsigned frame = background_phases[index];
    const CtGbaAnim *animation = video->animations + index;
    if (frame >= animation->frame_count) {
        frames->rendered = STAGE_LIT_ANIM_NONE;
        return 0;
    }
    if (frame != frames->rendered) {
        if (!(frames->ready & (1u << frame))) {
            const uint32_t *tile =
                animation->tiles + (frame * animation->tile_count + frames->cell) * STAGE_LIT_WORDS;
            stage_lit_make_tile(frames->pixels[frame], tile, stage_lit_fills[k]);
            frames->ready |= (uint8_t)(1u << frame);
        }
        /* The tile may still be fetched for this frame's scanlines. Keep it
           intact until the next frame's palette and raster are presented. */
        platform_queue_copy(frames->pixels[frame], stage_lit_chars(stage_lit_slot[k]),
                            STAGE_LIT_WORDS);
        frames->rendered = (uint8_t)frame;
    }
    return 1;
}

/* A slot for this entry, shared by every cell that shows it. */
static uint16_t stage_lit_place(uint16_t entry)
{
    uint16_t source = entry & (uint16_t)~STAGE_TILE_FLIPS;
    unsigned attributes = entry & (uint16_t)~STAGE_TILE_INDEX;

    /* The fill is uniform, so tilemap flips can mirror the same opaque tile. */
    for (unsigned k = 0; k < stage_lit_count; ++k) {
        if (stage_lit_entry[k] == source) {
            return (uint16_t)(stage_lit_slot[k] | attributes);
        }
    }
    if (stage_lit_count >= STAGE_SHIFT_FIRST - STAGE_LIT_TILES) {
        return entry;
    }
    unsigned k = stage_lit_count++;
    unsigned fill = stage_lit_fill(source);
    stage_lit_tile(STAGE_LIT_TILES + k, source, fill);
    stage_lit_fills[k] = (uint8_t)fill;
    stage_lit_entry[k] = source;
    stage_lit_slot[k] = (uint8_t)(STAGE_LIT_TILES + k);
    return (uint16_t)(stage_lit_slot[k] | attributes);
}

/* Every fourth frame: the flames animate, and the copies do not by themselves. */
static void stage_lit_animate(void)
{
    /* The counter includes background_animation's newly queued source tiles.
       The fallback reads the most recent committed tile in VRAM. */
    uint32_t uploads = g_background_animation_debug[3];
    if (stage_lit_uploads == uploads) {
        return;
    }
    stage_lit_uploads = uploads;
    /* The wall torches and the stands' small candles both flicker by tile: every copy
       follows its source, or a candle stays at whatever frame the room was built on. */
    for (unsigned k = 0; k < stage_lit_count; ++k) {
        if (!(stage_lit_animated & (1u << k))) {
            continue;
        }
        if (stage_lit_from_phase(k)) {
            continue;
        }
        const volatile uint32_t *tile = (const volatile uint32_t *)0x06000000u +
                                        (stage_lit_entry[k] & STAGE_TILE_INDEX) * STAGE_LIT_WORDS;
        uint32_t key = 0;
        for (unsigned row = 0; row < STAGE_LIT_WORDS; ++row) {
            key = key * 31u + tile[row];
        }
        if (key != stage_lit_keys[k]) {
            stage_lit_keys[k] = key;
            uint32_t *pixels = stage_lit_frames()[k].pixels[0];
            stage_lit_make_tile(pixels, tile, stage_lit_fills[k]);
            platform_queue_copy(pixels, stage_lit_chars(stage_lit_slot[k]), STAGE_LIT_WORDS);
        }
    }
}

static unsigned stage_flame_pixel(unsigned x, unsigned y)
{
    uint16_t e = stage_flame_cells[y / 8 * 3 + x / 8];
    const volatile uint32_t *tile = (const volatile uint32_t *)0x06000000u + (e & 0x3FF) * 8u;
    unsigned px = x & 7, py = y & 7;
    if (!e) {
        return 0;
    }
    if (e & 0x400) {
        px = 7 - px;
    }
    if (e & 0x800) {
        py = 7 - py;
    }
    return (tile[py] >> (px * 4)) & 15;
}

static void stage_build_maps(void)
{
    volatile uint16_t *front = BG_SCREEN(0), *far = BG_SCREEN(1);
    uint16_t floor = source_entry(&sources[1][0], 4, 26);
    int cx, cy;
    stage_build_wall(floor);
    stage_flame_count = 0;
    stage_origin_count = 0;
    stage_lit_count = 0;
    stage_lit_animated = 0;
    for (cy = 0; cy < 32; cy++) {
        for (cx = 0; cx < 32; cx++) {
            uint16_t e = stage_is_far(cx, cy) ? stage_back_entry(cx, cy) : floor;
            far[cy * 32 + cx] = e ? e : floor;
            far[0x400 + cy * 32 + cx] = floor; /* the right half (screen 30): open floor */
            front[cy * 32 + cx] = 0;
        }
    }
    /* The room's pillars, from the middle out on each side: cell 8 is the innermost, under
       the great arch over the statue; cells 2 and 6-7 are the middle pair under their own
       arch, on the wall; cells 0-1 are the nearest. Those go on BG1 at full size, a cell
       lower: the capital (row 9) near the top of the screen, the shaft to row 15, then the
       base (rows 20-23), ending by the disc's 3 and 9 o'clock. Above the capital is only a
       sliver of an arch whose rest is off the map, so it stays dark. Front-layer cells win
       over the ones behind them. */
    for (cy = 8; cy < 20; cy++) {
        for (cx = 0; cx < 2; cx++) {
            int from = cy < 16 ? (int)cy : (int)cy + 4; /* row 8 is their arch's springing */
            /* The right one is the left one mirrored, arch springing included. */
            uint16_t e = stage_front_entry(cx, from);
            if (!e) {
                e = stage_back_entry(cx, from);
            }
            far[(cy + 1) * 32 + cx] = e ? e : floor;
            far[(cy + 1) * 32 + 29 - cx] = e ? (uint16_t)(e ^ 0x400) : floor;
        }
    }
    /* Cells 30 and 31 lie just off either side, seen in a pan: beside each near pillar
       the low stone wall the middle pair stands in, at the near pillars' base, and above,
       the springing of the arch out from its capital. The room has that arch only right
       of its far-right pillar (cells 30-31, rows 7-10); the left one is its mirror, in
       cells 62-63 (left of cell 0). A cell lower, as the pillars are. */
    for (cy = 7; cy < 11; cy++) {
        for (cx = 30; cx < 32; cx++) {
            uint16_t e = stage_front_entry(cx, cy);
            if (!e) {
                e = stage_back_entry(cx, cy);
            }
            if (!e || e == floor) {
                continue;
            }
            far[(cy + 1) * 32 + cx] = e;
            far[0x400 + (cy + 1) * 32 + 61 - cx] = (uint16_t)(e ^ 0x400);
        }
    }
    /* Cell 31's band there stands a pixel higher than cell 30's and the capital beside it
       (it steps up at the cell edge), which a pan shows; its bottom border (row 9's fourth
       line) is level with cell 30's. Rows 7-8 and row 9's first line are redrawn a pixel
       lower in tiles of its own, the stage's last few (STAGE_SHIFT_TILES), taking up the
       blank line above the border; the left side's cell 62 takes the same tiles flipped. */
    {
        uint32_t src[6][8];
        uint16_t pal[6];
        uint8_t drawn[6];
        unsigned k, y;
        for (k = 0; k < 6; k++) { /* rows 6..11: the springing is rows 7-10 */
            unsigned r = 6 + k;
            uint16_t e = 0;
            if (r >= 7 && r < 11) {
                e = stage_front_entry(31, (int)r);
                if (!e) {
                    e = stage_back_entry(31, (int)r);
                }
                if (e == floor) {
                    e = 0;
                }
            }
            pal[k] = (uint16_t)(e & 0xF000);
            drawn[k] = e != 0;
            for (y = 0; y < 8; y++) {
                uint32_t v = e ? ((const volatile uint32_t *)0x06000000u)[(e & 0x3FF) * 8u +
                                                                          ((e & 0x800) ? 7 - y : y)]
                               : 0;
                if (e & 0x400) {
                    v = (v >> 16) | (v << 16);
                    v = ((v & 0xFF00FF00u) >> 8) | ((v & 0x00FF00FFu) << 8);
                    v = ((v & 0xF0F0F0F0u) >> 4) | ((v & 0x0F0F0F0Fu) << 4);
                }
                src[k][y] = v;
            }
        }
        /* The room's dark fill (the floor entry's colour) pads what the shift uncovers, as
           the index of that colour in the springing's own palette. */
        unsigned fill_colour =
            palette[(floor >> 12) * 16u +
                    (((const volatile uint32_t *)0x06000000u)[(floor & 0x3FF) * 8u] & 15u)];
        for (k = 1; k < 4; k++) { /* the new tile for row 6+k: the last line of the row above, then
                                     this row's first seven */
            uint32_t made[8], pad = 0;
            unsigned t = STAGE_SHIFT_FIRST + k - 1, j;
            uint16_t p = drawn[k] ? pal[k] : pal[k - 1]; /* one tile, one palette */
            if (!drawn[k] && !drawn[k - 1]) {
                continue;
            }
            for (j = 1; j < 16; j++) {
                if (palette[(p >> 12) * 16u + j] == fill_colour) {
                    pad = j * 0x11111111u;
                    break;
                }
            }
            made[0] = drawn[k - 1] ? src[k - 1][7] : pad;
            /* Row 9 drops its blank second line; the border and below stay put. */
            for (y = 1; y < 8; y++) {
                made[y] = drawn[k] ? src[k][k == 3 && y >= 2 ? y : y - 1] : pad;
            }
            platform_copy32(made, (volatile void *)(0x06000000u + t * 32u), 8);
            far[(6 + k + 1) * 32 + 31] = (uint16_t)(t | p);
            far[0x400 + (6 + k + 1) * 32 + 30] = (uint16_t)(far[(6 + k + 1) * 32 + 31] ^ 0x400);
        }
        /* Cell 30's last pixel above its band (row 8's first line) was the step up to cell
           31's band; with that band lowered it stands alone, so a copy of the tile clears it
           to the fill (the last shifted tile). */
        {
            uint16_t e = far[9 * 32 + 30];
            if (e && e != floor) {
                uint32_t made[8], pad = 0;
                unsigned t = STAGE_SHIFT_FIRST + STAGE_SHIFT_TILES - 1, j;
                for (y = 0; y < 8; y++) {
                    uint32_t v = ((const volatile uint32_t
                                       *)0x06000000u)[(e & 0x3FF) * 8u + ((e & 0x800) ? 7 - y : y)];
                    if (e & 0x400) {
                        v = (v >> 16) | (v << 16);
                        v = ((v & 0xFF00FF00u) >> 8) | ((v & 0x00FF00FFu) << 8);
                        v = ((v & 0xF0F0F0F0u) >> 4) | ((v & 0x0F0F0F0Fu) << 4);
                    }
                    made[y] = v;
                }
                for (j = 1; j < 16; j++) {
                    if (palette[(e >> 12) * 16u + j] == fill_colour) {
                        pad = j * 0x11111111u;
                        break;
                    }
                }
                made[0] = (made[0] & 0x0FFFFFFFu) | (pad & 0xF0000000u);
                platform_copy32(made, (volatile void *)(0x06000000u + t * 32u), 8);
                far[9 * 32 + 30] = (uint16_t)(t | (e & 0xF000));
                far[0x400 + 9 * 32 + 31] = (uint16_t)(far[9 * 32 + 30] ^ 0x400);
            }
        }
    }
    for (cy = 18; cy < 20; cy++) {
        uint16_t left = stage_back_entry(5, cy), right = stage_back_entry(24, cy);
        far[(cy + 1) * 32 + 30] = right ? right : floor;
        far[0x400 + (cy + 1) * 32 + 31] = left ? left : floor; /* cell 63: left of cell 0 */
    }
    /* The two columns each side hold the flames and the posts. */
    for (cx = STAGE_FAR_LEFT; cx < STAGE_FAR_RIGHT;
         cx = cx == STAGE_FAR_LEFT + 1 ? STAGE_FAR_RIGHT - 2 : cx + 1) {
        for (cy = 7; cy < STAGE_CANDLE_ROWS; cy++) {
            uint16_t c = stage_front_entry(cx, cy), e = c ? c : stage_back_entry(cx, cy);
            /* Only the candles: the back wall's bricks around them stay dark. */
            far[cy * 32 + cx] =
                e && e != floor && (c || (e >> 12) == 7) ? stage_lit_place(e) : floor;
        }
        /* The posts stand at the wall's foot, two cells above their map place. */
        for (cy = STAGE_CANDLE_ROWS; cy < STAGE_FAR_BOTTOM; cy++) {
            uint16_t e = stage_front_entry(cx, cy);
            if (!e) {
                e = stage_back_entry(cx, cy);
            }
            far[(cy - 2) * 32 + cx] = e && e != floor ? stage_lit_place(e) : floor;
        }
        far[(STAGE_FAR_BOTTOM - 2) * 32 + cx] = floor;
        far[(STAGE_FAR_BOTTOM - 1) * 32 + cx] = floor;
    }
    for (cy = 0; cy < 4; cy++) {
        for (cx = 0; cx < 2; cx++) {
            stage_stand_cells[cy * 2 + cx] =
                stage_front_entry(STAGE_FAR_LEFT + cx, STAGE_CANDLE_ROWS + cy);
        }
    }
    stage_stand_key = 0;
    stage_shrink_stand();
    /* A flame straddles cells, so each is found whole: its top-left filled cell
       and the 3x3 block from there. Cells claimed by a flame are not rescanned. */
    {
        uint32_t claimed[32 - STAGE_FLAME_ROWS];
        memset(claimed, 0, sizeof(claimed));
        for (cy = STAGE_FLAME_ROWS; cy < 32; cy++) {
            for (cx = 0; cx < 30; cx++) {
                unsigned dx, dy, k;
                int first = cx;
                if ((claimed[cy - STAGE_FLAME_ROWS] >> cx) & 1 || !stage_front_entry(cx, cy)) {
                    continue;
                }
                /* The flame's left edge may sit lower than its top cell. */
                if (cx && stage_front_entry(cx - 1, cy + 1)) {
                    first = cx - 1;
                }
                if (!stage_flame_count) {
                    for (k = 0; k < 9; k++) {
                        uint16_t e = stage_front_entry(first + (int)(k % 3), cy + (int)(k / 3));
                        stage_flame_cells[k] = e;
                        if (e) {
                            stage_flame_bank = (uint8_t)(e >> 12);
                        }
                    }
                    stage_flame_count = STAGE_FLAMES;
                }
                if (stage_origin_count < STAGE_FLAMES) {
                    stage_origin_x[stage_origin_count] = (int16_t)(first * 8 + 12);
                    stage_origin_y[stage_origin_count++] = (int16_t)(cy * 8 + 20);
                }
                for (dy = 0; dy < 3 && cy + (int)dy < 32; dy++) {
                    for (dx = 0; dx < 3; dx++) {
                        claimed[(unsigned)cy - STAGE_FLAME_ROWS + dy] |= 1u << (first + (int)dx);
                    }
                }
            }
        }
    }
    /* Centre the art in a 16x16 OBJ, standing on its bottom row. */
    {
        unsigned x, y, left = 24, right = 0, bottom = 0;
        for (y = 0; y < 24; y++) {
            for (x = 0; x < 24; x++) {
                if (stage_flame_pixel(x, y)) {
                    if (x < left) {
                        left = x;
                    }
                    if (x > right) {
                        right = x;
                    }
                    if (y > bottom) {
                        bottom = y;
                    }
                }
            }
        }
        left = left < 24 ? (left + right + 1) / 2 : 8;
        stage_flame_left = (uint8_t)(left > 8 ? left - 8 : 0);
        stage_flame_top = (uint8_t)(bottom > 15 ? bottom - 15 : 0);
    }
}

/* An effect origin on one of the room's flames, drawn at that flame's rim spot: the one
   whose direction from the disc's centre is nearest. */
static int stage_flame_spot(int *x, int *y)
{
    unsigned k, best = 0;
    int dx, dy, top = -0x7fffffff;
    for (k = 0; k < stage_origin_count; k++) {
        if ((unsigned)(*x - stage_origin_x[k] + 12) < 25u &&
            (unsigned)(*y - stage_origin_y[k] + 12) < 25u) {
            break;
        }
    }
    if (k == stage_origin_count) {
        return 0;
    }
    dx = (stage_origin_x[k] - STAGE_ROOM_X) * STAGE_DISC / STAGE_ROOM_W;
    dy = (stage_origin_y[k] - STAGE_ROOM_Y) * STAGE_DISC / STAGE_ROOM_H;
    for (k = 0; k < STAGE_FLAMES; k++) {
        int d = dx * stage_flame_x[k] + dy * stage_flame_y[k];
        if (d > top) {
            top = d;
            best = k;
        }
    }
    (void)stage_project_disc(&stage_camera, stage_flame_x[best], stage_flame_y[best], x, y);
    return 1;
}

/* This fight's Geyser: one ghost per blue flame. On its first drawn frame a ghost takes the
   nearest flame no living ghost holds, and is not drawn at all when none is free. It then
   rises straight up out of that flame with its path's vertical motion only. The flame OBJ
   is placed at (x-8, y-2048/pa-8), 16x16 scaled about its centre: its art is centred on
   (x, y-2048/pa), and the ghost's art (origin + box) starts there. */
/* A flame's base on screen and its scale: what stage_flames kept, while the camera holds. */
static int stage_flame_at(unsigned k, int *x, int *y)
{
    int pa;
    if (stage_flame_count == STAGE_FLAMES && !stage_camera.moved && stage_flame_pa[k]) {
        *x = stage_flame_sx[k];
        *y = stage_flame_sy[k];
        return stage_flame_pa[k];
    }
    pa = stage_project_disc(&stage_camera, stage_flame_x[k], stage_flame_y[k], x, y);
    return pa < STAGE_FLAME_LARGEST ? STAGE_FLAME_LARGEST : pa > 512 ? 512 : pa;
}

static int stage_ghost(unsigned o, const WorldState *w, int *x, int *y, int box_x, int box_y)
{
    int fx, fy, pa, raw = *y;
    if (!stage_ghost_age[o]) {
        unsigned k, j, best = STAGE_GHOST_NONE;
        int near = 0x7fffffff, px = *x, py = *y;
        if (!stage_flame_spot(&px, &py)) {
            field_to_screen(w, &px, &py);
        }
        for (k = 0; k < STAGE_FLAMES; k++) {
            int sx, sy, d;
            for (j = 0; j < CT_SCRIPT_OBJECTS; j++) {
                if (j != o && stage_ghost_age[j] && stage_ghost_flame[j] == k) {
                    break;
                }
            }
            if (j < CT_SCRIPT_OBJECTS) {
                continue; /* that flame has its ghost */
            }
            (void)stage_flame_at(k, &sx, &sy);
            d = (sx - px - box_x) * (sx - px - box_x) +
                (sy - 8 - py - box_y) * (sy - 8 - py - box_y); /* art centre to flame */
            if (d < near) {
                near = d;
                best = k;
            }
        }
        stage_ghost_flame[o] = (uint8_t)best;
        stage_ghost_y0[o] = (int16_t)raw;
    }
    if (stage_ghost_flame[o] == STAGE_GHOST_NONE) {
        return 0;
    }
    /* The flame's art is drawn 8 art rows (scaled by its pa) above its base: that centre. */
    pa = stage_flame_at(stage_ghost_flame[o], &fx, &fy);
    *x = fx - box_x;
    *y = fy - 2048 / pa - box_y + (raw - stage_ghost_y0[o]);
    return 1;
}
