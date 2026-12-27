/* Actor sprites: tile slots, palettes, occlusion masks and OAM entries. Part of render.c. */

typedef struct ObjFrame {
    uint32_t key, stamp;
    uint16_t base, count;
} ObjFrame;

static ObjFrame obj_cache[OBJ_CACHE];
static uint8_t actor_frame_hint[EVENT_MAX_ACTORS];
static unsigned obj_cache_count, obj_uploads, obj_tile_end;

/* Masked piece copies (oam_add): the top MASK_TILES of the actor area,
   staged here for the VBlank copy, refilled every frame. */
enum { MASK_TILES = 64, OBJ_MASK_COVERS = 8, OBJ_TILE_PIXELS = 8, OBJ_TILE_WORDS = 8 };

static uint32_t mask_staging[MASK_TILES * 8], nibble8[256];
static unsigned mask_used;
/* No lower-priority opaque piece can mask another until one has been emitted. */
static uint8_t oam_mask_priority;
static uint32_t obj_stamp;
/* The dissolving enemy's tiles take the battle side of g_mode_workspace;
   battle_hud_load drops dissolve_key so a battle never resumes the title's bytes. */
static uint32_t *const dissolve_tiles = g_mode_workspace.battle.dissolve_tiles;
static uint32_t atb_tiles[11 * 8], face_tiles[12 * 8];
static unsigned actor_palettes = ACTOR_PALETTES;
/* Set when an actor found no palette free and was not drawn. */
static uint8_t actor_without_palette;
static uint32_t dissolve_key = 0xffffffffu;
/* CPU-side pixels survive eviction of the corresponding OBJ tiles. */
static uint8_t dissolve_vram_valid;
/* Cyclone's whirl borrows the dissolve scratch tiles: no corpse dissolves
   while an action runs. Each owner invalidates the other's upload. */
static uint8_t cyclone_loaded;
static uint8_t crossbow_frame = 255;
static uint8_t gato_song_loaded, effect_palette = 255;
static uint32_t palette_sprite[ACTOR_PALETTES], palette_revision[ACTOR_PALETTES];
static uint32_t palette_stamp[ACTOR_PALETTES];
static uint8_t palette_hint[EVENT_MAX_ACTORS];
static const uint8_t obj_w[3][4] = {{8, 16, 32, 64}, {16, 32, 32, 64}, {8, 8, 16, 32}};
static const uint8_t obj_h[3][4] = {{8, 16, 32, 64}, {8, 8, 16, 32}, {16, 32, 32, 64}};
static int obj_alloc(unsigned actor_index, unsigned si, unsigned frame, int writable,
                     unsigned assembly, unsigned count);
static CtDissolveDeltaStream dissolve_stream;
static unsigned dissolve_base = ~0u;

/* The ROM-derived stream changes only the pixels cleared at this step.
   A corpse owns its staging buffer until its pose or cache allocation changes. */
/* The assemblies of an enemy action's dissolve steps, or 0. A cartridge
   call: actor() runs from IWRAM and needs this once per enemy a frame. */
static __attribute__((noinline)) const uint8_t *dissolve_steps(unsigned id, unsigned action)
{
    return id >= 256 && id < 256 + CT_DISSOLVE_SPRITES && action < 64
               ? ct_dissolve_action(id - 256, action)
               : 0;
}

