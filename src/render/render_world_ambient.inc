/* Part of render.c (overworld objects, clouds and vehicles): included there, never compiled alone.
 */
/* ---------------------------------------------------- world ambient -- */
/* Original overworld objects (src/world/world_ambient.c). BG3 holds the clouds:
   GBA BG3, char block 2, screen blocks 26-27 as one 64x32 map, priority 0
   above every OBJ as SNES mode 1's BG3 priority mode puts it. Sprites use
   the top AMBIENT_TILES of OBJ VRAM, one 16x16 SNES piece per slot. The
   Black Omen over the Epoch needs 37 distinct pieces at once (C3:EF89,
   EFBA and the Epoch's two records); the tiles below are battle-only. */
enum {
    AMBIENT_SLOTS = 40,
    AMBIENT_TILES = AMBIENT_SLOTS * 4,
    AMBIENT_TILE_BASE = 1024 - AMBIENT_TILES,
    CLOUD_CHARS = 0x06008000u,
    CLOUD_SCREEN = 26
};

/* Flipped pieces are built here; copies run in the VBlank that presents
   this frame, so the pool is reused every frame. */
enum { AMBIENT_FLIPS = 8 };

/* oam_info's actor tag for these pieces: they settle their own overlaps. */
enum { WORLD_OBJ_TAG = 0xE0 };

/* palette_sprite's key for the overworld's OBJ palette 0; 1-7 follow it. */
enum { WORLD_OBJ_PALETTE_KEY = 0x30000 };

static void light_layer_load(void);
static void light_pages_forget(void);
static void ambient_forget_pieces(void);
static uint32_t ambient_staging[AMBIENT_FLIPS][32];
static uint32_t ambient_flip_stamp;
static unsigned ambient_flips;
static uint16_t ambient_key[AMBIENT_SLOTS];
static uint32_t ambient_stamp[AMBIENT_SLOTS];
static uint8_t ambient_serial[16];
static uint8_t ambient_era = 0xff;
static uint8_t ambient_cloud_serial, ambient_obj_serial, ambient_obj_mode;
static uint8_t ambient_sky_serial;
static unsigned ambient_tile_end = 1024; /* OBJ tiles left to the actor cache */

static __attribute__((noinline)) int world_ambient_shown(const WorldState *w)
{
    return w->scene && w->scene->world_map && w->ambient.active &&
           w->ambient.era < CT_WORLD_AMBIENT_ERAS;
}

/* Original world recording DMA changes BG3/OBJ resources while its world
   script stays active. Keep the replacement packets in ROM and upload at
   the same display commit as their palette/scroll state. */
static __attribute__((noinline)) void ambient_resources(const WorldState *w)
{
    const CtWorldAmbientEra *e;
    unsigned i;
    if (!world_ambient_shown(w)) {
        return;
    }
    e = ct_world_ambient + w->ambient.era;
    if (ambient_cloud_serial != w->ambient.cloud_serial) {
        unsigned mode = w->ambient.cloud_mode;
        const uint32_t *tiles = e->cloud_tiles;
        const uint16_t *map = e->cloud_map;
        unsigned count = e->cloud_tile_count;
        ambient_cloud_serial = w->ambient.cloud_serial;
        if (mode == WORLD_CLOUDS_STORM) {
            tiles = ct_world_storm_tiles;
            map = ct_world_storm_map;
            count = ct_world_storm_tile_count;
        }
        if (mode == WORLD_CLOUDS_RECORDING) {
            tiles = ct_world_recording.cloud_tiles;
            map = ct_world_recording.cloud_map;
            count = ct_world_recording.cloud_tile_count;
            /* The globe's fixed-colour math belongs only to BG3. Its source
               CGRAM row is shared with the geography; use a spare BG row.
               Mode4 menus and this locked world display are exclusive. */
            uint16_t *screen = (uint16_t *)(void *)menu_cache;
            for (i = 0; i < 2048; i++) {
                screen[i] = (uint16_t)((map[i] & 0x0fff) | 0xf000);
            }
            map = screen;
        }
        light_pages_forget();
        if (mode == WORLD_CLOUDS_LIGHT) {
            light_layer_load();
        } else {
            platform_queue_copy(tiles, (volatile void *)CLOUD_CHARS, count * 8);
            platform_queue_copy(map, (volatile void *)(0x06000000u + CLOUD_SCREEN * 0x800u),
                                2048 / 2);
        }
    }
    if (ambient_obj_serial != w->ambient.obj_serial) {
        ambient_obj_mode = w->ambient.obj_mode;
        ambient_obj_serial = w->ambient.obj_serial;
        ambient_forget_pieces();
    }
}

static const WorldAmbient *ambient_world;
static uint8_t ambient_cached_party[3] = {0xff, 0xff, 0xff};

static __attribute__((noinline)) void ambient_load(const WorldState *w)
{
    unsigned i;
    ambient_world = &w->ambient;
    memset(ambient_cached_party, 0xff, sizeof(ambient_cached_party));
    ambient_era = 0xff;
    ambient_tile_end = 1024;
    ambient_forget_pieces();
    /* Reapply every cycled row over the freshly loaded map palette. */
    for (i = 0; i < 16; i++) {
        ambient_serial[i] = (uint8_t)(w->ambient.palette_serial[i] - 1);
    }
    if (!world_ambient_shown(w)) {
        return;
    }
    /* C2:6390 STZ $0920: after its palette DMA the world engine makes the
       backdrop black, which is what shows outside its curtain. */
    palette[0] = 0;
    palette_dirty = 1;
    ambient_era = w->ambient.era;
    ambient_tile_end = AMBIENT_TILE_BASE;
    ambient_cloud_serial = (uint8_t)(w->ambient.cloud_serial - 1);
    ambient_obj_serial = (uint8_t)(w->ambient.obj_serial - 1);
    ambient_sky_serial = 0;
    ambient_resources(w);
}

