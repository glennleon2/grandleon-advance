/* Per-frame game logic: -O2 here (Thumb in ROM), as GBA engines build theirs;
   the rest of the cartridge stays -Os to keep IWRAM within budget. */
#pragma GCC optimize("O2")
#include "lavos_resume.h"
#include "lavos_stage.h"
#include "world.h"
#include "settings.h"
#include "opening_scene_index.h"
#include "world_labels.h"
#ifdef CTA_DEVELOPER_MENU
#include "battle_lab.h"
#endif
#include "field_animation.h"
#include "battle_stats.h"
#include "battle_data.h"
#include "camera_pan.h"
#include "checkpoint.h"
#include "platform.h"
#include "actor_collision.h"
#include "audio.h"
#include "dream_field_assets.h"
#include "dream_progress.h"
#include "sanctum.h"
#include "shop.h"
#include "source_divergence.h"
#include "dialogue_portrait.h"
#include "dream_battle.h"
#include "dream_routes.h"
#include "storage_packet.h"
#include "arena.h"
#include "area_map.h"
#include "held_scroll.h"
#include "menu_sound.h"
#include "visit_rooms.h"
#include <string.h>

/* Norstein Bekkler's stage. L and R raise the player's arms in his game of mimicry, over
   his messages too. */
enum { BEKKLER_STAGE_SCENE = 434 };

static const CtOpeningScene introduction = {
    .id = 271, .width = 240, .height = 160, .map_w = 15, .map_h = 10, .name = "1000 A.D."};
extern const CtOpeningScene ct_event_stages[];
extern const unsigned ct_event_stage_count;

/* Keep the original opaque sprite bounds when framing a battle. Gato's
   head rises55px above his feet, beyond the ordinary40px actor allowance.
   Include his singing cells before the first cast so the camera stays put. */
static __attribute__((optimize("O2"))) void actor_bounds_measure(const EventActor *a, int bounds[4])
{
    unsigned i, n;
    bounds[0] = -16;
    bounds[1] = -40;
    bounds[2] = 16;
    bounds[3] = 4;
    /* This runs for every combatant on each battle frame. The ROM's dense
       index remains constant-time as the extracted catalogue grows. */
    i = a->sprite < 512 ? ct_opening_sprite_indices[a->sprite] : 0xffff;
    if (i < ct_opening_sprite_count) {
        const CtOpeningSprite *s = ct_opening_sprites + i;
        for (n = 0; n < (a->sprite == 402 ? 4u : 1u); n++) {
            unsigned assembly = n ? 12 + n : a->animation, frame = s->assembly_frames[assembly];
            const uint8_t *b;
            int x0, y0, x1, y1;
            if (frame >= s->frame_count) {
                continue;
            }
            b = s->frame_bounds + frame * 4;
            if (b[2] <= b[0] || b[3] <= b[1]) {
                continue;
            }
            x0 = (int)b[0] - s->anchor_x;
            y0 = (int)b[1] - s->anchor_y;
            x1 = (int)b[2] - s->anchor_x;
            y1 = (int)b[3] - s->anchor_y;
            if (x0 < bounds[0]) {
                bounds[0] = x0;
            }
            if (y0 < bounds[1]) {
                bounds[1] = y0;
            }
            if (x1 > bounds[2]) {
                bounds[2] = x1;
            }
            if (y1 > bounds[3]) {
                bounds[3] = y1;
            }
        }
    }
}

/* An actor's opaque rectangle relative to its feet in the first pose, which stays the
   same while it talks or gestures. */
static void actor_standing_bounds(const EventActor *a, int bounds[4])
{
    enum { WIDTH = 16, HEIGHT = 32, SPRITE_IDS = 512 };

    const CtOpeningSprite *s;
    const uint8_t *box;
    unsigned index = a->sprite < SPRITE_IDS ? ct_opening_sprite_indices[a->sprite] : 0xffff;

    bounds[0] = -WIDTH / 2;
    bounds[1] = -HEIGHT;
    bounds[2] = WIDTH / 2;
    bounds[3] = 0;
    if (index >= ct_opening_sprite_count) {
        return;
    }
    s = ct_opening_sprites + index;
    if (s->assembly_frames[0] >= s->frame_count) {
        return;
    }
    box = s->frame_bounds + s->assembly_frames[0] * 4;
    if (box[2] <= box[0] || box[3] <= box[1]) {
        return;
    }
    for (unsigned i = 0; i < 4; i++) {
        bounds[i] = (int)box[i] - (i & 1 ? s->anchor_y : s->anchor_x);
    }
}

/* How far E6's drift still displaces the view from the lead. */
static int view_scroll(const WorldState *w, unsigned axis)
{
    return w->background_scroll[0][axis] - w->view_scroll_spent[axis];
}

static void view_scroll_spend(WorldState *w, unsigned axis)
{
    w->view_scroll_spent[axis] = w->background_scroll[0][axis];
}

#include "world_battle_view.inc"

static void gate_snapshot(const WorldState *w)
{
    g_gate_debug[0] = w->warp_active;
    g_gate_debug[1] = (uint32_t)&w->gate;
    g_gate_debug[2] = w->gate.frames;
    g_gate_debug[3] = w->gate.counter;
    g_gate_debug[4] = w->gate.window;
    g_gate_debug[5] = w->gate.shown_radius;
    g_gate_debug[6] = w->gate.next_radius;
    g_gate_debug[7] = w->gate.brightness;
}

uint8_t world_original_facing(uint8_t facing)
{
    static const uint8_t order[4] = {1, 0, 2, 3};
    return order[facing & 3];
}

uint8_t world_game_facing(uint8_t facing)
{
    static const uint8_t order[4] = {1, 0, 2, 3};
    return order[facing & 3];
}

const CtOpeningScene *world_find_scene(uint16_t id)
{
    unsigned i;
    if (id == 271) {
        return &introduction;
    }
    i = ct_opening_scene_index(id);
    if (i < CT_OPENING_SCENE_COUNT) {
        return ct_opening_scenes + i;
    }
    for (i = 0; i < ct_event_stage_count; i++) {
        if (ct_event_stages[i].id == id) {
            return ct_event_stages + i;
        }
    }
    return dream_field_scene(id);
}

static int absolute(int value)
{
    return value < 0 ? -value : value;
}

/* C0:7399 sets the field's row and column masks, separately from the
   authored camera box. Keep one mutable copy of the source properties. */
int field_grid_mask(unsigned size)
{
    return size <= 16 ? 0x0f : size <= 32 ? 0x1f : 0x3f;
}

static int field_property_index(const CtOpeningScene *scene, int x, int y)
{
    if (x < 0 || y < 0) {
        return -1;
    }
    if (x >= scene->map_w || y >= scene->map_h) {
        if (scene->world_map) {
            return -1;
        }
        if (x >= scene->map_w) {
            if (x * 16 >= scene->x + scene->width) {
                return -1;
            }
            x &= field_grid_mask(scene->map_w);
        }
        if (y >= scene->map_h) {
            if (y * 16 >= scene->y + scene->height) {
                return -1;
            }
            y &= field_grid_mask(scene->map_h);
        }
        if (x >= scene->map_w || y >= scene->map_h) {
            return -1;
        }
    }
    return y * scene->map_w + x;
}

uint64_t world_floor_row(const WorldState *w, int tx0, int count, int ty)
{
    enum { SHAPE_WALL = 1, PLANE_WALL = 0, ROW_BITS = 64, TILE_CENTRE = 0x80 };

    uint64_t bits = 0;
    int i;
    if (w->scene->world_map || !w->collision_tiles) {
        return 0;
    }
    if (count > ROW_BITS) {
        count = ROW_BITS;
    }
    for (i = 0; i < count; i++) {
        int index = field_property_index(w->scene, tx0 + i, ty);
        const CollisionTile *tile;
        if (index < 0) {
            continue;
        }
        tile = w->collision_tiles + index;
        /* Floor by shape and plane, or a tile the party can stand on at its
           centre on its current plane: the 600 AD Truce interiors are
           shape 1 throughout, walkable on plane 1 by their flags. */
        if ((tile->shape != SHAPE_WALL && tile->zplane != PLANE_WALL) ||
            !collision_probe(tile, TILE_CENTRE, TILE_CENTRE, w->plane, NULL)) {
            bits |= (uint64_t)1 << i;
        }
    }
    return bits;
}

int world_probe(const WorldState *w, int x, int y, CollisionResult *result)
{
    CollisionTile tile;
    unsigned i, count;
    int index = field_property_index(w->scene, x >> 4, y >> 4);
    if (result) {
        memset(result, 0, sizeof(*result));
    }
    if (index < 0) {
        return 1;
    }
    if (w->scene->world_map) {
        /* ROM world collision property: the low three bits select terrain.
           The mask is supplied by the extractor from the original table. */
        unsigned cx = (unsigned)x / 8, cy = (unsigned)y / 8;
        unsigned property;
        if (!cx || !cy || cx >= 192 || cy >= 128) {
            return 1;
        }
        property = world_ambient_property(&w->ambient, cx - 1, cy - 1) |
                   world_ambient_property(&w->ambient, cx, cy - 1);
        if (result) {
            memset(result, 0, sizeof(*result));
        }
        return (property & 3) != 0;
    }
    if (!w->scene->shape && !w->scene->properties) {
        return 0;
    }
    /* The original probes its 12.4 foot word, one subpixel above the feet
       (y*16-1): a wall tile starting at row y only blocks feet below y. */
    y = y * 16 - 1;
    if (y < 0) {
        return 1;
    }
    const CtOpeningTreasure *chests = world_treasures(w, &count);
    for (i = 0; i < count; i++) {
        const CtOpeningTreasure *chest = chests + i;
        if (chest->x == (unsigned)x / 16 && chest->y == (unsigned)y / 256) {
            return 1;
        }
    }
    index = field_property_index(w->scene, x >> 4, y >> 8);
    if (index < 0) {
        return 1;
    }
    tile = w->collision_tiles[index];
    return collision_probe(&tile, (uint8_t)((x & 15) * 16), (uint8_t)y, w->plane, result);
}

