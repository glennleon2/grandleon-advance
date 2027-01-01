/* The camera of a fight: keeping combatants in view. Part of world.c. */

/* The camera asks more than once a frame, and a pose lasts several frames. */
static __attribute__((optimize("O2"))) void battle_actor_bounds(const EventActor *a, int bounds[4])
{
    enum { KNOWN_POSES = 16 };

    static struct {
        uint32_t pose;
        int16_t edges[4];
    } known[KNOWN_POSES];

    uint32_t pose = 1u << 31 | (uint32_t)a->animation << 16 | a->sprite;
    unsigned slot = (a->sprite ^ a->animation) & (KNOWN_POSES - 1);
    unsigned i;

    if (known[slot].pose != pose) {
        actor_bounds_measure(a, bounds);
        for (i = 0; i < 4; i++) {
            known[slot].edges[i] = (int16_t)bounds[i];
        }
        known[slot].pose = pose;
        return;
    }
    for (i = 0; i < 4; i++) {
        bounds[i] = known[slot].edges[i];
    }
}

enum { BATTLE_PAN_COMFORT = 8 };

static int clamp(int value, int lo, int hi)
{
    if (hi < lo) {
        hi = lo;
    }
    return value < lo ? lo : value > hi ? hi : value;
}

/* The camera and each unit's opaque rectangle on the LCD, for the clipping
   check in tools/checks/battle_trace.py: camera, field rows, then left|right<<16 and
   top|bottom<<16 per unit (both 0 when absent or hidden). */
#ifdef CTA_DEVELOPER_MENU
volatile uint32_t g_battle_view[2 + BATTLE_UNITS * 2];

static void battle_view_snapshot(const WorldState *w)
{
    unsigned i;
    int y0 = battle_field_top(&w->events);
    g_battle_view[0] = (uint16_t)w->camera_x | (uint32_t)(uint16_t)w->camera_y << 16;
    g_battle_view[1] = (uint32_t)y0 | (uint32_t)(y0 + BATTLE_FIELD_H) << 16;
    for (i = 0; i < BATTLE_UNITS; i++) {
        const CtBattleUnit *u = w->battle.units + i;
        uint32_t h = 0, v = 0;
        if (u->present && !u->hidden && w->events.actors[u->actor].visible) {
            const EventActor *a = w->events.actors + u->actor;
            int b[4];
            battle_actor_bounds(a, b);
            h = (uint16_t)(a->x + b[0] - w->camera_x) |
                (uint32_t)(uint16_t)(a->x + b[2] - w->camera_x) << 16;
            v = (uint16_t)(a->y + b[1] - w->camera_y) |
                (uint32_t)(uint16_t)(a->y + b[3] - w->camera_y) << 16;
        }
        g_battle_view[2 + i * 2] = h;
        g_battle_view[3 + i * 2] = v;
    }
}
#endif

/* Pixels to keep between the formation and the HUD. None when the party is what
   meets the HUD and nothing can come between. An enemy on the party's row or
   beyond gets BATTLE_PAN_COMFORT, so it does not touch the panels. If it can
   also walk (E4 byte 9, a nonzero mover) it gets as far as open arena cells
   ($7BFD) let it reach, so the fight starts without a reframe. */
enum { BATTLE_CLEARANCE_MAX = 24 };

extern volatile uint8_t g_battle_grid[256];

