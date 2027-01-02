/* The battle effects' background layer: tiles, bands, waves and registers. Part of render.c. */

/* CGADSUB 80 with the sub screen: BG3 shows itself minus the scene behind it (the domes of
   effects 21 and 81). */
static int fx_bg_inverts(const CtBattleProgram *p)
{
    enum { ADD_SUBSCREEN = 2, SUBTRACT_BG3 = 0x84, SCENE = 0x13 };

    return (p->cgwsel & ADD_SUBSCREEN) && (p->cgadsub & SUBTRACT_BG3) == SUBTRACT_BG3 &&
           (p->ts & SCENE);
}

/* Effect sheets are the fight's largest single cost, so a table replaces the pixel
   loop and a quarter of a sheet goes up each frame, 16 frames in all, while a new
   effect's map starts clear. */
enum { FX_SHEET_STEPS = 16, FX_SHEET_CHUNK = 16 };

/* Bit 7-x of a plane byte to the low bit of pixel x's nibble. A constant: built
   in the first effect's frame it cost 64,000 cycles. */
#define FX_SPREAD(b)                                                               \
    ((((b) >> 7) & 1u) | (((b) >> 6) & 1u) << 4 | (((b) >> 5) & 1u) << 8 |         \
     (((b) >> 4) & 1u) << 12 | (((b) >> 3) & 1u) << 16 | (((b) >> 2) & 1u) << 20 | \
     (((b) >> 1) & 1u) << 24 | ((b) & 1u) << 28)
#define FX_SPREAD_REVERSE(b)                                                                  \
    (((b) & 1u) | (((b) >> 1) & 1u) << 4 | (((b) >> 2) & 1u) << 8 | (((b) >> 3) & 1u) << 12 | \
     (((b) >> 4) & 1u) << 16 | (((b) >> 5) & 1u) << 20 | (((b) >> 6) & 1u) << 24 |            \
     (((b) >> 7) & 1u) << 28)
#define FX_SPREAD4(f, b) f(b), f((b) + 1), f((b) + 2), f((b) + 3)
#define FX_SPREAD16(f, b) \
    FX_SPREAD4(f, b), FX_SPREAD4(f, (b) + 4), FX_SPREAD4(f, (b) + 8), FX_SPREAD4(f, (b) + 12)
#define FX_SPREAD64(f, b) \
    FX_SPREAD16(f, b), FX_SPREAD16(f, (b) + 16), FX_SPREAD16(f, (b) + 32), FX_SPREAD16(f, (b) + 48)
#define FX_SPREAD256(f) \
    FX_SPREAD64(f, 0u), FX_SPREAD64(f, 64u), FX_SPREAD64(f, 128u), FX_SPREAD64(f, 192u)
static const uint32_t fx_spread[2][256] = {{FX_SPREAD256(FX_SPREAD)},
                                           {FX_SPREAD256(FX_SPREAD_REVERSE)}};
#undef FX_SPREAD256
#undef FX_SPREAD64
#undef FX_SPREAD16
#undef FX_SPREAD4
#undef FX_SPREAD_REVERSE
#undef FX_SPREAD
static uint8_t fx_sheet_step = FX_SHEET_STEPS;

static __attribute__((noinline, optimize("O2"))) void fx_bg_sheet(const CtBattleProgram *program,
                                                                  unsigned step)
{
    /* CF is word aligned. CD/0FB3 indexes pairs at even, wrapped addresses. */
    typedef uint16_t FxPlanePair __attribute__((may_alias));
    const FxPlanePair *bank = (const FxPlanePair *)ct_battle_bank_cf;
    unsigned sheet = step / 4;
    unsigned first = (step & 3) * FX_SHEET_CHUNK;
    unsigned base = program->layout[1] | ((program->layout[0] >> 6) & 1) << 8;

    if (step == FX_SHEET_STEPS - 1) {
        fx_tint_tile_valid = 0;
    }
    for (unsigned tile = first; tile < first + FX_SHEET_CHUNK; tile++) {
        unsigned address = ((((base + 2 * sheet) & 0x1FF) << 6) + 0x8000 + tile * 2) & 0xFFFF;
        unsigned word = bank[address / 2];
        unsigned source = ((word & 0x1FFF) << 3) & 0xFFFF;
        unsigned kind = word >> 14;
        const uint32_t *spread = fx_spread[kind & 1];
        volatile uint32_t *low = FX_BG_CHARS + (sheet * 64 + tile) * 8;
        volatile uint32_t *high = low + 256 * 8;
        int blank = sheet == 3 && (tile == 46 || tile == 47 || tile == 62 || tile == 63);

        for (unsigned row = 0; row < 8; row++) {
            unsigned source_row = kind & 2 ? 7 - row : row;
            unsigned planes = blank ? 0 : bank[((source + source_row * 2) & 0xFFFF) / 2];
            uint32_t first_plane = spread[planes & 0xFF];
            uint32_t second_plane = spread[planes >> 8];
            uint32_t pixels = first_plane | (second_plane << 1);
            uint32_t filled = first_plane | second_plane;
            low[row] = pixels | (filled * 8u);
            high[row] = pixels | (filled * 12u);
        }
    }
}

/* A block's quadrant as screen words, into `map` (VRAM or a cache slot). Resident ARM,
   shared by the field and stage frames: an effect that shows each block once (Lavos's
   opening tech, Magus's fire explosions) converts one every few frames, and from the
   cartridge the conversion alone took 30,000 cycles (16,000 here). */