/* A 16x16 SNES OBJ piece: tiles t, t+1, t+16, t+17 of the 16-wide sheet,
   flipped here (bit 9 h, bit 10 v of `tile`) since OAM flips are not used. */
static uint32_t reverse_nibbles(uint32_t v)
{
    v = (v >> 16) | (v << 16);
    v = ((v >> 8) & 0x00ff00ffu) | ((v << 8) & 0xff00ff00u);
    return ((v >> 4) & 0x0f0f0f0fu) | ((v << 4) & 0xf0f0f0f0u);
}

static inline const uint32_t *ambient_obj_source(unsigned word)
{
    if (ambient_obj_mode == WORLD_OBJ_RECORDING && word < ct_world_recording.obj_word_count) {
        return ct_world_recording.obj_tiles + word;
    }
    return world_ambient_object_word(ambient_world, word);
}

static void ambient_queue_pair(unsigned tile, volatile uint8_t *dst)
{
    enum { TILE_WORDS = 8, TILE_BYTES = TILE_WORDS * 4 };

    const uint32_t *first = ambient_obj_source(tile * TILE_WORDS);
    const uint32_t *second = ambient_obj_source((tile + 1) * TILE_WORDS);
    if (first + TILE_WORDS == second) {
        platform_queue_copy(first, dst, 2 * TILE_WORDS);
    } else {
        platform_queue_copy(first, dst, TILE_WORDS);
        platform_queue_copy(second, dst + TILE_BYTES, TILE_WORDS);
    }
}

/* A 16x16 piece's four tiles as displayed (TL, TR, BL, BR), flips applied. */
static __attribute__((optimize("O2"))) void ambient_piece_rows(unsigned tile, uint32_t *stage)
{
    unsigned k, r, h = (tile >> 9) & 1, v = (tile >> 10) & 1, base = tile & 511u;
    for (k = 0; k < 4; k++) {
        unsigned sx = (k & 1) ^ h, sy = (k >> 1) ^ v;
        unsigned t = ((base & ~15u) + (sy << 4) + ((base + sx) & 15u)) & 511u;
        const uint32_t *source = ambient_obj_source(t * 8);
        for (r = 0; r < 8; r++) {
            uint32_t row = source[v ? 7 - r : r];
            stage[k * 8 + r] = h ? reverse_nibbles(row) : row;
        }
    }
}

/* This frame's staging buffers, or 0 when the pool is spent. */
static uint32_t *ambient_stage(unsigned count)
{
    if (ambient_flip_stamp != obj_stamp) {
        ambient_flip_stamp = obj_stamp;
        ambient_flips = 0;
    }
    if (ambient_flips + count > AMBIENT_FLIPS) {
        return 0;
    }
    return ambient_staging[ambient_flips];
}

/* The least recently drawn slot, or -1 when every slot is in this frame. */
static int ambient_slot(void)
{
    unsigned i, slot = 0;
    for (i = 1; i < AMBIENT_SLOTS; i++) {
        if (ambient_stamp[i] < ambient_stamp[slot]) {
            slot = i;
        }
    }
    return ambient_stamp[slot] == obj_stamp ? -1 : (int)slot;
}

static __attribute__((noinline, optimize("O2"))) int ambient_piece(unsigned tile)
{
    unsigned i, h = (tile >> 9) & 1, v = (tile >> 10) & 1, base = tile & 511u;
    int slot;
    volatile uint8_t *dst;
    for (i = 0; i < AMBIENT_SLOTS; i++) {
        if (ambient_key[i] == tile) {
            ambient_stamp[i] = obj_stamp;
            return (int)(AMBIENT_TILE_BASE + i * 4);
        }
    }
    slot = ambient_slot();
    if (slot < 0) {
        return -1;
    }
    dst = OBJ_TILES + (AMBIENT_TILE_BASE + (unsigned)slot * 4) * 32;
    if (!h && !v && (base & 15) != 15) {
        /* Each row can cross from an animated pair to the era's sheet. */
        ambient_queue_pair(base, dst);
        ambient_queue_pair((base + 16) & 511u, dst + 64);
    } else {
        uint32_t *stage = ambient_stage(1);
        if (!stage) {
            return -1;
        }
        ++ambient_flips;
        ambient_piece_rows(tile, stage);
        platform_queue_copy(stage, dst, 32);
    }
    ambient_key[slot] = (uint16_t)tile;
    ambient_stamp[slot] = obj_stamp;
    ++obj_uploads;
    return (int)(AMBIENT_TILE_BASE + (unsigned)slot * 4);
}

/* A piece drawn this frame at a priority some later piece can be nearer
   than (GBA 2 or 3). */
typedef struct AmbientDrawn {
    int16_t x, y;
    uint16_t tile;
    uint8_t priority;
} AmbientDrawn;

enum { AMBIENT_DRAWN = 16, AMBIENT_CUT_KEY = 0xFFFE };

static uint32_t ambient_cut_signature[AMBIENT_SLOTS];
static uint16_t ambient_cut_tile[AMBIENT_SLOTS];

