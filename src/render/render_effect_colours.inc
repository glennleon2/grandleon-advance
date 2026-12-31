/* Colour math, fades and flashes of the battle effects. Part of render.c. */

/* The three five-bit channels and both arithmetic flags. */
static uint32_t fx_tint_key(void)
{
    return fx_tint.r | (uint32_t)fx_tint.g << 5 | (uint32_t)fx_tint.b << 10 |
           (uint32_t)fx_tint.subtract << 15 | (uint32_t)fx_tint.half << 16;
}

/* The fit follows the palette and the source rings' scene, layout, revision and bounds.
   Borrowed physical maps can change at VBlank, so they are checked every frame. */
static __attribute__((noinline)) void fx_tint_blend_fit(void)
{
    static struct {
        uint16_t palette[256];
        int16_t bounds[4][4];
        const CtGbaScene *video;
        const CtGbaBg *layers;
        uint32_t tint, revision, load_serial;
        uint8_t count, map_mask, valid;
    } fitted;
    unsigned rows = 0, i;
    uint32_t tint = fx_tint_key();
    int same = fitted.valid && fitted.tint == tint && fitted.video == video &&
               fitted.layers == field_layers && fitted.revision == drawn_revision &&
               fitted.load_serial == field_load_serial && fitted.count == layer_count &&
               fitted.map_mask == fx_field_map_mask && !fx_field_map_mask;

    for (i = 0; same && i < layer_count; ++i) {
        same = fitted.bounds[i][0] == drawn_x0[i] && fitted.bounds[i][1] == drawn_y0[i] &&
               fitted.bounds[i][2] == drawn_x1[i] && fitted.bounds[i][3] == drawn_y1[i];
    }
    if (same &&
        (!fx_tint.subtract || field_rgb_same(fitted.palette, palette, sizeof(fitted.palette)))) {
        return;
    }
    if (fx_tint.subtract) {
        for (i = 0; i < layer_count; i++) {
            rows |= field_ring_palettes(i);
        }
        memcpy(fitted.palette, palette, sizeof(fitted.palette));
    }
    color_tint_layer(&fx_tint_blend, &fx_tint, palette, rows);
    for (i = 0; i < layer_count; ++i) {
        fitted.bounds[i][0] = drawn_x0[i];
        fitted.bounds[i][1] = drawn_y0[i];
        fitted.bounds[i][2] = drawn_x1[i];
        fitted.bounds[i][3] = drawn_y1[i];
    }
    fitted.tint = tint;
    fitted.video = video;
    fitted.layers = field_layers;
    fitted.revision = drawn_revision;
    fitted.load_serial = field_load_serial;
    fitted.count = (uint8_t)layer_count;
    fitted.map_mask = fx_field_map_mask;
    fitted.valid = 1;
}

/* Whether the backdrop shows on screen: a screen cell with a corner where no
   field layer has a tile. Transparent pixels inside tiles are not counted. Checked
   again only when the room, a ring or a scroll changes. */
static __attribute__((noinline)) int field_backdrop_shows(const WorldState *w)
{
    static struct {
        int scroll[FX_FIELD_LAYERS][2];
        const CtGbaBg *layers;
        uint32_t revision, load_serial;
        uint8_t shows;
    } checked;
    static const uint8_t corners[4][2] = {{0, 0}, {7, 0}, {0, 7}, {7, 7}};
    const volatile uint16_t *maps[FX_FIELD_LAYERS];
    unsigned i;
    int same = checked.layers == field_layers && checked.revision == drawn_revision &&
               checked.load_serial == field_load_serial;
    /* Equal hardware scrolls can be a whole ring apart in the source map. */
    for (i = 0; i < layer_count; i++) {
        for (unsigned axis = 0; axis < 2; ++axis) {
            int position = background_position(w, i, axis);
            if (checked.scroll[i][axis] != position) {
                checked.scroll[i][axis] = position;
                same = 0;
            }
        }
    }
    if (same) {
        return checked.shows;
    }
    checked.layers = field_layers;
    checked.revision = drawn_revision;
    checked.load_serial = field_load_serial;
    for (i = 0; i < layer_count; ++i) {
        maps[i] = field_screen(i);
    }
    int shows = 0;
    for (int y = 0; y < 160 && !shows; y += 8) {
        for (int x = 0; x < 240 && !shows; x += 8) {
            for (unsigned c = 0; c < 4 && !shows; c++) {
                unsigned covered = 0;
                for (i = 0; i < layer_count && !covered; i++) {
                    unsigned column = (x + corners[c][0] + checked.scroll[i][0]) & 255;
                    unsigned row = (y + corners[c][1] + checked.scroll[i][1]) & 255;
                    covered = maps[i][(row >> 3) * 32 + (column >> 3)] & 0x3ff;
                }
                shows = !covered;
            }
        }
    }
    checked.shows = (uint8_t)shows;
    return shows;
}

/* A four-layer room lends a layer to the tint only where the lent cells keep their
   place exactly (a receiver of the same priority and scroll). */
static int field_tint_loan_exact(void)
{
    int exact = 0;
    fx_layer_cells();
    unsigned host = fx_loan_pick(fx_bg_host, fx_loan_receiver_shown(FX_LOAN_BG3));
    unsigned receiver =
        fx_loan_receiver(host, fx_bg_host, fx_loan_receiver_shown(FX_LOAN_BG3), 0, &exact);
    return receiver != FX_NO_LAYER && exact;
}