static int battle_arena_blocked(void *context, const EventActor *actor, int x, int y)
{
    const WorldState *w = context;
    int index;
    (void)actor;
    /* CC:E4A2 combines $2B23 bit7 (mover solid) and $2A23 bit7
       (battle wall). C1:2926 tests the two flags independently. */
    if (!w->scene->shape && !w->scene->properties) {
        return 0;
    }
    index = field_property_index(w->scene, x >> 4, y >> 4);
    if (index < 0) {
        return CT_BATTLE_MOVE_SOLID;
    }
    unsigned flags = w->collision_tiles[index].mover;
    return ((flags & COLLISION_MOVER_SOLID) ? CT_BATTLE_MOVE_SOLID : 0) |
           ((flags & COLLISION_BATTLE_WALL) ? CT_BATTLE_MOVE_WALL : 0);
}

static int mover_blocked(void *context, int32_t fx, int32_t fy)
{
    const WorldState *w = context;
    int index;
    if (!w->scene->shape && !w->scene->properties) {
        return 0;
    }
    index = field_property_index(w->scene, (uint16_t)fx >> 8, (uint16_t)fy >> 8);
    /* Source ACFD reads prop2 bit7 at the tentative foot's tile. This
       packed bit is deliberately separate from player's slope and plane. */
    return index < 0 || (w->collision_tiles[index].mover & 1) != 0;
}

/* C0:9AE3/9BDD: collision shape 30 is a climbing face (the prison's outer
   wall). It sets $5E=4, which C0:9E22 publishes as $1D34 for the lead and
   its trail; C0:9BE1 also caps the X speed at $10 there. */
static int field_climb_at(const WorldState *w, int x, int y)
{
    int index;
    if (w->scene->world_map || (!w->scene->shape && !w->scene->properties)) {
        return 0;
    }
    index = field_property_index(w->scene, x >> 4, (y - 1) >> 4);
    return index >= 0 && w->collision_tiles[index].shape == 30;
}

#include "world_camera.inc"

/* C3/02DD folds the field clock, scratch bytes and latched beam counters
   into the edge generator's seed. Use the GBA beam as its timing input. */
static uint8_t wipe_seed(const WorldState *w, unsigned first)
{
    const uint8_t *s = w->events.system;
    unsigned horizontal = (platform_cycles() % 1232) / 4, vertical = (REG_VCOUNT + 32) & 255;
    unsigned sum = 0xfd + s[0x386], state = sum & 255;
    sum = (first ? 0x67u : 4u) + state + (sum >> 8);
    sum = (sum & 255) + (w->events.frame & 255) + (sum >> 8);
    sum = (sum & 255) + (horizontal & 255) + ((sum & 255) >= 0x21);
    int diff = (int)(sum & 255) - (int)vertical - 1 + (int)(sum >> 8);
    sum = (uint8_t)diff + state + (diff >= 0);
    sum = (sum & 255) + s[0xf0] + (sum >> 8);
    sum = ((sum & 255) ^ s[0xf2]) + s[0xf4] + (sum >> 8);
    return (uint8_t)((sum & 255) - vertical - 1 + (sum >> 8));
}

/* C0/220E /2269. The open window persists after its radius finishes; close
   disables it only on the frame following the final radius-zero build. */
static void iris_tick(WorldState *w)
{
    uint8_t *s = w->events.system;
    if (s[0x139] == 1) {
        if (s[0x13c] >= s[0x13d]) {
            s[0x139] = 0;
            --s[0x13c];
        }
        w->iris_active = 1;
        w->iris_radius = s[0x13c]++;
    } else if (s[0x139] == 2) {
        if (!s[0x13c]) {
            s[0x139] = 0;
            w->iris_active = 0;
            w->iris_radius = 0;
        } else {
            w->iris_active = 1;
            w->iris_radius = --s[0x13c];
        }
    } else if (s[0x139] == 3 && s[0x350]) {
        unsigned closing = s[0x350] == 2, first = !s[0x351];
        w->wipe_held = 0;
        s[EVENT_FIELD_TMW] = s[EVENT_FIELD_TSW] = 0x17;
        s[0xbd9] = s[0xbda] = s[0xbdb] = 0x88;
        s[0xbdc] = 0;
        s[0xbdd] = 0xff;
        s[0x128] |= 0x80;
        s[0x119] = 15;
        /* The finished wipe's HDMA table stays in place, so a closed
           curtain keeps the screen black until the next load or wipe
           (wipe_held; $0350/$0351 clear as on the SNES). */
        if (++s[0x351] >= 32) {
            s[0x350] = s[0x351] = 0;
            w->wipe_held = 1;
        } else {
            if (first) {
                memset(w->wipe_edges, closing ? 255 : 0, sizeof w->wipe_edges);
            }
            s[0x386] = wipe_seed(w, first);
            field_wipe_step(w->wipe_edges, closing, s[0x386], event_random_table);
        }
    }
}

/* C0/9238..93DE: E6 adds signed 4.4 speeds to signed byte remainders.
   Whole pixels truncate toward zero; a zero duration keeps drifting. The
   current Telepod script moves BG3 independently of the field camera. */
static void background_tick(WorldState *w)
{
    uint8_t *s = w->events.system;
    unsigned layer, axis;
    /* $0400 counts field frames; C0/91F8 turns its low bits into F4's shake. */
    if (!++s[0x400]) {
        ++s[0x401];
    }
    if (s[0x1bc]) {
        unsigned mode = s[0x400];
        uint8_t speed = (uint8_t)((mode & 1) ? 0xf0 : 0x10);
        s[0x1d4e] = (uint8_t)((mode & 4) && s[0x1d0a] ? speed : 0);
        s[0x1d4f] = (uint8_t)((mode & 2) && s[0x1d0e] ? speed : 0);
    }
    for (layer = 0; layer < 3; layer++) {
        for (axis = 0; axis < 2; axis++) {
            unsigned speed = 0x1d24 + layer * 2 + axis, acc = 0x1d3b + layer * 2 + axis;
            unsigned base = layer ? s[0x1d37 + (layer - 1) * 2 + axis] : 0;
            unsigned detached = layer && (s[0x1d36] & (1u << layer));
            int value =
                (int8_t)(uint8_t)(s[acc] + s[speed] + base + (detached ? 0 : s[0x1d4e + axis]));
            int pixels = value / 16;
            s[acc] = (uint8_t)(value - pixels * 16);
            w->background_scroll[layer][axis] =
                (int16_t)(w->background_scroll[layer][axis] + pixels);
            if (!layer && pixels && !w->scene->world_map) {
                field_camera_set(&w->events, axis, field_camera_pixel(&w->events, axis) + pixels);
            }
            if (layer == 2 && w->caption.enabled) {
                unsigned at = 0x1d8f + axis * 2;
                unsigned scroll = (s[at] | (unsigned)s[at + 1] << 8) + (unsigned)pixels;
                s[at] = (uint8_t)scroll;
                s[at + 1] = (uint8_t)(scroll >> 8);
            }
        }
    }
    if (s[0x1d4d] && !--s[0x1d4d]) {
        memset(s + 0x1d24, 0, 6);
    }
}

/* C0:188C calls C0:2C41 on every battle frame. It works on the battle's saved
   copy of the field's $1D page ($7F:3415 = $1D35): each detached BG2/BG3
   (bits 1/2) adds only its map-header base speed ($1D37..$1D3A) to its 4.4
   remainder ($1D3D..$1D40) and moves its position ($1D8B..$1D91), so the
   Flea room's starfield keeps drifting through the fight. E6 speeds are not
   applied. */
static void battle_background_tick(WorldState *w)
{
    uint8_t *s = w->events.system;
    unsigned layer;
    unsigned axis;

    for (layer = 1; layer < 3; layer++) {
        if (!(s[0x1d35] & (1u << layer))) {
            continue;
        }
        for (axis = 0; axis < 2; axis++) {
            unsigned speed = 0x1d37 + (layer - 1) * 2 + axis;
            unsigned remainder = 0x1d3b + layer * 2 + axis;
            int value = (int8_t)(uint8_t)(s[remainder] + s[speed]);
            int pixels = value / 16;

            s[remainder] = (uint8_t)(value - pixels * 16);
            w->background_scroll[layer][axis] =
                (int16_t)(w->background_scroll[layer][axis] + pixels);
        }
    }
}

/* Whoever stands by at a fight keeps its idle loop. On the SNES the field's animation
   timers ($1601) stop until the fight ends; see DIV-012 in docs/source-divergences.md. */
static void battle_bystanders_tick(WorldState *w)
{
    enum { STANDING = 0, MODE_FIELD = 0, MODE_LOOP = 1, MASK_BITS = 32 };

    uint32_t fighters[(EVENT_MAX_ACTORS + MASK_BITS - 1) / MASK_BITS] = {0};

    if (battle_magus_stage(&w->events)) {
        return; /* Magus's stage shows nobody but the fighters */
    }

    for (unsigned i = 0; i < BATTLE_UNITS; ++i) {
        const CtBattleUnit *unit = w->battle.units + i;
        if (unit->present && unit->actor < EVENT_MAX_ACTORS) {
            fighters[unit->actor / MASK_BITS] |= 1u << unit->actor % MASK_BITS;
        }
    }
    for (unsigned i = 0; i < w->events.actor_count; ++i) {
        EventActor *a = w->events.actors + i;
        if (a->visible && !a->dead && !a->moving &&
            !(fighters[i / MASK_BITS] >> i % MASK_BITS & 1) &&
            (a->animation_mode == MODE_LOOP ||
             (a->animation_mode == MODE_FIELD && a->animation == STANDING))) {
            ++a->animation_tick;
        }
    }
}