static int battle_hud_clearance(const WorldState *w, int hud_top, int edge, int slack)
{
    const CtBattle *b = &w->battle;
    unsigned i;
    int party = hud_top ? 32767 : -32768, room = 0;
    for (i = 0; i < 3; i++) {
        if (b->units[i].present) {
            int y = w->events.actors[b->units[i].actor].y;
            if (hud_top ? y < party : y > party) {
                party = y;
            }
        }
    }
    for (i = 3; i < BATTLE_UNITS; i++) {
        if (b->units[i].present && !b->units[i].hidden) {
            const EventActor *a = w->events.actors + b->units[i].actor;
            int need = 0, bounds[4], side;
            if (!a->visible) {
                continue;
            }
            battle_actor_bounds(a, bounds);
            side = a->y + bounds[hud_top ? 1 : 3];
            /* On the party's row or past it. Anyone further off comes toward the
               party, not around it, even if it can walk: Yakra needs no room. */
            if (!(hud_top ? a->y - BATTLE_PAN_COMFORT <= party
                          : a->y + BATTLE_PAN_COMFORT >= party)) {
                continue;
            }
            need = BATTLE_PAN_COMFORT;
            if (b->units[i].movement.reload) {
                int r = (a->y - b->arena_y) >> 4, c = (a->x - b->arena_x) >> 4,
                    step = hud_top ? -1 : 1, reach = side;
                while (c >= 0 && c < 16 && r + step >= 0 && r + step < 16 &&
                       !(g_battle_grid[(r + step) * 16 + c] & 0xC0)) {
                    r += step;
                    reach += step * 16;
                }
                /* From the formation's edge: an enemy well inside it needs less. */
                reach = hud_top ? edge - reach : reach - edge;
                if (reach > need) {
                    need = reach;
                }
            }
            if (need > room) {
                room = need;
            }
        }
    }
    if (room > BATTLE_CLEARANCE_MAX) {
        room = BATTLE_CLEARANCE_MAX;
    }
    return room > slack ? (slack > 0 ? slack : 0) : room;
}

/* The SNES field and battle displays blank lines 211..223. A hidden HUD
   exposes the whole handheld crop, so even the rows under it must fit.
   The DS bonus scenes and the Magus stage use separate framing. */
enum {
    SOURCE_COLUMNS = 256,
    SOURCE_LINES_DRAWN = 211,
    CROP_W = 240,
    CROP_H = 160,
    CROP_SPAN_X = SOURCE_COLUMNS - CROP_W,
    CROP_SPAN_Y = SOURCE_LINES_DRAWN - CROP_H,
    BONUS_ARENA_HEIGHT = 239
};

static int source_crop_applies(const WorldState *w)
{
    return w->scene->id < CT_SNES_SCENE_IDS && !w->scene->world_map &&
           !battle_magus_stage(&w->events);
}

static void source_crop_bound(WorldState *w, int left, int top)
{
    if (source_crop_applies(w)) {
        w->camera_x = (int16_t)clamp(w->camera_x, left, left + CROP_SPAN_X);
        w->camera_y = (int16_t)clamp(w->camera_y, top, top + CROP_SPAN_Y);
    }
}

/* The same limits for a view that starts outside them, as after an ambush or when a
   fight aligns its arena: it may stay as far out as old_x,old_y but goes no further. */
static void source_crop_approach(WorldState *w, int left, int top, int old_x, int old_y)
{
    if (source_crop_applies(w)) {
        int right = left + CROP_SPAN_X, bottom = top + CROP_SPAN_Y;

        w->camera_x = (int16_t)clamp(w->camera_x, old_x < left ? old_x : left,
                                     old_x > right ? old_x : right);
        w->camera_y = (int16_t)clamp(w->camera_y, old_y < top ? old_y : top,
                                     old_y > bottom ? old_y : bottom);
    }
}

/* A combatant that leaves the source view is out of sight there too. */
static __attribute__((optimize("O2"))) int battle_source_clip(const WorldState *w, int edges[4])
{
    int x0 = w->battle.arena_x, y0 = w->battle.arena_y;
    int height = w->scene->id < CT_SNES_SCENE_IDS ? SOURCE_LINES_DRAWN : BONUS_ARENA_HEIGHT;

    edges[0] = clamp(edges[0], x0, x0 + SOURCE_COLUMNS);
    edges[2] = clamp(edges[2], x0, x0 + SOURCE_COLUMNS);
    edges[1] = clamp(edges[1], y0, y0 + height);
    edges[3] = clamp(edges[3], y0, y0 + height);
    return edges[0] < edges[2] && edges[1] < edges[3];
}

