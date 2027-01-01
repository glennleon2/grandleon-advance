#include "render.h"
#include "audio.h"
#include "palette_rows.h"
#include "opening_animation.h"
#include "nds_runtime_assets.h"
#include "palette_effect.h"
#include "color_tint.h"
#include "platform.h"
#include "bit_count.h"
#include "effect_pairs.h"
#include "ui_font.h"
#include "ui_font_small.h"
#include "answer_window.h"
#include "window_shades.h"
#include "message_font.h"
#include "field_iris.h"
#include "field_animation.h"
#include "visit_rooms.h"
#include "warp_assets.h"
#include "battle_data.h"
#include "battle_layer_motion.h"
#include "battle_results.h"
#include "battle_stats.h"
#include "battle_animation_assets.h"
#include "battle_dissolve_deltas.h"
#include "battle_dissolve_delta_stream.h"
#include "battle_fx.h"
#include "world_labels.h"
#include "dream_progress.h"
#include "sanctum.h"
#include "dream_routes.h"
#include "dream_battle.h"
#include "eclipse_stage_assets.h"
#include "save.h"
#include "start_menu.h"
#include "arena.h"
#include "arena_match.h"
#include "arena_wireless.h"
#include "settings.h"
#include "dialogue_portrait.h"
#include "field_menu.h"
#include "shop.h"
#include "shop_assets.h"
#include "world_ambient_assets.h"
#include "battle_stage.h"
#include "lavos_stage.h"
#include "lavos_stage_assets.h"
#include "raster_scratch.h"
#include "mode_workspace.h"
#include "storage_codec.h"
#ifdef CTA_DEVELOPER_MENU
#include "checkpoint.h"
#include "battle_lab.h"
#endif
#include <string.h>
#include "screen_map.h"
#include "area_map.h"
#include "area_map_paper.h"
#include "area_map_stairs.h"
#include "storage_packet.h"
#include "extras_content_assets.h"
#include "name_letters.h"
#include "dream_field_assets.h"
#define IWRAM      __attribute__((section(".iwram"), target("arm")))
/* UI colors: Mode4 palette indices for full-screen menus. */
#define INK        241
#define NAVY       240
#define GOLD       243
#define MUTED      244
#define SHADOW     245
/* Field text window: the SNES window look, three lines of the message font
   (MESSAGE_TOP, MESSAGE_PITCH) and the original indented line breaks. The
   other windows of this shape use the small window font at LINE_PITCH. */
#define WINDOW_X   ((240 - CT_WINDOW_W) / 2)
#define WINDOW_Y   (160 - CT_WINDOW_H)
#define TEXT_LEFT  (WINDOW_X + 7)
#define TEXT_RIGHT (WINDOW_X + CT_WINDOW_W - 7)
#define TEXT_TOP   (WINDOW_Y + 5)
#define LINE_PITCH 8
#define INDENT     10

enum { TEXT_BODY = 1, TEXT_SHADOW = 2, INDENT_MARK = 2 };

/* Battle HUD palette entries (gba_video.hud_template): 4-11 are the window
   colour's own colours, darkest first. */
/* HUD_ACTIVE_SHADE, the ready rim's bottom/right, is hud_pulse's darker
   gold; the gauge trough shares the near-black text shadow. */
/* Unavailable text has its own neutral grey, readable on every fill texture and
   distinct from the blue HP/MP labels. The gauge highlight shares the labels'
   light blue. */
enum {
    HUD_LABEL = 3,
    HUD_OUTLINE = 4,
    HUD_SHADE = 8,
    HUD_RIM = 11,
    HUD_ACTIVE = 12,
    HUD_READY = 12,
    HUD_WARN = 12,
    HUD_ACTIVE_SHADE = 13,
    HUD_TROUGH = TEXT_SHADOW,
    HUD_GAUGE_LIGHT = HUD_LABEL,
    HUD_DIM = 14,
    HUD_GAUGE = 15
};

/* Field VRAM, as in a native GBA engine (cf. pokeemerald's field camera):
   BG tiles in char base 0, one 32x32 screen block ring per layer (28..31),
   OBJ tiles 0..511 for the two text window buffers, the rest for actor frames. */
#define BG_SCREEN(i)    ((volatile uint16_t *)(0x0600E000u + (i) * 0x800u))
#define OBJ_TILES       ((volatile uint8_t *)0x06010000u)
#define OBJ_PALETTE     ((volatile uint16_t *)0x05000200u)
#define OBJ_256_COLOURS 0x2000 /* attribute 0 */

/* OBJ palettes 0..13 for actors; 14/15 hold the window's top/bottom half.
   In battle, 14 is the HUD palette and 11..13 the party's save-screen faces;
   outside it the dialogue window borrows 12 and 13 for its speaker's portrait;
   OBJ tiles 920..943 hold the faces and the ATB gauge fill. */
enum {
    WINDOW_TILES = 512,
    OBJ_TILE_END = 904,
    GATO_SONG_TILES = 904,
    CROSSBOW_TILES = 916,
    FACE_TILES = 920,
    ATB_TILES = 932,
    DISSOLVE_TILES = 944,
    DISSOLVE_LIMIT = CT_BATTLE_DISSOLVE_TILES,
    DISSOLVE_RESERVED = 48,
    POPUP_TILES = 992,
    OBJ_CACHE = 88,
    ACTOR_PALETTES = 14,
    FACE_PALETTE = 11,
    PORTRAIT_PALETTE = CT_PORTRAIT_FIRST_COLOUR / 16,
    WINDOW_PALETTE = CT_WINDOW_PALETTE,
    OAM_LIMIT = 128
};

enum { VRAM_NONE, VRAM_TILES, VRAM_BITMAP, VRAM_GATE, VRAM_NAMING, VRAM_GAUGE };

volatile uint32_t g_render_profile[8];
#ifdef CTA_DEVELOPER_MENU
/* Host tools: OAM entries used after the window and popups, the front
   effects, the actors and the back effects. */
volatile uint8_t g_oam_stages[4];
#endif
/* Profile clock: cycles excluding time spent in the VBlank interrupt. */
static uint32_t profile_clock(void)
{
    return platform_cycles() - g_vblank_cycles;
}

/* The Magus stage's IWRAM bank (PLATFORM_BANK_STAGE, loaded while the stage is up): its
   frame (stage_render_frame) and the stage's hot paths, as Thumb from IWRAM rather than
   the cartridge. Only code that runs while that bank is loaded may live here; the field
   bank's render_frame never runs with the stage on (it stops at the frame that loads it). */
#define STAGE_HOT __attribute__((section(".fast_stage"), noinline))
volatile uint32_t g_actor_profile[EVENT_MAX_ACTORS];

/* Catalogue indices exceed255 once later original actors are included. */
enum { FIELD_SPRITE_IDS = 1024 };

static uint16_t sprite_lookup[FIELD_SPRITE_IDS], mini_sprite_index;
static uint32_t gate_lines[2][CT_GATE_LINES][CT_GATE_WORDS];
static uint8_t gate_page;

#include "render_bitmap.inc"
#include "render_field_layers.inc"
#include "render_actors.inc"
#include "render_battle_sprites.inc"
#include "render_effect_objects.inc"
#include "render_effect_lights.inc" /* the room's lights under an effect */
#include "render_effect_bg.inc"
#include "render_effect_windows.inc"

static __attribute__((noinline)) void battle_gato_song(const WorldState *w)
{
    unsigned note;
    if (!w->battle.phase || !battle_anim_gato_song_playing(&w->battle.animation)) {
        return;
    }
    for (note = 0; note < 5; note++) {
        int x, y, frame = battle_anim_gato_song_effect(&w->battle.animation, note, &x, &y);
        if (frame < 0) {
            continue;
        }
        if (!gato_song_loaded) {
            platform_queue_copy(ct_battle_gato_song_tiles, OBJ_TILES + GATO_SONG_TILES * 32,
                                sizeof ct_battle_gato_song_tiles / 4);
            gato_song_loaded = 1;
            icon_slots_forget();
        }
        if (effect_palette != 2) {
            memcpy(palette + 256 + 15 * 16, ct_battle_gato_song_palette, 32);
            palette_dirty = 1;
            effect_palette = 2;
        }
        field_to_screen(w, &x, &y);
        oam_add(x, y, 1, GATO_SONG_TILES + (unsigned)frame * 4, 1, 15, 0xff, 0, 0);
    }
}

/* SNES OBJ priority 0..3 -> GBA: OBJ3 above BG1/2 high, OBJ2 between the
   bands, OBJ0/1 between BG1/2 low and BG3 low (FIELD BGMODE09). */
static const uint8_t obj_priority[4] = {3, 3, 2, 1};

typedef struct ActorPhase {
    uint32_t key;
    uint16_t tick, phase, total;
} ActorPhase;

static ActorPhase actor_phases[EVENT_MAX_ACTORS];