static __attribute__((noinline, optimize("O2"))) int
dissolve_frame(const WorldState *w, unsigned index, unsigned si, unsigned frame, unsigned assembly)
{
    const CtBattle *b = &w->battle;
    const CtOpeningSprite *s = ct_opening_sprites + si;
    const CtGbaSprite *g = ct_gba_sprites + si;
    const CtDissolveDeltaFrame *delta;
    unsigned step, count, original_count, base;
    uint32_t key;
    if (!b->phase || b->death_actor >= BATTLE_UNITS || battle_boss_dying(b) ||
        b->units[b->death_actor].actor != index || s->id < 256 ||
        s->id >= 256 + CT_DISSOLVE_SPRITES) {
        return -1;
    }
    step = b->death_age < 10 ? 0 : b->death_age - 10;
    if (step > 32) {
        step = 32;
    }
    if (!step) {
        return -1;
    }
    if ((delta = ct_dissolve_frame(s->id - 256, assembly)) == 0) {
        return -1;
    }
    original_count = g->tile_start[frame + 1] - g->tile_start[frame];
    count = delta->tile_count;
    if (count < original_count) {
        return -1;
    }
    if (count > DISSOLVE_LIMIT) {
        return -1;
    }
    if (count > DISSOLVE_RESERVED) {
        int n = obj_alloc(index, si, frame, 1, assembly, count);
        if (n < 0) {
            return -1;
        }
        base = (unsigned)n;
    } else {
        base = DISSOLVE_TILES;
    }
    key = (index << 26) | (si << 17) | (assembly << 9) | frame;
    if (dissolve_base != base) {
        dissolve_base = base;
        dissolve_vram_valid = 0;
    }
    /* After all 64 source-pixel positions have been cleared, no source
       layer can remain. Avoid replaying a whole stream on a late restart. */
    if (step == 32) {
        if (dissolve_key != key || dissolve_stream.step != 32) {
            memset(dissolve_tiles, 0, count * 32);
            dissolve_key = key;
            dissolve_stream.step = 32;
            dissolve_vram_valid = 0;
        }
        if (!dissolve_vram_valid) {
            platform_queue_copy(dissolve_tiles, OBJ_TILES + base * 32, count * 8);
            dissolve_vram_valid = 1;
            ++obj_uploads;
            cyclone_loaded = 0;
        }
        return (int)base;
    }
    if (dissolve_key != key || dissolve_stream.step > step) {
        const uint16_t *ids = ct_obj_tile_indices[si] + g->tile_start[frame];
        unsigned tile;
        for (tile = 0; tile < original_count; tile++) {
            memcpy(dissolve_tiles + tile * 8, g->tiles + ids[tile] * 8, 32);
        }
        if (count > original_count) {
            memset(dissolve_tiles + original_count * 8, 0, (count - original_count) * 32);
        }
        ct_dissolve_delta_begin(&dissolve_stream, delta);
        dissolve_key = key;
        dissolve_vram_valid = 0;
    }
    if (dissolve_stream.step != step) {
        if (ct_dissolve_delta_advance(&dissolve_stream, dissolve_tiles, count, step)) {
            dissolve_key = 0xffffffffu;
            return -1;
        }
        dissolve_vram_valid = 0;
    }
    if (!dissolve_vram_valid) {
        platform_queue_copy(dissolve_tiles, OBJ_TILES + base * 32, count * 8);
        dissolve_vram_valid = 1;
        ++obj_uploads;
        cyclone_loaded = 0;
    }
    return (int)base;
}

/* Frames stay resident while they are drawn; new ones take the first gap
   between resident frames, evicting the least recently drawn. Actor frames
   and the effect objects' cells share this one pool, so an effect takes only
   the tiles it draws and a large boss frame keeps its place beside it. Sets
   *fresh when the caller must upload the tiles; *hint remembers the entry. */
static int obj_reserve(uint32_t key, unsigned count, uint8_t *hint, int *fresh)
{
    unsigned i = *hint;
    *fresh = 0;
    if (i < obj_cache_count && obj_cache[i].key == key) {
        obj_cache[i].stamp = obj_stamp;
        return obj_cache[i].base;
    }
    for (i = 0; i < obj_cache_count; i++) {
        if (obj_cache[i].key == key) {
            *hint = (uint8_t)i;
            obj_cache[i].stamp = obj_stamp;
            return obj_cache[i].base;
        }
    }
    if (!count) {
        return 0;
    }
    for (;;) {
        unsigned start = WINDOW_TILES, j, lru = OBJ_CACHE;
        /* Keep residents in tile order: finding a gap is one walk, even
           when a large assembly needs several old frames evicted. */
        for (j = 0; j < obj_cache_count; j++) {
            if (start + count <= obj_cache[j].base) {
                break;
            }
            start = obj_cache[j].base + obj_cache[j].count;
        }
        if (start + count <= obj_tile_end - MASK_TILES && obj_cache_count < OBJ_CACHE) {
            ObjFrame *f;
            memmove(obj_cache + j + 1, obj_cache + j, (obj_cache_count - j) * sizeof(*obj_cache));
            ++obj_cache_count;
            f = obj_cache + j;
            *hint = (uint8_t)j;
            *fresh = 1;
            f->key = key;
            f->stamp = obj_stamp;
            f->base = (uint16_t)start;
            f->count = (uint16_t)count;
            return (int)start;
        }
        for (j = 0; j < obj_cache_count; j++) {
            if (obj_cache[j].stamp != obj_stamp &&
                (lru == OBJ_CACHE || obj_cache[j].stamp < obj_cache[lru].stamp)) {
                lru = j;
            }
        }
        if (lru == OBJ_CACHE) {
            return -1;
        }
        --obj_cache_count;
        memmove(obj_cache + lru, obj_cache + lru + 1, (obj_cache_count - lru) * sizeof(*obj_cache));
    }
}

static int obj_alloc(unsigned actor_index, unsigned si, unsigned frame, int writable,
                     unsigned assembly, unsigned count)
{
    const CtGbaSprite *g = ct_gba_sprites + si;
    uint32_t key =
        writable ? (0x80000000u | (si << 17) | (assembly << 9) | frame) : ((si << 16) | frame);
    int fresh, base = obj_reserve(key, count, actor_frame_hint + actor_index, &fresh);
    if (base >= 0 && fresh) {
        if (!writable) {
            platform_queue_tiles(ct_obj_tile_indices[si] + g->tile_start[frame], g->tiles,
                                 OBJ_TILES + base * 32, count);
            ++obj_uploads;
        } else {
            dissolve_vram_valid = 0;
        }
    }
    return base;
}