/* The clipped rectangles battle_frame_camera has read this frame: a formation too large for
   the view asks for each up to four times, and nothing moves in between. */
static struct {
    uint16_t known, shown; /* a bit per battle unit */
    int16_t edges[BATTLE_UNITS][4];
} clipped_units;

static __attribute__((optimize("O2"))) int battle_unit_measure(const WorldState *w, unsigned i,
                                                               int source_clip, int edges[4])
{
    const CtBattleUnit *u = w->battle.units + i;
    const EventActor *a = w->events.actors + u->actor;

    enum { PARTY_SEATS = 3 };

    int bounds[4];
    if (!u->present || u->hidden) {
        return 0;
    }
    if (!a->visible) {
        return 0; /* a tech that hides the others frames who is left */
    }
    /* Party poses can jump inside their cells without moving their feet. Frame their
       starting pose while still following any actual movement across the arena. */
    battle_actor_bounds(i < PARTY_SEATS ? &u->saved : a, bounds);
    edges[0] = a->x + bounds[0];
    edges[1] = a->y + bounds[1];
    edges[2] = a->x + bounds[2];
    edges[3] = a->y + bounds[3];
    return !source_clip || battle_source_clip(w, edges);
}

/* Battle unit i's map rectangle (left, top, right, bottom). Returns 0 when
   it is not shown. */
static __attribute__((optimize("O2"))) int battle_unit_edges(const WorldState *w, unsigned i,
                                                             int source_clip, int edges[4])
{
    unsigned bit = 1u << i;
    int16_t *kept = clipped_units.edges[i];

    if (!source_clip) {
        return battle_unit_measure(w, i, 0, edges);
    }
    if (!(clipped_units.known & bit)) {
        clipped_units.known |= (uint16_t)bit;
        if (battle_unit_measure(w, i, 1, edges)) {
            clipped_units.shown |= (uint16_t)bit;
            for (unsigned k = 0; k < 4; k++) {
                kept[k] = (int16_t)edges[k];
            }
        }
    }
    if (!(clipped_units.shown & bit)) {
        return 0;
    }
    for (unsigned k = 0; k < 4; k++) {
        edges[k] = kept[k];
    }
    return 1;
}

/* The map rectangle (left, top, right, bottom) around the shown units of
   `units`, one bit per battle unit. Returns 0 when none is shown. */
static __attribute__((optimize("O2"))) int battle_units_box(const WorldState *w, unsigned units,
                                                            int source_clip, int box[4])
{
    unsigned i;
    box[0] = box[1] = 32767;
    box[2] = box[3] = -32768;
    for (i = 0; i < BATTLE_UNITS; i++) {
        int edges[4];
        if (!w->battle.units[i].present || !(units & (1u << i)) ||
            !battle_unit_edges(w, i, source_clip, edges)) {
            continue;
        }
        if (edges[0] < box[0]) {
            box[0] = edges[0];
        }
        if (edges[1] < box[1]) {
            box[1] = edges[1];
        }
        if (edges[2] > box[2]) {
            box[2] = edges[2];
        }
        if (edges[3] > box[3]) {
            box[3] = edges[3];
        }
    }
    return box[0] <= box[2];
}

static int battle_box_fits(const int box[4])
{
    return box[2] - box[0] <= 240 && box[3] - box[1] <= BATTLE_FIELD_H;
}

/* The running action's units: everyone who performs it and everyone it
   reaches. A party combo's members are in the actor's queued_members until
   it completes; an enemy combo's partners are its co-actors (C1/9A7D). The
   script's roles 1-2 are not used: a dual tech's script names the third
   member too, who stands aside. */