static __attribute__((noinline)) unsigned animation_phase(const WorldState *w, unsigned index,
                                                          uint32_t key, const CtOpeningAnim *steps)
{
    ActorPhase *p = actor_phases + index;
    unsigned tick = w->events.actors[index].animation_tick;
    /* C0:C98D: a new field action starts with timer $1601 at zero,
       which the ticker treats as expired, so the first frame already
       advances to step 1. Step 0 shows only after the cycle wraps. */
    if (!w->battle.phase && steps->count > 1) {
        tick += steps->durations[0];
    }
    if (p->key == key && p->total && tick && (uint16_t)(p->tick + 1) == tick) {
        unsigned phase = p->phase + 1;
        p->phase = (uint16_t)(phase == p->total ? 0 : phase);
        p->tick = (uint16_t)tick;
        return p->phase;
    }
    if (p->key != key) {
        unsigned step, total = 0;
        for (step = 0; step < steps->count; step++) {
            total += steps->durations[step];
        }
        p->key = key;
        p->total = (uint16_t)total;
    }
    /* Recompute on resets, skipped renders and16-bit clock wrap. In the
       ordinary case a compare replaces one software divide per actor. */
    p->tick = (uint16_t)tick;
    p->phase = (uint16_t)(p->total ? tick % p->total : tick);
    return p->phase;
}

static unsigned actor_battle_priority(unsigned actor_index);

static IWRAM __attribute__((noinline)) void actor(const WorldState *restrict w, unsigned index,
                                                  unsigned si)
{
    const EventActor *a = w->events.actors + index;
    const CtOpeningSprite *s = ct_opening_sprites + si;
    const CtGbaSprite *g = ct_gba_sprites + si;
    const CtOpeningAnim *anim;
    const CtGbaPiece *piece, *end;
    unsigned action, frame = 0, assembly = 0, facing, step, tick, upper, lower;
    unsigned battle_priority = actor_battle_priority(index);
    int base, pal, origin_x, origin_y, dissolving;
    facing = a->facing & 3;
    action = a->animation;
    if (a->animation_mode == 3) {
        assembly = action;
        frame = s->assembly_frames[action];
    } else {
        anim = ct_opening_animation(s, action < CT_OPENING_ACTIONS ? action : 0);
        if (action >= CT_OPENING_ACTIONS || !anim->count) {
            action = 0;
            anim = ct_opening_animation(s, action);
        }
        tick = animation_phase(w, index, 1u + (si << 8) + action, anim);
        if (w->battle.phase == BATTLE_VICTORY && action == 10 && actor_phases[index].total &&
            a->animation_tick >= actor_phases[index].total) {
            tick = actor_phases[index].total - 1;
        }
        for (step = 0; step < anim->count; step++) {
            if (tick < anim->durations[step]) {
                frame = anim->frames[step * 4 + facing];
                if (s->id >= 256 && s->id < 256 + CT_DISSOLVE_SPRITES) {
                    const uint8_t *steps = dissolve_steps(s->id, action);
                    if (steps) {
                        assembly = steps[step * 4 + facing];
                    }
                }
                break;
            }
            tick -= anim->durations[step];
        }
    }
    if (frame >= s->frame_count) {
        return;
    }
    /* Original assembly units select one of the committed0C00/0C01 values.
       Their ownership survives GBA repacking; a pixel-row split can cut a
       whole16px head unit in half at stair railings and seated furniture. */
    upper = w->actor_priority[index] & 3u;
    lower = (w->actor_priority[index] >> 4) & 3u;
    upper = obj_priority[upper];
    lower = obj_priority[lower];
    base = dissolve_frame(w, index, si, frame, assembly);
    dissolving = base >= 0;
    if (base < 0) {
        base = obj_frame(index, si, frame);
    }
    pal = obj_palette(w, index, si);
    if (base < 0 || pal < 0) {
        return;
    }
    actor_to_screen(w, a, &origin_x, &origin_y);
    origin_x -= s->anchor_x;
    origin_y -= s->anchor_y;
    piece = g->pieces + g->piece_start[frame];
    end = g->pieces + g->piece_start[frame + 1];
    for (; piece < end; piece++) {
        const uint16_t *ids = ct_obj_tile_indices[si] + g->tile_start[frame] + piece->tile;
        const void *mask =
            dissolving ? (const void *)((uintptr_t)(dissolve_tiles + piece->tile * 8) | 1u) : ids;
        oam_add_piece(
            origin_x + piece->x, origin_y + piece->y, piece->attr, (unsigned)base + piece->tile,
            battle_priority        ? battle_priority - 1
            : (piece->attr & 0x40) ? obj_priority[2]
            : (piece->attr & 0x80) ? lower
                                   : upper,
            (unsigned)pal, index, mask, dissolving ? 0 : ids, dissolving ? 0 : piece->mask);
    }
    if (dissolving) {
        const CtDissolveDeltaFrame *d = ct_dissolve_frame(s->id - 256, assembly);
        unsigned k;
        for (k = 0; k < d->piece_count; k++) {
            const CtDissolvePiece *p = d->pieces + k;
            const void *mask = (const void *)((uintptr_t)(dissolve_tiles + p->tile * 8) | 1u);
            oam_add(origin_x + p->x, origin_y + p->y, p->attr, (unsigned)base + p->tile,
                    battle_priority    ? battle_priority - 1
                    : (p->attr & 0x40) ? obj_priority[2]
                    : (p->attr & 0x80) ? lower
                                       : upper,
                    (unsigned)pal, index, mask, 0);
        }
    }
}

static void world_actor(const WorldState *w, const EventActor *a);

/* Back-to-front sort key of one field object. Each frame C0:A800 unlinks
   every object and C0:A9CD pushes it on the head of the list for its
   4-pixel screen row ($0A80 >> 2), in object order; party slot 1 ($99)
   and then the leader ($97) are pushed again last. Within a row the
   leader is frontmost, then slot 1, then the higher object index. The
   overworld keeps a plain y order. */
enum { BATTLE_OBJ_FRONT = 0x80, BATTLE_OBJ_FLAGS = 0x7f };

static uint8_t battle_actor_style[EVENT_MAX_ACTORS];
static uint8_t battle_actor_style_active;

/* Select the priority before overlap masks can remove any pixels. */
static unsigned actor_battle_priority(unsigned actor_index)
{
    return battle_actor_style[actor_index] & BATTLE_OBJ_FLAGS;
}

/* CF/E83A sorts combatants with the front flag ahead of the foot-sorted list.
   The combatants' script attributes follow CC/E3F9 and C1/753A. */
static void battle_actor_style_update(const WorldState *world)
{
    const CtBattle *battle = &world->battle;
    const CtBattleScript *script = &battle->script;
    int active = battle->phase >= BATTLE_RUNNING;
    int scripted = battle->phase == BATTLE_RUNNING && script->on;

    if (battle_actor_style_active || (active && !stage_on)) {
        memset(battle_actor_style, 0, sizeof(battle_actor_style));
    }
    battle_actor_style_active = 0;
    if (!active) {
        return;
    }
    if (stage_on) {
        if (!scripted) {
            return;
        }
        /* Keep the stage's BG priorities. Only the front flag changes its
           actor order before the OBJ overlap pass. */
        for (unsigned seat = 0; seat < BATTLE_UNITS; ++seat) {
            const CtBattleUnit *unit = battle->units + seat;
            if (script->unit[seat].front && unit->present && unit->actor < EVENT_MAX_ACTORS) {
                battle_actor_style[unit->actor] = BATTLE_OBJ_FRONT;
                battle_actor_style_active = 1;
            }
        }
        return;
    }
    battle_actor_style_active = 1;
    for (unsigned seat = 0; seat < BATTLE_UNITS; ++seat) {
        const CtBattleUnit *unit = battle->units + seat;
        if (!unit->present || unit->actor >= EVENT_MAX_ACTORS) {
            continue;
        }
        const CtScriptUnit *pose = script->unit + seat;

        /* CF:EAAD keeps $A5E3 after the action closes, including victory. */
        enum { BASE_ATTRIBUTE = 0x20, RAISED_ATTRIBUTE = 0x10 };

        unsigned attr =
            scripted && pose->priority
                ? pose->priority
                : BASE_ATTRIBUTE | (world->events.system[SAVED_BATTLE_FLAGS] & RAISED_ATTRIBUTE);
        unsigned priority = obj_priority[(attr >> 4) & 3];
        battle_actor_style[unit->actor] =
            (uint8_t)((priority + 1) | (scripted && pose->front ? BATTLE_OBJ_FRONT : 0));
    }
}

static IWRAM uint32_t actor_depth(const WorldState *w, unsigned index, int camera_y)
{
    const EventActor *a = w->events.actors + index;
    unsigned group = (a->priority & 4) ? 0 : (a->priority & 8) ? 2 : 1;
    unsigned rank = index == w->events.party_actors[0]   ? 0x100
                    : index == w->events.party_actors[1] ? 0x80
                                                         : index;
    if (battle_actor_style[index] & BATTLE_OBJ_FRONT) {
        return UINT32_MAX - index;
    }
    int row = w->scene->world_map ? a->y : (((int)(a->fixed_y >> 4) - camera_y) >> 2) + 0x4000;
    return (group << 25) | ((uint32_t)(row & 0xffff) << 9) | rank;
}

/* The actors on the screen by depth, and their pictures. Apart from actors(), whose drawing
   would otherwise run on top of the 256 bytes of sort keys. */