/* The Black Omen's dissolve moves some twenty cuts by a line at once. Each
   piece is cut afresh one frame in eight, its turn, and shows its last cut
   between turns, when the layers have moved by a line at most. */
enum { AMBIENT_TURNS = 8 };

static __attribute__((noinline, optimize("O2"))) int ambient_kept_cut(unsigned tile)
{
    /* Pieces are drawn in the same order every frame, so the search goes on
       from the last one found. */
    static uint8_t last;
    unsigned i = last, left;
    uint32_t stamp = obj_stamp;
    for (left = AMBIENT_SLOTS; left; left--) {
        if (++i >= AMBIENT_SLOTS) {
            i = 0;
        }
        if (ambient_cut_tile[i] == tile && ambient_key[i] == AMBIENT_CUT_KEY &&
            ambient_stamp[i] != stamp) {
            ambient_stamp[i] = stamp;
            last = (uint8_t)i;
            return (int)(AMBIENT_TILE_BASE + i * 4);
        }
    }
    return -1;
}

/* The columns (bit = column) each of a piece's 16 rows covers. The Black
   Omen's dissolve lays the same few dither tiles over all of it, so the last
   covers are kept; new OBJ graphics forget them (ambient_forget_pieces). */
enum { AMBIENT_COVERS = 4, AMBIENT_NO_TILE = 0xffff };

static uint16_t ambient_covers[AMBIENT_COVERS][16];
static uint16_t ambient_cover_tile[AMBIENT_COVERS];
static uint8_t ambient_cover_next;

static __attribute__((noinline)) void ambient_forget_pieces(void)
{
    unsigned i;
    for (i = 0; i < AMBIENT_SLOTS; i++) {
        ambient_key[i] = 0xffff;
        ambient_stamp[i] = 0;
    }
    for (i = 0; i < AMBIENT_COVERS; i++) {
        ambient_cover_tile[i] = AMBIENT_NO_TILE;
    }
}

static __attribute__((noinline, optimize("O2"))) const uint16_t *ambient_piece_cover(unsigned tile)
{
    uint16_t *cover;
    uint32_t rows[32];
    unsigned row, i;
    for (i = 0; i < AMBIENT_COVERS; i++) {
        if (ambient_cover_tile[i] == tile) {
            return ambient_covers[i];
        }
    }
    i = ambient_cover_next++ % AMBIENT_COVERS;
    ambient_cover_tile[i] = (uint16_t)tile;
    cover = ambient_covers[i];
    ambient_piece_rows(tile, rows);
    for (row = 0; row < 16; row++) {
        unsigned at = (row >> 3) * 16 + (row & 7);
        cover[row] = (uint16_t)(row_opacity(rows[at]) | row_opacity(rows[at + 8]) << 8);
    }
    return cover;
}

/* SNES OBJs overlap in OAM order whatever their priority: an earlier
   piece's opaque pixels hide a later one's even where the earlier piece is
   behind the map (1999's crater floor, priority 0, under the flames written
   after it). The GBA lets the nearer priority win, so a piece overlapping
   an earlier, further one is drawn from a copy with those pixels cleared. */
static __attribute__((noinline, optimize("O2"))) int ambient_cut_piece(unsigned tile, int x, int y,
                                                                       unsigned priority,
                                                                       const AmbientDrawn *drawn,
                                                                       unsigned count)
{
    unsigned i, row, hits = 0;
    uint32_t *stage, signature = tile;
    int slot;
    /* The cut depends only on the piece and what covers it where, so a
       still layout (the crater) reuses last frame's copy. */
    for (i = 0; i < count; i++) {
        const AmbientDrawn *d = drawn + i;
        if (d->priority > priority && d->x < x + 16 && d->x + 16 > x && d->y < y + 16 &&
            d->y + 16 > y) {
            ++hits;
            signature =
                signature * 0x01000193u ^ ((uint32_t)d->tile | (uint32_t)((x - d->x) & 31) << 11 |
                                           (uint32_t)((y - d->y) & 31) << 16);
        }
    }
    if (!hits) {
        return ambient_piece(tile);
    }
    for (i = 0; i < AMBIENT_SLOTS; i++) {
        if (ambient_key[i] == AMBIENT_CUT_KEY && ambient_cut_signature[i] == signature) {
            ambient_stamp[i] = obj_stamp;
            return (int)(AMBIENT_TILE_BASE + i * 4);
        }
    }
    if ((stage = ambient_stage(1)) == 0 || (slot = ambient_slot()) < 0) {
        return ambient_piece(tile);
    }
    ambient_piece_rows(tile, stage);
    for (i = 0; i < count; i++) {
        const AmbientDrawn *d = drawn + i;
        const uint16_t *covers;
        int dx = x - d->x, dy = y - d->y;
        if (d->priority <= priority || dx <= -16 || dx >= 16 || dy <= -16 || dy >= 16) {
            continue;
        }
        covers = ambient_piece_cover(d->tile);
        for (row = 0; row < 16; row++) {
            int uy = (int)row + dy;
            unsigned cover, at;
            if (uy < 0 || uy >= 16) {
                continue;
            }
            /* Bit n: the earlier piece is opaque at column n of this one. */
            cover = covers[uy];
            cover = dx >= 0 ? cover >> dx : (cover << -dx) & 0xFFFFu;
            if (!cover) {
                continue;
            }
            at = (row >> 3) * 16 + (row & 7);
            stage[at] &= ~nibble8[cover & 255u];
            stage[at + 8] &= ~nibble8[cover >> 8];
        }
    }
    ++ambient_flips;
    platform_queue_copy(stage, OBJ_TILES + (AMBIENT_TILE_BASE + (unsigned)slot * 4) * 32, 32);
    ambient_key[slot] = AMBIENT_CUT_KEY;
    ambient_cut_signature[slot] = signature;
    ambient_cut_tile[slot] = (uint16_t)tile;
    ambient_stamp[slot] = obj_stamp;
    ++obj_uploads;
    return (int)(AMBIENT_TILE_BASE + (unsigned)slot * 4);
}