static __attribute__((noinline, section(".iwram"), target("arm"))) void
fx_bg_words(volatile uint32_t *map, const uint16_t *entries, unsigned palette_bank)
{
    enum {
        MAP_ENTRIES = 256,
        MAP_COLUMNS = 16,
        SCREEN_ROW_WORDS = 32,
        PAIR_TILE_MASK = 0x00FF00FFu,
        PAIR_NEXT_ROW = 0x00100010u,
        RIGHT_TILE = 0x00010000u,
        ENTRY_FLIP_X = 0x4000,
        ENTRY_FLIP_Y = 0x8000,
        ENTRY_PALETTE = 0x1C00,
        GBA_FLIPS = 0x0C00,
        TILE_CODE_MASK = 0xFF,
        SECOND_TILESET = 256
    };

    unsigned palette_flags = palette_bank << 12;
    for (unsigned i = 0; i < MAP_ENTRIES; i++) {
        unsigned entry = entries[i];
        uint32_t tiles = entry & TILE_CODE_MASK;
        unsigned flags = ((entry >> 4) & GBA_FLIPS) | palette_flags;
        uint32_t row = entry & ENTRY_FLIP_Y ? PAIR_NEXT_ROW : 0;
        volatile uint32_t *at = map + (i / MAP_COLUMNS) * SCREEN_ROW_WORDS + i % MAP_COLUMNS;
        tiles |= tiles << 16;
        tiles += entry & ENTRY_FLIP_X ? 1 : RIGHT_TILE;
        if ((entry & ENTRY_PALETTE) == ENTRY_PALETTE) {
            flags |= SECOND_TILESET;
        }
        flags |= flags << 16;
        /* Each halfword stays below 273: neither lane can carry into the other. */
        at[0] = ((tiles + row) & PAIR_TILE_MASK) | flags;
        at[MAP_COLUMNS] = ((tiles + (row ^ PAIR_NEXT_ROW)) & PAIR_TILE_MASK) | flags;
    }
}

static unsigned fx_bg_palette(void)
{
    return fx_bg_banded ? VIDEO_TINT_BANK : 1;
}

/* All four quadrants as fx_bg_words makes them from 256 empty entries (0x00EE):
   each 16x16 entry's top pair is tiles EE,EF and its bottom pair FE,FF, so every
   map row is 16 words of one and 16 of the other. The first row is filled and
   one DMA copies the map onto itself a row further on: DMA reads each word just
   before writing it, so every row repeats the one before. The conversion from the
   cartridge, and then a fill per half row, each took about 30,000 cycles at every
   effect's start. */
static void fx_bg_clear(unsigned palette_bank)
{
    enum { EMPTY = 0xEE, ROW_WORDS = 32, MAP_WORDS = 4 * 512 };

    uint32_t flags = palette_bank << 12;
    uint32_t top = (EMPTY | flags) | ((EMPTY + 1) | flags) << 16,
             bottom = ((EMPTY + 16) | flags) | ((EMPTY + 17) | flags) << 16;
    volatile uint32_t *map = (volatile uint32_t *)(0x06000000u + FX_BG_SCREEN * 0x800u);
    platform_fill32(top, map, 16);
    platform_fill32(bottom, map + 16, 16);
    platform_copy32((const void *)map, map + ROW_WORDS, MAP_WORDS - ROW_WORDS);
}

/* Decoded blocks, kept as the screen words they become: an effect's animation cycles
   through a few blocks, and a hit is one DMA copy instead of a decode and 512 writes.
   The source entries depend on the program and block; converted words also depend
   on their palette bank and the stage's explosion mask. The
   attract demo's rows hold them; no demo or stream runs during a battle. */
enum { FX_BLOCK_WORDS = 512, FX_BLOCK_SLOTS = RASTER_SCRATCH_BYTES / (FX_BLOCK_WORDS * 4) };

static uint16_t fx_block_key[FX_BLOCK_SLOTS];
static uint8_t fx_block_next, fx_block_valid;

/* The block after one the effect has just shown for the first time is decoded
   ahead, in frames that decode no block, into the scratch past the slots, then
   converted into the next slot: an effect that shows each block once (Lavos's
   opening tech, thirteen blocks) then copies a slot when the block is due instead
   of spending 35,000-48,000 cycles on it that frame. Each frame takes only the rows
   its spare scanlines allow, keeping FX_PREFETCH_TAIL_LINES for the rest of the
   frame (the fade and palette pass and the OAM sort: frames with 30 lines left
   here still present on time). A row is about 2,000 cycles, under 2 lines; the
   conversion is 18,000, 15 lines. A block that falls due first is finished then, as
   without the prefetch. A block decodes to the same entries either way; only when
   the work is done moves. */
enum {
    FX_PREFETCH_NONE = 0xffff,
    FX_PREFETCH_TAIL_LINES = 28,
    // Keep time for the stage projection and its wide HBlank raster.
    FX_PREFETCH_STAGE_TAIL_LINES = 36,
    FX_PREFETCH_ROW_LINES = 2,
    FX_PREFETCH_CONVERT_LINES = 15
};

typedef char
    FxPrefetchFits[(FX_BLOCK_SLOTS * FX_BLOCK_WORDS * 4 + 512) <= RASTER_SCRATCH_BYTES ? 1 : -1];
static CtBlockCursor fx_prefetch_cursor;
static uint16_t fx_prefetch_key = FX_PREFETCH_NONE;
static uint16_t fx_block_staged; /* slots filled ahead and not yet shown */
static uint8_t fx_prefetch_decoded, fx_block_decoded;
static uint8_t fx_block_queued = 0xff; /* the slot VBlank copies this frame */

static uint16_t *fx_prefetch_entries(void)
{
    return (uint16_t *)((uint32_t *)raster_scratch() + FX_BLOCK_SLOTS * FX_BLOCK_WORDS);
}

static void fx_block_cache_begin(void)
{
    unsigned context = 1u | (fx_bg_palette() << 1) |
                       ((stage_on && stage_camera.room == CT_STAGE_MAGUS) ? 64u : 0u);
    if (fx_block_valid != context) {
        memset(fx_block_key, 0xff, sizeof(fx_block_key));
        fx_block_valid = (uint8_t)context;
        fx_block_staged = 0;
        fx_prefetch_key = FX_PREFETCH_NONE;
    }
}