/* C0:A88D and A947 publish the source allocator's activation byte.
   The renderer uses its own crop. */
static void object_window(WorldState *w)
{
    unsigned i;
    EventVm *v = &w->events;
    int left = v->system[0x1d0a] - 4, right = v->system[0x1d0c] + 4;
    int top = v->system[0x1d0e] - 2, bottom = v->system[0x1d10] + 5;
    for (i = 0; i < w->events.actor_count; i++) {
        const EventActor *a = v->actors + i;
        int x = (uint8_t)((a->fixed_x >> 8) * 2), y = (uint8_t)((a->fixed_y >> 8) * 2);
        int min_y = a->defined ? top : top + 2;
        /* C0/A947 also arms sprite-less coordinate objects. Their source
           contact functions must see the same movement feeler as people. */
        uint8_t *active = v->system + 0x0F00 + i * 2;
        /* C0:A86B dispatches coordinate objects directly to A947. Hiding
           their drawing with 91 does not disable the contact box. */
        int enabled = a->visible || (!a->defined && !(v->system[0x1a81 + i * 2] & 0x80));
        int inside = enabled && !a->dead && a->positioned && x >= left && x < right &&
                     y >= min_y && y < bottom;
        if (inside && !*active) {
            event_object_activated(v, i);
        }
        *active = inside ? 0x80 : 0;
    }
}

static void audio_request(WorldState *w, uint8_t kind, uint8_t a, uint8_t b, uint8_t c)
{
    enum {
        PLAY_SONG = 0xEA,
        SOUND_COMMAND = 0xEC,
        SONG_START = 0x10,
        SONG_TABLE_B = 0x11,
        SONG_SAVE = 0x14,
        SONG_SAVE_TABLE_B = 0x15,
        FADE_SONG = 0xEB,
        FADE_ALL = 0x80,
        FADE_MUSIC = 0x81,
        STOP_ALL = 0xF0,
        STOP_MUSIC = 0xF1
    };

    uint8_t *q;
    if (w->audio_count >= WORLD_AUDIO_QUEUE) {
        return;
    }
    if (kind == SOUND_COMMAND && (a == SONG_SAVE || a == SONG_SAVE_TABLE_B) && b != audio_song()) {
        w->reward_fanfare = b;
        w->reward_music_state = WORLD_REWARD_MUSIC_CANDIDATE;
    } else if (kind == PLAY_SONG ||
               (kind == SOUND_COMMAND &&
                (a == SONG_START || a == SONG_TABLE_B || a == STOP_ALL || a == STOP_MUSIC)) ||
               (kind == FADE_SONG && !b) ||
               (kind == SOUND_COMMAND && (a == FADE_ALL || a == FADE_MUSIC) && !c)) {
        w->reward_music_state = WORLD_REWARD_MUSIC_OFF;
    }
    q = w->audio_queue[w->audio_count++];
    q[0] = kind;
    q[1] = a;
    q[2] = b;
    q[3] = c;
}

#include "world_tiles.inc"

/* An E7 seek directly followed by D9 (party battle positions) or D8 (battle)
   scrolls the SNES view onto a fight's arena; the 600 A.D. Guardia Forest
   ambushes use E7 D9 D8. When the handheld crop already lies inside that
   SNES view it holds still, and the battle entry pans once to the
   formation, instead of a short seek pan followed by a second entry pan. */
static int seek_starts_battle(const WorldState *w, const EventEffect *seek)
{
    unsigned next;
    if (!seek->source || battle_magus_stage(&w->events)) {
        return 0;
    }
    next = seek->source[seek->length];
    return next == 0xD8 || next == 0xD9;
}

static int battle_seek_holds(const WorldState *w, const EventEffect *seek)
{
    int view_x = seek->args[0] * 16, view_y = seek->args[1] * 16;
    if (!seek_starts_battle(w, seek)) {
        return 0;
    }
    int height = source_crop_applies(w) ? SOURCE_LINES_DRAWN : BONUS_ARENA_HEIGHT;
    return w->camera_x >= view_x && w->camera_x + CROP_W <= view_x + SOURCE_COLUMNS &&
           w->camera_y >= view_y && w->camera_y + CROP_H <= view_y + height;
}

/* A seek's aim shows the SNES view's upper rows. An enemy waiting higher in
   that view (the sleeping Mutant at the top right of Lab 16, scene 213) was
   cut at the top, and the battle entry then panned a second time to show it.
   Before a battle, raise the aim so each visible enemy in the view shows from
   its E4 cursor row (byte 6, the top of its sprite) with the battle's comfort
   margin, as long as the lead's feet stay inside the battle's field rows. */
static int battle_seek_aim_y(const WorldState *w, const EventEffect *seek, int aim)
{
    enum { SNES_VIEW_W = 256, SNES_VIEW_H = 224 };

    const EventVm *v = &w->events;
    int view_x = seek->args[0] * 16, view_y = seek->args[1] * 16;
    int y0 = battle_field_top(v), top = aim + y0 + BATTLE_PAN_COMFORT, raised;
    unsigned i;

    if (!seek_starts_battle(w, seek) || v->player_actor >= v->actor_count) {
        return aim;
    }
    for (i = 0; i < v->actor_count; i++) {
        const EventActor *a = v->actors + i;
        int sprite_top;
        const uint8_t *record = battle_enemy_record(a->sprite);
        if (!a->visible || !a->positioned || a->dead || !record) {
            continue;
        }
        if (a->x < view_x || a->x >= view_x + SNES_VIEW_W || a->y < view_y ||
            a->y >= view_y + SNES_VIEW_H) {
            continue;
        }
        sprite_top = a->y + (int8_t)record[6];
        if (sprite_top < top) {
            top = sprite_top;
        }
    }
    raised = top - y0 - BATTLE_PAN_COMFORT;
    if (v->actors[v->player_actor].y > raised + y0 + BATTLE_FIELD_H) {
        return aim;
    }
    return raised;
}

static void effects(WorldState *w)
{
    unsigned ei, layer;
    for (ei = 0; ei < w->events.effect_count; ei++) {
        const EventEffect *effect = w->events.effects + ei;
        const uint8_t *a = effect->args;
        field_caption_effect(&w->caption, effect);
        if (effect->opcode == 0xFF &&
            field_sequence_command(&w->sequence, &w->events, a[0], a + 1)) {
            continue;
        }
        if (effect->opcode >= 0xe8 && effect->opcode <= 0xee) {
            audio_request(w, effect->opcode, a[0], a[1], a[2]);
            continue;
        }
        if (effect->opcode == 0x85) {
            field_camera_center(&w->events, a[0] * 16, a[1] * 16 + 1, DS_VIEW_ROWS);
            w->camera_seeking = 0;
            w->camera_held = 0;
            w->camera_scripted = CAMERA_SCRIPTED_X | CAMERA_SCRIPTED_Y | CAMERA_CENTERED_DS;
            w->camera_returning = CAMERA_CUT;
            continue;
        }
        if (effect->opcode == 0xe7) {
            /* The operands are the SNES view's corner. Show its middle columns
               and the upper rows of the 170 above its battle HUD, so the scene above the party
               stays on screen:
               the same place a fight set up by this seek is framed from. */
            w->camera_seek_x =
                (int16_t)clamp(a[0] * 16 + 8, w->scene->x, w->scene->x + w->scene->width - 240);
            w->camera_seek_y = (int16_t)clamp(
                battle_seek_aim_y(w, effect, a[1] * 16 + (w->scene->id == 423 ? 32 : 30)),
                w->scene->y, w->scene->y + w->scene->height - 160);
            if (battle_seek_holds(w, effect)) {
                w->camera_seek_x = w->camera_x;
                w->camera_seek_y = w->camera_y;
            }
            /* Combat seeks retain their formation framing when the field script hands over. */
            w->camera_scripted &=
                (uint8_t)~(CAMERA_BATTLE_VIEW | CAMERA_HELD_CROP | CAMERA_SCENERY_PAN);
            if (seek_starts_battle(w, effect)) {
                w->camera_scripted |= CAMERA_BATTLE_VIEW;
            }
            w->camera_seeking = 1;
            w->camera_held = 0;
            w->speaker_shift = 0;
            w->camera_returning = 2;
            continue;
        }
        if (effect->opcode == 0xe6) {
            uint8_t *s = w->events.system;
            for (layer = 0; layer < 3; layer++) {
                if (a[2] & (1u << layer)) {
                    s[0x1d24 + layer * 2] = a[0];
                    s[0x1d25 + layer * 2] = a[1];
                }
            }
            s[0x1d4d] = a[3];
            if ((a[2] & 1) && !w->scene->world_map && !battle_magus_stage(&w->events)) {
                camera_scroll_begin(w, a[0], a[1]);
                /* E7 and E6 both move the source BG1 scroll; the later one
                   owns the view. A held E7 framing would keep the camera from
                   following this scroll (Good Night, scene 240, pans its
                   sleepers off screen before "THE END"). The axis it does not
                   scroll stays where E7 put the source view. */
                if ((a[0] || a[1]) && w->camera_seeking) {
                    w->camera_scripted |= 3;
                    w->camera_seeking = 0;
                }
            }
            continue;
        }
        if (effect->opcode == 0xff && a[0] == 0x90) {
            uint8_t *s = w->events.system;
            s[0x139] = 1;
            s[0x13a] = a[1];
            s[0x13b] = a[2];
            s[0x13c] = 0;
            s[0x13d] = a[3];
            continue;
        }
        if (effect->opcode == 0xff && a[0] == 0x91) {
            w->events.system[0x139] = 2;
            continue;
        }
        if (effect->opcode == 0xff && a[0] >= 0x80 && a[0] <= 0x8f) {
            /* The standalone time tunnel owns the display before reentry.
               Its source scratch state never replaces persistent story data. */
            w->warp_active = (uint8_t)gate_warp_open(&w->gate, a[0]);
            if (!w->warp_active) {
                w->frontier_scene = w->events.transition_scene;
            }
            continue;
        }
        if (effect->opcode != 0xe4 && effect->opcode != 0xe5) {
            continue;
        }
        if (a[2] < a[0] || a[3] < a[1]) {
            continue;
        }
        ++w->tile_revision;
        for (layer = 0; layer < 3; layer++) {
            const CtOpeningLayer *l = w->scene->layers + layer;
            unsigned copy_low = a[6] & (1u << layer);
            unsigned copy_high = (layer < 2) ? (a[6] & (8u | (64u << layer))) : 0;
            if ((!copy_low && !copy_high) || !l->tiles || l->width * l->height > WORLD_MAX_TILES) {
                continue;
            }
            edit_layer(w, layer);
            copy_tile_rect(w, layer, a, copy_low, copy_high);
        }
        if ((a[6] & 0x38) && (w->scene->shape || w->scene->properties)) {
            (void)world_edit_properties(w);
            copy_property_rect(w, a);
        }
    }
}