static __attribute__((noinline)) IWRAM unsigned sort_actors(const WorldState *w,
                                                            uint8_t order[EVENT_MAX_ACTORS],
                                                            uint16_t indices[EVENT_MAX_ACTORS])
{
    uint32_t depth[EVENT_MAX_ACTORS];
    unsigned count = 0, i, j;
    int camera_y = event_source_camera(&w->events, 1);
    for (i = 0; i < w->events.actor_count; i++) {
        const EventActor *a = w->events.actors + i;
        if (a->defined && a->visible && !a->dead && a->positioned) {
            unsigned si = w->scene->world_map            ? mini_sprite_index
                          : a->sprite < FIELD_SPRITE_IDS ? sprite_lookup[a->sprite]
                                                         : 0xffff;
            const CtOpeningSprite *s;
            if (si >= ct_opening_sprite_count) {
                continue;
            }
            s = ct_opening_sprites + si;
            if (!stage_on && actor_outside_view(w, a, s)) {
                continue;
            }

            /* A stage's camera moves its floor by less than this, so an actor parked farther
               below the view cannot reach it. */
            enum { STAGE_PARKED_BELOW = 288 };

            if (stage_on && a->y - s->anchor_y >= w->camera_y + STAGE_PARKED_BELOW) {
                continue;
            }
            indices[i] = si;
            depth[i] = actor_depth(w, i, camera_y);
            j = count;
            while (j && depth[order[j - 1]] > depth[i]) {
                order[j] = order[j - 1];
                j--;
            }
            order[j] = i;
            count++;
        }
    }
    return count;
}

static IWRAM void actors(const WorldState *w)
{
    /* Sized to their values, which are few enough for the stack. */
    uint8_t order[EVENT_MAX_ACTORS];
    uint16_t indices[EVENT_MAX_ACTORS];
    unsigned i, count = sort_actors(w, order, indices);

    /* Back-to-front draw order; OAM index 0 is in front, so emit reversed.
       As on the SNES, an earlier OBJ hidden by a BG still masks later OBJs. */
    for (i = count; i--;) {
        if (w->scene->world_map) {
            world_actor(w, w->events.actors + order[i]);
            continue;
        }
#ifdef CTA_PROFILE_ACTORS
        uint32_t stamp = profile_clock();
        actor(w, order[i], indices[order[i]]);
        g_actor_profile[order[i]] = profile_clock() - stamp;
#else
        actor(w, order[i], indices[order[i]]);
#endif
    }
}

#include "render_world_ambient.inc" /* overworld objects, clouds and vehicles */

typedef char
    FxFieldMapsBeforePalette[(FIELD_WAVE_AT + (FX_FIELD_MAP_COUNT + 1) * FX_FIELD_MAP_WORDS <=
                              FIELD_WAVE_AT + 2 * FIELD_WAVE_PAGE)
                                 ? 1
                                 : -1];

/* Battles do not use the field wave raster. Keep source map rings there while
   their physical screen blocks hold a tint or a loan's merged map. */
static volatile uint16_t *fx_field_map_saved(unsigned layer)
{
    return (volatile uint16_t *)(void *)(menu_cache + FIELD_WAVE_AT + layer * FX_FIELD_MAP_WORDS);
}

static void fx_field_map_borrow(unsigned layer)
{
    unsigned bit = 1u << layer;
    if (!(fx_field_map_mask & bit)) {
        platform_copy32((const void *)BG_SCREEN(layer), fx_field_map_saved(layer),
                        FX_FIELD_MAP_WORDS);
        fx_field_map_mask |= (uint8_t)bit;
        field_rgb_loaded = field_rgb_wave_valid = 0;
    }
    fx_field_map_wanted |= (uint8_t)bit;
}

static void fx_tint_map_upload(unsigned screen)
{
    unsigned entry = 0x1000u | FX_TINT_TILE;
    uint32_t pair = entry | entry << 16;
    volatile void *dest = (volatile void *)(0x06000000u + screen * 0x800u);
    if (screen >= FX_FIELD_MAP_FIRST && fx_field_map_mask) {
        uint32_t *map = menu_cache + FIELD_WAVE_AT + FX_FIELD_MAP_COUNT * FX_FIELD_MAP_WORDS;
        /* The previous frame still reads this field ring until VBlank. */
        platform_fill32(pair, map, FX_FIELD_MAP_WORDS);
        platform_queue_copy(map, dest, FX_FIELD_MAP_WORDS);
    } else {
        platform_fill32(pair, dest, FX_FIELD_MAP_WORDS);
    }
}

static void fx_field_maps_publish(void)
{
    if (!fx_field_map_mask) {
        return;
    }
    unsigned released = fx_field_map_mask & ~fx_field_map_wanted;
    for (unsigned layer = 0; layer < FX_FIELD_MAP_COUNT; ++layer) {
        if (released & (1u << layer)) {
            platform_queue_copy((const void *)fx_field_map_saved(layer), BG_SCREEN(layer),
                                FX_FIELD_MAP_WORDS);
        }
    }
    fx_field_map_mask &= fx_field_map_wanted;
}

#include "render_window.inc"     /* the dialogue window */
#include "render_battle_hud.inc" /* the battle HUD */
#include "render_area_map.inc"   /* the area map pages */
#include "render_menu_art.inc"   /* the bitmap menu pages */
#include "render_time_gauge.inc" /* the Epoch's time gauge */

/* ----------------------------------------------------------- frame -- */
static __attribute__((noinline)) void select_field_layers(const WorldState *w, unsigned kind)
{
    const CtGbaBg *plan = field_sequence_layers(video->bg, layer_count, kind);
    const CtGbaBg *previous = field_layers;
    unsigned i;
    if (previous == plan) {
        return;
    }
    field_layers = plan;
    for (i = 0; i < layer_count; i++) {
        unsigned k;
        if (previous && previous[i].source[0] == plan[i].source[0] &&
            previous[i].source[1] == plan[i].source[1] && previous[i].pad == plan[i].pad) {
            continue;
        }
        fixed_row_layers &= (uint8_t)~(1u << i);
        layer_merged[i] = plan[i].source[1] != 0xff;
        for (k = 0; k < 1u + layer_merged[i]; k++) {
            unsigned s = field_art_source(plan + i, k), bg = s >> 1;
            Source *src = &sources[i][k];
            src->entries = video->entries[s];
            src->quads = video->quads;
            src->map = w->scene->world_map ? w->tile_map[bg]
                       : video->maps[bg]   ? video->maps[bg]
                                           : w->tile_map[bg];
            /* A packed layer has no ROM copy to compare against; it is never
               paired with a precomposed screen map (tools/pack_scene_maps.py). */
            src->original = video->maps[bg] ? video->maps[bg]
                            : (w->scene->packed_maps & (CT_SCENE_PACKED_LAYER0 << bg))
                                ? src->map
                                : w->scene->layers[bg].tiles;
            src->width = video->map_w[bg];
            src->height = video->map_h[bg];
        }
        if (!layer_merged[i] && layer_repeats_rows(w, plan[i].source[0] >> 1)) {
            fixed_row_layers |= (uint8_t)(1u << i);
        }
        drawn_x0[i] = drawn_x1[i] = drawn_y0[i] = drawn_y1[i] = 0;
    }
    shake_cells_reset();
}

static __attribute__((noinline)) void update_field_layers(const WorldState *w)
{
    unsigned kind = w->battle.phase ? FIELD_SEQUENCE_NONE : w->sequence.kind;
    if (!w->battle.phase && (w->sequence.stage || w->events.system[0x139] == 0x0d)) {
        kind = (w->events.system[0xbd8] & 4) ? FIELD_SEQUENCE_NONE : FIELD_SEQUENCE_BG1;
    }
    if (field_layers != video->bg || kind >= FIELD_SEQUENCE_BG3) {
        select_field_layers(w, kind);
    }
}

static void stage_forget(void);
static void lavos_stage_raise(const WorldState *w);

/* The people of the 1999 A.D. rooms share their sprites with other eras, so only the
   lookup changes in a room and goes back in the next scene. Their scripts, colours and
   portraits still go by the sprite's own number. */
static void dress_residents(const WorldState *w)
{
    for (unsigned source = 0; source < CT_VISIT_SPRITE_SOURCES; ++source) {
        unsigned dressed = sprite_lookup[CT_VISIT_SPRITE_OFFSET + source];
        if (dressed < ct_opening_sprite_count) {
            sprite_lookup[source] =
                w->visit_room ? (uint16_t)dressed : ct_opening_sprite_indices[source];
        }
    }
}