static int obj_frame(unsigned actor_index, unsigned si, unsigned frame)
{
    const CtGbaSprite *g = ct_gba_sprites + si;
    return obj_alloc(actor_index, si, frame, 0, 0, g->tile_start[frame + 1] - g->tile_start[frame]);
}

/* The Magus fight's redesign (docs/battle-stage.md): while his shadow attack's circle is
   up (effect program 21 with its colour math on: its op 93 at the start, cleared as it
   ends), the party member it targets shows in negative, as his ice and fire spells
   tint theirs: each colour channel c becomes 31 - c. That member's battle unit, or
   STAGE_NEGATIVE_NONE, set by stage_negative_scan before the stage draws its actors. */
enum {
    STAGE_SHADOW_FX = 0x21,
    STAGE_NEGATIVE_NONE = 0xFF,
    STAGE_NEGATIVE_EFFECT = 3,
    STAGE_NEGATIVE_LEVEL = 64
}; /* its palette revision: apart from the flash's 32+ and the dissolve's 0-15 */

static uint8_t stage_negative_unit = STAGE_NEGATIVE_NONE;

static __attribute__((noinline)) void stage_negative_scan(const WorldState *w)
{
    const CtBattleScript *sc = &w->battle.script;
    int target = sc->role[3];
    stage_negative_unit = STAGE_NEGATIVE_NONE;
    if (w->battle.phase && sc->on && sc->kind == CT_SCRIPT_ENEMY_TECH &&
        sc->program.fx == STAGE_SHADOW_FX && sc->program.cgadsub && target >= 0 && target < 3) {
        stage_negative_unit = (uint8_t)target;
    }
}

/* An actor palette under the room's light (CtGbaScene.actor_light): each channel
   takes the light's and stops at 31, as the SNES and DS colour math does. */
static void actor_light_write(uint16_t *dest, const uint16_t *colors, unsigned light)
{
    enum { CHANNEL = 31, CHANNEL_BITS = 5, COLOR_BITS = 15 };

    for (unsigned color = 0; color < 16; ++color) {
        unsigned lit = 0;
        for (unsigned shift = 0; shift < COLOR_BITS; shift += CHANNEL_BITS) {
            unsigned level = (colors[color] >> shift & CHANNEL) + (light >> shift & CHANNEL);
            lit |= (level > CHANNEL ? CHANNEL : level) << shift;
        }
        dest[color] = (uint16_t)lit;
    }
}

/* Tinted OBJ colours are needed only when a palette slot's revision changes. */
enum { DISSOLVE_EFFECT = 2, BODY_FADE_EFFECT = 4 };

/* The falling enemy's palette effect and its level: the dissolve's red ramp from its
   third frame, or the boss death's program colours. */
static __attribute__((noinline)) unsigned death_palette_level(const CtBattle *battle,
                                                              unsigned *effect)
{
    enum { FIRST_RAMP_FRAME = 2, LAST_RAMP_LEVEL = 15 };

    unsigned level;

    if (battle_boss_dying(battle)) {
        *effect = BODY_FADE_EFFECT;
        return battle_program_body_fade(&battle->script.program);
    }
    if (battle->death_age < FIRST_RAMP_FRAME) {
        return 0;
    }
    *effect = DISSOLVE_EFFECT;
    level = battle->death_age - FIRST_RAMP_FRAME;
    return level > LAST_RAMP_LEVEL ? LAST_RAMP_LEVEL : level;
}

static __attribute__((noinline)) void obj_palette_write(uint16_t *dest, const uint16_t *colors,
                                                        unsigned effect, unsigned level,
                                                        const CtBattleUnit *unit,
                                                        unsigned glow_turn)
{
    if (!effect && video && video->actor_light) {
        actor_light_write(dest, colors, palette[video->actor_light]);
    } else if (!effect) {
        memcpy(dest, colors, 32);
    } else if (effect == 1) {
        color_tint_flash(dest, unit->flash_id, glow_turn);
    } else if (effect == STAGE_NEGATIVE_EFFECT) {
        for (unsigned color = 0; color < 16; ++color) {
            dest[color] = (uint16_t)(colors[color] ^ 0x7FFF);
        }
    } else if (effect == BODY_FADE_EFFECT) {
        battle_program_body_colours(dest, colors, level);
    } else {
        for (unsigned color = 0; color < 16; ++color) {
            dest[color] = (uint16_t)((colors[color] & 0x7FE0) |
                                     ct_battle_dissolve_red[level][colors[color] & 31]);
        }
    }
}