/* The OBJ palette slot each row took this frame (ambient_row_stamp). */
static uint8_t ambient_row_slot[8];
static uint32_t ambient_row_stamp[8];

static __attribute__((noinline, optimize("O2"))) int ambient_palette(const WorldState *w,
                                                                     unsigned row)
{
    const uint16_t *colors;
    uint32_t key = WORLD_OBJ_PALETTE_KEY + row, revision;
    unsigned i, slot = actor_palettes;
    if (ambient_row_stamp[row] == obj_stamp) {
        return ambient_row_slot[row] == 0xff ? -1 : (int)ambient_row_slot[row];
    }
    colors = world_ambient_palette_row(&w->ambient, 8 + row);
    revision = w->ambient.palette_serial[8 + row];
    ambient_row_stamp[row] = obj_stamp;
    ambient_row_slot[row] = 0xff;
    for (i = 0; i < actor_palettes; i++) {
        if (palette_sprite[i] == key) {
            ambient_row_slot[row] = (uint8_t)i;
            palette_stamp[i] = obj_stamp;
            if (palette_revision[i] != revision) {
                memcpy(palette + 256 + i * 16, colors, 32);
                palette_revision[i] = revision;
                palette_dirty = 1;
            }
            return (int)i;
        }
    }
    for (i = 0; i < actor_palettes; i++) {
        if (palette_stamp[i] != obj_stamp &&
            (slot == actor_palettes || palette_stamp[i] < palette_stamp[slot])) {
            slot = i;
        }
    }
    if (slot == actor_palettes) {
        return -1;
    }
    palette_sprite[slot] = key;
    palette_stamp[slot] = obj_stamp;
    palette_revision[slot] = revision;
    memcpy(palette + 256 + slot * 16, colors, 32);
    palette_dirty = 1;
    ambient_row_slot[row] = (uint8_t)slot;
    return (int)slot;
}

/* World C3 descriptors address the leader's dynamically loaded tile and
   palette slots. Resolve those slots through the same source-backed cache as
   world objects, rather than always drawing Crono's baked miniature. */
static __attribute__((noinline)) void world_actor(const WorldState *w, const EventActor *a)
{
    enum { ZEAL_WORLD = 0x1F5 };

    static const uint8_t stand[4] = {3, 0, 6, 9}, walk[4] = {4, 1, 7, 10};
    unsigned facing = a->facing & 3, index = a->animation == 1 ? walk[facing] : stand[facing];
    unsigned ptr, step = 0, tick = a->animation_tick & 31, descriptor = 0, chip;
    int x = a->x, y = a->y, pal, base;
    if (ambient_cached_party[0] != w->ambient.party[0] ||
        ambient_cached_party[1] != w->ambient.party[1] ||
        ambient_cached_party[2] != w->ambient.party[2]) {
        memcpy(ambient_cached_party, w->ambient.party, 3);
        ambient_forget_pieces();
    }
    /* C2:35CB starts A2 (C3:E1B8) whatever the facing: the miniature turns
       to the camera and raises its arms, 8/8/8/8/24 frames round. The
       facing byte ($28) is left alone, so the next press resumes it. */
    if (a->animation == 2) {
        index = 0xa2;
        tick = a->animation_tick % 56;
    }
    ptr = (unsigned)(ct_world_anim_bank[index * 2] | ct_world_anim_bank[index * 2 + 1] << 8);
    if (ptr < 0xe000) {
        return;
    }
    ptr -= 0xe000;
    while (ptr + 3 < 0x2000 && step++ < 32) {
        unsigned op = ct_world_anim_bank[ptr];
        if (op == 0 || op == 1) {
            ptr += 2;
            continue;
        }
        if (op != 4) {
            break;
        }
        descriptor = ct_world_anim_bank[ptr + 1] | ct_world_anim_bank[ptr + 2] << 8;
        if (!ct_world_anim_bank[ptr + 3] || tick < ct_world_anim_bank[ptr + 3]) {
            break;
        }
        tick -= ct_world_anim_bank[ptr + 3];
        ptr += 4;
    }
    if (descriptor < 0xe000 || descriptor > 0xfffb) {
        return;
    }
    ptr = descriptor - 0xe000;
    if (ct_world_anim_bank[ptr] != 1) {
        return;
    }
    chip = ct_world_anim_bank[ptr + 3] | ct_world_anim_bank[ptr + 4] << 8;
    base = ambient_piece((chip & 511u) | ((chip >> 14) & 3u) << 9);
    pal = ambient_palette(w, 4);
    if (base < 0 || pal < 0) {
        return;
    }
    field_to_screen(w, &x, &y);
    x += (int8_t)ct_world_anim_bank[ptr + 1];
    y += (int8_t)ct_world_anim_bank[ptr + 2] + 1;
    /* C2:34FF-350D: the party's attributes are $B8 over 12000 B.C., whose land
       is BG2's front tiles, and $A8 elsewhere. */
    unsigned attr = world_ambient_word(&w->ambient, OW_LOCATION) == ZEAL_WORLD ? 0xB8 : 0xA8;
    oam_add(x, y, 1, (unsigned)base, obj_priority[(attr >> 4) & 3], (unsigned)pal, 0xff, 0, 0);
}