static void fx_prefetch_start(const CtBattleProgram *program, unsigned block)
{
    uint16_t key = (uint16_t)(program->fx << 8 | (block & 255));
    fx_prefetch_key = FX_PREFETCH_NONE;
    if (block > 255) {
        return;
    }
    fx_block_cache_begin();
    for (unsigned slot = 0; slot < FX_BLOCK_SLOTS; ++slot) {
        if (fx_block_key[slot] == key) {
            return;
        }
    }
    if (!battle_program_block_begin(program, block, &fx_prefetch_cursor, fx_prefetch_entries())) {
        return;
    }
    fx_prefetch_key = key;
    fx_prefetch_decoded = 0;
}

/* The Magus fight's fire barrier change (docs/battle-stage.md) shows half its
   explosions: each is a 2x2 group of entries, and scanning in reading order the
   first entry not yet claimed is always some explosion's top-left one. One whose
   top-left (row + column) is odd is cleared. The test depends only on where an
   explosion sits, which its later frames keep, so none flickers between blocks;
   15 of the effect's 29 places stay, spread as before. */
enum { FX_EMPTY_ENTRY = 0x00EE };

static __attribute__((noinline)) void fx_thin_explosions(uint16_t *entries)
{
    uint16_t claimed[16]; /* a bit per column: the stack sits under battle_script_bg3's entries */
    unsigned row, col;
    memset(claimed, 0, sizeof(claimed));
    for (row = 0; row < 16; row++) {
        for (col = 0; col < 16; col++) {
            unsigned at = row * 16 + col, dr, dc;
            if (entries[at] == FX_EMPTY_ENTRY || (claimed[row] >> col & 1)) {
                continue;
            }
            for (dr = 0; dr < 2 && row + dr < 16; dr++) {
                for (dc = 0; dc < 2 && col + dc < 16; dc++) {
                    claimed[row + dr] |= (uint16_t)(1u << (col + dc));
                    if ((row + col) & 1) {
                        entries[at + dr * 16 + dc] = FX_EMPTY_ENTRY;
                    }
                }
            }
        }
    }
}

/* A converted block into the next slot. */
static unsigned fx_block_store(const CtBattleProgram *p, uint16_t key, uint16_t *entries)
{
    uint32_t *slots = (uint32_t *)raster_scratch();
    unsigned k = fx_block_next;
    if (stage_on && stage_camera.room == CT_STAGE_MAGUS && p->fx == BATTLE_FX_FIRE_BARRIER) {
        fx_thin_explosions(entries);
    }
    fx_block_next = (uint8_t)((k + 1) % FX_BLOCK_SLOTS);
    fx_block_staged &= (uint16_t)~(1u << k);
    fx_bg_words(slots + k * FX_BLOCK_WORDS, entries, fx_bg_palette());
    fx_block_key[k] = key;
    return k;
}

/* A menu can replace all four quadrants. Retain their block numbers, not
   copies of the maps or references to slots that prefetch can recycle. */
enum { FX_QUADRANTS = 4, FX_NO_BLOCK = 0xffff };

static uint16_t fx_bg_blocks[FX_QUADRANTS];
static uint8_t fx_bg_restore_pending;

static unsigned fx_bg_block_slot(const CtBattleProgram *p, unsigned block, uint16_t *entries)
{
    uint16_t key = (uint16_t)(p->fx << 8 | (block & 255));
    unsigned k;
    fx_block_cache_begin();
    for (k = 0; k < FX_BLOCK_SLOTS; k++) {
        if (fx_block_key[k] == key) {
            if (fx_block_staged & (1u << k)) {
                fx_block_staged &= (uint16_t)~(1u << k);
                fx_prefetch_start(p, block + 1);
            }
            return k;
        }
    }
    if (key == fx_prefetch_key) {
        /* Due before it was staged: the rest of its rows now. */
        battle_program_block_rows(&fx_prefetch_cursor, fx_prefetch_entries(), 256);
        fx_prefetch_key = FX_PREFETCH_NONE;
        k = fx_block_store(p, key, fx_prefetch_entries());
    } else {
        if (!battle_program_block(p, block, entries)) {
            return FX_NO_BLOCK;
        }
        k = fx_block_store(p, key, entries);
    }
    fx_block_decoded = 1;
    fx_prefetch_start(p, block + 1);
    return k;
}

static void fx_bg_upload(const CtBattleProgram *p, unsigned block, unsigned quadrant,
                         uint16_t *entries)
{
    unsigned slot = fx_bg_block_slot(p, block, entries);
    if (slot == FX_NO_BLOCK) {
        return;
    }
    const uint32_t *words = (const uint32_t *)raster_scratch() + slot * FX_BLOCK_WORDS;
    quadrant &= FX_QUADRANTS - 1;
    volatile void *screen = (volatile void *)(0x06000000u + (FX_BG_SCREEN + quadrant) * 0x800u);
    fx_bg_blocks[quadrant] = (uint16_t)block;
    if (fx_bg_restore_pending) {
        /* Still blank. The next quadrant can evict this slot immediately. */
        platform_copy32(words, screen, FX_BLOCK_WORDS);
    } else {
        /* While playing, the current screen keeps its block until VBlank. */
        platform_queue_copy(words, screen, FX_BLOCK_WORDS);
        fx_block_queued = (uint8_t)slot;
    }
}

/* On return from a full-screen page, rebuild just the sheets and map blocks
   already shown. New block requests stay in the program's own queue. */