static __attribute__((section(".iwram"), noinline)) int
obj_palette(const WorldState *w, unsigned actor_index, unsigned si)
{
    const EventVm *vm = &w->events;
    const CtBattleUnit *unit = 0;
    unsigned i, slot = actor_palettes, row = vm->actors[actor_index].palette;
    unsigned effect = 0, level = 0;
    unsigned glow_turn = w->battle.script.on ? w->battle.script.glow_turn : 0;

    const EventPalette *p = row < vm->palette_count ? vm->palettes + row : 0;
    if (si == mini_sprite_index) {
        p = 0; /* World actor is rebuilt outside field VM. */
    }
    const uint16_t *colors = p ? p->colors : ct_gba_sprites[si].palette;
    uint32_t key = p ? (0x10000u | row) : si, revision = p ? p->revision : 0;
    if (w->battle.phase) {
        for (i = 0; i < BATTLE_UNITS; i++) {
            if (w->battle.units[i].present && w->battle.units[i].actor == actor_index) {
                unit = battle_flash_owner(&w->battle, i);
                if (unit->flash) {
                    effect = 1;
                } else if (w->battle.death_actor == i) {
                    level = death_palette_level(&w->battle, &effect);
                } else if (stage_on && i == stage_negative_unit) {
                    effect = STAGE_NEGATIVE_EFFECT;
                    level = STAGE_NEGATIVE_LEVEL;
                }
                break;
            }
        }
    }
    if (effect) {
        key = 0x20000u | actor_index;
        revision =
            (revision << 16) | (effect == 1 ? glow_turn << 8 | (32u + unit->flash_id) : level);
    }
    i = p ? palette_hint[row] : actor_palettes;
    if (i >= actor_palettes || palette_sprite[i] != key) {
        for (i = 0; i < actor_palettes && palette_sprite[i] != key; i++) {}
    }
    if (i < actor_palettes) {
        if (p) {
            palette_hint[row] = (uint8_t)i;
        }
        palette_stamp[i] = obj_stamp;
        if (palette_revision[i] != revision) {
            obj_palette_write(palette + 256 + i * 16, colors, effect, level, unit, glow_turn);
            palette_revision[i] = revision;
            palette_dirty = 1;
        }
        return (int)i;
    }
    for (i = 0; i < actor_palettes; i++) {
        if (palette_stamp[i] != obj_stamp &&
            (slot == actor_palettes || palette_stamp[i] < palette_stamp[slot])) {
            slot = i;
        }
    }
    if (slot == actor_palettes) {
        actor_without_palette = 1;
        return -1;
    }
    palette_sprite[slot] = key;
    palette_stamp[slot] = obj_stamp;
    palette_revision[slot] = revision;
    if (p) {
        palette_hint[row] = (uint8_t)slot;
    }
    obj_palette_write(palette + 256 + slot * 16, colors, effect, level, unit, glow_turn);
    palette_dirty = 1;
    return (int)slot;
}

/* Bit k is set where pixel k of a 4bpp tile row is opaque (a nonzero nibble). */
static inline __attribute__((always_inline)) unsigned row_opacity(uint32_t row)
{
    row |= row >> 2;
    row |= row >> 1;
    row &= 0x11111111u;
    row = (row | row >> 3) & 0x03030303u;
    row = (row | row >> 6) & 0x000F000Fu;
    return (row | row >> 12) & 0xFFu;
}

/* Row r of tile `cell` of an actor OBJ (see OamInfo.mask). */
static inline __attribute__((always_inline)) uint32_t obj_tile_row(const void *mask, unsigned cell,
                                                                   unsigned r)
{
    uintptr_t source = (uintptr_t)mask;
    if (source & 1u) {
        return ((const uint32_t *)(source & ~(uintptr_t)1))[cell * 8 + r];
    }
    return ct_obj_tile_pool[((const uint16_t *)source)[cell] * 8 + r];
}

static inline __attribute__((always_inline)) uint64_t obj_source_opacity_row(const uint16_t *rows,
                                                                             unsigned line)
{
    unsigned id = rows[line];
    return (uint64_t)ct_obj_opacity_rows[id * 2 + 1] << 32 | ct_obj_opacity_rows[id * 2];
}

static inline __attribute__((always_inline)) uint64_t obj_shift_opacity(uint64_t bits, int shift)
{
    return shift >= 0 ? bits << shift : bits >> -shift;
}

/* The earlier OBJ a's opaque pixels on line y, bit j for screen x = x + j
   (j < width). Only a's tiles that meet x .. x + width - 1 are read. */
static IWRAM uint64_t cover_line(const OamInfo *a, int y, int x, unsigned width)
{
    int left = a->x0 > x ? a->x0 : x, right = a->x1 < x + (int)width ? a->x1 : x + (int)width,
        shift;
    unsigned row, cell, tile, last;
    uint32_t half[2] = {0, 0};
    uint64_t bits;
    uintptr_t source = (uintptr_t)a->mask;
    if (y < a->y0 || y >= a->y1 || left >= right) {
        return 0;
    }
    if (a->extent && !(source & 1u)) {
        const uint16_t *rows = ct_obj_piece_opacity_rows + ct_obj_piece_opacity_start[a->extent];
        return obj_shift_opacity(obj_source_opacity_row(rows, (unsigned)(y - a->my)), a->mx - x);
    }
    row = (unsigned)(y - a->my);
    cell = (row >> 3) * ((unsigned)(a->x1 - a->x0) >> 3);
    row &= 7;
    tile = (unsigned)(left - a->mx) >> 3;
    last = (unsigned)(right - 1 - a->mx) >> 3;
    if (source & 1u) {
        const uint32_t *rows = (const uint32_t *)(source & ~(uintptr_t)1) + cell * 8 + row;
        for (; tile <= last; tile++) {
            if (rows[tile * 8]) {
                half[tile >> 2] |= row_opacity(rows[tile * 8]) << ((tile & 3) * 8);
            }
        }
    } else {
        const uint16_t *ids = (const uint16_t *)source + cell;
        for (; tile <= last; tile++) {
            uint32_t word = ct_obj_tile_pool[ids[tile] * 8 + row];
            if (word) {
                half[tile >> 2] |= row_opacity(word) << ((tile & 3) * 8);
            }
        }
    }
    bits = (uint64_t)half[1] << 32 | half[0];
    shift = a->mx - x;
    return obj_shift_opacity(bits, shift);
}