/* C2:1DD4's rows: BG rows replace the map's palette, OBJ rows re-key. */
static __attribute__((noinline)) void ambient_palettes(const WorldState *w)
{
    unsigned row, moved = 0;
    if (!world_ambient_shown(w)) {
        return;
    }
    if (ambient_sky_serial != w->ambient.effects.sky_serial) {
        /* $0920, the backdrop, and $0922-$0927, the storm's three colours. */
        unsigned count = w->ambient.cloud_mode == WORLD_CLOUDS_STORM ? 4 : 1;
        ambient_sky_serial = w->ambient.effects.sky_serial;
        memcpy(palette, world_ambient_palette_row(&w->ambient, 0), count * sizeof(*palette));
        palette_dirty = 1;
    }
    for (row = 0; row < 8; row++) {
        if (ambient_serial[row] != w->ambient.palette_serial[row]) {
            ambient_serial[row] = w->ambient.palette_serial[row];
            if (w->ambient.palette_serial[row]) {
                memcpy(palette + row * 16, world_ambient_palette_row(&w->ambient, row), 32);
                moved = palette_dirty = 1;
            }
        }
    }
    if (moved) {
        merged_colours_follow();
    }
}

/* The last fixed-colour effect applied, and whether this frame's upload
   needs it applied again. */
static uint32_t ambient_math_key;
static uint8_t ambient_math_flash, ambient_math_redo;

static uint16_t ambient_color(uint16_t color, uint16_t fixed, unsigned math)
{
    unsigned channel, result = 0;
    for (channel = 0; channel < 15; channel += 5) {
        int value = (color >> channel) & 31, amount = (fixed >> channel) & 31;
        value += (math & 0x80) ? -amount : amount;
        if (math & 0x40) {
            value >>= 1;
        }
        if (value < 0) {
            value = 0;
        }
        if (value > 31) {
            value = 31;
        }
        result |= (unsigned)value << channel;
    }
    return (uint16_t)result;
}

static __attribute__((noinline)) void ambient_prepare_colors(const WorldState *w)
{
    unsigned i, math;
    uint16_t fixed;
    if (!world_ambient_shown(w)) {
        return;
    }
    math = world_ambient_color_math(&w->ambient);
    fixed = world_ambient_fixed_color(&w->ambient);
    if (w->ambient.cloud_mode == WORLD_CLOUDS_RECORDING) {
        for (i = 0; i < 16; i++) {
            uint16_t color = palette[16 + i];
            if ((math & 4) && !(world_ambient_color_control(&w->ambient) & 2)) {
                color = ambient_color(color, fixed, math);
            }
            if (palette[240 + i] != color) {
                palette[240 + i] = color;
                palette_dirty = 1;
            }
        }
    }
    /* Fixed-colour world effects (the intro's flashes, 1999's CGADSUB $8F
       darkening) are applied afresh to the upload below, so a held flash
       cannot accumulate in the persistent palette. Only a change of effect,
       brightness or palette redoes them; adding a zero colour unhalved (498's
       $3F) changes nothing and is skipped. */
    {
        int active = !(world_ambient_color_control(&w->ambient) & 2) &&
                     !world_ambient_math_windowed(&w->ambient) && (math & 0x33) &&
                     (fixed || (math & 0x40));
        uint32_t key = active ? 0x80000000u | math | (uint32_t)fixed << 8 |
                                    (uint32_t)(w->events.system[0x119] & 15) << 24
                              : 0;
        if (key != ambient_math_key || (active && ambient_math_flash != w->events.system[0x121])) {
            ambient_math_key = key;
            ambient_math_flash = w->events.system[0x121];
            palette_dirty = 1;
        }
        ambient_math_redo = (uint8_t)(active && palette_dirty);
    }
}

/* One colour range through the channel curves. */
static void ambient_curve_span(unsigned first, unsigned end, const uint8_t curve[3][32])
{
    unsigned i;
    for (i = first; i < end; i++) {
        unsigned c = palette[i];
        faded[i] = (uint16_t)(curve[0][c & 31] | curve[1][(c >> 5) & 31] << 5 |
                              curve[2][(c >> 10) & 31] << 10);
    }
}

/* The SNES applies colour math only to OBJ palettes 4-7, so the year placard,
   the place names and the objects of palettes 0-3 keep their colours. */
static void ambient_curve_objects(const uint8_t curve[3][32])
{
    enum { FIRST_MATH_ROW = 4, ROWS = 8, COLOURS = 16, OBJ_COLOURS = 256 };

    for (unsigned slot = 0; slot < actor_palettes; slot++) {
        unsigned row = palette_sprite[slot] - WORLD_OBJ_PALETTE_KEY;
        if (row >= FIRST_MATH_ROW && row < ROWS) {
            unsigned first = OBJ_COLOURS + slot * COLOURS;
            ambient_curve_span(first, first + COLOURS, curve);
        }
    }
}

/* The colours CGADSUB targets (backdrop $20, BG1/BG2 $03, OBJ $10) take the
   fixed colour and then the brightness, each channel through a 32-entry
   curve built once, so a palette change costs one lookup per channel. */