static unsigned battle_action_units(const CtBattle *b)
{
    unsigned units, k;
    if (!b->action || b->actor >= BATTLE_UNITS) {
        return 0;
    }
    units = (1u << b->actor) | b->hit_set;
    if (b->actor < 3) {
        units |= b->units[b->actor].queued_members;
    } else {
        for (k = 0; k < 2; k++) {
            if (b->enemy_co_actor[k] < BATTLE_UNITS) {
                units |= 1u << b->enemy_co_actor[k];
            }
        }
    }
    if (b->victim < BATTLE_UNITS) {
        units |= 1u << b->victim;
    }
    return units;
}

/* Each acting unit's span on one axis: `near` and `far` edges in map pixels. */
typedef struct BattleSpans {
    int near[BATTLE_UNITS], far[BATTLE_UNITS];
    unsigned count;
} BattleSpans;

static void battle_units_spans(const WorldState *w, unsigned units, int axis, BattleSpans *spans)
{
    unsigned i;
    spans->count = 0;
    for (i = 0; i < BATTLE_UNITS; i++) {
        int edges[4];
        if (!(units & (1u << i)) || !battle_unit_edges(w, i, 1, edges)) {
            continue;
        }
        spans->near[spans->count] = edges[axis];
        spans->far[spans->count] = edges[axis + 2];
        ++spans->count;
    }
}

/* The fewest pixels of any unit inside a view `length` long from `start`;
   negative for a unit wholly outside, by its distance. As a minimum of
   concave functions of `start` it rises to a single peak. */
static __attribute__((optimize("O2"))) int battle_least_shown(const BattleSpans *spans,
                                                              int length, int start)
{
    unsigned i;
    int least = 32767;
    for (i = 0; i < spans->count; i++) {
        int near = spans->near[i] > start ? spans->near[i] : start;
        int far = spans->far[i] < start + length ? spans->far[i] : start + length;
        if (far - near < least) {
            least = far - near;
        }
    }
    return least;
}

/* The start in [low, high] where battle_least_shown peaks, by ternary
   search; `from` when it does as well there. */
static __attribute__((optimize("O2"))) int
battle_share_view(const BattleSpans *spans, int length, int low, int high, int from)
{
    int best, best_shown, at;
    while (high - low > 2) {
        int third = (high - low) / 3;
        int left = low + third, right = high - third;
        int shown_left = battle_least_shown(spans, length, left);
        int shown_right = battle_least_shown(spans, length, right);
        if (shown_left < shown_right) {
            low = left + 1;
        } else if (shown_left > shown_right) {
            high = right - 1;
        } else {
            low = left;
            high = right;
        }
    }
    best = low;
    best_shown = battle_least_shown(spans, length, low);
    for (at = low + 1; at <= high; at++) {
        int shown = battle_least_shown(spans, length, at);
        if (shown > best_shown) {
            best = at;
            best_shown = shown;
        }
    }
    return battle_least_shown(spans, length, from) >= best_shown ? from : best;
}

/* Where a view `length` long starts on one axis (0 x, 1 y) so that it cuts
   the fewest pixels off `units` in all, which is the lowest average. Each
   pixel the start moves past a unit's near edge, or short of its far edge
   less `length`, cuts one more, so the total is lowest anywhere between the
   n-th and (n+1)-th of those 2n values. A unit wholly outside counts its
   whole distance, which only pulls the view toward it. That range is often
   a tie: Sword Stream lifts Crono far above Frog, and every pixel that shows
   more of one hides as much of the other. Within it the view is shared out,
   keeping the least-shown unit's pixels highest; the start stays at `from`
   when that does as well, so a settled view does not drift. Each unit's
   bounds are read once; then at most 22 values are sorted by insertion and
   about 20 search steps scan at most 11 spans each. */