volatile uint32_t g_scene_load_profile[6];

#include "world_entry.inc"

void world_intro_begin(WorldState *w)
{
    unsigned count = w->audio_count;
    w->world_intro = 0;
    if (!enter(w, 0x1F0, 0x3F * 8, 0x38 * 8, 0)) {
        return;
    }
    /* Scene 0 arrives without the world's song: the opening's own 3D 11. */
    w->audio_count = (uint8_t)count;
    w->events.system[0x104] = 0x80;
    world_ambient_begin(&w->ambient, 0, 0x80, 0x3F * 8 - 128, 0x38 * 8 - 112, w->events.global,
                        w->events.system + SAVED_PARTY);
    bind_world_ambient(w);
    w->events.actors[0].visible = 0;
    w->events.system[0x119] = 0;
    w->world_intro = 1;
    camera(w);
    w->background_origin[0] = w->camera_x;
    w->background_origin[1] = w->camera_y;
}

static void intro_tick(WorldState *w)
{
    WorldAmbient *a = &w->ambient;
    world_ambient_tick(a, 0, 0);
    ambient_changes(w);
    ambient_audio(w);
    w->events.system[0x119] = (uint8_t)world_ambient_brightness(a);
    camera(w);
    if (a->exit_pending) {
        /* Op 05 (C2:1100) names the field tile; C0's arrival convention. */
        w->world_intro = 0;
        (void)enter(w, a->exit_scene, a->exit_x * 16 + 8, a->exit_y * 16 + 16, a->exit_flags);
    }
}

enum {
    WORLD_RESET_BYTES = sizeof(WorldState) - sizeof(EventVm),
    WORLD_RESET_DMA_WORDS = 512,
};

typedef char AlignedWorldReset[(sizeof(EventVm) % sizeof(uint32_t) == 0 &&
                                WORLD_RESET_BYTES % sizeof(uint32_t) == 0)
                                   ? 1
                                   : -1];

void world_init(WorldState *w)
{
    /* event_init owns its arena; do not clear that arena twice at boot. */
    uint32_t *reset = (uint32_t *)((uint8_t *)w + sizeof(w->events));
    unsigned remaining = WORLD_RESET_BYTES / sizeof(uint32_t);
    /* Leave room for VBlank and serial service between large clears. */
    while (remaining) {
        unsigned words = remaining > WORLD_RESET_DMA_WORDS ? WORLD_RESET_DMA_WORDS : remaining;
        platform_fill32(0, reset, words);
        reset += words;
        remaining -= words;
    }
    game_init(&w->player);
    event_init(&w->events);
    battle_stats_new_game(&w->events);
    (void)enter(w, 271, 136, 144, 2);
    gate_snapshot(w);
    w->transitions = 0;
}

int world_resume(WorldState *w, uint16_t scene, int16_t x, int16_t y, uint8_t facing)
{
    /* enter() stands the lead at x,y unless the location's own script places it. */
    return enter(w, scene, x, y, facing) && !w->events.fault;
}

int world_sequence_resume(WorldState *w)
{
    /* DD/DE stages these without starting a field transition. The C3
       display owner reloads the staged location on return. */
    EventVm *v = &w->events;
    return world_resume(w, v->transition_scene, v->transition_x, v->transition_y,
                        v->transition_facing);
}

static uint16_t vehicle_keys(uint16_t keys)
{
    return (uint16_t)(((keys & GAME_KEY_A) ? 0x80 : 0) | ((keys & GAME_KEY_B) ? 8 : 0) |
                      ((keys & GAME_KEY_SELECT) ? 4 : 0) | ((keys & GAME_KEY_R) ? 1 : 0) |
                      ((keys & GAME_KEY_START) ? 0x40 : 0) |
                      ((keys & GAME_KEY_UP) ? 0x800 : 0) | ((keys & GAME_KEY_DOWN) ? 0x400 : 0) |
                      ((keys & GAME_KEY_LEFT) ? 0x200 : 0) | ((keys & GAME_KEY_RIGHT) ? 0x100 : 0));
}

#include "world_movement.inc"

static int interact(WorldState *w, int touch)
{
    unsigned i = w->events.actor_count;
    uint8_t facing = world_original_facing(w->player.facing);
    if (touch) {
        unsigned contact = contact_object(w);
        /* C0/9923 already chose the highest active object at the original
           fixed-point directional foot, including coordinate-only objects.
           A second centre-radius scan misses triggers beyond blocked tiles
           and can invoke a lower object after the selected one refused. */
        return contact < w->events.actor_count && event_touch(&w->events, (uint8_t)contact);
    }
    /* C0/1AC6 answers the object the lead is walking against before any
       other. Failing that, C0/1CFC scans downward and accepts one source
       interaction box. Either way the choice is final, even if the chosen
       object refuses (C0/5AC5). */
    if (contact_object(w) < w->events.actor_count) {
        return event_activate(&w->events, (uint8_t)contact_object(w));
    }
    while (i--) {
        EventActor *a = w->events.actors + i;
        int dx = a->x - w->player.x, dy = a->y - w->player.y;
        if (i == w->events.player_actor || a->dead || !a->positioned ||
            (a->defined && !a->visible)) {
            continue;
        }
        if (!a->talkable) {
            continue;
        }
        if (facing < 2) {
            if (absolute(dx) >= 12 || absolute(dy) >= 28 || (facing == 0 ? dy >= 0 : dy < 0)) {
                continue;
            }
        } else if (absolute(dy) >= 12 || absolute(dx) >= 28 || (facing == 2 ? dx >= 0 : dx < 0)) {
            continue;
        }
        return event_activate(&w->events, (uint8_t)i);
    }
    return 0;
}

/* Scene 280's Crono function polls the five dance buttons at body00EB..0103. */
static int feast_dance_active(const WorldState *w)
{
    enum { FEAST_SCENE = 280, CRONO_OBJECT = 2, DANCE_FIRST = 0xD7, DANCE_END = 0x104 };

    const EventThread *thread = w->events.threads + CRONO_OBJECT;
    return w->scene->id == FEAST_SCENE && thread->active && thread->pc >= DANCE_FIRST &&
           thread->pc < DANCE_END;
}

/* The feast's room-wide source menu lock ends with its scripted activity. */
static int field_menu_keys_allowed(const WorldState *w)
{
    return !w->events.system[0x110] || (w->scene->id == 280 && !feast_dance_active(w));
}

/* Keep the six original face buttons distinct in the VM. Some games use
   SNES X/Y, which the handheld lacks: A/B take their places in the dance
   (scene 7), where A still talks and directional B still runs, and Select
   is Y in the Tent of Horrors, whose games read L and R as well. */
static uint16_t field_event_keys(const WorldState *w, uint16_t keys, uint16_t pressed, int talking)
{
    if (w->events.dialogue_active || talking) {
        return keys;
    }
    if (w->scene->id == 7) {
        if ((keys & GAME_KEY_A) &&
            ((pressed & GAME_KEY_A) || (w->events.previous_keys & EVENT_KEY_X))) {
            keys = (uint16_t)((keys & ~GAME_KEY_A) | EVENT_KEY_X);
        }
        if ((keys & GAME_KEY_B) && !(keys & 0xf0) &&
            ((pressed & GAME_KEY_B) || (w->events.previous_keys & EVENT_KEY_Y))) {
            keys = (uint16_t)((keys & ~GAME_KEY_B) | EVENT_KEY_Y);
        }
    } else if (feast_dance_active(w)) {
        /* A dances; B stops. Dialogue still advances with the ordinary A key. */
        unsigned face = keys & (GAME_KEY_A | GAME_KEY_B);
        keys = (uint16_t)(keys & ~(GAME_KEY_A | GAME_KEY_B));
        keys |= (uint16_t)(((face & GAME_KEY_A) ? GAME_KEY_B : 0) |
                           ((face & GAME_KEY_B) ? GAME_KEY_A : 0));
        if (keys & GAME_KEY_SELECT) {
            keys = (uint16_t)((keys & ~GAME_KEY_SELECT) | EVENT_KEY_X);
        }
        if (keys & GAME_KEY_START) {
            keys = (uint16_t)((keys & ~GAME_KEY_START) | EVENT_KEY_Y);
        }
    } else if (w->scene->id == BEKKLER_STAGE_SCENE && (keys & GAME_KEY_SELECT)) {
        keys = (uint16_t)((keys & ~GAME_KEY_SELECT) | EVENT_KEY_Y);
    } else if ((w->scene->id == 231 || w->scene->id == 235 || w->scene->id == 377) &&
               w->events.system[0x110]) {
        /* Factory terminals use all four SNES face buttons, and the winged
           Epoch's first flight (377) waits for Y (op 42) and then X (op 41).
           Their scripts read neither shoulder button, so L/R supply X/Y here. */
        if (keys & GAME_KEY_L) {
            keys = (uint16_t)((keys & ~GAME_KEY_L) | EVENT_KEY_X);
        }
        if (keys & GAME_KEY_R) {
            keys = (uint16_t)((keys & ~GAME_KEY_R) | EVENT_KEY_Y);
        }
    }
    return keys;
}