/* FE quads and FF97/98 circles clip a fixed colour to a window. With no sub
   screen, the SNES adds COLDATA to every targeted pixel inside it. A solid tint
   layer blended 16/16 inside the window is exact per channel when every field
   layer is a math target and the backdrop is either one too or hidden. It costs
   no tile work as the window moves, where the 8bpp path (field_rgb.inc) rebuilds
   the window's edge cells every frame. A subtraction takes the layer only once the
   exact paths have failed for its colour (field_tint_fallback_key), with the fitted
   blend of color_tint_layer instead of BLDY. Sets fx_tint. */
static __attribute__((noinline)) int field_tint_layer_wanted(const WorldState *w)
{
    const uint8_t *s = w->events.system;
    unsigned fixed = s[0x121], amount = fixed & 31, math = s[0xbe0], i, k;
    if (w->battle.phase || !(s[0xbdb] & 0x20) || s[0xbde] != 0x12) {
        field_tint_fallback_key = 0;
        return 0;
    }
    if (!video || w->scene->world_map || w->caption.enabled || w->iris_active ||
        w->sequence.kind >= FIELD_SEQUENCE_BG3 || !amount || !(s[0x119] & 15) || s[0xbd8]) {
        return 0;
    }
    if ((math & 0x80) && (stage_on || field_tint_fallback_key != (fixed | math << 8))) {
        return 0;
    }
    for (i = 0; i < layer_count; i++) {
        /* The tint draws at priority 0, in front of every field layer. */
        if (!stage_on && !(field_layers[i].priority & 3)) {
            return 0;
        }
        for (k = 0; k < 1u + layer_merged[i]; k++) {
            if (!(math & (1u << (field_layers[i].source[k] >> 1)))) {
                return 0;
            }
        }
    }
    if (!(math & 0x20) && !stage_on && field_backdrop_shows(w)) {
        return 0;
    }
    if (layer_count == 4 && !fx_tint_layer_shown && !field_tint_loan_exact()) {
        return 0;
    }
    fx_tint.r = (uint8_t)((fixed & 0x20) ? amount : 0);
    fx_tint.g = (uint8_t)((fixed & 0x40) ? amount : 0);
    fx_tint.b = (uint8_t)((fixed & 0x80) ? amount : 0);
    /* A transparent sub screen gives COLDATA at full strength: no half. */
    fx_tint.subtract = (uint8_t)(math >> 7);
    fx_tint.half = 0;
    return 1;
}

/* The colours a room's composites need beyond its own, in palette entries the room
   leaves unused (tools/effect_pair_tables.py). Each follows a field colour. `banks` has
   a bit for each eight field colours that changed; the colours are sorted by source. */
static __attribute__((noinline)) void fx_pair_colours_follow(unsigned banks)
{
    enum { BANK_COLOURS = 8 };

    if (!video || fx_pair_colours_video != video) {
        return;
    }
    const CtEffectPairs *pairs = ct_effect_pairs + original_video_index();
    const CtPaletteBinding *colours = pairs->colours;
    for (unsigned first = 0; banks; first += BANK_COLOURS, banks >>= 1) {
        if (!(banks & 1u)) {
            continue;
        }
        unsigned k = 0, end = pairs->colour_count;
        while (k < end) {
            unsigned middle = (k + end) / 2;
            if (colours[middle].source < first) {
                k = middle + 1;
            } else {
                end = middle;
            }
        }
        for (; k < pairs->colour_count && colours[k].source < first + BANK_COLOURS; k++) {
            palette[colours[k].destination] = palette[colours[k].source];
        }
    }
}

/* Set them when a fight or a tint layer starts, before the frame's palette goes out:
   a room pays for them only if it can compose tiles. */
static void fx_pair_colours_show(const WorldState *w)
{
    enum { ALL_BANKS = 0xFFFF };

    if (!video || stage_on || fx_pair_colours_video == video ||
        (!w->battle.phase && !fx_tint_layer) || original_video_index() >= CT_OPENING_SCENE_COUNT) {
        return;
    }
    fx_pair_colours_video = video;
    fx_pair_colours_follow(ALL_BANKS);
    palette_dirty = 1;
}

/* The SNES applies colour math only to OBJ palettes 4-7 (CtScriptUnit.lit). Bit k:
   palette slot k draws a unit standing in one of them. */
static uint16_t fx_math_slots;

/* CGADSUB bit 4 lets the sprites take colour math at all. */
static inline int fx_math_on_sprites(const WorldState *w)
{
    enum { MATH_OBJ = 0x10 };

    return w->battle.script.program.cgadsub & MATH_OBJ;
}

static __attribute__((noinline)) unsigned fx_math_slots_find(const WorldState *w)
{
    enum { OWNER_ROW = 0x10000, OWNER_EFFECT = 0x20000 };

    unsigned slots = 0;
    if (!fx_math_on_sprites(w)) {
        return 0;
    }
    for (unsigned seat = 0; seat < BATTLE_UNITS; seat++) {
        const CtBattleUnit *unit = w->battle.units + seat;
        if (!unit->present || !w->battle.script.unit[seat].lit ||
            unit->actor >= w->events.actor_count) {
            continue;
        }
        uint32_t row = OWNER_ROW | w->events.actors[unit->actor].palette;
        uint32_t effect = OWNER_EFFECT | unit->actor;
        for (unsigned slot = 0; slot < actor_palettes; slot++) {
            if (palette_sprite[slot] == row || palette_sprite[slot] == effect) {
                slots |= 1u << slot;
            }
        }
    }
    return slots;
}