/* Cold: not inlined into render_frame, which lives in IWRAM. */
static __attribute__((noinline)) void load_field(const WorldState *w)
{
    ++field_load_serial;
    field_tint_fallback_key = 0;
    fx_bg_restore_pending = fx_bg_key != 0xffff;
    fx_bg_colours_loaded = 0;
    fx_bg_host = FX_NO_LAYER;
    fx_tint_layer_shown = fx_tint_tile_valid = 0;
    body_flash_shown = 0;
    body_flash_first = CT_TINT_BODY_END;
    fx_field_map_mask = fx_field_map_wanted = 0;
    fx_cell_layer_count = 0;
    fx_loan_plan_effect = FX_LOAN_PLAN_NONE;
    fx_pool.video = NULL;
    fx_pair_colours_video = NULL;
    uintptr_t offset = (uintptr_t)w->scene - (uintptr_t)ct_opening_scenes;
    unsigned i, index = offset < sizeof(ct_opening_scenes) ? offset / sizeof(*w->scene)
                                                           : CT_OPENING_SCENE_COUNT;
    /* Stop any prior scanline DMA before replacing VRAM. Otherwise its
       VBlank restart can restore the old world's registers mid-load and
       expose a frame containing both maps and the wrong palette. */
    platform_video_blank();
    video =
        index < CT_OPENING_SCENE_COUNT ? ct_gba_scenes + index : dream_field_graphics(w->scene->id);
    field_layers = 0;
    field_rgb_loaded = 0;
    field_rgb_wave_valid = 0;
    fx_loan_end(&fx_loans[FX_LOAN_BG3]);
    fx_loan_end(&fx_loans[FX_LOAN_TINT]);
    memset(pair_cache_keys, 0, sizeof(pair_cache_keys));
    memset(palette, 0, sizeof(palette));
    layer_count = 0;
    stage_forget();
    caption_loaded = 0;
    if (video) {
        platform_copy_tiles(field_tile_indices(w->scene, index), video->tiles,
                            (volatile void *)0x06000000u, video->tile_count);
        palette_rows_copy(palette, video->palette_rows, 0, 256);
        layer_count = video->bg_count;
        update_field_layers(w);
    }
    memcpy(palette + 256 + WINDOW_PALETTE * 16, ct_window_palette[window_colour], 64);
    palette_colour = window_colour;
    dissolve_key = 0xffffffffu;
    dissolve_vram_valid = 0;
    crossbow_frame = 255;
    gato_song_loaded = 0;
    cyclone_loaded = 0;
    effect_palette = 255;
    icon_slots_forget();
    for (i = 0; i < ACTOR_PALETTES; i++) {
        palette_sprite[i] = 0xffffffffu;
        palette_stamp[i] = 0;
        palette_revision[i] = 0;
    }
    /* Scene uploads replace the mask tiles even when the next pose has the same key. */
    ++mask_ownership;
    obj_cache_count = 0;
    obj_tile_end = 1024;
    window_kind = WINDOW_NONE;
    hud_loaded = 0;
    dress_residents(w);
    palette_dirty = 1;
    loaded = w->scene;
    vram_mode = VRAM_TILES;
    memset(background_phases, 0xff, sizeof(background_phases));
    background_checked = background_due = 0;
    (void)ambient_render(w, AMBIENT_LOAD);
    lavos_stage_raise(w);
}

unsigned render_field_plane_mask(unsigned source_planes)
{
    unsigned mask = 0;
    if (video) {
        for (unsigned i = 0; i < layer_count; i++) {
            for (unsigned k = 0; k < 1u + layer_merged[i]; k++) {
                if (source_planes & (1u << (field_layers[i].source[k] >> 1))) {
                    mask |= 1u << i;
                }
            }
        }
    }
    return mask;
}

/* C0/A509 commits TM/TS each frame. A layer designated to either screen
   stays visible, with its existing composite blend. */
static __attribute__((noinline)) void field_layer_designation(const WorldState *w,
                                                              const CtGbaScene *scene)
{
    if (w->scene->world_map) {
        return;
    }
    const uint8_t *s = w->events.system;
    unsigned pulse = s[0x139] == 0x0d || (s[0x139] == 0x0c && w->sequence.stage);
    unsigned main = pulse ? s[EVENT_FIELD_TM] : s[0xbd7];
    unsigned designated = main | s[0xbd8];
    if (!(designated & 0x10) && !event_dialogue_boxed(&w->events)) {
        g_video.dispcnt &= (uint16_t)~0x1000;
    }
    if (scene) {
        g_video.dispcnt &= (uint16_t)(0xf0ff | render_field_plane_mask(designated) << 8);
    }
}

/* The effect programs' colour records (FD/E39C) while a script runs. The
   GBA BG palette keeps CGRAM's layout for its first 128 colours, so a record
   fades exactly its words there; the composite palettes 8-15 follow a record
   over a large part of the arena, and the actor OBJ palettes (cached, not in
   CGRAM order) one over most of $80-$FF. Modes 5 / 4: each selected channel
   c -> k*c/256, or toward white c + k*(31-c)/256. */
static CtProgramFade fx_fades[8] __attribute__((aligned(2)));
static unsigned fx_fade_count, fx_palette_active;
static uint8_t fx_fade_field;
static uint8_t fx_fade_result;
static uint16_t fx_result_pc_slots;

enum { STAGE_ROOM_SCENE = 172 };

static CtProgramFade stage_fade_hold;
static uint8_t stage_fade_held, stage_fade_held_slot;
/* Magus appears in the darkened room (frame ~848 of the approach) with his palette row
   still lit, and his own darkening ramp arrives a few frames later: those frames showed
   him fully lit. While this room's held fade is black, a non-party OBJ palette whose
   row is still its source colours takes the held fade too, until the script first
   touches such a row (stage_npc_lit). */
static uint8_t stage_fade_here, stage_npc_gate, stage_npc_lit;
static const EventVm *stage_npc_vm;
/* One32-entry curve per channel, reused across the ordered source fades.
   This avoids repeating the same scale/mask calculation for every colour. */
static uint8_t fx_fade_curve[3][32];
static unsigned field_ring_palettes(unsigned layer);
static int field_rgb_same(const void *a, const void *b, unsigned bytes);

#include "render_effect_colours.inc"
#include "render_window_shades.inc"

static IWRAM __attribute__((optimize("O2"))) void flush_palette(unsigned brightness, unsigned flash)
{
    unsigned i;
    unsigned fixed = flash & 0xff, amount = flash & 31, subtract = flash >> 1 & 0x80;
    if (!palette_dirty && faded_level == brightness && faded_flash == flash) {
        return;
    }
    if (brightness == 15 && !amount && !fx_palette_active) {
        /* Most field frames have no colour math to bake. A new actor
           palette must not trigger512 software identity lookups. */
        fx_palette_copy(0, FX_PALETTE_COLOURS);
        platform_queue_copy(faded, (volatile void *)0x05000000, 256);
        palette_dirty = 0;
        faded_level = 15;
        faded_flash = (uint16_t)flash;
        return;
    }
    { /* Each span of colours through its composed curves (fx_palette_plan). */
        unsigned s, n = fx_palette_plan(brightness, fixed, subtract, 1);
        const uint8_t *const *tab = fx_plan_tab;
        const uint16_t *end = fx_plan_end;
        for (s = 0, i = 0; s < n; s++) {
            const uint8_t *t = tab[s];
            unsigned e = end[s];
            if (!t || t[FX_CURVE_BYTES]) {
                fx_palette_copy(i, e);
                i = e;
            } else {
                palette_map_span(faded + i, palette + i, e - i, (const uint8_t (*)[32])t);
                i = e;
            }
        }
    }
    if (fx_palette_active) {
        fx_fade_apply(faded);
    }
    platform_queue_copy(faded, (volatile void *)0x05000000, 256);
    palette_dirty = 0;
    faded_level = (uint8_t)brightness;
    faded_flash = (uint16_t)flash;
}

/* The full semibold edge needs 8x16 cells. Feedback borrows 16 corpse tiles;
   larger dissolves already fall back to the actor cache in dissolve_frame. */
/* Battle entry: resident damage digits, gauge fill and the party's faces
   (original 16x16 save-screen art and palettes). Palettes 11..13 leave the
   actor pool for the battle's duration. */
static void battle_hud_load(const WorldState *w)
{
    fx_tint_tile_valid = 0;
    unsigned i, x, y;
    panel_valid[0] = panel_valid[1] = 0;
    hud_message_pages = 0;
    hud_background_ready = 0;
    dissolve_key = 0xffffffffu;
    platform_queue_copy(ct_battle_popup_tiles, OBJ_TILES + POPUP_TILES * 32,
                        sizeof ct_battle_popup_tiles / 4);
    platform_queue_copy(atb_tiles, OBJ_TILES + ATB_TILES * 32, sizeof atb_tiles / 4);
    memset(face_tiles, 0, sizeof face_tiles);
    for (i = 0; i < 3; i++) {
        const CtBattleUnit *u = w->battle.units + i;
        const uint8_t *src;
        palette_sprite[FACE_PALETTE + i] = 0xffffffffu;
        palette_stamp[FACE_PALETTE + i] = 0;
        if (!u->present || u->id > 6) {
            continue;
        }
        src = ct_menu_art.faces[u->id];
        for (y = 0; y < 16; y++) {
            for (x = 0; x < 16; x++) {
                face_tiles[(i * 4 + (y >> 3) * 2 + (x >> 3)) * 8 + (y & 7)] |=
                    (uint32_t)src[y * 16 + x] << ((x & 7) * 4);
            }
        }
        memcpy(palette + 256 + (FACE_PALETTE + i) * 16, ct_menu_art.face_palettes[u->id], 32);
    }
    /* The faces use colours 0..12; feedback body and edge use 13 and 15. */
    for (i = 0; i < 2; i++) {
        uint16_t *feedback_palette = palette + 256 + (POPUP_DAMAGE_PALETTE + i) * 16;

        feedback_palette[POPUP_INK] = ct_battle_popup_colours[i][0];
        feedback_palette[POPUP_OUTLINE] = ct_battle_popup_colours[i][1];
    }
    palette_dirty = 1;
    platform_queue_copy(face_tiles, OBJ_TILES + FACE_TILES * 32, sizeof face_tiles / 4);
}