/* The columns (bit = column) and first and last lines of an actor OBJ's
   opaque pixels, read a tile at a time; first is -1 when none is opaque. */
static void measure_obj_opaque_extent(const OamInfo *a, uint64_t *columns, int *first, int *last)
{
    unsigned across = (unsigned)(a->x1 - a->x0) >> 3, down = (unsigned)(a->y1 - a->y0) >> 3, tx, ty,
             r;
    uint32_t column_rows[8] = {0};
    *columns = 0;
    *first = *last = -1;
    for (ty = 0; ty < down; ty++) {
        for (r = 0; r < 8; r++) {
            uint32_t line = 0;
            for (tx = 0; tx < across; tx++) {
                uint32_t word = obj_tile_row(a->mask, ty * across + tx, r);
                column_rows[tx] |= word;
                line |= word;
            }
            if (line) {
                int y = a->y0 + (int)(ty * 8 + r);
                if (*first < 0) {
                    *first = y;
                }
                *last = y;
            }
        }
    }
    for (tx = 0; tx < across; tx++) {
        *columns |= (uint64_t)row_opacity(column_rows[tx]) << (tx * 8);
    }
}

/* The next OBJ, already known to have a free entry and to touch the screen. */
static inline __attribute__((always_inline)) void
oam_put(int x, int y, unsigned shape, unsigned size, unsigned width, unsigned height, unsigned tile,
        unsigned pal, unsigned actor, const void *mask, unsigned priority, unsigned extent)
{
    unsigned index = oam_count;
    OamInfo *info = oam_info + index;
    uint16_t *o = oam + index * 4;
    info->mask = mask;
    info->mx = (int16_t)x;
    info->my = (int16_t)y;
    info->x0 = (int16_t)x;
    info->y0 = (int16_t)y;
    info->x1 = (int16_t)(x + (int)width);
    info->y1 = (int16_t)(y + (int)height);
    info->priority = (uint8_t)priority;
    info->actor = (uint8_t)actor;
    if (mask && priority > oam_mask_priority) {
        oam_mask_priority = (uint8_t)priority;
    }
    info->extent = (uint16_t)extent;
    oam_count = index + 1;
    o[0] = (uint16_t)(((unsigned)y & 255) | (shape << 14));
    o[1] = (uint16_t)(((unsigned)x & 511) | (size << 14));
    o[2] = (uint16_t)(tile | (priority << 10) | (pal << 12));
}

static IWRAM void oam_emit(int x, int y, unsigned shape, unsigned size, unsigned tile, unsigned pal,
                           unsigned actor, const void *mask, unsigned priority)
{
    unsigned width = obj_w[shape][size];
    unsigned height = obj_h[shape][size];
    if (oam_count >= OAM_LIMIT || x >= 240 || y >= 160 || x + (int)width <= 0 ||
        y + (int)height <= 0) {
        return;
    }
    oam_put(x, y, shape, size, width, height, tile, pal, actor, mask, priority, 0);
}

enum { MASK_REUSE_ENTRIES = 16, MASK_REUSE_COVERS = 8 };

typedef struct MaskCoverKey {
    const void *source;
    int16_t x, y;
    uint16_t width, height;
} MaskCoverKey;

typedef struct MaskReuseKey {
    MaskCoverKey covers[MASK_REUSE_COVERS];
    const uint16_t *source;
    uint32_t serial, ownership;
    int16_t x, y;
    uint16_t width, height, first;
    uint8_t count, valid;
} MaskReuseKey;

static MaskReuseKey mask_reuse[MASK_REUSE_ENTRIES], mask_pending;
static uint8_t mask_reuse_hint[MASK_TILES];
static uint32_t mask_ownership;