/* Name the handheld's button where the current page names a source one. */
static void field_control_name(EventVm *vm, char source, char native)
{
    static const char button[] = " Button";

    enum {
        BUTTON_LENGTH = sizeof(button) - 1,
        LAST = sizeof(vm->dialogue_text) - BUTTON_LENGTH - 1
    };

    for (unsigned at = 0; at < LAST && vm->dialogue_text[at]; ++at) {
        unsigned same = 0;
        while (same < BUTTON_LENGTH && vm->dialogue_text[at + 1 + same] == button[same]) {
            ++same;
        }
        if (vm->dialogue_text[at] == source && same == BUTTON_LENGTH) {
            vm->dialogue_text[at] = native;
        }
    }
}

static void field_control_prompt(EventVm *vm)
{
    static const char dance[] = "Catchy rhythm!\nUse A, B, L, and R to dance!";
    static const char feast[] = "L, R, Select, Start, A: Dance\nB: Stop.";
    static const char mimic[] =
        "Mimic what you see!\nL: Left Arm   R: Right Arm\nSelect: Laugh   A: Surprise!";

    /* Adapt the two source instruction strings, leaving the original
       bytecode, page offsets and all other dialogue intact. */
    enum {
        EPOCH_TEXT_TABLE = 0x374daa,
        EPOCH_FIRST_Y = 0x9b,
        EPOCH_LAST_X = 0xa2,
        EPOCH_FIRST_X = 0x9f
    };

    if (!vm->dialogue_active) {
        return;
    }
    if (vm->scene == 377 && vm->text_table == EPOCH_TEXT_TABLE &&
        vm->dialogue_index >= EPOCH_FIRST_Y && vm->dialogue_index <= EPOCH_LAST_X) {
        field_control_name(vm, vm->dialogue_index >= EPOCH_FIRST_X ? 'X' : 'Y',
                           vm->dialogue_index >= EPOCH_FIRST_X ? 'L' : 'R');
    } else if (vm->scene == 7 && vm->text_table == 0x1ee300 && vm->dialogue_index == 0x3f) {
        memcpy(vm->dialogue_text, dance, sizeof(dance));
    } else if (vm->scene == 280 && vm->text_table == 0x18dd80 && vm->dialogue_index == 0xa6) {
        memcpy(vm->dialogue_text, feast, sizeof(feast));
    } else if (vm->scene == BEKKLER_STAGE_SCENE && vm->text_table == 0x3cbb96 &&
               vm->dialogue_index == 0x4c) {
        memcpy(vm->dialogue_text, mimic, sizeof(mimic));
    }
}

#include "world_pages.inc"

/* Run the scripts for a frame. Moving between a message's answers, and giving one, make the
   cursor's sound (DIV-040). */
static void event_tick_heard(EventVm *vm, uint16_t keys)
{
    const int choosing = event_dialogue_choice_page(vm);
    const unsigned line = vm->choice_line;

    event_tick(vm, keys);
    if (choosing && (!vm->dialogue_active || line != vm->choice_line)) {
        menu_sound_select();
    }
}

static void battle_music_begin(WorldState *w, const EventVm *vm)
{
    battle_music_phase = w->battle.phase;
    battle_music_paused = 0;
    battle_fanfare_wait = 0;
    audio_request(w, 0xec, 0x70, 1, 0);
    if (!(vm->system[SAVED_BATTLE_ROOM_FLAGS] & 0x40)) {
        audio_request(w, 0xec, 0x14, vm->system[0x1fa], 0);
    }
}

static void battle_game_over_music(WorldState *w)
{
    /* C0:1C90: $1E10 = 0, silence, the game-over song $26 saving the
       battle one, faded in over $80 steps; both effect groups to full. */
    audio_request(w, 0xec, 0x70, 0, 0);
    audio_request(w, 0xec, 0x81, 0, 0);
    audio_request(w, 0xec, 0x14, 0x26, 0);
    audio_request(w, 0xec, 0x81, 0x80, 0xff);
    audio_request(w, 0xec, 0x82, 0, 0xff);
    audio_request(w, 0xec, 0x83, 0, 0xff);
}

static void battle_music_tick(WorldState *w, EventVm *vm)
{
    const CtBattle *b = &w->battle;
    if (b->paused != battle_music_paused) {
        /* CD:3E44: $F5 holds the music while the battle is paused. */
        battle_music_paused = b->paused;
        audio_request(w, 0xec, 0xf5, b->paused ? 0xf5 : 0, 0);
    }
    if (b->phase != battle_music_phase) {
        uint8_t flags = vm->system[SAVED_BATTLE_RESULT_FLAGS] & 0x11,
                loss = b->phase == BATTLE_DEFEAT;
        battle_music_phase = b->phase;
        if (b->phase == BATTLE_VICTORY && !b->escaped) {
            arena_battle_won(vm->system);
        }
        /* CD/03B4 clears the keep-field-song bit during the results handoff. */
        if ((loss || (b->phase == BATTLE_VICTORY && !b->escaped)) &&
            (vm->system[SAVED_BATTLE_RESULT_FLAGS] & 0x80)) {
            vm->system[SAVED_BATTLE_ROOM_FLAGS] &= (uint8_t)~0x40;
        }
        if (loss && !(vm->system[SAVED_BATTLE_ROOM_FLAGS] & 0x20)) {
            battle_game_over_music(w);
        } else if ((b->phase == BATTLE_VICTORY && !b->escaped) || loss) {
            /* CD:03EE: $2A21 bit 0, or bit 4 after a loss, fades the music
               ($81 $10 $00, CD:039E) for the fanfare; CD:0DB1 (a win with
               bit 0) holds $80 frames more. */
            if (((flags & 1) || ((flags & 0x10) && loss)) &&
                (loss ? vm->scene == 172 : !b->core.on)) {
                audio_request(w, 0xec, 0x81, 0x10, 0);
                battle_fanfare_wait = (uint8_t)(36 + ((flags & 1) && !loss ? 0x80 : 0));
            }
        }
    }
    if (b->animation_events & BATTLE_EVENT_RESULT_FADE) {
        audio_request(w, 0xec, 0x81, 0x10, 0);
    }
    if ((b->animation_events & BATTLE_EVENT_RESULT_SONG) ||
        (battle_fanfare_wait && !--battle_fanfare_wait)) {
        /* CD:0D62, once the fade has ended (16 fade steps, 35 frames):
           every fade to full, then song $3A. */
        audio_request(w, 0xec, 0x80, 0, 0xff);
        audio_request(w, 0xec, 0x10, 0x3a, 0);
    }
}

static void battle_music_end(WorldState *w, const EventVm *vm)
{
    /* C0:1BE6: $1E10 = 0 (the next load restores the field set); unless
       $2A1F bit 6 kept it, the room's song in $29AE resumes with $11, where $14
       saved it, faded in over $40 steps, and both effect groups return to full. */
    battle_fanfare_wait = 0;
    audio_request(w, 0xec, 0x70, 0, 0);
    if (vm->system[SAVED_BATTLE_ROOM_FLAGS] & 0x40) {
        return;
    }
    audio_request(w, 0xec, 0x81, 0, 0);
    audio_request(w, 0xec, 0x11, vm->system[SAVED_WORLD_SONG], 0);
    audio_request(w, 0xec, 0x81, 0x40, 0xff);
    audio_request(w, 0xec, 0x82, 0, 0xff);
    audio_request(w, 0xec, 0x83, 0, 0xff);
}

#ifdef CTA_DEVELOPER_MENU
/* A checkpoint enters a boss scene mid-story, without the cutscene that placed
   the camera. If the battle window (C0:0617: tiles 1..14, 1..13) would catch
   nobody, centre it on the visible enemies. Only while a checkpoint prepares:
   ordinary play keeps the source window and its empty-arena acknowledgement.
   Guardian (219) and Giga Gaia (396) scroll layer0 with E6 toward the fight
   past the scene bounds, so the scrolled window is tried before recentring. */
static void checkpoint_battle_window(const WorldState *w, int *x, int *y)
{
    const EventVm *v = &w->events;
    unsigned i;
    int lx = 255, hx = -1, ly = 255, hy = -1, inside = 0, scrolled = 0;
    int sx = *x + w->background_scroll[0][0], sy = *y + w->background_scroll[0][1];
#ifndef CTA_BOSS_PROBE
    if (!checkpoint_preparing()) {
        return;
    }
#endif
    for (i = 1; i < v->actor_count; i++) {
        const EventActor *a = v->actors + i;
        unsigned kind = v->system[0x1100 + i * 2];
        int tx = a->fixed_x >> 8, ty = a->fixed_y >> 8;
        if ((kind != 5 && kind != 6) || !a->defined || a->dead || !a->positioned || !a->visible) {
            continue;
        }
        if (tx - (*x >> 4) >= 1 && tx - (*x >> 4) <= 14 && ty - (*y >> 4) >= 1 &&
            ty - (*y >> 4) <= 13) {
            inside = 1;
        }
        if (tx - (sx >> 4) >= 1 && tx - (sx >> 4) <= 14 && ty - (sy >> 4) >= 1 &&
            ty - (sy >> 4) <= 13) {
            scrolled = 1;
        }
        if (tx < lx) {
            lx = tx;
        }
        if (tx > hx) {
            hx = tx;
        }
        if (ty < ly) {
            ly = ty;
        }
        if (ty > hy) {
            hy = ty;
        }
    }
    if (inside || hx < 0) {
        return;
    }
    if (scrolled) {
        *x = sx;
        *y = sy;
        return;
    }
    *x = clamp(((lx + hx) / 2 - 8) * 16, w->scene->x, w->scene->x + w->scene->width - 256);
    *y = clamp(((ly + hy) / 2 - 7) * 16, w->scene->y, w->scene->y + w->scene->height - 224);
}
#endif
static void world_shop_trade(WorldState *w, unsigned item, unsigned quantity)
{
    int traded = w->shop_mode ? event_shop_sell(&w->events, item, quantity)
                              : event_shop_buy(&w->events, item, quantity);

    if (traded) {
        menu_sound_traded();
    } else {
        menu_sound_refused();
    }
}