void render_init(void)
{
    unsigned i;
    for (i = 0; i < 256; i++) {
        unsigned k;
        nibble8[i] = 0;
        for (k = 0; k < 8; k++) {
            if (i & (1u << k)) {
                nibble8[i] |= 15u << (k * 4);
            }
        }
    }
    last_scene = 0xffff;
    last_view = 0xffff;
    last_menu = 0xff;
    last_dialogue[0] = 0;
    page_base = (uint8_t *)0x06000000u;
    for (i = 0; i < CT_SMALL_FONT_COUNT; i++) {
        unsigned row, col;
        for (row = 0; row < WINDOW_GLYPH_ROWS; row++) {
            const CtSmallGlyph *g = ct_ui_font_small + i;
            uint32_t bits = 0, mask = 0;
            for (col = 0; col <= g->width; col++) {
                unsigned body =
                    col < g->width && row < CT_SMALL_FONT_HEIGHT && (g->rows[row] >> col & 1);
                unsigned shadow = g->shadow[row] >> col & 1;
                unsigned v = body ? TEXT_BODY : shadow ? TEXT_SHADOW : 0;
                if (v) {
                    bits |= (uint32_t)v << (col * 4);
                    mask |= 15u << (col * 4);
                }
            }
            glyph_bits[i][row] = bits;
            glyph_mask[i][row] = mask;
        }
    }
    /* ATB fill: tiles 0..6 fill the left 1..7 columns, 7..10 are full (a
       32x8 run). Row 0 is the highlight, row 1 the fill. */
    for (i = 0; i < 11; i++) {
        unsigned k = i < 7 ? i + 1 : 8, col;
        atb_tiles[i * 8] = atb_tiles[i * 8 + 1] = 0;
        for (col = 0; col < k; col++) {
            atb_tiles[i * 8] |= (uint32_t)HUD_GAUGE_LIGHT << (col * 4);
            atb_tiles[i * 8 + 1] |= (uint32_t)HUD_GAUGE << (col * 4);
        }
    }
    memset(sprite_lookup, 255, sizeof(sprite_lookup));
    mini_sprite_index = 0xffff;
    for (i = 0; i < ct_opening_sprite_count; i++) {
        unsigned id = ct_opening_sprites[i].id;
        if (id < FIELD_SPRITE_IDS) {
            sprite_lookup[id] = (uint16_t)i;
        }
        if (id == 0x8000) {
            mini_sprite_index = (uint16_t)i;
        }
    }
}

#include "render_field_tint.inc"
#include "field_rgb.inc"
#include "render_field_windows.inc"
#include "render_rasters.inc"
#include "render_stage.inc" /* the Magus fight's stage */
#include "render_lavos_stage.inc"

/* Effect objects (battle_script_effects) carry their SNES OBJ priority as actor tag
   0xF0|p. On the SNES that priority sets them against the BGs, while between OBJs only
   OAM order counts: effects written before the actors (front) cover them and effects
   written after (back) go under them. The GBA lets the stronger priority win instead,
   so each effect takes the actors' mapping (obj_priority, one step back while the
   BG3 layer shows, as after_actors does) and is then moved just far enough that every
   actor it overlaps keeps the SNES order: a front piece no weaker than those actors,
   a back piece no stronger (the sort is stable, so on a tie the earlier entry wins). */
static inline __attribute__((always_inline)) int fx_obj_overlap(const OamInfo *a, const OamInfo *b)
{
    return a->x1 > b->x0 && a->x0 < b->x1 && a->y1 > b->y0 && a->y0 < b->y1;
}

/* Move an entry in front of an effect of this priority, unless a field layer covers it: the
   step would also lift it past that layer (the Dragon Tank's wheel behind the edge of the
   bridge). */
static __attribute__((noinline)) void fx_obj_step_forward(unsigned entry, unsigned effect_priority)
{
    enum { PRIORITY = 0x0C00, PRIORITY_SHIFT = 10 };

    uint16_t *obj = oam + entry * 4;

    if (!fx_obj_behind_field(obj, fx_bg_host)) {
        obj[2] = (uint16_t)((obj[2] & ~PRIORITY) | (effect_priority - 1) << PRIORITY_SHIFT);
    }
}

/* The SNES writes an effect object just before the combatant it is attached to (op 73),
   so the combatants it writes earlier (CF:E83A) still cover it: Ayla rides the crystal
   of tech 53 that hides the enemy. They step in front of it. */
static inline __attribute__((always_inline)) void
fx_obj_riders(const WorldState *w, unsigned effect, unsigned actors0, unsigned actors1)
{
    enum { PRIORITY = 0x0C00, PRIORITY_SHIFT = 10 };

    unsigned owner = (unsigned)oam_info[effect].mx;
    unsigned priority = (oam[effect * 4 + 2] & PRIORITY) >> PRIORITY_SHIFT;
    if (stage_on || owner >= BATTLE_UNITS || !priority) {
        return;
    }
    unsigned first = actors0;
    while (first < actors1 && oam_info[first].actor != w->battle.units[owner].actor) {
        ++first;
    }
    for (unsigned k = actors0; k < first && first < actors1; k++) {
        if (((oam[k * 4 + 2] & PRIORITY) >> PRIORITY_SHIFT) >= priority &&
            fx_obj_overlap(oam_info + k, oam_info + effect)) {
            fx_obj_step_forward(k, priority);
        }
    }
}

static __attribute__((noinline, optimize("O2"), section(".fast_field"), target("arm"))) void
fx_obj_order(const WorldState *w, unsigned front0, unsigned actors0, unsigned actors1)
{
    unsigned k, a, step = fx_bg_in_front(w) ? 1u : 0u;
    for (k = front0; k < oam_count; k++) {
        const OamInfo *e;
        unsigned pr, front, limit;
        if (k == actors0) {
            k = actors1; /* the actors themselves stay as placed */
        }
        if (k >= oam_count) {
            break;
        }
        e = oam_info + k;
        if ((e->actor & 0xF0u) != FX_OBJ_TAG) {
            continue;
        }
        pr = obj_priority[e->actor & 3u] + step;
        if (pr > 3) {
            pr = 3;
        }
        front = k < actors0;
        limit = front ? 0 : 3;
        for (a = actors0; a < actors1 && pr != limit; a++) {
            unsigned cp = (oam[a * 4 + 2] >> 10) & 3u;
            const OamInfo *c = oam_info + a;
            /* Only a priority that can move the effect needs a box test. */
            if (front ? cp >= pr : cp <= pr) {
                continue;
            }
            if (!fx_obj_overlap(c, e)) {
                continue;
            }
            pr = cp;
        }
        oam[k * 4 + 2] = (uint16_t)((oam[k * 4 + 2] & ~0x0C00u) | (pr << 10));
    }
    for (k = front0; k < actors0; k++) {
        if ((oam_info[k].actor & 0xF0u) == FX_OBJ_TAG) {
            fx_obj_riders(w, k, actors0, actors1);
        }
    }
}

static __attribute__((noinline)) void after_actors(const WorldState *w, unsigned first)
{
    unsigned k;
    if (stage_on) {
        stage_size_actors(w, first);
        stage_flames();
    } else if (fx_bg_in_front(w) ||
               (w->sequence.kind == FIELD_SEQUENCE_BG23 && video && field_layers == video->bg)) {
        for (k = first; k < oam_count; k++) {
            unsigned pr = (oam[k * 4 + 2] >> 10) & 3;
            if (pr < 3) {
                oam[k * 4 + 2] = (uint16_t)((oam[k * 4 + 2] & ~0x0C00) | ((pr + 1) << 10));
            }
        }
    }
}

#include "render_effect_loans.inc"

/* The layers a fight can lend, and those op 9D takes off the screen. */
static unsigned field_battle_hidden_layers(const WorldState *w)
{
    unsigned hidden = fx_room_lights;

    if (!w->battle.phase || stage_on || !video) {
        return 0;
    }
    if (w->battle.action && w->battle.choreographed == 2 && w->battle.script.on) {
        /* Op 9D takes BG1 or BG2 off the main screen (Black Hole's star field, effect 88). */
        enum { FIELD_PLANES = 3 };

        unsigned shown = w->battle.script.program.layers & FIELD_PLANES;
        if (shown != FIELD_PLANES) {
            hidden |= ((1u << layer_count) - 1) & ~render_field_plane_mask(shown);
        }
    }
    return hidden;
}

/* The Blackbird's room adds BG3's drifting cloud to the hull only, never to the
   open sky. BG3 stands between the two on the GBA, so a window shows it on the
   hull's lines and nowhere else. A transition that already owns the window
   leaves the cloud out. */