static __attribute__((noinline)) int mask_reuse_rows(const uint16_t *source, int x, int y,
                                                     unsigned width, unsigned height,
                                                     const OamInfo *const *under, unsigned count)
{
    mask_pending.source = 0;
    if (!source || count > MASK_REUSE_COVERS) {
        return 0;
    }
    for (unsigned i = 0; i < count; ++i) {
        if (((uintptr_t)under[i]->mask & 1u) || under[i]->x0 != under[i]->mx ||
            under[i]->y0 != under[i]->my) {
            return 0;
        }
    }
    mask_pending.source = source;
    mask_pending.serial = g_present_debug[0];
    mask_pending.ownership = mask_ownership;
    mask_pending.x = (int16_t)x;
    mask_pending.y = (int16_t)y;
    mask_pending.width = (uint16_t)width;
    mask_pending.height = (uint16_t)height;
    mask_pending.first = (uint16_t)(obj_tile_end - MASK_TILES + mask_used);
    mask_pending.count = (uint8_t)count;
    mask_pending.valid = 0;
    for (unsigned i = 0; i < count; ++i) {
        const OamInfo *piece = under[i];
        mask_pending.covers[i] =
            (MaskCoverKey){piece->mask, piece->x0, piece->y0, (uint16_t)(piece->x1 - piece->x0),
                           (uint16_t)(piece->y1 - piece->y0)};
    }
    {
        MaskReuseKey *entry = mask_reuse + mask_reuse_hint[mask_used];
        if (!entry->valid || entry->ownership != mask_ownership ||
            mask_pending.serial - entry->serial != 1 || entry->source != source || entry->x != x ||
            entry->y != y || entry->width != width || entry->height != height ||
            entry->first != mask_pending.first || entry->count != count) {
            return 0;
        }
        unsigned i;
        for (i = 0; i < count; ++i) {
            const MaskCoverKey *a = entry->covers + i;
            const MaskCoverKey *b = mask_pending.covers + i;
            if (a->source != b->source || a->x != b->x || a->y != b->y || a->width != b->width ||
                a->height != b->height) {
                break;
            }
        }
        if (i == count) {
            unsigned words = width / 8 * (height / 8) * 8;
            platform_copy32((const void *)(OBJ_TILES + entry->first * 32),
                            mask_staging + mask_used * 8, words);
            entry->serial = mask_pending.serial;
            mask_pending.valid = 1;
            return 1;
        }
    }
    return 0;
}

static __attribute__((noinline)) unsigned mask_finish(unsigned cut, unsigned tiles,
                                                      unsigned original)
{
    if (!cut) {
        return original;
    }
    int reused = mask_pending.source && mask_pending.valid;
    if (mask_pending.source && !mask_pending.valid) {
        unsigned oldest = 0;
        for (unsigned slot = 1; slot < MASK_REUSE_ENTRIES; ++slot) {
            if (!mask_reuse[slot].valid || mask_pending.serial - mask_reuse[slot].serial >
                                               mask_pending.serial - mask_reuse[oldest].serial) {
                oldest = slot;
            }
        }
        mask_pending.valid = 1;
        mask_reuse[oldest] = mask_pending;
        mask_reuse_hint[mask_used] = (uint8_t)oldest;
    }
    unsigned first = obj_tile_end - MASK_TILES + mask_used;
    if (!reused) {
        platform_queue_copy(mask_staging + mask_used * 8, OBJ_TILES + first * 32, tiles * 8);
    }
    mask_used += tiles;
    return first;
}

/* Each byte names one eight-pixel tile word, retaining its mask-slot ownership. */
static inline __attribute__((always_inline)) uint32_t obj_opaque_word_groups(uint32_t row)
{
    row |= row >> 4;
    row |= row >> 2;
    row |= row >> 1;
    return (row & 0x01010101u) * 255u;
}

/* A cover's rows of opacity, relative to the piece it covers; a null `rows` is read
   through cover_line. */
typedef struct ObjCoverRows {
    const uint16_t *rows;
    int16_t dx, dy;
    uint16_t height;
} ObjCoverRows;

enum { MASK_BLOCK = 32 };

/* The covered columns of each row of the 32 by 32 block being masked. */
static __attribute__((section(".iwram.data"), aligned(4))) uint32_t mask_cover_rows[MASK_BLOCK];

/* Add a cover to mask_cover_rows, visiting only the rows it reaches. Its corner is at
   (left, top) in the block, and it is at most 64 pixels wide. */
static __attribute__((section(".work_mask"), target("arm"), noinline, optimize("O2"))) void
work_mask_cover(const ObjCoverRows *cover, int left, int top, int height)
{
    int first = top > 0 ? top : 0;
    int end = top + cover->height < height ? top + cover->height : height;
    const uint16_t *id = cover->rows + (first - top);
    uint32_t *out = mask_cover_rows + first;
    const uint32_t *last = mask_cover_rows + end;

    if (left >= MASK_BLOCK || left <= -2 * MASK_BLOCK) {
        return;
    }
    if (left >= 0) {
        while (out < last) {
            *out++ |= ct_obj_opacity_rows[*id++ * 2u] << left;
        }
    } else if (left > -MASK_BLOCK) {
        while (out < last) {
            const uint32_t *half = ct_obj_opacity_rows + *id++ * 2u;
            *out++ |= half[0] >> -left | half[1] << (MASK_BLOCK + left);
        }
    } else {
        while (out < last) {
            *out++ |= ct_obj_opacity_rows[*id++ * 2u + 1] >> (-left - MASK_BLOCK);
        }
    }
}