static __attribute__((optimize("O2"))) int battle_least_cut(const WorldState *w, unsigned units,
                                                            int axis, int length, int from)
{
    BattleSpans spans;
    int value[2 * BATTLE_UNITS];
    unsigned i, n = 0;
    battle_units_spans(w, units, axis, &spans);
    if (!spans.count) {
        return from;
    }
    for (i = 0; i < spans.count; i++) {
        int pair[2], k;
        pair[0] = spans.near[i];
        pair[1] = spans.far[i] - length;
        for (k = 0; k < 2; k++) {
            unsigned at = n++;
            while (at && value[at - 1] > pair[k]) {
                value[at] = value[at - 1];
                --at;
            }
            value[at] = pair[k];
        }
    }
    if (value[n / 2 - 1] == value[n / 2]) {
        return value[n / 2];
    }
    return battle_share_view(&spans, length, value[n / 2 - 1], value[n / 2],
                             clamp(from, value[n / 2 - 1], value[n / 2]));
}

/* Whether the view at camera_x,camera_y cuts off a formation box that it could show. */
static int battle_box_cut(const WorldState *w, const int box[4], int y0)
{
    return battle_box_fits(box) &&
           (box[0] < w->camera_x || box[2] > w->camera_x + 240 || box[1] < w->camera_y + y0 ||
            box[3] > w->camera_y + y0 + BATTLE_FIELD_H);
}

/* Whether every unit of the running action has stood in one place for a while: only their
   poses change then. */
static int battle_action_stands(WorldState *w, unsigned units)
{
    enum { STANDING_FRAMES = 16 };
    uint32_t feet = units;

    for (unsigned i = 0; i < BATTLE_UNITS; i++) {
        if (units & (1u << i)) {
            const EventActor *actor = w->events.actors + w->battle.units[i].actor;

            feet = feet * 31u + ((uint32_t)(uint16_t)actor->x << 16 | (uint16_t)actor->y);
        }
    }
    if (feet != w->battle_action_feet) {
        w->battle_action_feet = feet;
        w->battle_action_still = 0;
    } else if (w->battle_action_still < STANDING_FRAMES) {
        ++w->battle_action_still;
    }
    return units && w->battle_action_still == STANDING_FRAMES;
}

/* The saved party poses keep short spins from rocking the camera, but a
   sustained pose can extend past them. Allow one speed hold before moving
   the least distance that shows both poses and the rest of the formation. */
static int battle_pose_fit(WorldState *w, const int box[4], int y0, int vy)
{
    enum { PARTY_SEATS = 3 };

    int top = box[1], bottom = box[3];
    for (unsigned i = 0; i < PARTY_SEATS; ++i) {
        const CtBattleUnit *u = w->battle.units + i;
        if (!(clipped_units.shown & (1u << i))) {
            continue;
        }
        const EventActor *a = w->events.actors + u->actor;
        if (a->animation == u->saved.animation && a->sprite == u->saved.sprite) {
            continue;
        }
        int bounds[4];
        battle_actor_bounds(a, bounds);
        if (a->y + bounds[1] < top) {
            top = a->y + bounds[1];
        }
        if (a->y + bounds[3] > bottom) {
            bottom = a->y + bounds[3];
        }
    }
    int target = bottom - top <= BATTLE_FIELD_H
                     ? camera_pan_fit(vy + y0, top, bottom, BATTLE_FIELD_H) - y0
                     : vy;
    int direction = (target > vy) - (target < vy);
    if (w->battle_pose_hold * direction <= 0) {
        w->battle_pose_hold = 0;
    }
    if (w->battle_pose_hold * direction < CT_PAN_HOLD) {
        w->battle_pose_hold += direction;
        return vy;
    }
    return target;
}

/* The start nearest `vy` of a view that shows `rows` of every unit, or all of a shorter one,
   going only toward the panel's side; `vy` when it does already, or when no such view exists.
   The panel covers rows that the SNES view has, so the view may pass the crop by that many. */