static __attribute__((noinline, optimize("O2"))) void hull_light_registers(const WorldState *w)
{
    enum { MAP_WIDTH = 512, MAP_LINES = 512, VIEW_WIDTH = 240, VIEW_LINES = 160, SOURCE_BG3 = 2 };

    unsigned light = 0;
    unsigned i;
    int centre, top, y;
    uint16_t *lines;

    if (w->scene->id != CT_HULL_SCENE || w->battle.phase || w->caption.enabled) {
        return;
    }
    for (i = 0; i < layer_count; i++) {
        if ((field_layers[i].source[0] >> 1) == SOURCE_BG3) {
            light |= 1u << i;
        }
    }
    if (g_video.dispcnt & 0x2000) {
        g_video.dispcnt &= (uint16_t)~(light << 8);
        return;
    }
    /* The scroll and the map repeat, so take the hull's copy nearest the view. */
    centre = (CT_HULL_CENTRE - background_position(w, 0, 0) + MAP_WIDTH / 4) & (MAP_WIDTH - 1);
    centre -= MAP_WIDTH / 4;
    top = background_position(w, 0, 1) - CT_HULL_TOP;
    iris_page ^= 1;
    quad_lines_kept = 0;
    lines = iris_lines[iris_page];
    for (y = 0; y < VIEW_LINES; y++) {
        unsigned row = (unsigned)(top + y) & (MAP_LINES - 1);
        int half = row < CT_HULL_ROWS ? ct_blackbird_hull_half_widths[row] : 0;
        int left = centre - half;
        int right = centre + half;

        if (left < 0) {
            left = 0;
        }
        if (right > VIEW_WIDTH) {
            right = VIEW_WIDTH;
        }
        lines[y] = left < right ? (uint16_t)(left << 8 | right) : 0;
    }
    lines[VIEW_LINES] = 0;
    g_video.dispcnt |= 0x2000;
    g_video.win0v = VIEW_LINES;
    g_video.win0h = lines;
    g_video.winin = 0x3f;
    g_video.winout = (uint16_t)(0x3f & ~light);
}

/* Reptite Lair, object 9 walks from column 56 to 52 behind the cave
   (0241..028C). The high rocks leave a slit onto low BG2 tile 80.
   Keep this backing opaque to objects until he steps out. */
static __attribute__((noinline)) void cave_wall_window(const WorldState *w)
{
    enum {
        DEN = 289, NIZBEL = 9, SPRITE = 256 + 0x9B, EXIT_X = 52 * 16 + 8,
        WALL_LEFT = 53 * 16 + 8, WALL_RIGHT = 54 * 16 + 8, WALL_BOTTOM = 7 * 16,
        ALL = 0x3F, OBJECTS = 0x10, WINDOWS = 0xE000
    };
    const EventActor *a = w->events.actors + NIZBEL;
    if (w->scene->id != DEN || w->battle.phase || (g_video.dispcnt & WINDOWS) ||
        w->events.actor_count <= NIZBEL || !a->visible || a->sprite != SPRITE ||
        a->x <= EXIT_X || a->y > 8 * 16) {
        return;
    }
    int left = WALL_LEFT - w->camera_x;
    int right = WALL_RIGHT - w->camera_x;
    int bottom = WALL_BOTTOM - w->camera_y;
    if (left < 0 || right > CTA_SCREEN_W || bottom <= 0 || bottom > CTA_SCREEN_H) {
        return;
    }
    iris_page ^= 1;
    quad_lines_kept = 0;
    uint16_t *lines = iris_lines[iris_page];
    for (unsigned i = 0; i <= CTA_SCREEN_H; ++i) {
        lines[i] = (uint16_t)(left << 8 | right);
    }
    g_video.dispcnt |= 0x2000;
    g_video.win0v = (uint16_t)bottom;
    g_video.win0h = lines;
    g_video.winin = ALL & ~OBJECTS;
    g_video.winout = ALL;
}

/* Whether a field layer has a filled cell under an OBJ piece's box. */
static int field_cell_under(const OamInfo *part, unsigned layer, int sx, int sy)
{
    enum { TILE = 1023, VIEW_WIDTH = 240, VIEW_LINES = 160 };

    const volatile uint16_t *screen = BG_SCREEN(layer);
    int left = part->x0 < 0 ? 0 : part->x0;
    int right = part->x1 > VIEW_WIDTH ? VIEW_WIDTH : part->x1;
    int top = part->y0 < 0 ? 0 : part->y0;
    int bottom = part->y1 > VIEW_LINES ? VIEW_LINES : part->y1;

    if (left >= right || top >= bottom) {
        return 0;
    }
    for (int cy = (top + sy) >> 3; cy <= (bottom - 1 + sy) >> 3; ++cy) {
        for (int cx = (left + sx) >> 3; cx <= (right - 1 + sx) >> 3; ++cx) {
            if (screen[32 * ((unsigned)cy & 31) + ((unsigned)cx & 31)] & TILE) {
                return 1;
            }
        }
    }
    return 0;
}

/* The subscreen layer whose light a room adds to its OBJs, or -1. The SNES adds it to OBJs
   of palettes 4-7 when CGADSUB names them and only the main screen shows them. */
static int field_obj_light_layer(const WorldState *w)
{
    enum { WINDOWS = 0xE000, SUBTRACT = 0x80, OBJ = 0x10, BGS = 7, ALPHA = 0x40, EFFECT = 0xC0 };

    const uint8_t *s = w->events.system;
    unsigned light;
    int layer = 0;

    if (!(s[0xbd7] & s[0xbe0] & OBJ) || !(s[0xbd8] & BGS) || (s[0xbd8] & OBJ) ||
        (s[0xbe0] & SUBTRACT) || stage_on || w->battle.phase || w->caption.enabled ||
        w->scene->world_map || (g_video.dispcnt & WINDOWS) || (g_video.bldcnt & EFFECT) != ALPHA ||
        dream_route_program(w->scene->id)) {
        return -1;
    }
    light =
        render_field_plane_mask(s[0xbd8] & BGS) & (g_video.dispcnt >> 8) & (g_video.bldcnt >> 8);
    if (!light || (light & (light - 1))) {
        return -1;
    }
    while (!(light & (1u << layer))) {
        ++layer;
    }
    return layer;
}

/* The light of a room's subscreen on its OBJs (the courtroom window, scene 438). The GBA
   blends a semi-transparent OBJ with the layer directly under it, and the floor lies
   between the OBJ and the light. Each lit piece over the light gets a copy in OBJ-window
   mode, and the OBJ window hides the layers behind the piece, so the light is what lies
   under it, pixel for pixel. A layer in front of a lit piece stays shown; a nearer piece
   over that layer then keeps its plain colours. OBJ and the backdrop are no part of the
   subscreen, so neither is a second target here. */
static __attribute__((noinline)) void field_light_objects(const WorldState *w)
{
    enum {
        HIDDEN = 0x0200,
        AFFINE = 0x0300,
        OBJ_MODE = 0x0C00,
        SEMI_TRANSPARENT = 0x0400,
        OBJ_WINDOW = 0x0800
    };

    enum { SECOND_OBJ_BACKDROP = 0x3000, OBJ_WINDOW_ON = 0x8000, SHOW_ALL = 0x3F, NO_ACTOR = 255 };

    int layer = field_obj_light_layer(w);
    unsigned pieces = oam_count, hidden = 0, nearest = 1;
    int sx, sy;

    if (layer < 0) {
        return;
    }
    g_video.bldcnt &= (uint16_t)~SECOND_OBJ_BACKDROP;
    sx = background_position(w, (unsigned)layer, 0);
    sy = background_position(w, (unsigned)layer, 1);
    for (unsigned i = 0; i < pieces && oam_count < OAM_LIMIT; ++i) {
        uint16_t *obj = oam + i * 4;
        unsigned priority = (obj[2] >> 10) & 3;

        if ((obj[0] & AFFINE) == HIDDEN || (obj[0] & OBJ_MODE) ||
            !field_obj_tint_eligible(&w->events, oam_info[i].actor) ||
            !field_cell_under(oam_info + i, (unsigned)layer, sx, sy)) {
            continue;
        }
        if (priority > nearest && fx_obj_behind_field(obj, (unsigned)layer)) {
            nearest = priority;
        }
        oam[oam_count * 4] = (uint16_t)(obj[0] | OBJ_WINDOW);
        oam[oam_count * 4 + 1] = obj[1];
        oam[oam_count * 4 + 2] = obj[2];
        oam_info[oam_count] = oam_info[i];
        oam_info[oam_count].actor = NO_ACTOR;
        ++oam_count;
        obj[0] |= SEMI_TRANSPARENT;
    }
    if (oam_count == pieces) {
        return;
    }
    for (unsigned i = 0; i < layer_count; ++i) {
        if (i != (unsigned)layer && (g_video.bgcnt[i] & 3u) >= nearest) {
            hidden |= 1u << i;
        }
    }
    g_video.dispcnt |= OBJ_WINDOW_ON;
    g_video.winout = (uint16_t)(SHOW_ALL | (SHOW_ALL & ~hidden) << 8);
}

/* Register ownership changes per effect, once per frame. Keep the setup
   outside the fast code overlay used by the tile and sprite loops. */
/* Whether every layer keeps its map's place under the camera, as background_position works
   it out when no sequence, overworld register, held scroll or half-speed sky moves one.
   A layer that is a sequence's copy of BG1 is still asked for on its own. */