static __attribute__((section(".work_mask"), target("arm"), noinline, optimize("O2"))) unsigned
work_mask_source_rows(const uint16_t *src, const OamInfo *const *under, unsigned n, uint32_t *dst,
                      unsigned extent, int x, int y, unsigned w, unsigned h)
{
    unsigned cut = 0;
    unsigned across = w / 8;
    unsigned block_width = w < MASK_BLOCK ? w : MASK_BLOCK;
    unsigned block_height = h < MASK_BLOCK ? h : MASK_BLOCK;
    const uint16_t *source_rows = ct_obj_piece_opacity_rows + ct_obj_piece_opacity_start[extent];
    ObjCoverRows covers[OBJ_MASK_COVERS];

    for (unsigned k = 0; k < n; ++k) {
        const OamInfo *piece = under[k];
        covers[k].rows = piece->extent && !((uintptr_t)piece->mask & 1u) &&
                                 piece->x0 == piece->mx && piece->y0 == piece->my
                             ? ct_obj_piece_opacity_rows + ct_obj_piece_opacity_start[piece->extent]
                             : 0;
        covers[k].dx = (int16_t)(piece->mx - x);
        covers[k].dy = (int16_t)(piece->my - y);
        covers[k].height = (uint16_t)(piece->y1 - piece->my);
    }
    /* The blocks run across, then down. */
    for (unsigned left = 0, top = 0; top < h; left += block_width) {
        if (left == w) {
            left = 0;
            top += block_height;
            if (top == h) {
                break;
            }
        }
        for (unsigned row = 0; row < block_height; ++row) {
            mask_cover_rows[row] = 0;
        }
        for (unsigned k = 0; k < n; ++k) {
            if (covers[k].rows) {
                work_mask_cover(covers + k, covers[k].dx - (int)left, covers[k].dy - (int)top,
                                (int)block_height);
                continue;
            }
            for (unsigned row = 0; row < block_height; ++row) {
                mask_cover_rows[row] |= (uint32_t)cover_line(under[k], y + (int)(top + row),
                                                             x + (int)left, block_width);
            }
        }
        for (unsigned row = 0; row < block_height; ++row) {
            uint32_t cover = mask_cover_rows[row];
            if (!cover) {
                continue;
            }
            cover &= obj_opaque_word_groups(
                ct_obj_opacity_rows[source_rows[top + row] * 2u + left / MASK_BLOCK]);
            if (!cover) {
                continue;
            }
            if (!cut) {
                platform_copy_tiles(src, ct_obj_tile_pool, dst, across * (h / 8));
                cut = 1;
            }
            uint32_t *word = dst + ((top + row) / 8 * across + left / 8) * 8 + row % 8;
            for (; cover; cover >>= 8, word += 8) {
                *word &= ~nibble8[cover & 255u];
            }
        }
    }
    return cut;
}

static __attribute__((noinline)) unsigned mask_source_rows(const uint16_t *src,
                                                           const OamInfo *const *under, unsigned n,
                                                           uint32_t *dst, unsigned extent, int x,
                                                           int y, unsigned w, unsigned h)
{
    platform_work_bank(PLATFORM_WORK_MASK);
    return work_mask_source_rows(src, under, n, dst, extent, x, y, w, h);
}

/* The SNES resolves overlapping OBJs by OAM order alone: an earlier OBJ's
   opaque pixels hide a later one's, even where that earlier OBJ is itself
   behind a BG (the sleeping cover over Crono). The GBA picks the higher
   priority instead, so wherever an earlier OBJ of lower priority overlaps a
   piece, the piece is drawn from a copy of its tiles with exactly those
   pixels cleared; the earlier OBJ and the BGs then decide them as on the
   SNES. `mask`/`src` are zero for non-actor objects; `mask` is described
   at OamInfo, and `src` is the piece's ROM tile IDs (zero while dissolving). */
static inline __attribute__((always_inline)) unsigned
obj_covering_pieces(const OamInfo **under, int x, int y, unsigned width, unsigned height,
                    unsigned priority, unsigned actor)
{
    unsigned count = 0;
    for (unsigned i = 0; i < oam_count && count < OBJ_MASK_COVERS; ++i) {
        const OamInfo *piece = oam_info + i;
        if (piece->actor == actor || !piece->mask || piece->priority <= priority) {
            continue;
        }
        if (piece->x1 <= x || piece->x0 >= x + (int)width || piece->y1 <= y ||
            piece->y0 >= y + (int)height) {
            continue;
        }
        under[count++] = piece;
    }
    return count;
}