static void fx_bg_restore(const CtBattleProgram *p, uint16_t *entries)
{
    if (fx_bg_clear_pending) {
        return;
    }
    if (ct_battle_fx_bg3_sheets[p->fx / 8] & (1u << (p->fx & 7))) {
        for (unsigned step = 0; step < fx_sheet_step; ++step) {
            fx_bg_sheet(p, step);
        }
    }
    fx_bg_clear(fx_bg_palette());
    for (unsigned q = 0; q < FX_QUADRANTS; ++q) {
        if (fx_bg_blocks[q] != FX_NO_BLOCK) {
            fx_bg_upload(p, fx_bg_blocks[q], q, entries);
        }
    }
}

/* One step of the block decoded ahead, in a field or stage frame that decoded no
   block. The slot VBlank copies from this frame is never the one converted into. A cartridge call:
   inlined, it grew render_frame's IWRAM bank past the window. */
static __attribute__((noinline)) void fx_bg_prefetch(const WorldState *w)
{
    const CtBattleProgram *p = &w->battle.script.program;
    unsigned tail = stage_on ? FX_PREFETCH_STAGE_TAIL_LINES : FX_PREFETCH_TAIL_LINES;
    unsigned k, left, decoded = fx_block_decoded, queued = fx_block_queued;
    fx_block_decoded = 0;
    fx_block_queued = 0xff;
    if (decoded || fx_prefetch_key == FX_PREFETCH_NONE) {
        return;
    }
    if (fx_bg_key != p->fx || (fx_prefetch_key >> 8) != p->fx) {
        fx_prefetch_key = FX_PREFETCH_NONE;
        return;
    }
    left = platform_lines_left();
    if (!fx_prefetch_decoded) {
        if (left < tail + FX_PREFETCH_ROW_LINES) {
            return;
        }
        fx_prefetch_decoded = (uint8_t)battle_program_block_rows(
            &fx_prefetch_cursor, fx_prefetch_entries(), (left - tail) / FX_PREFETCH_ROW_LINES);
        if (!fx_prefetch_decoded) {
            return;
        }
        left = platform_lines_left();
    }
    if (fx_block_next == queued || left < tail + FX_PREFETCH_CONVERT_LINES) {
        return;
    }
    k = fx_block_store(p, fx_prefetch_key, fx_prefetch_entries());
    fx_block_staged |= (uint16_t)(1u << k);
    fx_prefetch_key = FX_PREFETCH_NONE;
}

/* The scratch past the block being decoded. */
AudioReservePage *render_battle_audio_pages(void)
{
    enum { PAGES_WORD = FX_BLOCK_SLOTS * FX_BLOCK_WORDS + 256 / 2 };

    _Static_assert(PAGES_WORD * sizeof(uint32_t) + AUDIO_RESERVE_PAGES * sizeof(AudioReservePage) <=
                       RASTER_SCRATCH_BYTES,
                   "The battle scratch holds the reserve's pages");
    return (AudioReservePage *)(void *)((uint32_t *)raster_scratch() + PAGES_WORD);
}

/* The scratch is the demo's again outside battles. */
void render_battle_scratch_release(void)
{
    fx_block_valid = 0;
    fx_prefetch_key = FX_PREFETCH_NONE;
    fx_block_decoded = 0;
    fx_block_queued = 0xff;
}

/* Give CGRAM 25-31 back to the room, whose own lights and fogs use them. */
static void fx_bg_room_colours(const WorldState *w)
{
    int restore = fx_bg_colours_loaded && !fx_bg_banded && video;

    fx_bg_colours_loaded = 0;
    if (restore) {
        palette_rows_copy(palette + 24, video->palette_rows, 24, 8);
        palette_dirty = 1;
        background_palette(w); /* The room's scripts and cycles may have moved them on. */
    }
}