static int fx_bg_shows_inverted(const WorldState *w)
{
    return !stage_on && fx_bg_host != 0xff && fx_bg_visible(w) &&
           fx_bg_inverts(&w->battle.script.program);
}

/* A new program can start with the same write count and serial. Read the live
   page and compare the resulting fades, including their full colour and owners. */
static uint32_t fx_plan_key;

static void fx_palette_changes(void)
{
    static CtProgramFade shown[8] __attribute__((aligned(2)));
    static uint32_t shown_tint, shown_flags;
    static uint16_t shown_math, shown_result;
    unsigned bytes = fx_fade_count * sizeof(*fx_fades);
    uint32_t tint = fx_tint_on ? fx_tint_key() : 0;
    uint32_t flags = fx_fade_count | (uint32_t)actor_palettes << 4 |
                     (uint32_t)fx_tint_targets << 12 | (uint32_t)fx_fade_field << 20 |
                     (uint32_t)fx_fade_result << 21 | (uint32_t)fx_bg_banded << 22 |
                     (uint32_t)stage_npc_gate << 23;

    if (shown_flags == flags && shown_tint == tint && shown_math == fx_math_slots &&
        shown_result == fx_result_pc_slots && (!bytes || field_rgb_same(shown, fx_fades, bytes))) {
        return;
    }
    shown_flags = flags;
    shown_tint = tint;
    shown_math = fx_math_slots;
    shown_result = fx_result_pc_slots;
    if (bytes) {
        memcpy(shown, fx_fades, bytes);
    }
    fx_plan_key = 0;
    palette_dirty = 1;
}

/* C1/5DDC and C1/5E8B: a hit colours a boss's body that is arena art by its background
   colours, and gives them back what the scene or its script last put there. */
static __attribute__((noinline)) void battle_body_flash_show(const WorldState *w)
{
    enum { OWNED_COLOURS = 0x3A00, LIVE_COLOURS = 0x2200 };
    const uint8_t *system = w->events.system;
    unsigned first = body_flash_first;
    unsigned id = battle_body_flash(&w->battle, &first);
    unsigned turn = w->battle.script.body_turn;
    uint16_t wanted = id ? (uint16_t)(id << 8 | turn) : 0;

    if (wanted == body_flash_shown && (!id || first == body_flash_first)) {
        return;
    }
    body_flash_shown = wanted;
    palette_dirty = 1;
    if (id) {
        body_flash_first = (uint8_t)first;
        color_tint_body_flash(palette + first, first, id, turn);
        return;
    }
    first = body_flash_first;
    body_flash_first = CT_TINT_BODY_END;
    for (unsigned at = first; at < CT_TINT_BODY_END; ++at) {
        const uint8_t *live = system + LIVE_COLOURS + at * 2;
        int owned = system[OWNED_COLOURS + at / 8] >> (at & 7) & 1;

        palette[at] = owned ? (uint16_t)(live[0] | live[1] << 8)
                            : palette_row_colour(video->palette_rows, at);
    }
}