static int battle_rows_view(const WorldState *w, int y0, int vy, int rows)
{
    enum { PANEL_ROWS = CROP_H - BATTLE_FIELD_H };

    int low = w->battle.arena_y - y0;
    int high = w->battle.arena_y + CROP_SPAN_Y + PANEL_ROWS - y0;

    for (unsigned i = 0; i < BATTLE_UNITS; i++) {
        int edges[4];

        if (!battle_unit_edges(w, i, 1, edges)) {
            continue;
        }
        int height = edges[3] - edges[1];
        int part = height < rows ? height : rows;
        int first = edges[1] + part - BATTLE_FIELD_H - y0;
        int last = edges[3] - part - y0;

        low = first > low ? first : low;
        high = last < high ? last : high;
    }
    if (low > high) {
        return vy;
    }
    return y0 ? (vy > high ? high : vy) : (vy < low ? low : vy);
}

/* Where the view has to start so that no enemy stands under the panel, out of sight and hard
   to aim at, as the Jugglers over the stairs of scene 176 did; `vy` when none does. */
static int battle_uncover(const WorldState *w, int y0, int vy)
{
    enum { PARTY_SEATS = 3, LEAST_ROWS = 16, WANTED_ROWS = 32, ROW_STEP = 4 };

    int covered = 0;

    for (unsigned i = PARTY_SEATS; i < BATTLE_UNITS && !covered; i++) {
        int edges[4];

        if (battle_unit_edges(w, i, 1, edges)) {
            int height = edges[3] - edges[1];
            int need = height < LEAST_ROWS ? height : LEAST_ROWS;

            covered = y0 ? edges[3] - vy - y0 < need : vy + BATTLE_FIELD_H - edges[1] < need;
        }
    }
    for (int rows = WANTED_ROWS; covered && rows; rows -= ROW_STEP) {
        int start = battle_rows_view(w, y0, vy, rows);

        if (start != vy) {
            return start;
        }
    }
    return vy;
}

/* A bat that crosses the panel is soon back; an enemy that stays under it is uncovered. */
static int battle_uncovered_view(WorldState *w, int centre, int y0, int vy)
{
    enum { COVERED_FRAMES = 30 };

    int uncovered;

    if (!centre && (w->battle.action || w->battle_focus_hold)) {
        return vy;
    }
    uncovered = battle_uncover(w, y0, vy);
    if (uncovered == vy) {
        w->battle_covered = 0;
        return vy;
    }
    if (!centre && w->battle_covered < COVERED_FRAMES) {
        ++w->battle_covered;
        return vy;
    }
    return uncovered;
}