static __attribute__((noinline)) void ambient_finish_colors(const WorldState *w)
{
    unsigned math, channel, value, evy;
    uint16_t fixed;
    uint8_t curve[3][32];
    if (!world_ambient_shown(w) || !ambient_math_redo) {
        return;
    }
    ambient_math_redo = 0;
    math = world_ambient_color_math(&w->ambient);
    fixed = world_ambient_fixed_color(&w->ambient);
    evy = 16 - (w->events.system[0x119] & 15) * 16 / 15;
    for (channel = 0; channel < 3; channel++) {
        int amount = (fixed >> (channel * 5)) & 31;
        for (value = 0; value < 32; value++) {
            int v = (int)value + ((math & 0x80) ? -amount : amount);
            if (math & 0x40) {
                v >>= 1;
            }
            if (v < 0) {
                v = 0;
            }
            if (v > 31) {
                v = 31;
            }
            curve[channel][value] = (uint8_t)(v - ((v * (int)evy) >> 4));
        }
    }
    if (math & 0x20) {
        ambient_curve_span(0, 1, curve);
    }
    if (math & 3) {
        ambient_curve_span(1, 128, curve);
    }
    if (math & 0x10) {
        ambient_curve_objects(curve);
    }
}

/* C2:0D08 for each queued record, front to back. World-space records only:
   the screen-space year placard is drawn natively. */
static __attribute__((noinline, optimize("O2"))) void ambient_sprites(const WorldState *w)
{
    AmbientDrawn drawn[AMBIENT_DRAWN];
    /* The area the pieces in `drawn` cover. */
    int left = 240, top = 160, right = 0, bottom = 0;
    unsigned i, k, drawn_count = 0;
    int cx = w->camera_x - WORLD_AMBIENT_VIEW_X, cy = w->camera_y - WORLD_AMBIENT_VIEW_Y;
    int lit;
    if (!world_ambient_shown(w) || ambient_era != w->ambient.era) {
        return;
    }
    lit = w->ambient.cloud_mode == WORLD_CLOUDS_LIGHT && world_ambient_math_windowed(&w->ambient);
    for (i = 0; i < w->ambient.sprite_count; i++) {
        const WorldAmbientSprite *s = w->ambient.sprites + i;
        const uint8_t *d;
        int rx, ry;
        unsigned count, at = (unsigned)s->descriptor - 0xE000u;
        /* Bit 7 clear: a place on the screen, as the story scenes' lights are.
           Elsewhere that is the year placard, which is drawn natively. */
        int placed = !(s->attr & 0x80);
        if ((placed && !world_ambient_story_scene(&w->ambient)) || s->descriptor < 0xE000 ||
            at >= 0x2000) {
            continue;
        }
        d = ct_world_anim_bank + at;
        count = d[0];
        if (at + 1 + count * 4 > 0x2000) {
            continue;
        }
        rx = placed ? s->x : s->x - cx;
        ry = placed ? s->y : s->y - cy;
        if (rx < 0) {
            if (rx < -0x300) {
                rx += 0x600;
            }
        } else if (rx >= 0x300) {
            rx -= 0x600;
        }
        if (ry < 0) {
            if (ry < -0x200) {
                ry += 0x400;
            }
        } else if (ry >= 0x200) {
            ry -= 0x400;
        }
        for (k = 0; k < count; k++) {
            const uint8_t *q = d + 1 + k * 4;
            unsigned word = (unsigned)(q[2] | q[3] << 8) + (s->tile_offset & 0x3FFFu);
            unsigned row = ((s->attr >> 1) & 7) | ((word >> 9) & 7),
                     prio = ((s->attr >> 4) & 3) | ((word >> 12) & 3);
            unsigned sub, subs = (s->tile_offset & 0x4000) ? 4 : 1, span = subs > 1 ? 32 : 16;
            int px = rx + (int8_t)q[0] - WORLD_AMBIENT_VIEW_X,
                py = ry + (int8_t)q[1] - WORLD_AMBIENT_VIEW_Y;
            int pal;
            /* Off-screen pieces (most of the opening's flock) take no
               palette or tile slot. */
            if (px >= 240 || py >= 160 || px + (int)span <= 0 || py + (int)span <= 0) {
                continue;
            }
            pal = ambient_palette(w, row);
            if (pal < 0) {
                continue;
            }
            for (sub = 0; sub < subs; sub++) {
                unsigned sx = sub & 1, sy = sub >> 1, ox = (word & 0x4000) ? (subs > 1) - sx : sx,
                         oy = (word & 0x8000) ? (subs > 1) - sy : sy;
                int x = px + (int)ox * 16, y = py + (int)oy * 16, base;
                if (x >= 240 || y >= 160 || x + 16 <= 0 || y + 16 <= 0) {
                    continue;
                }
                {
                    unsigned tile = (((word & 511u) + sx * 2 + sy * 32) & 511u) |
                                    ((word >> 14) & 3u) << 9,
                             priority = obj_priority[prio];
                    base = -1;
                    if (x >= right || x + 16 <= left || y >= bottom || y + 16 <= top) {
                        base = ambient_piece(tile);
                    } else {
                        if (w->ambient.effects.dither && (oam_count + obj_stamp) % AMBIENT_TURNS) {
                            base = ambient_kept_cut(tile);
                        }
                        if (base < 0) {
                            base = ambient_cut_piece(tile, x, y, priority, drawn, drawn_count);
                        }
                    }
                    if (priority > 1 && drawn_count < AMBIENT_DRAWN) {
                        AmbientDrawn *d = drawn + drawn_count++;
                        d->x = (int16_t)x;
                        d->y = (int16_t)y;
                        d->tile = (uint16_t)tile;
                        d->priority = (uint8_t)priority;
                        if (x < left) {
                            left = x;
                        }
                        if (y < top) {
                            top = y;
                        }
                        if (x + 16 > right) {
                            right = x + 16;
                        }
                        if (y + 16 > bottom) {
                            bottom = y + 16;
                        }
                    }
                    if (base < 0) {
                        continue;
                    }
                    /* OBJ palettes 0-3 take no colour math, so a light passes behind them. */
                    if (lit && row < 4 && priority < 3) {
                        priority = 0;
                    }
                    oam_add(x, y, 1, (unsigned)base, priority, (unsigned)pal, WORLD_OBJ_TAG, 0, 0);
                }
            }
        }
    }
}