static __attribute__((noinline)) void fx_fade_scan(const WorldState *w)
{
    const CtBattleScript *sc = &w->battle.script;
    unsigned i;
    battle_body_flash_show(w);
    fx_fade_count = 0;
    if (w->battle.phase && sc->on) {
        if (stage_on && stage_camera.room == CT_STAGE_MAGUS &&
            sc->program.fx == CT_PROGRAM_DELTA_STORM) {
            fx_fade_count = battle_program_magus_delta_fades(&sc->program, fx_fades);
        } else if (sc->program.page_writes) {
            fx_fade_count = battle_program_fades(&sc->program, fx_fades, 4);
        }
    }
    fx_fade_field = (uint8_t)(!w->battle.phase && !w->scene->world_map);
    fx_fade_result = (uint8_t)(w->battle.result_fx_stage >= BATTLE_RESULT_FX_PLAY &&
                               (sc->program.fx == BATTLE_FX_SCRIPTED_LOSS ||
                                sc->program.fx == CT_LAVOS_CORE_FX_DEFEAT));
    fx_result_pc_slots = 0;
    if (fx_fade_result) {
        for (i = 0; i < FACE_PALETTE; i++) {
            unsigned row = palette_sprite[i] & 255;
            if ((palette_sprite[i] & 0x30000) == 0x10000 && row < w->events.palette_count) {
                unsigned group = w->events.palettes[row].group;
                if (group >= 1 && group <= 3) {
                    fx_result_pc_slots |= (uint16_t)(1u << i);
                }
            }
        }
    }
    if (fx_fade_field) {
        for (i = 0; i < 8 && fx_fade_count < 8; i++) {
            const uint8_t *r = w->events.system + 0x520 + i * 12;
            /* A new fade is not active until its first step. Magus's room replaces the fade
               holding it black, and those frames would show it fully lit: keep the old one.
               As its last flames light, the script also puts another record (a colour cycle)
               in that slot for one frame before the new fade: the SNES's CGRAM stays faded
               through it, so the held fade stays too. */
            if (w->events.palette_rotations[i].kind != 1) {
                if (w->events.palette_rotations[i].kind && w->scene->id == STAGE_ROOM_SCENE &&
                    stage_fade_held && stage_fade_held_slot == i) {
                    fx_fades[fx_fade_count++] = stage_fade_hold;
                }
                continue;
            }
            if (!r[9]) {
                if (w->scene->id == STAGE_ROOM_SCENE && stage_fade_held &&
                    stage_fade_held_slot == i) {
                    fx_fades[fx_fade_count++] = stage_fade_hold;
                }
                continue;
            }
            CtProgramFade *f = fx_fades + fx_fade_count++;
            f->dst = r[1];
            f->count = r[2];
            f->k = r[7];
            f->kind = r[10];
            stage_fade_hold = *f;
            stage_fade_held = 1;
            stage_fade_held_slot = (uint8_t)i;
            stage_fade_here = (uint8_t)(w->scene->id == STAGE_ROOM_SCENE);
        }
    }
    /* The latch is the row's colours changing, not its ramp record appearing: the record
       comes a frame before its first step. */
    if (!fx_fade_field || w->scene->id != STAGE_ROOM_SCENE) {
        stage_fade_here = stage_npc_lit = 0;
    }
    stage_npc_vm = &w->events;
    stage_npc_gate = (uint8_t)(stage_fade_here && stage_fade_held && !stage_npc_lit &&
                               !stage_fade_hold.k && fx_fade_count);
    /* A program's fixed colour with a hue: baked here, exact and for the whole
       screen. HUD rows are never touched. Only a windowed one still needs BLDY. */
    fx_tint_on = fx_tint_layer = field_tint_window = 0;
    fx_math_slots = fx_tint_targets = 0;
    if (w->battle.phase && w->battle.action && w->battle.choreographed == 2 && sc->on) {
        const CtBattleProgram *p = &sc->program;
        enum CtTintPath path =
            color_tint_plan(&fx_tint, p->fix, p->cgwsel, p->cgadsub, !(p->ts & 0x13), 0x33);
        fx_tint_on = path == CT_TINT_PALETTE;
        if (fx_tint_on) {
            fx_math_slots = (uint16_t)fx_math_slots_find(w);
            fx_tint_targets = p->cgadsub;
        }
        /* The stage's backdrop stand-in can only add, so a subtraction there keeps BLDY. */
        fx_tint_layer = path == CT_TINT_WINDOW && (!fx_tint.subtract || !stage_on) &&
                        !fx_bg_added(p) && p->windows;
    } else if (field_tint_layer_wanted(w)) {
        fx_tint_layer = field_tint_window = 1;
    }
    if (fx_tint_layer) {
        fx_tint_blend_fit();
    }
    fx_tint_layer_scan(w);
    if (fx_bg_shows_inverted(w)) {
        palette_dirty = 1; /* fx_invert_colours rewrites colours of the faded page */
    }
    fx_pair_colours_show(w);
    fx_palette_active = fx_fade_count | fx_tint_on;
    fx_palette_changes();
}

static uint16_t fx_fade_colour(uint16_t c, const CtProgramFade *f)
{
    return palette_effect_color(c, c, f->k, f->kind);
}

/* flush_palette's one pass. Brightness (with F1's fixed colour), each program fade and
   the tint are each one 32-entry curve per channel (palette_effect_color and
   color_tint_curve treat the channels apart), so the colours a set of them covers take
   their composition: flush_palette maps every colour once, in IWRAM, through the table
   of its span, instead of a ROM pass per fade (Dark Matter's three overlapping fades
   had cost 45,000-70,000 cycles a frame). The spans are fx_fade_apply's own ranges.
   Both battle renderers keep the composed tables in EWRAM until the fade parameters,
   palette ownership or brightness change. Field fades retain their map bindings;
   scripted losses retain their per-owner rows. */
/* The final word holds the identity flag and keeps every curve table word aligned. */
enum {
    FX_PALETTE_COLOURS = 512,
    FX_CURVE_BYTES = 96,
    FX_TABLE_BYTES = FX_CURVE_BYTES + sizeof(uint32_t)
};

enum {
    FX_PLAN_FADES = 5,
    FX_PLAN_TINT = 5,
    FX_PLAN_TABLES = 16,
    FX_PLAN_SPANS = 48,
    FX_SPAN_MAX = FX_PLAN_FADES * 3 + 8
};

typedef struct FxPlan {
    uint8_t curve[FX_PLAN_FADES + 1][3][32];
    uint8_t table[FX_PLAN_TABLES][FX_TABLE_BYTES];
    const uint8_t *tab[FX_PLAN_SPANS];
    uint16_t end[FX_PLAN_SPANS];
} FxPlan;

static FxPlan battle_palette_plan;
static uint32_t battle_curve_keys[FX_PLAN_FADES + 1];
static uint16_t battle_table_masks[FX_PLAN_TABLES], battle_table_valid;
static uint32_t battle_table_base_keys[FX_PLAN_TABLES];

static struct {
    uint8_t table[2][FX_TABLE_BYTES];
    const uint8_t *tab[3];
    uint16_t end[3];
} fx_plan_small;

static uint8_t fx_plan_base[3][3][32];
static uint32_t fx_plan_base_key;
static unsigned fx_plan_count;
static const uint8_t *const *fx_plan_tab;
static const uint16_t *fx_plan_end;
static uint8_t fx_plan_composed; /* the program fades and tint are in the tables */

/* palette_effect_color on a grey, a channel at a time (palette_effect_curves). */
static void fx_fade_curves(const CtProgramFade *f, uint8_t out[3][32])
{
    palette_effect_curves(f->k, f->kind, out);
}