static void battle_frame_camera(WorldState *w, int centre)
{
    enum { BATTLE_SIDE_HOLD = 16 };
    enum { BATTLE_ALL_UNITS = (1u << BATTLE_UNITS) - 1 };

    /* Results keep the last battle view while the party celebrates. */
    if (!centre && (w->battle.phase == BATTLE_VICTORY || w->battle.phase == BATTLE_DEFEAT)) {
        return;
    }
    int box[4], left, right, top, bottom;
    unsigned acting = 0;
    int room_left = w->scene->x + view_scroll(w, 0);
    int room_right = room_left + w->scene->width - 240;
    int altar_room = w->scene->id == 198;
    /* After entry, reframes follow only the pannable area. The
       Magus stage (scene 172) keeps its own staging; see docs/battle-stage.md. */
    int bounded = source_crop_applies(w);
    int source_clip = !centre && !battle_magus_stage(&w->events);
    clipped_units.known = clipped_units.shown = 0;
    int shown = battle_units_box(w, BATTLE_ALL_UNITS, source_clip, box);
    /* The field is 134 rows against the SNES screen's 224, so an action can
       spread the formation past it. Then the view frames the action's units;
       on an axis where even they do not fit, it cuts the fewest pixels off
       them (battle_least_cut). */
    if (shown && source_clip && !battle_box_fits(box)) {
        int action_box[4];
        acting = battle_action_units(&w->battle);
        if (acting && battle_units_box(w, acting, 1, action_box)) {
            memcpy(box, action_box, sizeof(box));
        } else {
            acting = 0;
        }
    }
    /* Oversized formations use the same fair crop at entry, at rest and
       during an action. Switching from bottom alignment to that crop only
       when an attack starts causes a pan before any combatant moves.
       The Magus stage retains its separate framing policy. */
    unsigned framing_units = acting;
    if (!framing_units && !battle_magus_stage(&w->events)) {
        framing_units = BATTLE_ALL_UNITS;
    }
    left = box[0];
    top = box[1];
    right = box[2];
    bottom = box[3];
    /* One pan to one place. At entry the formation sits against the HUD, feet at
       its edge as on the SNES, so the rows it frees show more arena on the far
       side, less any clearance this fight needs (battle_hud_clearance); the map's
       edge limits it below. A scripted seek has already chosen the spot: it stays
       if everyone fits.
       After entry the view moves only when someone leaves it. Source feet and
       the saved field camera never change here. */
    int y0 = battle_field_top(&w->events);
    int old_x = w->camera_x, old_y = w->camera_y;
    int vx, vy, bx = w->battle_view_x, by = w->battle_view_y;
    if (centre) {
        camera_pan_place(&w->camera_pan, w->camera_x, w->camera_y);
        bx = w->camera_seeking ? w->camera_seek_x : w->camera_x;
        by = w->camera_seeking ? w->camera_seek_y : w->camera_y;
    }
    if (!shown) {
        w->battle_pose_hold = 0;
        return;
    }
    vx = bx;
    vy = by;
    if (right - left <= 240 && (left < vx || right > vx + 240)) {
        vx = right - left + 2 * BATTLE_PAN_COMFORT <= 240
                 ? camera_pan_fit(vx, left - BATTLE_PAN_COMFORT, right + BATTLE_PAN_COMFORT, 240)
                 : camera_pan_fit(vx, left, right, 240);
    } else if (framing_units && right - left > 240) {
        vx = battle_least_cut(w, framing_units, 0, 240, vx);
    }
    if (bottom - top > BATTLE_FIELD_H) {
        vy = framing_units ? battle_least_cut(w, framing_units, 1, BATTLE_FIELD_H, vy + y0) - y0
                           : bottom - y0 - BATTLE_FIELD_H;
    } else if (centre && !w->camera_seeking) {
        int room =
            battle_hud_clearance(w, y0 != 0, y0 ? top : bottom, BATTLE_FIELD_H - (bottom - top));
        vy = y0 ? top - y0 - room : bottom + room - BATTLE_FIELD_H;
    }
    /* A seek's spot, and any later reframe: move only as far as the
       formation needs, keeping BATTLE_PAN_COMFORT when it fits, so a
       one-pixel animation bob at the edge cannot start a second pan. */
    else if (top < vy + y0 || bottom > vy + y0 + BATTLE_FIELD_H) {
        vy = bottom - top + 2 * BATTLE_PAN_COMFORT <= BATTLE_FIELD_H
                 ? camera_pan_fit(vy, top - y0 - BATTLE_PAN_COMFORT,
                                  bottom - y0 + BATTLE_PAN_COMFORT, BATTLE_FIELD_H)
                 : camera_pan_fit(vy, top - y0, bottom - y0, BATTLE_FIELD_H);
    }
    if (source_clip && !bounded) {
        if (vx != bx) {
            vx = clamp(vx, w->battle.arena_x, w->battle.arena_x + CROP_SPAN_X);
        }
        if (vy != by) {
            vy = clamp(vy, w->battle.arena_y - y0,
                       w->battle.arena_y + BONUS_ARENA_HEIGHT - y0 - BATTLE_FIELD_H);
        }
    }
    /* Never past the map's edge while the formation still shows without it. */
    {
        int lo = w->scene->y + view_scroll(w, 1), hi = lo + w->scene->height - 160;
        /* Scene 198's original altar occupies columns 0..15 of a wider
           tilemap. Yakra's attack poses can extend across that edge. */
        if (altar_room) {
            vx = clamp(vx, room_left, room_right);
        } else if (room_right >= room_left) {
            if (vx < room_left && left >= room_left) {
                vx = room_left;
            }
            if (vx > room_right && right <= room_right + 240) {
                vx = room_right;
            }
        }
        if (hi >= lo && vy < lo && top - y0 >= lo) {
            vy = lo;
        }
        if (hi >= lo && vy > hi && bottom - y0 <= hi + BATTLE_FIELD_H) {
            vy = hi;
        }
    }
    /* A pose is no reason to move: two frames of Aura Whirl's spin reach two rows lower,
       and following them rocked the view at every turn. */
    if (source_clip && battle_action_stands(w, battle_action_units(&w->battle)) &&
        vy - by < 2 * BATTLE_PAN_COMFORT && by - vy < 2 * BATTLE_PAN_COMFORT) {
        vy = by;
    }
    /* A leap past the side by a little is over in a moment, but the view that made room for it
       would stay moved until the fight ends. Up and down, the circles of a tech bring it back. */
    if (source_clip && w->battle.action && vx - bx <= BATTLE_SIDE_HOLD &&
        bx - vx <= BATTLE_SIDE_HOLD) {
        vx = bx;
    }

    /* An oversized formation needs an action view. Keep that view through a short
       turn handoff instead of starting a return that the next hit immediately reverses. */
    enum { ACTION_VIEW_HOLD = 48 };

    if (centre) {
        w->battle_focus_hold = 0;
    } else if (source_clip && w->battle.action) {
        w->battle_focus_hold = ACTION_VIEW_HOLD;
    } else if (w->battle_focus_hold) {
        --w->battle_focus_hold;
        if (source_clip && !battle_box_fits(box)) {
            vx = bx;
            vy = by;
        }
    }
    if (bounded && !centre && !acting && vy == by && battle_box_fits(box)) {
        vy = battle_pose_fit(w, box, y0, vy);
    } else {
        w->battle_pose_hold = 0;
    }
    if (bounded) {
        vx = clamp(vx, w->battle.arena_x, w->battle.arena_x + CROP_SPAN_X);
        /* A view that uncovered an enemy stays there until the formation moves it. */
        int first = w->battle.arena_y, last = first + CROP_SPAN_Y;
        if (!centre && by < first && by >= first - y0) {
            first = by;
        }
        if (!centre && by > last && by <= last + CROP_H - BATTLE_FIELD_H - y0) {
            last = by;
        }
        vy = battle_uncovered_view(w, centre, y0, clamp(vy, first, last));
    }
    w->battle_view_x = (int16_t)vx;
    w->battle_view_y = (int16_t)vy;
    if (centre || w->camera_pan.axis[0].target != vx || w->camera_pan.axis[1].target != vy) {
        camera_pan_retarget(&w->camera_pan, vx, vy, 0);
    }
    camera_pan_step(&w->camera_pan, battle_box_cut(w, box, y0) ? CT_PAN_HASTE : CT_PAN_HOLD);
    if (altar_room) {
        CtPanAxis *across = &w->camera_pan.axis[0];
        int x = clamp(across->at, room_left, room_right);
        if (x != across->at) {
            across->at = (int16_t)x;
            across->speed = 0;
        }
    }
    w->camera_x = w->camera_pan.axis[0].at;
    w->camera_y = w->camera_pan.axis[1].at;
    {
        int past = vy < w->battle.arena_y ? vy - w->battle.arena_y
                   : vy > w->battle.arena_y + CROP_SPAN_Y
                       ? vy - w->battle.arena_y - CROP_SPAN_Y
                       : 0;
        source_crop_approach(w, w->battle.arena_x, w->battle.arena_y + past, old_x, old_y);
    }
    if (w->scene->id == CT_DREAM_BATTLE_SCENE) {
        /* Keep the center party member just above the handheld HUD. */
        enum { ECLIPSE_BATTLE_VIEW_LIFT = 4 };

        w->camera_y -= ECLIPSE_BATTLE_VIEW_LIFT;
    }
}

/* Read-only debugger view of the standalone display machine. */
volatile uint32_t g_gate_debug[8];