/* Mutable dissolve tiles retain their current pixels as the opacity source. */
static inline __attribute__((always_inline)) unsigned
mask_runtime_piece(const uint16_t *source, const void *mask, const OamInfo *const *under,
                   unsigned count, uint32_t *dest, int x, int y, unsigned width, unsigned height)
{
    unsigned cut = 0;
    unsigned across = width / OBJ_TILE_PIXELS;
    for (unsigned tile_y = 0; tile_y < height / OBJ_TILE_PIXELS; ++tile_y) {
        for (unsigned row = 0; row < OBJ_TILE_PIXELS; ++row) {
            uint64_t cover = 0;
            uint32_t line = 0;
            for (unsigned tile_x = 0; tile_x < across; ++tile_x) {
                unsigned at = (tile_y * across + tile_x) * OBJ_TILE_WORDS + row;
                uint32_t word = source
                                    ? ct_obj_tile_pool[source[at >> 3] * OBJ_TILE_WORDS + (at & 7)]
                                    : ((const uint32_t *)((uintptr_t)mask & ~(uintptr_t)1))[at];
                dest[at] = word;
                line |= word;
            }
            if (!line) {
                continue;
            }
            for (unsigned i = 0; i < count; ++i) {
                cover |= cover_line(under[i], y + (int)(tile_y * OBJ_TILE_PIXELS + row), x, width);
            }
            if (!cover) {
                continue;
            }
            for (unsigned tile_x = 0; tile_x < across; ++tile_x) {
                unsigned at = (tile_y * across + tile_x) * OBJ_TILE_WORDS + row;
                unsigned bits = (unsigned)cover & UINT8_MAX;
                cover >>= OBJ_TILE_PIXELS;
                if (bits && dest[at]) {
                    dest[at] &= ~nibble8[bits];
                    cut = 1;
                }
            }
        }
    }
    return cut;
}

/* A piece's tile with the pixels that earlier OBJs of lower priority hide cut out of it.
   Apart from oam_add_piece, whose usual path needs none of this one's stack. */
static __attribute__((noinline)) IWRAM unsigned
oam_cut_piece(int x, int y, unsigned width, unsigned height, unsigned tile, unsigned priority,
              unsigned actor, const void *mask, const uint16_t *source, unsigned extent)
{
    const OamInfo *under[OBJ_MASK_COVERS];
    unsigned count = obj_covering_pieces(under, x, y, width, height, priority, actor);
    unsigned tiles = (width / OBJ_TILE_PIXELS) * (height / OBJ_TILE_PIXELS);
    if (!count || mask_used + tiles > MASK_TILES) {
        return tile;
    }
    uint32_t *dest = mask_staging + mask_used * OBJ_TILE_WORDS;
    unsigned cut;
    if (mask_reuse_rows(source, x, y, width, height, under, count)) {
        cut = 1;
    } else if (extent) {
        cut = mask_source_rows(source, under, count, dest, extent, x, y, width, height);
    } else {
        cut = mask_runtime_piece(source, mask, under, count, dest, x, y, width, height);
    }
    return mask_finish(cut, tiles, tile);
}

static IWRAM void oam_add_piece(int x, int y, unsigned attr, unsigned tile, unsigned priority,
                                unsigned pal, unsigned actor, const void *mask,
                                const uint16_t *source, unsigned extent)
{
    unsigned size = attr & 3;
    unsigned shape = (attr >> 2) & 3;
    unsigned width = obj_w[shape][size];
    unsigned height = obj_h[shape][size];
    if (oam_count >= OAM_LIMIT || x >= CTA_SCREEN_W || y >= CTA_SCREEN_H || x + (int)width <= 0 ||
        y + (int)height <= 0) {
        return;
    }
    if (priority < oam_mask_priority && mask && (source || ((uintptr_t)mask & 1u))) {
        tile = oam_cut_piece(x, y, width, height, tile, priority, actor, mask, source, extent);
    }
    oam_put(x, y, shape, size, width, height, tile, pal, actor, mask, priority, extent);
}

static inline __attribute__((always_inline)) void oam_add(int x, int y, unsigned attr,
                                                          unsigned tile, unsigned priority,
                                                          unsigned pal, unsigned actor,
                                                          const void *mask, const uint16_t *source)
{
    /* Nothing in front cuts a piece that has no mask. */
    if (__builtin_constant_p(mask) && !mask) {
        oam_emit(x, y, attr >> 2 & 3, attr & 3, tile, pal, actor, 0, priority);
        return;
    }
    oam_add_piece(x, y, attr, tile, priority, pal, actor, mask, source, 0);
}

/* Semibold port glyphs stay resident; only OAM positions change per frame.
   CF:E781's digit-row curve retains the original real-time motion. */
enum {
    POPUP_PIXELS = 9,
    POPUP_LIFETIME = 57,
    POPUP_MAX_DIGITS = 5,
    POPUP_MISS_KIND = 1,
    POPUP_HEAL_KIND = 2,
    POPUP_NO_ACTOR = 0xff,
    POPUP_OBJECT_ATTRIBUTE = 8, /* Vertical shape, size 0: 8x16 pixels. */
    POPUP_DAMAGE_PALETTE = FACE_PALETTE,
    POPUP_HEAL_PALETTE = FACE_PALETTE + 1,
    POPUP_INK = 13,
    POPUP_OUTLINE = 15,
};