static __attribute__((noinline)) void battle_script_bg3(WorldState *w)
{
    CtBattleProgram *p = &w->battle.script.program;
    unsigned i;
    uint16_t entries[256], key;
    if (!(w->battle.phase && w->battle.action && w->battle.choreographed == 2 &&
          w->battle.script.on && p->bg3)) {
        if (fx_bg_key != 0xffff) {
            fx_bg_room_colours(w);
            if (fx_bg_banded && video) {
                palette_rows_copy(palette + VIDEO_TINT_FIRST, video->palette_rows, VIDEO_TINT_FIRST,
                                  8);
                palette_dirty = 1;
            }
            fx_bg_key = 0xffff;
            fx_bg_banded = 0;
            fx_bg_clear_pending = 0;
            fx_bg_restore_pending = 0;
            fx_lights_kept = 0;
            fx_river_palette(w, 0);
        }
        return;
    }
    /* A new effect: another program, or the same one begun again (the script's frame
       count restarts). The battle's revision is no guide: menus and gauges move it. */
    key = p->fx;
    int starting = fx_bg_key != key || w->battle.script.frames < fx_bg_frames;
    if (starting) {
        if (!stage_on) {
            fx_bg_room_colours(w);
        }
        fx_bg_key = key;
        memset(fx_bg_blocks, 0xff, sizeof(fx_bg_blocks));
        fx_lights_kept = (uint8_t)fx_lights_keep(p);
        fx_bg_banded = p->band_table || fx_lights_kept;
        /* D1:6240's programs start with BG3 off. Tint-only programs never
           enable it with 9D, so their unused graphics need no conversion. */
        fx_sheet_step = ct_battle_fx_bg3_sheets[key / 8] & (1u << (key & 7)) ? 0 : FX_SHEET_STEPS;
        fx_bg_clear_pending = 1;
    } else if (fx_bg_restore_pending) {
        fx_bg_restore(p, entries);
    }
    if (starting || fx_bg_restore_pending) {
        fx_river_palette(w, 1);
        /* Banded effects without palette IDs use the room's own colours. */
        if (fx_bg_banded) {
            memcpy(palette + VIDEO_TINT_FIRST, palette + 24, 16);
            palette_dirty = 1;
        }
        fx_bg_serial = (uint8_t)(p->bg3_serial - 1);
    }
    fx_bg_restore_pending = 0;
    fx_bg_frames = w->battle.script.frames;

    /* CD/0E9D leaves time before the sheets are visible. Use that lead
       for the first clear and sheet chunk when the frame is busy: the frame that
       resolves a tech and draws its name has no 25 scanlines to spare for them, and
       the stage's frame still has its camera raster and its fighters' sizes to do. */
    enum { FX_STARTUP_SCANLINES = 72 };

    if (fx_bg_clear_pending && (w->battle.script.lead <= FX_SHEET_STEPS || p->upload_count ||
                                (p->layers & 4) || platform_lines_left() >= FX_STARTUP_SCANLINES)) {
        fx_bg_clear(fx_bg_palette());
        fx_bg_clear_pending = 0;
    }
    if (!fx_bg_clear_pending && fx_sheet_step < FX_SHEET_STEPS) {
        fx_bg_sheet(p, fx_sheet_step++);
        /* Block zero can use the idle decoder before the first request.
           The upload's actual block ID and quadrant still come from the program. */
        if (fx_sheet_step == FX_SHEET_STEPS && !stage_on && !p->block_new) {
            fx_prefetch_start(p, 0);
        }
    }
    /* One map block a frame; the program queues them faster than that only rarely. */
    if (p->upload_count) {
        fx_bg_upload(p, p->upload_block[0], p->upload_quadrant[0], entries);
        for (i = 1; i < p->upload_count; i++) {
            p->upload_block[i - 1] = p->upload_block[i];
            p->upload_quadrant[i - 1] = p->upload_quadrant[i];
        }
        --p->upload_count;
    }
    /* CD/1004: CGRAM 25-27, 29-31. Every program loads them at its start; here only a
       picture on screen has them, since the room's lights and fogs use them until then
       and again after it (room_bg3_shown). */
    if (!stage_on && !fx_bg_visible(w)) {
        fx_bg_room_colours(w);
        fx_bg_serial = (uint8_t)(p->bg3_serial - 1);
    } else if (fx_bg_serial != p->bg3_serial) {
        fx_bg_serial = p->bg3_serial;
        fx_bg_colours_loaded = 1;
        unsigned base = fx_bg_banded ? VIDEO_TINT_FIRST : 24;
        for (i = 0; i < 3; ++i) {
            if (p->pal_id[0] != 0xff) {
                palette[base + 1 + i] = p->bg3_colours[i];
            }
            if (p->pal_id[1] != 0xff) {
                palette[base + 5 + i] = p->bg3_colours[3 + i];
            }
        }
        palette_dirty = 1;
    }
}

/* BG3's colours under the bands. Entries 0 and 4 are its transparent index, never shown:
   black there, like the effects' own, needs no arithmetic. */
static void fx_band_colours(uint16_t *to, const uint16_t *base)
{
    memcpy(to, base, VIDEO_TINT_COLOURS * sizeof(*to));
    to[0] = to[4] = 0;
}

/* A page of band rows, the first of them band `first`'s. A channel's ramp falls as it rose,
   so of two bands alike only one is expanded, and after a whole turn the rows repeat. */
static void fx_band_rows(uint32_t *rows, unsigned first, const uint16_t *base)
{
    enum { ROW_WORDS = VIDEO_TINT_COLOURS / 2, LAST_STEP = CT_PROGRAM_RAMP_BANDS_PER_CHANNEL - 1 };

    unsigned band = first, step = first % CT_PROGRAM_RAMP_BANDS_PER_CHANNEL;

    for (unsigned line = 0; line < CT_PROGRAM_RAMP_BANDS; ++line) {
        uint32_t *row = rows + line * ROW_WORDS;
        int alike = (int)line + LAST_STEP - 2 * (int)step;

        if (alike < 0) {
            alike += CT_PROGRAM_RAMP_BANDS;
        }
        if (alike < (int)line) {
            for (unsigned word = 0; word < ROW_WORDS; ++word) {
                row[word] = rows[(unsigned)alike * ROW_WORDS + word];
            }
        } else {
            platform_palette_raster_row(row, battle_program_band_tint(band), base);
        }
        if (++band == CT_PROGRAM_RAMP_BANDS) {
            band = 0;
        }
        if (++step == CT_PROGRAM_RAMP_BANDS_PER_CHANNEL) {
            step = 0;
        }
    }
    memcpy(rows + CT_PROGRAM_RAMP_BANDS * ROW_WORDS, rows,
           (VIDEO_RASTER_LINES - CT_PROGRAM_RAMP_BANDS) * ROW_WORDS * sizeof(*rows));
}

/* The band raster's page: each line's row is BG3's eight colours plus its band's
   COLDATA. Between frames the table only rotates and the camera only moves, so
   the rows the last page already holds are copied, shifted, and only the lines
   that come into view are expanded again (expanding all 161 cost about 110,000
   cycles a frame). With a register raster on DMA0 the HBlank interrupt reads the
   rows as a ring instead (platform_palette_ring_publish): the 96 band rows are
   expanded once for BG3's colours and each frame only names line 0's band. */
static int fx_band_ring(unsigned band)
{
    static const uint32_t *ring;
    static unsigned ring_fill;
    static uint16_t ring_base[VIDEO_TINT_COLOURS];
    const uint16_t *base = faded + VIDEO_TINT_FIRST;
    int same = ring && ring_fill == platform_palette_raster_fills();
    if (!g_video.raster || !g_video.raster_width) {
        ring = 0;
        return 0;
    }
    /* Entries 0 and 4 are BG3's transparent index: never shown, never compared. */
    for (unsigned colour = 1; colour < VIDEO_TINT_COLOURS && same; ++colour) {
        same = colour == 4 || ring_base[colour] == base[colour];
    }
    if (!same) {
        uint32_t *rows = platform_palette_raster_begin();
        fx_band_colours(ring_base, base);
        fx_band_rows(rows, 0, ring_base);
        ring = rows;
        ring_fill = platform_palette_raster_fills();
    }
    platform_palette_ring_publish(ring, CT_PROGRAM_RAMP_BANDS, band);
    return 1;
}