/* Curve levels change more often than their palette ranges. Keep the span
   topology until its ranges, owners or enabled transforms change. */
typedef struct FxPaletteTopology {
    uint16_t ranges[FX_PLAN_FADES], flags, math_slots;
    uint8_t valid, used, tables, plans;
} FxPaletteTopology;

static FxPaletteTopology battle_palette_topology;

static int fx_palette_topology_same(unsigned flags)
{
    if (!battle_palette_topology.valid || battle_palette_topology.flags != flags ||
        battle_palette_topology.math_slots != fx_math_slots) {
        return 0;
    }
    for (unsigned fade = 0; fade < fx_fade_count; fade++) {
        unsigned range = fx_fades[fade].dst | (unsigned)fx_fades[fade].count << 8;
        if (battle_palette_topology.ranges[fade] != range) {
            return 0;
        }
    }
    return 1;
}

static __attribute__((noinline, optimize("O2"))) void fx_palette_table(FxPlan *big,
                                                                       uint8_t out[FX_TABLE_BYTES],
                                                                       unsigned slot, unsigned mask,
                                                                       int composed)
{
    uint32_t base_key = mask & 0x180u ? fx_plan_base_key : 0;
    int reuse = composed && (battle_table_valid & (1u << slot)) &&
                battle_table_masks[slot] == mask && battle_table_base_keys[slot] == base_key;
    if (!reuse && composed && mask && mask < (1u << (FX_PLAN_TINT + 1)) && !(mask & (mask - 1))) {
        /* A single fade with no brightness or fixed colour composes with identity. */
        unsigned fade = 0;
        while (!(mask >> fade & 1u)) {
            ++fade;
        }
        memcpy(out, big->curve[fade], FX_CURVE_BYTES);
    } else if (!reuse) {
        for (unsigned channel = 0; channel < 3; channel++) {
            uint8_t *curve = out + channel * 32;
            memcpy(curve, fx_plan_base[mask & 0x80u ? 1 : mask & 0x100u ? 2 : 0][channel], 32);
            for (unsigned fade = 0; fade <= FX_PLAN_TINT; fade++) {
                if (!(mask & (1u << fade))) {
                    continue;
                }
                const uint8_t *source = big->curve[fade][channel];
                for (unsigned level = 0; level < 32; level += 4) {
                    curve[level] = source[curve[level]];
                    curve[level + 1] = source[curve[level + 1]];
                    curve[level + 2] = source[curve[level + 2]];
                    curve[level + 3] = source[curve[level + 3]];
                }
            }
        }
    }
    if (!reuse) {
        /* Each channel's 32 levels in order, four a word. */
        const PlatformWord *levels = (const PlatformWord *)(const void *)out;
        const uint32_t next_levels = 0x04040404u;
        uint32_t expected = 0x03020100u;
        unsigned identity = 1;
        for (unsigned word = 0; word < FX_CURVE_BYTES / 4; word++) {
            if (levels[word] != expected) {
                identity = 0;
                break;
            }
            expected = word % 8 == 7 ? 0x03020100u : expected + next_levels;
        }
        out[FX_CURVE_BYTES] = (uint8_t)identity;
    }
    if (composed) {
        battle_table_masks[slot] = (uint16_t)mask;
        battle_table_base_keys[slot] = base_key;
        battle_table_valid |= (uint16_t)(1u << slot);
    }
}

/* A banded effect's BG3 colours (CGRAM 24-31, kept at VIDEO_TINT_FIRST) take a colour
   record as CGRAM does, word by word: the bank's span that [lo, hi) covers. */
enum { FX_BG3_FIRST = 24, FX_BG3_END = 32 };

static unsigned fx_bg3_span_first(unsigned lo)
{
    return VIDEO_TINT_FIRST +
           (lo > FX_BG3_FIRST ? (lo < FX_BG3_END ? lo : FX_BG3_END) - FX_BG3_FIRST : 0);
}

static unsigned fx_bg3_span_end(unsigned hi)
{
    return VIDEO_TINT_FIRST + (hi < FX_BG3_END
                                   ? (hi > FX_BG3_FIRST ? hi : FX_BG3_FIRST) - FX_BG3_FIRST
                                   : FX_BG3_END - FX_BG3_FIRST);
}