static int background_follows_camera(const WorldState *w)
{
    enum { HELD_SCROLL = 0x1d35, HELD_BG2_BG3 = 6, HALF_CAMERA = 0x40 };

    return w->sequence.kind != FIELD_SEQUENCE_BG3 && w->sequence.kind != FIELD_SEQUENCE_BG23 &&
           !w->scene->world_map && !(w->events.system[HELD_SCROLL] & HELD_BG2_BG3) &&
           !(w->scene->scroll[0] & HALF_CAMERA);
}

/* Program 38 takes the falling boss off the main screen and adds it to the arena, so its
   colours light the room as they turn white and vanish as they turn black. */
static __attribute__((noinline)) void boss_death_registers(const WorldState *w)
{
    enum { HIDDEN = 0x0200, AFFINE = 0x0300, SEMI_TRANSPARENT = 0x0400 };

    enum { ADD_OVER_LAYERS = 0x2F40, FULL_BOTH = 0x1010 };

    unsigned body;

    if (!w->battle.phase || !battle_boss_dying(&w->battle) ||
        !w->battle.script.program.object_add) {
        return;
    }
    body = w->battle.units[w->battle.death_actor].actor;
    for (unsigned i = 0; i < oam_count; ++i) {
        if (oam_info[i].actor == body && (oam[i * 4] & AFFINE) != HIDDEN) {
            oam[i * 4] |= SEMI_TRANSPARENT;
        }
    }
    g_video.bldcnt = ADD_OVER_LAYERS;
    g_video.bldalpha = FULL_BOTH;
    g_video.bldy = 0;
}

static __attribute__((noinline)) void field_registers(const WorldState *w)
{
    int sx = 0, sy = 0;
    window_shades_fade();
    int follows = background_follows_camera(w);
    g_video.dispcnt = (uint16_t)(0x1040 | (((1u << layer_count) - 1) << 8));
    if (!w->battle.phase) {
        field_layer_designation(w, video);
    }
    /* CD/0B51's shake moves the arena layers (CD/06C4), not the OBJs. */
    if (w->battle.phase && w->battle.script.on) {
        sx = w->battle.script.program.shake_x;
        sy = w->battle.script.program.shake_y;
    }
    for (unsigned i = 0; i < 4; i++) {
        g_video.bgcnt[i] =
            (uint16_t)(i < layer_count ? field_layers[i].priority | ((28 + i) << 8) : 0);
        int x = 0, y = 0;
        if (i < layer_count) {
            if (follows && field_layers[i].pad != FIELD_SEQUENCE_BG1_COPY) {
                const int16_t *origin = w->background_scroll[0];
                const int16_t *scroll = w->background_scroll[field_layers[i].source[0] >> 1];
                x = w->camera_x + scroll[0] - origin[0] + sx;
                y = w->camera_y + scroll[1] - origin[1] + sy;
            } else {
                x = background_position(w, i, 0) + sx;
                y = background_position(w, i, 1) + sy;
            }
        }
        g_video.scroll[i][0] = (uint16_t)(x & 255);
        g_video.scroll[i][1] = (uint16_t)(y & 255);
        fx_field_scroll[i][0] = g_video.scroll[i][0];
        fx_field_scroll[i][1] = g_video.scroll[i][1];
    }
    g_video.win0h = 0;
    if (video && w->iris_active) {
        iris_registers(w);
    }
    g_video.bldcnt = video ? video->bldcnt : 0;
    g_video.bldalpha = video ? video->bldalpha : 0;
    g_video.bldy = 0;
    fx_room_lights = (uint8_t)room_bg3_layers(w);
    fx_hidden_layers = (uint8_t)field_battle_hidden_layers(w);
    unsigned dark = fx_hidden_layers;
    if (room_bg3_shown(w)) {
        dark &= ~(unsigned)fx_room_lights;
    }
    g_video.dispcnt &= (uint16_t)~(dark << 8);
    g_video.bldcnt &= (uint16_t)~(dark | dark << 8);
    fx_bg_registers(w);
    fx_glow_registers(w);
    fx_light_registers(w);
    /* Before the window raster copies the layer controls. The stage lends no field
       layer, and its frame budget and stack have no room for the call. */
    if (!stage_on) {
        fx_field_loans(w);
    }
    if (stage_on) {
        fx_window_registers_stage(w);
    } else {
        fx_window_registers(w);
    }
    if (stage_on && w->battle.phase) {
        stage_registers(w);
    }
    (void)ambient_render(w, AMBIENT_REGISTERS);
    boss_death_registers(w);
    caption_registers(w);
    field_quad_registers(w);
    if (w->events.system[0x139] == 3 && (w->events.system[0x351] || w->wipe_held)) {
        wipe_registers(w);
    }
    /* A scene on the stage opens its windows above; the stage's raster carries them. */
    if (stage_on && !w->battle.phase) {
        stage_registers(w);
    }
    if (!stage_on && stage_curtain_close && stage_curtain_lines) {
        /* The fight's opening curtain closing over the field: the room shows inside. */
        g_video.dispcnt |= 0x2000;
        g_video.win0v = 160;
        g_video.win0h = stage_curtain_lines;
        g_video.winin = 0x3f;
        g_video.winout = 0x20;
    }
    hull_light_registers(w);
    cave_wall_window(w);
    field_light_objects(w);
    field_raster_registers(w);
    fx_bg_ramp(w);
    fx_bg_wave(w);
    fx_bg_line_scroll(w);
    fx_field_maps_publish();
}

/* SNES OBJs overlap in OAM order whatever their priority, which ranks
   them only against the BGs; GBA ranks OBJs by priority first. Field
   actors carry masks for this, and the world's own pieces cut each other
   (ambient_cut_piece). Anything else, such as the party over a world
   piece, takes no nearer priority than an earlier entry it overlaps, and
   present_oam's stable sort keeps OAM order. */
static __attribute__((noinline)) void world_obj_order(void)
{
    unsigned i, furthest = 0, others = 0;
    for (i = 0; i < oam_count; i++) {
        const OamInfo *e = oam_info + i;
        unsigned j, own = (oam[i * 4 + 2] >> 10) & 3, back = own;
        int piece = e->actor == WORLD_OBJ_TAG;
        others += !piece;
        if (piece && !others) {
            /* Pieces cut each other (ambient_cut_piece), and nothing else came first. */
            if (own > furthest) {
                furthest = own;
            }
            continue;
        }
        /* Only an earlier entry further back can move this one. */
        for (j = 0; back < furthest && j < i; j++) {
            const OamInfo *c = oam_info + j;
            unsigned front = (oam[j * 4 + 2] >> 10) & 3;
            if (front <= back || c->x1 <= e->x0 || c->x0 >= e->x1 || c->y1 <= e->y0 ||
                c->y0 >= e->y1) {
                continue;
            }
            if (c->actor == WORLD_OBJ_TAG && e->actor == WORLD_OBJ_TAG) {
                continue; /* cut by ambient_cut_piece */
            }
            back = front;
        }
        if (back != own) {
            oam[i * 4 + 2] = (uint16_t)((oam[i * 4 + 2] & ~0x0C00u) | (back << 10));
        }
        if (back > furthest) {
            furthest = back;
        }
    }
}

/* render_oam.s: `count` entries of `oam` stable by priority into `sorted`, the rest up to
   `limit` hidden, each entry's fourth halfword (the affine matrices) untouched. */
void render_oam_sort(uint16_t *sorted, const uint16_t *entries, unsigned count, unsigned limit);

static __attribute__((noinline)) void present_oam(void)
{
    render_oam_sort(oam_sorted, oam, oam_count, OAM_LIMIT);
    platform_queue_copy(oam_sorted, (volatile void *)0x07000000, OAM_LIMIT * 2);
}

/* The stage's frame, from its IWRAM bank: render_frame's own path for a fight on the stage,
   with the stage's copies of its hot functions. Returns 0, having done nothing, when the
   frame is not the stage's (a menu, a warp, naming, the fight ending): the caller then
   loads the field bank and draws it with render_frame, which also releases the stage. */
/* Whether the next frame is the stage's. This stays in the cartridge, outside
   both IWRAM banks, so the main loop can ask before it selects one: a frame
   the stage hands back (a menu, the fight's end) then loads no bank at all. */
int render_stage_frame_ready(const WorldState *w)
{
    return stage_on && !w->warp_active && w->events.special_active != 1 &&
           w->events.special_active != 2 && !w->menu && vram_mode == VRAM_TILES &&
           loaded == w->scene && video && stage_shown(w) &&
           stage_scene_room(w) == stage_camera.room;
}

static __attribute__((noinline)) void stage_background_animation(WorldState *w)
{
    background_animation(w);
    /* Publish the opaque copies with their source tiles at the same VBlank. */
    if ((stage_camera.frame & 3) == 3) {
        stage_lit_animate();
    }
}

/* Whether a page owned by the event is up and lit. A shop (2) dims the field itself,
   and a request that leaves the field (6 title, 7 reset, 8 credits, 9 sequence) keeps
   the scene's own brightness until it is taken, so a darkened scene stays dark. */
static __attribute__((noinline)) int special_page_lit(const WorldState *w)
{
    switch (w->events.special_active) {
    case 0:
    case 2:
    case 6:
    case 7:
    case 8:
    case 9:
        return 0;
    default:
        return 1;
    }
}