static void fx_band_page(unsigned top, const CtBattleProgram *program)
{
    enum { ROW_WORDS = VIDEO_TINT_COLOURS / 2, HALF_TURN = CT_PROGRAM_RAMP_BANDS / 2 };

    static const uint32_t *last_page;
    static unsigned last_band, last_fill;
    static uint16_t last_base[VIDEO_TINT_COLOURS];
    const uint16_t *base = faded + VIDEO_TINT_FIRST;
    unsigned band = battle_program_band(program, top);
    if (fx_band_ring(band)) {
        last_page = 0;
        return;
    }
    int shift = 0, reuse = last_page && last_fill == platform_palette_raster_fills();
    uint32_t *page = platform_palette_raster_begin();
    reuse = reuse && page != last_page;
    /* Entries 0 and 4 are BG3's transparent index: never shown, never compared. */
    for (unsigned colour = 1; colour < VIDEO_TINT_COLOURS && reuse; ++colour) {
        reuse = colour == 4 || last_base[colour] == base[colour];
    }
    if (reuse) {
        int turned = (int)((band + CT_PROGRAM_RAMP_BANDS - last_band) % CT_PROGRAM_RAMP_BANDS);
        if (turned > HALF_TURN) {
            turned -= CT_PROGRAM_RAMP_BANDS;
        }
        shift = turned;
    }
    if (!reuse) {
        fx_band_colours(last_base, base);
        fx_band_rows(page, band, last_base);
    }
    /* The rows the last page already holds are one run, moved by the turn. */
    int first_kept = shift < 0 ? -shift : 0;
    int last_kept = shift > 0 ? VIDEO_RASTER_LINES - shift : VIDEO_RASTER_LINES;
    if (reuse) {
        memcpy(page + first_kept * ROW_WORDS, last_page + (first_kept + shift) * ROW_WORDS,
               (unsigned)(last_kept - first_kept) * ROW_WORDS * sizeof(*page));
    }
    for (int line = 0; line < VIDEO_RASTER_LINES; ++line) {
        if (line == first_kept) {
            line = last_kept;
            if (line >= VIDEO_RASTER_LINES) {
                break;
            }
        }
        platform_palette_raster_row(
            page + line * ROW_WORDS,
            battle_program_band_tint((band + (unsigned)line) % CT_PROGRAM_RAMP_BANDS), last_base);
    }
    last_page = page;
    last_fill = platform_palette_raster_fills();
    last_band = band;
    platform_palette_raster_publish(page);
}

static void fx_bg_ramp(const WorldState *w)
{
    const CtBattleProgram *program = &w->battle.script.program;
    /* CD/2D4A writes BG3's colour-math enable into the HDMA table itself. */
    if (fx_bg_host == 0xff || !program->band_table ||
        program->ramp_phase >= CT_PROGRAM_RAMP_BANDS) {
        return;
    }
    int top = w->camera_y - w->battle.arena_y - 1;
    if (top < 0) {
        top = 0;
    }
    fx_band_page((unsigned)top, program);
    g_video.bldcnt &= (uint16_t)~(1u << fx_bg_host);
}

/* Op 8F's wave on the effect's BG3 (CD/0800): SNES line y shows BG3 moved by entry
   y % n of the n-entry table, as 7E:C8EE's HDMA reads it in runs of n lines. The host
   layer streams the same table at HBlank, starting from the SNES line
   at the top of the view, as the windows do. A stage puts the motion in its own line stream
   (fx_bg_stage_lines) and comes here only when an effect's windows hold the stream that is
   left; BG1/BG2 waves (effect 0) are not drawn, as a field layer can hold cells of both
   planes. */
static int8_t fx_wave_pages[2][CT_PROGRAM_WAVE_LONG];

static int fx_bg_waves(const CtBattleProgram *program)
{
    return program->wave_entries && (program->wave_layers & CT_PROGRAM_WAVE_BG3);
}

/* The stages whose line stream runs from BG2CNT, so it restates BG0's scroll on every line. */
static int stage_restates_bg0(void)
{
    return stage_camera.room != CT_STAGE_ECLIPSE && stage_camera.room != CT_STAGE_LAVOS_CORE;
}

/* Whether the effect moves BG3 line by line on a stage: op 8F's wave, op E7's split or HDMA
   mode 0A's table. */
static __attribute__((noinline)) int fx_bg_stage_moves(const WorldState *w)
{
    const CtBattleProgram *program = &w->battle.script.program;

    return fx_bg_host == 0 && w->battle.script.on &&
           (fx_bg_waves(program) || program->raster_mode == CT_PROGRAM_LINE_SCROLL);
}

/* HDMA mode 0A's table as the host layer's scroll words, `stride` words apart, for the view's
   lines from `first` up to `end`. */
static __attribute__((noinline, optimize("O2"))) void
fx_bg_table_lines(const WorldState *w, uint32_t *line, unsigned stride, int first, int end)
{
    const int16_t (*table)[2] = battle_layer_lines(&w->battle.script.program);
    int left = w->camera_x - w->battle.arena_x - (stage_on ? stage_effect_dx : 0);
    int top = w->camera_y - w->battle.arena_y - (stage_on ? stage_effect_dy : 0);

    for (int y = first; y < end; ++y, line += stride) {
        int source = y + top;
        source = source < 0                          ? 0
                 : source >= CT_PROGRAM_SCROLL_LINES ? CT_PROGRAM_SCROLL_LINES - 1
                                                     : source;
        *line = (uint32_t)((table[source][0] + left) & 511) |
                (uint32_t)((table[source][1] + top) & 511) << 16;
    }
}