/* 600 A.D. (C2:7652): BG3's horizontal offset per line through the HBlank
   register raster. Row 0 restates this frame's registers; each line takes
   word ((A916 window) + SNES line) & 63, SNES line = GBA line + 32. */
static uint32_t wave_rows[2][VIDEO_RASTER_WORDS], wave_lines[2][160];
static unsigned wave_page;

/* Field waves that share DMA0 with WIN0H span up to 13 register words.
   Both pages follow the caption's map and the layer loans' merged maps (the first
   8 KiB of menu_cache): a windowed tint queues its map for VBlank in the same frame. */
enum { FIELD_WAVE_AT = 2048, FIELD_WAVE_WORDS = 13, FIELD_WAVE_PAGE = 160 * FIELD_WAVE_WORDS };

typedef char FieldWaveScratchFits
    [FIELD_WAVE_AT + 2 * FIELD_WAVE_PAGE <= sizeof(menu_cache) / sizeof(*menu_cache) ? 1 : -1];

static int field_wave_scratch_active(void)
{
    return g_video.raster && (g_video.raster_lines == menu_cache + FIELD_WAVE_AT ||
                              g_video.raster_lines == menu_cache + FIELD_WAVE_AT + FIELD_WAVE_PAGE);
}

static void text_raster_row(uint32_t row[VIDEO_RASTER_WORDS])
{
    unsigned i;
    row[0] = g_video.dispcnt;
    row[1] = 0x0008;
    row[2] = g_video.bgcnt[0] | (uint32_t)g_video.bgcnt[1] << 16;
    row[3] = g_video.bgcnt[2] | (uint32_t)g_video.bgcnt[3] << 16;
    for (i = 0; i < 4; i++) {
        row[4 + i] = g_video.scroll[i][0] | (uint32_t)g_video.scroll[i][1] << 16;
    }
    row[8] = row[12] = 0x00000100;
    row[9] = row[13] = 0x01000000;
    row[10] = row[11] = row[14] = row[15] = 0;
    row[16] = (g_video.dispcnt & 0x2000) && g_video.win0h ? g_video.win0h[0] : 0;
    row[17] = g_video.win0v;
    row[18] = g_video.winin | (uint32_t)g_video.winout << 16;
    row[19] = g_video.mosaic;
    row[20] = g_video.bldcnt | (uint32_t)g_video.bldalpha << 16;
    row[21] = g_video.bldy;
}

#include "render_world_effects.inc" /* the story scenes' lights */

/* The cloud layer's scroll on one of the view's lines. */
static uint16_t ambient_wave_x(const WorldAmbient *a, unsigned line)
{
    unsigned source = line + WORLD_AMBIENT_VIEW_Y;
    int x = a->wave_active == WORLD_WAVE_MIST
                ? a->wave[(a->wave_top + source) & 63]
                : (int)world_ambient_bg3_x(a) + world_ambient_ripple(a, source);
    return (uint16_t)((x + WORLD_AMBIENT_VIEW_X) & 511);
}

static void ambient_wave(const WorldState *w)
{
    const WorldAmbient *a = &w->ambient;
    uint32_t *row, *lines,
        v = (uint32_t)((world_ambient_bg3_y(a) + WORLD_AMBIENT_VIEW_Y) & 255) << 16;
    unsigned i;
    if (!a->wave_active) {
        if (g_video.raster == wave_rows[0] || g_video.raster == wave_rows[1]) {
            g_video.raster = 0;
        }
        return;
    }
    wave_page ^= 1;
    row = wave_rows[wave_page];
    lines = wave_lines[wave_page];
    for (i = 0; i < 160; i++) {
        lines[i] = v | ambient_wave_x(a, i + 1);
    }
    text_raster_row(row);
    row[7] = v | ambient_wave_x(a, 0);
    g_video.raster = row;
    g_video.raster_lines = lines;
    g_video.raster_first = 7;
    g_video.raster_width = 1;
}

/* The recording's two112-line indirect lists advance independently through
   the original448-byte ROM pattern. The standalone gate and world movie
   are exclusive, so its existing raster buffers also hold these scanlines. */