/* Up and Down move the marker by a row, Left and Right by a page; A opens the quantity of
   the item under it. An item that cannot be traded at all goes straight to its refusal. */
static __attribute__((noinline)) void world_shop_list_input(WorldState *w, uint16_t pressed)
{
    uint16_t items[256];
    unsigned count = world_shop_shelf(w, items);

    if (!count) {
        return;
    }
    if (pressed & GAME_KEY_UP) {
        w->shop_cursor = (uint8_t)(w->shop_cursor ? (unsigned)w->shop_cursor - 1 : count - 1);
    }
    if (pressed & GAME_KEY_DOWN) {
        w->shop_cursor = (uint8_t)((w->shop_cursor + 1) % count);
    }
    if (pressed & GAME_KEY_LEFT) {
        w->shop_cursor = (uint8_t)(w->shop_cursor > SHOP_ROWS ? w->shop_cursor - SHOP_ROWS : 0);
    }
    if (pressed & GAME_KEY_RIGHT) {
        unsigned next = w->shop_cursor + SHOP_ROWS;
        w->shop_cursor = (uint8_t)(next < count ? next : count - 1);
    }
    if (pressed & GAME_KEY_A) {
        unsigned item = items[w->shop_cursor];
        w->shop_bar = 0;
        if (event_shop_limit(&w->events, item, w->shop_mode)) {
            w->shop_quantity = 1;
        } else {
            world_shop_trade(w, item, 1);
        }
    }
}

/* Up and Down change the quantity by one, Right and Left by ten; A trades and
   B returns to the list. */
static __attribute__((noinline)) void world_shop_quantity_input(WorldState *w, uint16_t pressed)
{
    enum { TENS = 10 };

    uint16_t items[256];
    unsigned count = world_shop_shelf(w, items);
    unsigned item = w->shop_cursor < count ? items[w->shop_cursor] : 0;
    int limit = (int)event_shop_limit(&w->events, item, w->shop_mode);
    int quantity = w->shop_quantity;

    if (pressed & (GAME_KEY_A | GAME_KEY_B)) {
        w->shop_quantity = 0;
        if (pressed & GAME_KEY_A) {
            world_shop_trade(w, item, (unsigned)quantity);
        }
        return;
    }
    quantity += (pressed & GAME_KEY_UP) ? 1 : 0;
    quantity -= (pressed & GAME_KEY_DOWN) ? 1 : 0;
    quantity += (pressed & GAME_KEY_RIGHT) ? TENS : 0;
    quantity -= (pressed & GAME_KEY_LEFT) ? TENS : 0;
    w->shop_quantity = (uint8_t)(quantity < 1 ? 1 : quantity > limit ? limit : quantity);
}

/* The shop page. The 512-byte item lists live in the helpers' frames, one at a
   time, so they take stack only on a button press. */
static __attribute__((noinline)) void world_shop_press(WorldState *w, uint16_t pressed)
{
    EventVm *vm = &w->events;

    /* B dims the page; the script resumes once it is dark. */
    if (w->map_closing) {
        if (!page_fade_dim(w)) {
            event_special_close(vm);
        }
        return;
    }
    if (page_fade_light(w)) {
        return;
    }
    if (w->shop_bar) {
        --w->shop_bar;
    }
    if (!pressed) {
        return;
    }
    if (vm->special_result) {
        /* Any button dismisses the shop's message and does nothing else. */
        vm->special_result = EVENT_SHOP_NONE;
        return;
    }
    if (w->shop_quantity) {
        world_shop_quantity_input(w, pressed);
        if (w->shop_mode && !w->shop_quantity) {
            world_shop_settle(w);
        }
        return;
    }
    if (world_shop_in_arena(w)) {
        if (pressed & (GAME_KEY_L | GAME_KEY_R)) {
            w->shop_page ^= SHOP_PAGE_MONSTER;
            return;
        }
        if (w->shop_page == SHOP_PAGE_MONSTER) {
            pressed &= GAME_KEY_B;
        }
    }
    if (pressed & GAME_KEY_SELECT) {
        w->shop_mode ^= 1;
        w->shop_type = SHOP_TYPE_ALL;
        w->shop_cursor = w->shop_bar = 0;
    } else if (pressed & (GAME_KEY_L | GAME_KEY_R)) {
        world_shop_turn_type(w, pressed & GAME_KEY_R ? 1 : -1);
    }
    if (w->shop_bar) {
        pressed &= (uint16_t)~GAME_KEY_DIRECTIONS;
    }
    if (pressed & (GAME_KEY_DIRECTIONS | GAME_KEY_A)) {
        world_shop_list_input(w, pressed);
    }
    if (pressed & GAME_KEY_B) {
        w->map_closing = 1;
    }
}

static __attribute__((noinline)) void world_shop_tick(WorldState *w, uint16_t pressed)
{
    uint8_t cursor = w->shop_cursor, type = w->shop_type, mode = w->shop_mode;
    uint8_t quantity = w->shop_quantity, closing = w->map_closing, page = w->shop_page;
    uint8_t result = w->events.special_result;

    menu_sound_begin();
    world_shop_press(w, pressed);
    menu_sound_end(pressed &&
                   (cursor != w->shop_cursor || type != w->shop_type || mode != w->shop_mode ||
                    quantity != w->shop_quantity || page != w->shop_page ||
                    closing != w->map_closing || result != w->events.special_result));
}