/* The effect's line motion on a stage, in the same form: view line 0's word to `line0`, the
   others `stride` words apart from `line`. The SNES line a view line shows follows the
   effect's place on the stage. */
static __attribute__((noinline, optimize("O2"))) void
fx_bg_stage_lines(const WorldState *w, uint32_t *line0, uint32_t *line, unsigned stride)
{
    const CtBattleProgram *program = &w->battle.script.program;

    if (!fx_bg_waves(program)) {
        fx_bg_table_lines(w, line0, 1, 0, 1);
        fx_bg_table_lines(w, line, stride, 1, VIDEO_RASTER_LINES);
        return;
    }
    int8_t *wave = fx_wave_pages[0];
    const int top = w->camera_y - w->battle.arena_y - stage_effect_dy;
    const uint32_t down = (uint32_t)g_video.scroll[0][1] << 16;
    const unsigned across = g_video.scroll[0][0], mask = program->wave_entries - 1u;
    battle_program_fill_wave(program, wave);
    *line0 = down | ((across + (unsigned)wave[(unsigned)top & mask]) & 511u);
    for (int y = 1; y < VIDEO_RASTER_LINES; ++y, line += stride) {
        *line = down | ((across + (unsigned)wave[(unsigned)(top + y) & mask]) & 511u);
    }
}

static __attribute__((noinline)) void fx_bg_wave(const WorldState *w)
{
    const CtBattleProgram *program = &w->battle.script.program;
    static unsigned page;
    if (fx_bg_host == 0xff || !fx_bg_waves(program) ||
        (stage_on && (stage_restates_bg0() || g_video.window_lines_word))) {
        return;
    }
    page ^= 1;
    int8_t *wave = fx_wave_pages[page];
    battle_program_fill_wave(program, wave);
    int top = w->camera_y - w->battle.arena_y - (stage_on ? stage_effect_dy : 0);
    platform_scroll_wave_publish(fx_bg_host, g_video.scroll[fx_bg_host][0], wave,
                                 program->wave_entries - 1u, (unsigned)top);
}

/* While BG3 shows: the arena's front layer takes it, and BG3's colour
   addition (CGWSEL $02 + CGADSUB bit 2, half with bit 6) is GBA alpha
   blending onto everything behind it. */
/* Whether BG3's pixels add to the arena: BG3 is itself a math target adding the sub
   screen, or BG3 is on the sub screen (TS bit 2) that CGWSEL adds to lit BG1/BG2 (X Strike,
   effect 46: TS 04, CGWSEL 02, CGADSUB 03). In the second form BG3 on the main screen
   sits behind the arena, so the SNES shows arena + BG3; GBA alpha 16/16 with BG3 as the
   first target is the same saturating sum. Subtraction has no alpha form. */
static inline int fx_bg_added(const CtBattleProgram *p)
{
    if (!(p->cgwsel & 2)) {
        return 0;
    }
    if (p->cgadsub & 4) {
        return 1;
    }
    return fx_bg_on_subscreen(p);
}

/* This fight's Magus casts its spells from himself: while an effect's own centre is on
   him (a ring drawn about his feet, a half-plane fan, which turns about (80,70), his place
   in the arena, or a 3-D object's triangle with its origin there, as Dark Matter's), its
   windows and BG3 are moved so that centre is the middle of his sprite as the stage draws
   it this frame, not where the flat arena would put him. Effects centred on the
   party keep their target's shift even when the target stands close to Magus. */
static __attribute__((noinline)) void stage_boss_anchor(const WorldState *w)
{
    const CtBattle *b = &w->battle;
    const CtBattleProgram *p = &b->script.program;
    int ax, ay, bx, by, k, found = 0, x0 = 0x7fff, x1 = -0x7fff,
                           y0 = 0x7fff;         /* x0/x1: only whether he is drawn */
    int struck = 0, struck_x = 0, struck_y = 0; /* the member his tech strikes, in arena pixels */
    if (!stage_on || !stage_boss_on || !b->action || b->actor >= BATTLE_UNITS ||
        b->units[b->actor].id != 0xF9) {
        return;
    }
    if (!(b->choreographed == 2 && b->script.on)) {
        return;
    }
    /* Shadow barrier keeps its dome centered on the marked party member. */
    if (p->fx == STAGE_SHADOW_FX) {
        return;
    }
    bx = stage_boss_x - b->arena_x;
    by = stage_boss_y - b->arena_y;
    {
        int target = b->script.role[3];
        if (target >= 0 && target < 3 && b->units[target].present &&
            b->units[target].actor < w->events.actor_count) {
            const EventActor *t = w->events.actors + b->units[target].actor;
            struck_x = t->x - b->arena_x;
            struck_y = t->y - b->arena_y;
            struck = 1;
        }
    }
    for (k = 0; k < 2 && !found; k++) {
        int r = p->regs[k] & 0x7F, cx = p->regs[2 + k], cy = p->regs[4 + k];
        if (r && (p->shape_kind[k] & 0x7F) <= 5 && cx - bx <= 40 && bx - cx <= 40 &&
            cy - by <= 40 && by - cy <= 40) {
            /* Nearer the struck member than Magus: the member's shape. */
            int to_boss = (cx > bx ? cx - bx : bx - cx) + (cy > by ? cy - by : by - cy);
            int to_struck = (cx > struck_x ? cx - struck_x : struck_x - cx) +
                            (cy > struck_y ? cy - struck_y : struck_y - cy);
            if (struck && to_struck < to_boss) {
                return;
            }
            ax = cx;
            ay = cy;
            found = 1;
        }
    }
    if (!found && p->radial) {
        ax = 0x80;
        ay = 0x70;
        found = 1;
    }
    if (!found && p->model) { /* a 3-D object's triangle (Dark Matter): its origin, $CAD4/$CAD6 */
        int cx = p->obj3d[p->model - 1], cy = p->obj3d[2 + p->model - 1];
        if (cx - bx <= 40 && bx - cx <= 40 && cy - by <= 40 && by - cy <= 40) {
            ax = cx;
            ay = cy;
            found = 1;
        }
    }
    if (!found) {
        return;
    }
    for (k = 0; k < (int)oam_count; k++) {
        if (oam_info[k].actor == stage_boss_actor) {
            if (oam_info[k].x0 < x0) {
                x0 = oam_info[k].x0;
            }
            if (oam_info[k].x1 > x1) {
                x1 = oam_info[k].x1;
            }
            if (oam_info[k].y0 < y0) {
                y0 = oam_info[k].y0;
            }
        }
    }
    if (x0 > x1) {
        return;
    }
    { /* His OBJs stand unscaled on his feet here; the stage scales them about the feet. */
        const StagePoint *f = stage_point(stage_boss_x, stage_boss_y);
        int mx = f->sx,
            my = f->sy - (f->sy - y0) * stage_size_scale(f->size) /
                             512; /* his feet are his body's middle; the cape widens the box */
        stage_effect_dx = (int16_t)(mx - ax + (w->camera_x - b->arena_x));
        stage_effect_dy = (int16_t)(my - ay + (w->camera_y - b->arena_y));
    }
}