static __attribute__((noinline)) void ambient_shake(const WorldState *w)
{
    const WorldAmbient *a = &w->ambient;
    uint32_t *row, *lines;
    unsigned y, i;
    wave_page ^= 1;
    row = wave_rows[wave_page];
    lines = &gate_lines[wave_page][0][0];
    text_raster_row(row);
    for (y = 0; y <= 160; y++) {
        unsigned sy = y + WORLD_AMBIENT_VIEW_Y;
        unsigned at = sy < 112 ? a->shake_phase + sy * 2 : a->shake_phase2 + (sy - 112) * 2;
        int offset = 0;
        /* The source lists can read beyond the copied ROM block. Until
           those padding bytes are captured, retain a zero offset there. */
        if (a->shake_mode == 2 && at + 1 < sizeof(ct_world_shake_bytes)) {
            offset = (int16_t)(ct_world_shake_bytes[at] | ct_world_shake_bytes[at + 1] << 8);
        }
        for (i = 0; i < 3; i++) {
            uint32_t value = (uint16_t)((g_video.scroll[i][0] + offset) & 511) |
                             (uint32_t)g_video.scroll[i][1] << 16;
            if (!y) {
                row[4 + i] = value;
            } else {
                lines[(y - 1) * 3 + i] = value;
            }
        }
    }
    g_video.raster = row;
    g_video.raster_lines = lines;
    g_video.raster_first = 4;
    g_video.raster_width = 3;
}

/* Whether the Epoch's trip has turned the clouds' colours (rows 0-1, BG3's) white. */
static int ambient_clouds_white(void)
{
    enum { WHITE = 0x7FFF, ROW = 16, CLOUD_COLOURS = 2 * ROW };

    for (unsigned i = 1; i < CLOUD_COLOURS; i++) {
        if (i % ROW && palette[i] != WHITE) {
            return 0;
        }
    }
    return 1;
}

/* GBA BG3 and blending for the cloud layer, after the map's own setup. */
static __attribute__((noinline)) void ambient_registers(const WorldState *w)
{
    unsigned math, i, enabled;
    if (!world_ambient_shown(w) || layer_count >= 4) {
        if (g_video.raster == wave_rows[0] || g_video.raster == wave_rows[1]) {
            g_video.raster = 0;
        }
        return;
    }
    /* BG3 scroll $24/$2A is screen-relative: shift by the centred view. */
    g_video.bgcnt[3] = (uint16_t)((2u << 2) | (CLOUD_SCREEN << 8) | (1u << 14));
    g_video.scroll[3][0] =
        (uint16_t)((world_ambient_bg3_x(&w->ambient) + WORLD_AMBIENT_VIEW_X) & 511);
    g_video.scroll[3][1] =
        (uint16_t)((world_ambient_bg3_y(&w->ambient) + WORLD_AMBIENT_VIEW_Y) & 255);
    enabled = world_ambient_main_layers(&w->ambient) | world_ambient_sub_layers(&w->ambient);
    if (!enabled) {
        enabled = 0x17;
    }
    for (i = 0; i < layer_count; i++) {
        unsigned s = video->bg[i].source[0] >> 1, other = video->bg[i].source[1],
                 show = enabled & (1u << s);
        if (other != 0xff) {
            show |= enabled & (1u << (other >> 1));
        }
        if (show) {
            g_video.dispcnt |= (uint16_t)(1u << (8 + i));
        } else {
            g_video.dispcnt &= (uint16_t)~(1u << (8 + i));
        }
    }
    if (enabled & 4) {
        g_video.dispcnt |= 0x0800;
    } else {
        g_video.dispcnt &= (uint16_t)~0x0800u;
    }
    if (!(enabled & 16)) {
        g_video.dispcnt &= (uint16_t)~0x1000u;
    }
    /* CGADSUB $46 (the era's script): BG3 added to BG1/BG2/OBJ, halved
       when bit 6 is set (1000 A.D. 0x44, 600 A.D. 0x04). */
    math = world_ambient_color_math(&w->ambient);
    if ((math & 4) && (world_ambient_color_control(&w->ambient) & 2) &&
        w->ambient.cloud_mode != WORLD_CLOUDS_STORM) {
        g_video.bldcnt = (uint16_t)(0x08 | 0x40 | ((0x07 | 0x10 | 0x20) << 8));
        g_video.bldalpha = (math & 0x40) ? 0x0808 : 0x1010;
        /* The SNES dims the finished sum, so white on white dims with the screen. The
           GBA adds colours already dimmed, and the sum would stay white: there the
           clouds cover instead. */
        if (!(math & 0x40) && ambient_clouds_white()) {
            g_video.bldcnt = 0;
        }
    }
    add_sub_screen(w, math);
    if (w->ambient.intro && w->ambient.shake_mode) {
        ambient_shake(w);
    } else if (!story_effect_registers(w)) {
        ambient_wave(w);
    }
    ambient_finish_colors(w);
}

/* One entry from the IWRAM frame code, so it needs a single long-call
   veneer. AMBIENT_SPRITES also takes the cycled palette rows before the
   flush. world.c drops the wave raster when a bitmap menu opens. */
enum { AMBIENT_LOAD, AMBIENT_SPRITES, AMBIENT_REGISTERS };

static __attribute__((noinline)) unsigned ambient_render(const WorldState *w, unsigned step)
{
    switch (step) {
    case AMBIENT_LOAD:
        ambient_load(w);
        break;
    case AMBIENT_SPRITES:
        if (!world_ambient_shown(w)) {
            break;
        }
        ambient_resources(w);
        ambient_sprites(w);
        ambient_palettes(w);
        ambient_prepare_colors(w);
        break;
    default:
        ambient_registers(w);
        break;
    }
    return 0;
}