__attribute__((optimize("O2"))) void world_tick(WorldState *w, uint16_t keys)
{
    uint16_t pressed = (uint16_t)(keys & ~w->previous_keys);
    EventVm *vm = &w->events;
    int16_t manual_dx = 0, manual_dy = 0;
    int talking = 0, fine_x = 0, fine_y = 0;
    w->previous_keys = keys;
    w->player.prev_keys = keys;
    w->player.frame++;
    w->player.last_action = GAME_ACTION_NONE;
    w->transitioned = 0;
    /* Hold the final poses while the stage goes dark. The field script resumes
       once the same room in its ordinary projection has brightened again. */
    if (w->magus_fade) {
        if (++w->magus_fade > 2 * MAGUS_FADE_STEPS) {
            w->magus_fade = 0;
        } else if (w->magus_fade != MAGUS_FADE_STEPS + 1) {
            return;
        }
    }
    if (!w->menu && !w->warp_active && !vm->special_active && !w->frontier_scene) {
        ++w->background_frame;
        if (!w->scene->world_map) {
            field_tile_dma_tick(vm->system, w->background_frame);
        }
    }
    if (w->exit_cooldown) {
        --w->exit_cooldown;
    }
    if (w->map_opening) {
        world_map_dim_field(w);
        return;
    }
    if (w->map_restoring) {
        world_map_restore_field(w);
        keys = pressed = 0;
    }
    if (w->exit_fading && !w->menu) {
        if (vm->system[0x119]) {
            --vm->system[0x119];
        } else {
            w->exit_fading = 0;
            vm->system[0x117] &= 0x7F;
            if (enter(w, w->exit_scene, w->exit_x, w->exit_y, w->exit_facing)) {
                /* The world brightens by its own arrival script. */
                w->entry_waits = !w->scene->world_map;
                camera(w);
                return;
            }
            vm->system[0x119] = 15;
        }
        /* The menus, A and further exits wait for the destination. */
        pressed &= (uint16_t)~(GAME_KEY_A | GAME_KEY_START | GAME_KEY_SELECT);
    }
    uint8_t frame_brightness = vm->system[0x119];
    /* C0:2829 brightens the new field a step a frame, unless its own script has taken the
       brightness over. Input waits for it after an exit; a scripted change takes input at
       once, as its script holds the controls when it needs to. */
    if (w->entry_fade) {
        if (vm->system[0x119] == FULL_BRIGHTNESS - w->entry_fade) {
            ++vm->system[0x119];
            --w->entry_fade;
        } else {
            w->entry_fade = 0;
        }
        if (w->entry_waits) {
            keys = pressed = 0;
        }
    }
    if (w->warp_active) {
        if (gate_warp_tick(&w->gate)) {
            w->warp_active = 0;
            (void)enter(w, vm->transition_scene, vm->transition_x, vm->transition_y,
                        vm->transition_facing);
        }
        gate_snapshot(w);
        return;
    }
    if (w->world_intro) {
        intro_tick(w);
        gate_snapshot(w);
        return;
    }
    if (w->scene->world_map && w->ambient.active) {
        world_ambient_vehicle_input(&w->ambient, vehicle_keys(keys), vehicle_keys(pressed));
    }
    /* C0:0C8A tests the pending exit (bit 7) before the battle request (bit 0):
       a fight asked for while the screen dims never opens over the room's load. */
    if ((vm->system[0x117] & 1) && !w->exit_fading) {
        if (w->battle.phase == BATTLE_OFF) {
            w->battle_camera_x = w->camera_x;
            w->battle_camera_y = w->camera_y;
            int source_x = field_camera_pixel(vm, 0), source_y = field_camera_pixel(vm, 1);
            /* C0:1779/885A aligns the field view to a tile towards the
               lead before C0:0617 scans the formation. */
            if (source_x & 15) {
                source_x = (source_x & ~15) + (w->player.x - source_x >= 128 ? 16 : 0);
            }
            if (source_y & 15) {
                source_y = (source_y & ~15) + (w->player.y - 1 - source_y >= 136 ? 16 : 0);
            }
            if (battle_magus_stage(vm)) {
                source_x = clamp((w->camera_seeking ? vm->system[0x1d02] * 8 : w->player.x - 128),
                                 w->scene->x, w->scene->x + w->scene->width - 256);
                source_y = clamp((w->camera_seeking ? vm->system[0x1d03] * 8 : w->player.y - 112),
                                 w->scene->y, w->scene->y + w->scene->height - 224);
            }
#ifdef CTA_DEVELOPER_MENU
            checkpoint_battle_window(w, &source_x, &source_y);
#endif
            battle_begin_at(&w->battle, vm, source_x, source_y);
            w->battle_hud_hidden = 0;
            if (!battle_magus_stage(vm)) {
                field_camera_set(vm, 0, source_x);
                field_camera_set(vm, 1, source_y);
            }
            if (w->battle.phase == BATTLE_OFF) {
                return;
            }
            battle_set_movement_collision(&w->battle, battle_arena_blocked, w);
            /* Frame the whole formation with its actual sprite bounds
               in the field above the party panels, centring it
               where it fits; otherwise keep the party's feet in view. The
               original field coordinates and event camera remain intact. */
            battle_frame_camera(w, 1);
            battle_music_begin(w, vm);
        }
        w->player.mode = GAME_MODE_BATTLE;
        if (battle_select_toggles_hud() && (pressed & GAME_KEY_SELECT)) {
            w->battle_hud_hidden ^= 1;
        }
        if (w->magus_fade || battle_tick(&w->battle, vm, keys)) {
            if (!w->magus_fade && battle_magus_stage(vm)) {
                w->magus_fade = 1;
                return;
            }
            battle_finish(&w->battle, vm);
            party_reset(&w->party, vm);
            /* Hold the battle view this frame; camera() eases the rest from a
               standstill, also when the results stopped the view during a pan. */
            camera_pan_reset(&w->camera_pan, w->camera_x, w->camera_y);
            w->camera_returning = 2;
            w->camera_after_fight = GENTLE_RETURN_FRAMES;
            w->camera_held = 0;
            speaker_view_forget(w);
            battle_music_end(w, vm);
            w->player.mode = GAME_MODE_FIELD;
        } else {
            battle_music_tick(w, vm);
            if (!w->battle.paused) {
                battle_background_tick(w);
                battle_bystanders_tick(w);
            }
            if (!w->battle.paused) {
                battle_frame_camera(w, 0);
            }
#ifdef CTA_DEVELOPER_MENU
            if (platform_exports_due()) {
                battle_view_snapshot(w);
            }
#endif
        }
        /* CD:9F0A's78:AA accompanies the song's primary-victim flinch.
           The event is an edge, so a paused frame cannot replay the cue. */
        if (w->battle.animation_events & CT_ANIM_TARGET_FLINCH) {
            audio_request(w, 0xe8, 0xaa, 0, 0);
        }
        /* Animation script sounds, C1/619E / C1/61C1: command 18/19, id, pan. */
        {
            CtBattleScript *sc = &w->battle.script;
            unsigned k;
            for (k = 0; k < sc->sound_count; k++) {
                audio_request(w, 0xec, sc->sound[k].command, sc->sound[k].id, sc->sound[k].pan);
            }
            sc->sound_count = 0;
        }
        return;
    }
    if (vm->special_active != w->special_seen) {
        w->special_seen = vm->special_active;
        world_name_begin(w);
        w->shop_mode = w->shop_cursor = w->shop_quantity = w->shop_bar = 0;
        w->shop_type = SHOP_TYPE_ALL;
        w->shop_page = SHOP_PAGE_STOCK;
        if (vm->special_active == 1) {
            page_fade_begin(w, PAGE_FADE_NAME, 1);
        }
        if (vm->special_active == 2) {
            page_fade_begin(w, PAGE_FADE_SHOP, 1);
        }
    }
    if (vm->special_active == 1) {
        world_name_tick(w, pressed);
        return;
    }
    if (vm->special_active == 2) {
        world_shop_tick(w, held_scroll(keys, pressed, GAME_KEY_DIRECTIONS));
        return;
    }
    /* C8/40 parks the original save-point object. The main host owns its
       file picker and closes the request before the script resumes. */
    if (vm->special_active >= 3) {
        return;
    }
    /* FF9E is an inner source display loop. Audio/video keep running,
       while field scripts, movement and encounter ownership stay frozen. */
    if (field_sequence_blocking(vm)) {
        field_sequence_tick(&w->sequence, vm);
        event_palette_tick(vm);
        return;
    }
    if (w->frontier_scene) {
        if ((pressed & GAME_KEY_B) && !vm->player_locked) {
            w->frontier_scene = 0;
            vm->pending_transition = 0;
            w->exit_cooldown = 30;
        }
        return;
    }
    if (w->menu) {
        w->events.save_flash = 0;
        if (w->menu == 2) {
            world_map_page_tick(w, pressed);
            return;
        }
        if (pressed & (GAME_KEY_B | GAME_KEY_START | GAME_KEY_SELECT)) {
            w->menu = 0;
        }
        w->player.mode = w->menu ? GAME_MODE_MENU : GAME_MODE_FIELD;
        return;
    }
    world_entrance_latch(w);
    /* A room's floor belongs to the scene it borrows, whose own map must not fill in. */
    if (!w->visit_room) {
        area_map_explore(w->area_explored, w->scene, w->player.x, w->player.y);
    }
    /* C0/3570 (BB) and C0/35B5 (C1/C2) only open the window ($29) and wait
       for it to close; they never take control away. With $11F set, the
       SNES lead keeps walking while ordinary text is open (oracle: the
       bridge Chancellor's line after the Dragon Tank). A still pages the
       text; menus, A-interactions and choices stay blocked. */
    /* Only a notice page waits out its sound (world_notice_timeout); spoken
       text before an ED/EE poll still closes on A, as BB does (scene 81's
       farewell, body 0x02CC). */
    int sound_notice = event_dialogue_is_notice(vm) && event_dialogue_waits_sound(vm);
    int text_walk = vm->dialogue_active && !w->scene->world_map && !vm->fault &&
                    vm->system[0x11F] && !vm->special_active && !vm->dialogue_choice &&
                    !sound_notice;
    int belt_ride = belt_carries_lead(w);
    if (((!vm->player_locked && !vm->dialogue_active) || text_walk || belt_ride) &&
        !w->travel.busy && !(w->scene->world_map && world_ambient_vehicle_mode(&w->ambient))) {
        /* Bitmap menus own every register: drop the 600 A.D. mist's line
           raster (render.c's only raster on a world map) as they open. */
        if (belt_ride) {
            movement(w, 0, &fine_x, &fine_y);
        } else if (text_walk) {
            movement(w, (uint16_t)(keys & ~GAME_KEY_A), &fine_x, &fine_y);
        } else if (field_menu_keys_allowed(w) && (pressed & (GAME_KEY_START | GAME_KEY_SELECT)) &&
                   w->ambient.wave_active) {
            g_video.raster = 0;
        }
        lavos_resume_tick(vm, (pressed & (GAME_KEY_START | GAME_KEY_SELECT)) || text_walk);
        if (text_walk || belt_ride) {
        } else if (field_menu_keys_allowed(w) && (pressed & GAME_KEY_START)) {
            menu_sound_select();
            w->menu = 1;
            w->player.mode = GAME_MODE_MENU;
            return;
        }
        /* Select opens the era map on the overworld, as on the SNES, and the
           area map in the field, where the SNES ignores Select
           (docs/source-divergences.md). */
        else if (field_menu_keys_allowed(w) && (pressed & GAME_KEY_SELECT)) {
            menu_sound_select();
            world_map_open(w, 1);
            return;
        } else if (pressed & GAME_KEY_A) {
            if (w->scene->world_map) {
                if (!world_ambient_vehicle_can_board(&w->ambient)) {
                    (void)check_exit(w, w->player.x, w->player.y);
                }
            } else {
                talking = event_arena_gate(vm);
                if (!talking) {
                    /* C0/1AD0 looks for a chest whether or not an object took
                       the press: Vynega's blade hangs over one (scene 179). */
                    talking = interact(w, 0);
                    talking |= treasure_probe(w);
                }
            }
        } else {
            movement(w, keys, &fine_x, &fine_y);
        }
        if (!w->transitioned && vm->player_actor < vm->actor_count) {
            EventActor *a = vm->actors + vm->player_actor;
            int32_t old_fx = a->fixed_x, old_fy = a->fixed_y;
            event_move_player_fixed(vm, (w->player.x - a->x) * 16 + fine_x,
                                    (w->player.y - a->y) * 16 + fine_y,
                                    world_original_facing(w->player.facing));
            manual_dx = (int16_t)(a->fixed_x - old_fx);
            manual_dy = (int16_t)(a->fixed_y - old_fy);
            if (manual_dx || manual_dy) {
                camera_release(w);
            }
            if ((keys & 0x00f0) || vm->system[0x1d2a] || vm->system[0x1d2b]) {
                interact(w, 1);
            }
        }
    } else {
        manual_walk_release(w);
    }
    world_entrance_latch(w);
    if (w->transitioned) {
        camera(w);
        return;
    }
    if (!vm->dialogue_active) {
        w->dialogue_view_offset = w->dialogue_next_offset = w->dialogue_typing = 0;
        w->dialogue_box = WORLD_BOX_NONE;
        /* The renderer still closes this window here; its side lasts until the next opens. */
    }
    /* A GBA addition: L or R moves the message window on screen to the
       other edge. The renderer clears it when the next window opens. */
    else if (pressed & (GAME_KEY_L | GAME_KEY_R) && w->scene->id != BEKKLER_STAGE_SCENE) {
        w->dialogue_side_swap ^= 1;
    }
    if (!(keys & GAME_KEY_A)) {
        w->suppress_a = 0;
    }
    if (vm->dialogue_active && (w->dialogue_typing || sound_notice)) {
        if (pressed & GAME_KEY_A) {
            w->suppress_a = 1;
        }
    } else if (vm->dialogue_active && (pressed & GAME_KEY_A) && w->dialogue_next_offset) {
        w->dialogue_view_offset = w->dialogue_next_offset;
        w->dialogue_next_offset = 0;
        w->dialogue_shown = 0;
        w->suppress_a = 1;
    }
    if (w->suppress_a) {
        keys &= (uint16_t)~GAME_KEY_A;
    }
    iris_tick(w);
    field_sequence_tick(&w->sequence, vm);
    field_camera_step(w, manual_dx / 16, manual_dy / 16);
    if (!w->scene->world_map) {
        object_window(w);
    }
    /* An E6 scroll takes the view from a seek (effects), but the E7 that armed it
       still waits for the source view to arrive. */
    camera_seek_step(w);
    field_caption_tick(&w->caption, vm);
    unsigned lead = vm->player_actor;
    int lead_x = lead < vm->actor_count ? vm->actors[lead].x : 0,
        lead_y = lead < vm->actor_count ? vm->actors[lead].y : 0;
    event_tick_heard(vm, field_event_keys(w, keys, pressed, talking));
    /* C0:3FE0 resets the stack when FF hands the field to C3. The main
       loop's brightness steps for that frame (C0:2829's arrival fade and
       C0/1F24) come after the object scripts that C0:00C4 runs, so they
       never happen: the C3 fade starts from the brightness before them. */
    if (vm->special_active == 8 || vm->special_active == 9) {
        vm->system[0x119] = frame_brightness;
    }
    field_control_prompt(vm);
    if (!w->scene->world_map && vm->system[0x1df9]) {
        ++vm->system[0x1dfb];
    }
    party_tick(&w->party, vm, manual_dx, manual_dy, keys);
    effects(w);
    background_tick(w);
    if (w->dialogue_original_source != vm->dialogue_source ||
        w->dialogue_original_offset != vm->dialogue_offset) {
        w->dialogue_original_source = vm->dialogue_source;
        w->dialogue_original_offset = vm->dialogue_offset;
        w->dialogue_view_offset = w->dialogue_next_offset = w->dialogue_shown = 0;
        w->name_cursor = 0;
    }
    if (w->dialogue_shown == vm->dialogue_offset + 1u && !w->dialogue_next_offset &&
        event_dialogue_auto(vm)) {
        w->dialogue_shown = 0;
        event_dialogue_advance(vm);
    }
    world_notice_timeout(w);
    if (vm->pending_transition && !w->warp_active && !w->frontier_scene) {
        uint16_t target = vm->transition_scene;
        if (w->visit_room && target == CT_VISIT_EXIT_SCENE) {
            visit_room_way_taken(w);
            vm->pending_transition = 0;
        } else if (vm->pending_transition == EVENT_TRANSITION_FADE) {
            exit_begin(w, target, vm->transition_x, vm->transition_y, vm->transition_facing);
            vm->pending_transition = 0;
        } else {
            (void)enter(w, target, vm->transition_x, vm->transition_y, vm->transition_facing);
        }
    }
    if (vm->player_actor < vm->actor_count) {
        EventActor *a = vm->actors + vm->player_actor;
        if (!manual_dx && !manual_dy && !w->transitioned &&
            (vm->player_actor != lead || a->x != lead_x || a->y != lead_y)) {
            camera_hold_begin(w);
        }
        w->camera_lead_way = (int8_t)(a->y < lead_y ? -1 : a->y > lead_y);
        w->player.x = a->x;
        w->player.y = a->y;
        w->player.facing = world_game_facing(a->facing);
    }
    w->player.mode = vm->dialogue_active ? GAME_MODE_DIALOGUE : GAME_MODE_FIELD;
    if (w->scene->world_map) {
        int party = !w->ambient.active || world_ambient_has_party(&w->ambient);
        w->world_date_shown =
            (uint8_t)(party && world_date_tick(&w->world_idle, manual_dx || manual_dy));
    }
    camera(w);
    if (w->scene->world_map && w->ambient.active) {
        CtWorldTravelHit hit;
        WorldAmbient *a = &w->ambient;
        unsigned k;
        world_ambient_party_update(a, vm->system + SAVED_PARTY);
        if (!w->travel.busy && !world_ambient_vehicle_mode(a)) {
            world_ambient_write(a, 0x283, (uint8_t)w->player.x);
            world_ambient_write(a, 0x284, (uint8_t)(w->player.x >> 8));
            world_ambient_write(a, 0x285, (uint8_t)w->player.y);
            world_ambient_write(a, 0x286, (uint8_t)(w->player.y >> 8));
            if (!w->world_stepping && world_travel_event(&w->travel, (unsigned)w->player.x,
                                                         (unsigned)w->player.y, &hit)) {
                world_ambient_write(a, 0x280, 1);
                for (k = 0; k < 6; k++) {
                    world_ambient_write(a, 0x1B3B + k, 0);
                }
                if (hit.found & 1) {
                    world_ambient_write(a, 0x1B43, 0);
                }
                for (k = 0x0B30; k < 0x1B30; k += 0x40) {
                    unsigned cls = world_ambient_read(a, k) | (unsigned)world_ambient_read(a, k + 1)
                                                                  << 8;
                    if (cls == 0x3404 || cls == 0x3AE2) {
                        world_ambient_write(a, k + 2, 0);
                    }
                }
                if (!world_ambient_start_script(a, hit.script, 0x7F)) {
                    vm->fault = 1;
                    vm->fault_opcode = 0xFF;
                    vm->fault_pc = hit.script;
                }
            }
        }
        vm->actors[0].visible = (uint8_t)(!w->travel.busy && !world_ambient_vehicle_mode(a) &&
                                          world_ambient_has_party(a));
        world_ambient_tick(&w->ambient, w->camera_x - WORLD_AMBIENT_VIEW_X,
                           w->camera_y - WORLD_AMBIENT_VIEW_Y);
        if (a->curtain_start) {
            /* C6:E241 falls into C6:E27E, so its first step is this frame.
               Window 2 keeps the part right of the edge. */
            vm->system[0x139] = 3;
            vm->system[0x13c] = 1;
            vm->system[0x350] = a->curtain_start;
            vm->system[0x351] = 0;
            a->curtain_start = 0;
            iris_tick(w);
        }
        /* C2:3264 publishes the event mode seen this visit. Native party
           objects compare280/281 to reset once on entry, not every frame. */
        world_ambient_write(a, 0x281, world_ambient_read(a, 0x280));
        ambient_changes(w);
        /* The world engine owns INIDISP (C2:2105 fades in, C2:20A2 out),
           except while the map page restores the field or a field exit
           fades. */
        if (!w->map_restoring && !w->exit_fading) {
            vm->system[0x119] = (uint8_t)world_ambient_brightness(a);
        }
        if (w->travel.busy || world_ambient_vehicle_mode(a)) {
            /* The vehicle places the party, and a walk step begun before
               boarding does not outlast it: the original leaves the party
               where the vehicle lands, not on the step's old target. */
            w->world_stepping = 0;
            w->player.x = (int16_t)(world_ambient_read(a, 0x283) |
                                    (unsigned)world_ambient_read(a, 0x284) << 8);
            w->player.y = (int16_t)(world_ambient_read(a, 0x285) |
                                    (unsigned)world_ambient_read(a, 0x286) << 8);
            event_set_player(vm, w->player.x, w->player.y, world_original_facing(w->player.facing));
            w->camera_x = (int16_t)(world_ambient_camera_x(a) + WORLD_AMBIENT_VIEW_X);
            w->camera_y = (int16_t)(world_ambient_camera_y(a) + WORLD_AMBIENT_VIEW_Y);
            if (w->travel.busy && world_ambient_read(a, 0x1B43)) {
                w->travel.busy = 0;
                world_ambient_write(a, 0x280, 0);
                vm->actors[0].visible = 1;
            }
        } else if (!world_ambient_has_party(a)) {
            script_camera(w);
        }
        ambient_audio(w);
        if (world_ambient_vehicle_mode(a)) {
            unsigned service = world_ambient_read(a, 0x27c);
            if (service == 5 || service == 6) {
                menu_sound_select();
                /* Source Y/Select transfer the flying vehicle to its menu
                   or map. The modal host freezes the same object arena. */
                if (service == 6) {
                    world_map_open(w, 1);
                } else {
                    w->menu = 1;
                    w->player.mode = GAME_MODE_MENU;
                }
                world_ambient_write(a, 0x27c, 1);
            }
        }
        if (w->ambient.exit_pending) {
            const CtOpeningScene *target = world_find_scene(a->exit_scene);
            int world = target && target->world_map;
            /* A location entered from the overworld brightens a step a frame,
               as a field exit's destination does (C0:2829). */
            if (enter(w, a->exit_scene, a->exit_x * (world ? 8 : 16) + (world ? 0 : 8),
                      a->exit_y * (world ? 8 : 16) + (world ? 0 : 16), a->exit_flags) &&
                !world) {
                w->entry_waits = 1;
            }
        }
    }
    gate_snapshot(w);
}