/* The highest GBA layer that neither the field nor the tint uses, or FX_NO_LAYER.
   With up to three field layers the tint takes layer 3 (fx_tint_layer_place). */
static unsigned fx_bg_free_layer(void)
{
    unsigned layer = FX_FIELD_LAYERS - 1;
    if (fx_tint_layer && fx_tint_index == layer) {
        --layer;
    }
    return layer >= layer_count ? layer : FX_NO_LAYER;
}

static __attribute__((noinline)) void fx_bg_registers(const WorldState *w)
{
    const CtBattleProgram *p = &w->battle.script.program;
    unsigned i, host;
    stage_boss_anchor(w); /* before the BG3 scroll and the windows read the shift */
    if (!fx_bg_visible(w)) {
        fx_bg_host = 0xff;
        return;
    }
    if (stage_on) {
        host = 0;
    } else if (fx_bg_free_layer() != FX_NO_LAYER) {
        host = fx_bg_free_layer();
    } else if (fx_bg_host < layer_count) {
        host = fx_bg_host;
    } else {
        host = fx_loan_choose(fx_tint_layer ? fx_tint_index : FX_NO_LAYER,
                              fx_loan_receiver_shown(FX_LOAN_TINT));
    }
    fx_bg_host = (uint8_t)host;
    unsigned priority = fx_bg_behind(w) ? 3 : 0;
    if (!priority) {
        for (i = 0; i < layer_count; i++) {
            if (i != host && (g_video.bgcnt[i] & 3) < 3) {
                ++g_video.bgcnt[i]; /* behind it, with the actors */
            }
        }
    }
    g_video.bgcnt[host] = (uint16_t)(priority | (2 << 2) | (FX_BG_SCREEN << 8) | (3u << 14));
    g_video.dispcnt |= (uint16_t)(0x100u << host);
    g_video.scroll[host][0] = (uint16_t)((battle_program_bg3_x(p) + w->camera_x -
                                          w->battle.arena_x - (stage_on ? stage_effect_dx : 0)) &
                                         511);
    g_video.scroll[host][1] = (uint16_t)((battle_program_bg3_y(p) + w->camera_y -
                                          w->battle.arena_y - (stage_on ? stage_effect_dy : 0)) &
                                         511);
    if (fx_bg_added(p)) {
        g_video.bldcnt = (uint16_t)((1u << host) | 0x40 | ((0x3Fu & ~(1u << host)) << 8));
        g_video.bldalpha = (uint16_t)((p->cgadsub & 0x40) ? 0x0808 : 0x1010);
        /* The stage keeps the half blend: its dome is a pale light over the room. */
        if (!stage_on && fx_bg_inverts(p)) {
            g_video.bldalpha = 16; /* fx_invert_colours holds the whole result */
        }
    }
    /* CD/2D4A's bands are BG3's colour math, added to its colours line by line
       (fx_bg_ramp); the host draws them as they are, blended with nothing. Cleared
       here, before the window raster takes BLDCNT. */
    if (p->band_table && p->ramp_phase < CT_PROGRAM_RAMP_BANDS) {
        g_video.bldcnt &= (uint16_t)~((1u << host) | (1u << (host + 8)));
    }
}

/* fx_sprite_glow: BG3 blended onto the OBJ layer inside an OBJ window, which
   fx_math_objects cuts to the lit units' sprites. Elsewhere BG3 shows only if the
   program has it on the main screen. */
static __attribute__((noinline)) void fx_glow_registers(const WorldState *w)
{
    enum {
        LAYERS = 0x1F,
        BLEND = 0x20,
        ALPHA = 0x40,
        SECOND_OBJ = 0x1000,
        OBJ_WINDOW = 0x8000,
        ANY_WINDOW = 0xE000
    };

    if (fx_bg_host == 0xff || !fx_sprite_glow(w)) {
        return;
    }
    unsigned bg3 = 1u << fx_bg_host;
    unsigned outside = w->battle.script.program.layers & 4 ? LAYERS : LAYERS & ~bg3;
    if (!(g_video.dispcnt & ANY_WINDOW)) {
        g_video.winout = (uint16_t)(outside | (LAYERS | BLEND) << 8);
    }
    g_video.dispcnt |= OBJ_WINDOW;
    g_video.bldcnt = (uint16_t)(bg3 | ALPHA | SECOND_OBJ);
    g_video.bldalpha = 0x1010;
    g_video.bldy = 0;
}