static __attribute__((noinline, optimize("O2"))) unsigned
fx_palette_plan(unsigned brightness, unsigned fixed, unsigned subtract, int allow)
{
    uint16_t from[FX_SPAN_MAX], to[FX_SPAN_MAX], cut[FX_SPAN_MAX * 2 + 4], key[FX_PLAN_TABLES];
    uint8_t bit[FX_SPAN_MAX];
    unsigned spans = 0, cuts = 0, n, i, j, used = 0, tables = 0, plans = 0, limit, span_limit,
             evy = 16 - brightness * 16 / 15, amount = fixed & 31;
    unsigned changed_curves = 0;
    int bright = brightness != 15 || amount;
    unsigned window_first =
        256 + (dialogue_borrows_palette() ? CT_PORTRAIT_FIRST_COLOUR : WINDOW_PALETTE * 16);
    unsigned topology_flags = actor_palettes | fx_tint_on << 5 | (fx_tint_targets & 0x33u) << 6 |
                              (unsigned)bright << 12 | fx_fade_count << 13;
    int same_topology = 0;
    FxPlan *big = hud_loaded ? &battle_palette_plan : 0;
    /* fx_palette_changes invalidates the plan when its transforms or owners change. */
    uint32_t plan_key = brightness | fixed << 8 | subtract << 16 | 1u << 31;
    if (!hud_loaded) {
        fx_plan_key = 0;
    } else if (allow && plan_key == fx_plan_key) {
        return fx_plan_count;
    }
    uint8_t (*table)[FX_TABLE_BYTES];
    const uint8_t **tab;
    uint16_t *end;
    fx_plan_composed = (uint8_t)(allow && big && !fx_fade_field && !fx_fade_result &&
                                 fx_fade_count <= FX_PLAN_FADES);
    if (fx_plan_composed) {
        table = big->table;
        tab = big->tab;
        end = big->end;
        limit = FX_PLAN_TABLES;
        span_limit = FX_PLAN_SPANS;
    } else {
        table = fx_plan_small.table;
        tab = fx_plan_small.tab;
        end = fx_plan_small.end;
        limit = 2;
        span_limit = 3;
    }
#define FX_SPAN(a, b_, k)                \
    do {                                 \
        unsigned a_ = (a), z_ = (b_);    \
        if (a_ < z_) {                   \
            from[spans] = (uint16_t)a_;  \
            to[spans] = (uint16_t)z_;    \
            bit[spans++] = (uint8_t)(k); \
            used |= 1u << (k);           \
        }                                \
    } while (0)
    if (fx_plan_composed) {
        static uint8_t planned_banded;
        if (planned_banded != fx_bg_banded) {
            planned_banded = fx_bg_banded;
            battle_palette_topology.valid = 0;
        }
        same_topology = fx_palette_topology_same(topology_flags);
        if (same_topology) {
            used = battle_palette_topology.used;
        } else {
            /* A fallback may replace some slots before abandoning this plan. */
            battle_palette_topology.valid = 0;
            for (n = 0; n < fx_fade_count; n++) {
                const CtProgramFade *f = fx_fades + n;
                unsigned lo = f->dst, hi = f->dst + f->count;
                if (!f->count) {
                    continue;
                }
                FX_SPAN(lo < 1 ? 1 : lo, hi < 128 ? hi : 128, n);
                if ((hi < 128 ? hi : 128) > lo + 0x30) {
                    if (fx_bg_banded) {
                        FX_SPAN(128, VIDEO_TINT_FIRST, n);
                        FX_SPAN(VIDEO_TINT_FIRST + 8, 256, n);
                    } else {
                        FX_SPAN(128, 256, n);
                    }
                }
                if (fx_bg_banded) {
                    FX_SPAN(fx_bg3_span_first(lo), fx_bg3_span_end(hi), n);
                }
                if (hi > 0x80 && (hi > 256 ? 256 : hi) - (lo > 0x80 ? lo : 0x80) >= 0x40) {
                    FX_SPAN(256, 256 + actor_palettes * 16, n);
                }
            }
            if (fx_tint_on) {
                if (fx_tint_targets & 0x20) {
                    FX_SPAN(0, 1, FX_PLAN_TINT);
                }
                if (fx_tint_targets & 3) {
                    FX_SPAN(1, 24, FX_PLAN_TINT);
                    FX_SPAN(32, 256, FX_PLAN_TINT);
                }
                for (n = 0; (fx_tint_targets & 0x10) && n < actor_palettes; n++) {
                    unsigned first = n;
                    while (n < actor_palettes && (fx_math_slots >> n & 1u)) {
                        n++;
                    }
                    FX_SPAN(256 + first * 16, 256 + n * 16, FX_PLAN_TINT);
                }
            }
        }
        for (n = 0; n < FX_PLAN_FADES; n++) {
            if (!(used & (1u << n))) {
                continue;
            }
            const CtProgramFade *fade = fx_fades + n;
            uint32_t curve_key = (uint32_t)fade->k << 8 | fade->kind | 1u << 31;
            if (battle_curve_keys[n] != curve_key) {
                fx_fade_curves(fade, big->curve[n]);
                battle_curve_keys[n] = curve_key;
                changed_curves |= 1u << n;
            }
        }
        if (used & (1u << FX_PLAN_TINT)) {
            uint32_t tint_key = fx_tint_key() | 1u << 31;
            if (battle_curve_keys[FX_PLAN_TINT] != tint_key) {
                color_tint_curve(big->curve[FX_PLAN_TINT][0], fx_tint.r, fx_tint.subtract,
                                 fx_tint.half);
                color_tint_curve(big->curve[FX_PLAN_TINT][1], fx_tint.g, fx_tint.subtract,
                                 fx_tint.half);
                color_tint_curve(big->curve[FX_PLAN_TINT][2], fx_tint.b, fx_tint.subtract,
                                 fx_tint.half);
                battle_curve_keys[FX_PLAN_TINT] = tint_key;
                changed_curves |= 1u << FX_PLAN_TINT;
            }
        }
    }
#undef FX_SPAN
    if (fx_plan_base_key != plan_key) {
        /* 0: identity; 1: brightness after F1's fixed colour; 2: the backdrop's, without it. */
        uint8_t (*base)[3][32] = fx_plan_base;
        unsigned c, ch;
        fx_plan_base_key = plan_key;
        for (ch = 0; ch < 3; ch++) {
            for (c = 0; c < 32; c++) {
                int x = (int)c;
                base[0][ch][c] = (uint8_t)c;
                base[2][ch][c] = (uint8_t)(x - ((x * (int)evy) >> 4));
                if (fixed & (0x20u << ch)) {
                    x += subtract ? -(int)amount : (int)amount;
                    if (x < 0) {
                        x = 0;
                    }
                    if (x > 31) {
                        x = 31;
                    }
                }
                base[1][ch][c] = (uint8_t)(x - ((x * (int)evy) >> 4));
            }
        }
    }
    if (changed_curves) {
        /* Invalidate dormant slots too; a later span plan may use them again. */
        for (i = 0; i < FX_PLAN_TABLES; i++) {
            if (battle_table_masks[i] & changed_curves) {
                battle_table_valid &= (uint16_t)~(1u << i);
            }
        }
    }
    if (same_topology) {
        for (i = 0; i < battle_palette_topology.tables; i++) {
            fx_palette_table(big, big->table[i], i, battle_table_masks[i], 1);
        }
        fx_plan_tab = big->tab;
        fx_plan_end = big->end;
        fx_plan_key = plan_key;
        fx_plan_count = battle_palette_topology.plans;
        return fx_plan_count;
    }
    cut[cuts++] = 0;
    cut[cuts++] = 1;
    /* F1 selects BG1/BG2 and OBJ (CGADSUB 17), excluding the BG3 text window.
       Its native OBJ palettes retain screen brightness without the fixed colour. */
    cut[cuts++] = (uint16_t)window_first;
    cut[cuts++] = 512;
    for (i = 0; i < spans; i++) {
        cut[cuts++] = from[i];
        cut[cuts++] = to[i];
    }
    for (i = 1; i < cuts; i++) {
        uint16_t v = cut[i];
        for (j = i; j > 0 && cut[j - 1] > v; j--) {
            cut[j] = cut[j - 1];
        }
        cut[j] = v;
    }
    for (i = 0; i + 1 < cuts; i++) {
        unsigned a = cut[i], z = cut[i + 1], mask = 0, k;
        const uint8_t *t = 0;
        if (a == z) {
            continue;
        }
        for (k = 0; k < spans; k++) {
            if (from[k] <= a && a < to[k]) {
                mask |= 1u << bit[k];
            }
        }
        if (bright) {
            mask |= a && a < window_first ? 0x80u : 0x100u;
        }
        if (mask) {
            for (k = 0; k < tables && key[k] != mask; k++) {}
            if (k == tables) {
                uint8_t *out;
                if (tables == limit) {
                    fx_plan_composed = 0;
                    return fx_palette_plan(brightness, fixed, subtract, 0);
                }
                out = table[tables];
                key[tables++] = (uint16_t)mask;
                fx_palette_table(big, out, k, mask, fx_plan_composed);
            }
            t = table[k];
        }
        if (plans && tab[plans - 1] == t) {
            end[plans - 1] = (uint16_t)z;
        } else {
            if (plans == span_limit) {
                fx_plan_composed = 0;
                return fx_palette_plan(brightness, fixed, subtract, 0);
            }
            tab[plans] = t;
            end[plans++] = (uint16_t)z;
        }
    }
    if (fx_plan_composed) {
        battle_palette_topology.flags = (uint16_t)topology_flags;
        battle_palette_topology.math_slots = fx_math_slots;
        battle_palette_topology.used = (uint8_t)used;
        battle_palette_topology.tables = (uint8_t)tables;
        battle_palette_topology.plans = (uint8_t)plans;
        for (i = 0; i < fx_fade_count; i++) {
            battle_palette_topology.ranges[i] =
                (uint16_t)(fx_fades[i].dst | (unsigned)fx_fades[i].count << 8);
        }
        battle_palette_topology.valid = 1;
    }
    fx_plan_tab = tab;
    fx_plan_end = end;
    fx_plan_key = allow && hud_loaded ? plan_key : 0;
    fx_plan_count = plans;
    return plans;
}