static __attribute__((noinline)) unsigned battle_exit_light(const WorldState *w, unsigned brightness)
{
    unsigned step = w->magus_fade;
    if (!step) {
        return brightness;
    }
    unsigned light = step <= MAGUS_FADE_STEPS ? MAGUS_FADE_STEPS - step
                                               : step - MAGUS_FADE_STEPS - 1;
    return brightness * light / MAGUS_FADE_STEPS;
}

static __attribute__((noinline)) void stage_shadow_flash(unsigned first_shadow, unsigned end_shadow)
{
    /* Shadows share HUD ink. Suppress just their objects when the floor
       washes out, leaving the cursor and text legible. */
    if (first_shadow != end_shadow && stage_floor_white()) {
        for (unsigned i = first_shadow; i < end_shadow; ++i) {
            oam[i * 4] = 0x0200; /* disabled, non-affine */
        }
    }
}

STAGE_HOT void stage_render_frame(WorldState *w)
{
    unsigned brightness = w->events.system[0x119] & 15;
    uint32_t started = profile_clock(), stamp;
    window_colour = (uint8_t)(w->events.system[SAVED_SCREEN_OPTIONS] & 7);
    g_video.affine_window = 0;
    g_video.mosaic = 0;
    g_render_profile[7] = brightness;
    if (special_page_lit(w) || w->frontier_scene) {
        brightness = 15;
    }
    last_menu = 0xff;
    update_field_layers(w);
    obj_area_update(w);
    stage_update(w);
    resume_screens = 0;
    stage_background_animation(w);
    stamp = profile_clock();
    g_render_profile[0] = stamp - started;
    ++obj_stamp;
    oam_count = 0;
    obj_uploads = 0;
    mask_used = 0;
    oam_mask_priority = 0;
    window(w);
    battle_popups(w);
    battle_status_icons(w);
    battle_crossbow(w);
    battle_gato_song(w);
    battle_cyclone(w);
    battle_script_effects_stage(w, 1);
    stage_negative_scan(w);
    g_render_profile[3] = profile_clock() - stamp;
    stamp = profile_clock();
    {
        unsigned first = oam_count;
        actors(w);
        after_actors(w, first);
    }
    battle_script_effects_stage(w, 0);
    unsigned first_shadow = oam_count;
    stage_shadows(w);
    unsigned end_shadow = oam_count;
    (void)ambient_render(w, AMBIENT_SPRITES);
    battle_target_brackets(w);
    g_render_profile[2] = profile_clock() - stamp;
    g_render_profile[4] = oam_count;
    g_render_profile[5] = obj_cache_count;
    g_render_profile[6] = obj_uploads;
    battle_script_bg3(w);
    fx_bg_prefetch(w);
    fx_fade_scan(w);
    flush_palette(battle_exit_light(w, brightness), palette_flash(&w->events));
    stage_shadow_flash(first_shadow, end_shadow);
    field_registers(w);
    present_oam();
    stage_wide_prefetch();
    g_debug[16] = 0;
    g_render_profile[1] = profile_clock() - started;
}

/* The screens that own all of VRAM in place of the field: the time
   tunnel and the time gauge. Kept out of the frame's IWRAM bank, which
   reaches them through this one call. */
static __attribute__((noinline)) int own_screen_frame(WorldState *w)
{
    if (w->warp_active) {
        gate_frame(w);
        return 1;
    }
    if (w->scene->world_map && world_ambient_gauge_shown(&w->ambient)) {
        gauge_frame(w);
        return 1;
    }
    return 0;
}

enum { NAMING_PAGE_LIT = 15 }; /* WorldState.map_light when a page is fully lit */

__attribute__((section(".fast_field"), target("arm"))) void render_frame(WorldState *w)
{
    unsigned i, brightness = w->events.system[0x119] & 15;
    uint32_t started = profile_clock(), stamp;
    window_colour = (uint8_t)(w->events.system[SAVED_SCREEN_OPTIONS] & 7);
    g_video.affine_window = 0;
    g_video.mosaic = 0;
    if (vram_mode == VRAM_NAMING && w->events.special_active != 1) {
        naming_leave(w);
    }
    if (own_screen_frame(w)) {
        g_render_profile[1] = profile_clock() - started;
        return;
    }
    g_render_profile[7] = brightness;
    /* Until a field naming's field fade ends, the field shows at its dimming brightness. */
    int naming_page = world_name_page_shown(w);
    if ((special_page_lit(w) && (w->events.special_active != 1 || naming_page)) ||
        w->frontier_scene) {
        brightness = 15;
    }
    if (naming_page) {
        naming_native(w);
        /* The page brightens and dims with the page fade (map_light 0..15):
           BLDY darkening of all layers and the backdrop, 16 being black. */
        if (w->map_light < NAMING_PAGE_LIT) {
            enum { DARKEN_ALL = 0x00ff };

            g_video.bldcnt = DARKEN_ALL;
            g_video.bldy =
                (uint16_t)(16 - (w->map_light * 16 + NAMING_PAGE_LIT - 1) / NAMING_PAGE_LIT);
        }
        g_render_profile[1] = profile_clock() - started;
        return;
    }
    if (world_shop_page_shown(w) || w->menu) {
        if (video && loaded == w->scene && field_layers != video->bg) {
            select_field_layers(w, FIELD_SEQUENCE_NONE);
        }
        bitmap_frame(w, w->menu == 2 || w->events.special_active == 2
                            ? w->map_light
                            : w->events.system[0x119] & 15);
        g_render_profile[1] = profile_clock() - started;
        return;
    }
    last_menu = 0xff;
    if (vram_mode != VRAM_TILES || loaded != w->scene) {
        load_field(w);
    } else if (video) {
        update_field_layers(w);
    }
    obj_area_update(w);
    if (stage_on || w->battle.phase) {
        stage_update(w);
    }
    if (stage_on) {
        /* The stage has just loaded (the field bank never draws it): this frame shows the
           backdrop, as the load's cut already does, and the next is the stage bank's. */
        g_video.dispcnt = 0;
        g_video.raster = 0;
        g_video.raster_width = 0;
        g_render_profile[1] = profile_clock() - started;
        return;
    }
    if (video) {
        stream_map(w);
        resume_screens = 0;
    }
    background_animation(w);
    stamp = profile_clock();
    g_render_profile[0] = stamp - started;
    ++obj_stamp;
    oam_count = 0;
    obj_uploads = 0;
    mask_used = 0;
    oam_mask_priority = 0;
    window(w);
    battle_popups(w);
    battle_status_icons(w);
    battle_crossbow(w);
    battle_gato_song(w);
    battle_cyclone(w);
    unsigned first, last, front0 = oam_count;
    {
#ifdef CTA_DEVELOPER_MENU
        g_oam_stages[0] = (uint8_t)front0;
#endif
        battle_script_effects(w, 1);
        g_render_profile[3] = profile_clock() - stamp;
        stamp = profile_clock();
        /* BG3's high-priority tiles cover every sprite (BGMODE $49): while
           the effect layer shows on GBA priority 0, the actors step back one. */
        first = oam_count;
        actors(w);
        after_actors(w, first);
        last = oam_count;
        battle_script_effects(w, 0);
#ifdef CTA_DEVELOPER_MENU
        g_oam_stages[1] = (uint8_t)first;
        g_oam_stages[2] = (uint8_t)last;
        g_oam_stages[3] = (uint8_t)oam_count;
#endif
        if (w->battle.phase && (front0 != first || last != oam_count)) {
            fx_obj_order(w, front0, first, last);
        }
    }
    (void)ambient_render(w, AMBIENT_SPRITES);
    if (w->battle.phase) {
        battle_target_brackets(w);
    }
    g_render_profile[2] = profile_clock() - stamp;
    g_render_profile[4] = oam_count;
    g_render_profile[5] = obj_cache_count;
    g_render_profile[6] = obj_uploads;
    battle_script_bg3(w);
    fx_bg_prefetch(w);
    fx_fade_scan(w);
    flush_palette(battle_exit_light(w, brightness), palette_flash(&w->events));
    field_registers(w);
    fx_math_objects(w, front0, last);
    fx_invert_colours(w, first, last);
    if (w->scene->world_map && !w->battle.phase) {
        world_obj_order();
    }
    /* The field bank sorts the small OAM lists directly in IWRAM. */
    {
        unsigned p, n = 0;
        for (p = 0; p < 4; p++) {
            for (i = 0; i < oam_count; i++) {
                if (((oam[i * 4 + 2] >> 10) & 3) == p) {
                    *(uint32_t *)(oam_sorted + n * 4) = *(const uint32_t *)(oam + i * 4);
                    oam_sorted[n * 4 + 2] = oam[i * 4 + 2];
                    ++n;
                }
            }
        }
    }
    for (i = oam_count; i < OAM_LIMIT; i++) {
        oam_sorted[i * 4] = 0x0200;
    }
    platform_queue_copy(oam_sorted, (volatile void *)0x07000000, OAM_LIMIT * 2);
    g_debug[16] = 0;
    if (w->battle.phase) {
        fx_loans_warm(w);
    }
    if (w->scene->id == CT_DREAM_BATTLE_SCENE) {
        eclipse_prepare(w);
    }
    g_render_profile[1] = profile_clock() - started;
}