/* Colours first .. last - 1 of out through fx_fade_curve. */
static void fx_fade_map_span(uint16_t *out, unsigned first, unsigned last)
{
    if (first < last) {
        palette_map_span(out + first, out + first, last - first,
                         (const uint8_t (*)[32])fx_fade_curve);
    }
}

/* BG colours 128-255 through fx_fade_curve, but not the BG3 band's tint rows nor the
   map's bound colours (taken in order: one out of order ends the bound ones). */
static void fx_fade_map_bg(uint16_t *out, const CtMapPalette *map)
{
    enum { FIRST = 128, END = 256 };

    unsigned i = FIRST, binding = 0;
    while (i < END) {
        unsigned next = END;
        if (map && binding < map->binding_count && map->bindings[binding].destination >= i) {
            next = map->bindings[binding].destination;
        }
        if (fx_bg_banded && i < VIDEO_TINT_FIRST + 8 && next > VIDEO_TINT_FIRST) {
            fx_fade_map_span(out, i, next < VIDEO_TINT_FIRST ? next : VIDEO_TINT_FIRST);
            if (next > VIDEO_TINT_FIRST + 8) {
                fx_fade_map_span(out, VIDEO_TINT_FIRST + 8, next);
            }
        } else {
            fx_fade_map_span(out, i, next);
        }
        if (next == END) {
            break;
        }
        ++binding;
        i = next + 1;
    }
}

static __attribute__((noinline)) void fx_fade_apply(uint16_t *out)
{
    const CtMapPalette *map = fx_fade_field ? field_palette_record() : 0;
    unsigned n, i;
    /* The program fades and tint, unless fx_palette_plan composed them. */
    if (!fx_plan_composed) {
        for (n = 0; n < fx_fade_count; n++) {
            const CtProgramFade *f = fx_fades + n;
            unsigned lo = f->dst, hi = f->dst + f->count;
            if (!f->count) {
                continue;
            }
            fx_fade_curves(f, fx_fade_curve);
            if (!fx_fade_field) {
                fx_fade_map_span(out, lo < 1 ? 1 : lo, hi < 128 ? hi : 128);
            }
            if ((hi < 128 ? hi : 128) > lo + 0x30) {
                fx_fade_map_bg(out, map);
            }
            if (fx_bg_banded) {
                fx_fade_map_span(out, fx_bg3_span_first(lo), fx_bg3_span_end(hi));
            }
            /* FX84's and FX87's OBJ records target enemy rows 1-3 and PC rows 5-7.
               Native palettes use virtual rows, so translate by their owner. */
            if (fx_fade_result && (lo == 0x90 || lo == 0xd0)) {
                for (i = 0; i < actor_palettes; i++) {
                    if (((fx_result_pc_slots >> i) & 1) == (lo == 0xd0)) {
                        fx_fade_map_span(out, 256 + i * 16, 256 + i * 16 + 16);
                    }
                }
            } else if (hi > 0x80 && (hi > 256 ? 256 : hi) - (lo > 0x80 ? lo : 0x80) >= 0x40) {
                fx_fade_map_span(out, 256, 256 + actor_palettes * 16);
            }
        }
        if (fx_tint_on) {
            /* CGRAM 24-31 are BG3's: CGADSUB bit 2 owns those. */
            if (fx_tint_targets & 0x20) {
                color_tint_apply(out, 0, 1, &fx_tint);
            }
            if (fx_tint_targets & 3) {
                color_tint_apply(out, 1, 24, &fx_tint);
                color_tint_apply(out, 32, 256, &fx_tint);
            }
            for (i = 0; (fx_tint_targets & 0x10) && i < actor_palettes; i++) {
                if (fx_math_slots >> i & 1u) {
                    color_tint_apply(out, 256 + i * 16, 272 + i * 16, &fx_tint);
                }
            }
        }
    }
    if (fx_tint_layer && !stage_on) {
        /* The tint's solid colour is COLDATA, not the CGRAM word whose place it takes. */
        out[FX_TINT_COLOUR] = palette[FX_TINT_COLOUR];
    }
    if (stage_npc_gate) {
        for (n = 0; n < actor_palettes && !stage_npc_lit; n++) {
            unsigned row = palette_sprite[n] & 0xffff;
            const EventPalette *p;
            if ((palette_sprite[n] & 0x30000) != 0x10000 || row >= stage_npc_vm->palette_count) {
                continue;
            }
            p = stage_npc_vm->palettes + row;
            if ((p->group >= 1 && p->group <= 4) || !p->source) {
                continue;
            }
            for (i = 1; i < 16 && p->colors[i] == p->source[i]; i++) {}
            if (i < 16) {
                stage_npc_lit = 1;
                break;
            }
            for (i = 1; i < 16; i++) {
                out[256 + n * 16 + i] = fx_fade_colour(out[256 + n * 16 + i], &stage_fade_hold);
            }
        }
    }
    /* The floor flames are BG art on the SNES, so effects colour them as BG. */
    if (stage_on && stage_camera.room == CT_STAGE_MAGUS && !stage_flame_bldy) {
        memcpy(out + 256 + STAGE_FLAME_PALETTE * 16, out + stage_flame_bank * 16u, 32);
        stage_stand_colours(out + 256 + STAGE_STAND_PALETTE * 16, out, 0);
    }
}

/* Brightness as a palette fade (pokeemerald's faded palette buffer): BLDCNT
   stays free for the scene's color math. Same curve as BLDY: c - c*evy/16. */
/* Copy a palette span through aligned words, retaining either odd endpoint. */
static __attribute__((noinline)) void fx_palette_copy(unsigned first, unsigned last)
{
    if (first == 0 && last == FX_PALETTE_COLOURS &&
        (!hud_loaded || layer_count < FX_FIELD_LAYERS)) {
        memcpy(faded, palette, sizeof(faded));
        return;
    }
    if ((first & 1) && first < last) {
        faded[first] = palette[first];
        ++first;
    }
    unsigned words = (last - first) >> 1;
    if (words) {
        platform_copy32(palette + first, faded + first, words);
        first += words * 2;
    }
    if (first < last) {
        faded[first] = palette[first];
    }
}

/* The fixed colour to bake into the whole palette: COLDATA in bits 0..7 and
   CGADSUB's subtract flag in bit 8. */
static __attribute__((noinline)) unsigned palette_flash(const EventVm *events)
{
    enum { ALL_CHANNELS = 0xE0, SUBTRACT = 0x80 };

    unsigned fixed = events->system[0x121];
    if (events->save_flash) {
        return ALL_CHANNELS | events->save_flash;
    }
    /* FE's color math is clipped to a quad. GBA window brightness owns
       that adaptation; baking the tint here would recolor the outside. */
    if ((events->system[0xbdb] & 0x20) && events->system[0xbde] == 0x12) {
        fixed = ALL_CHANNELS;
    }
    return fixed | (events->system[0xbe0] & SUBTRACT) << 1;
}
