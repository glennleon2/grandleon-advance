/* The field camera: following, holds, scripted scrolls and framings. Part of world.c. */

/* Source camera coordinates drive field conditions independently of the GBA
   crop. C0:944B..9510 keeps the half-tile bytes and pixel phases in sync. */
static int field_camera_pixel(const EventVm *v, unsigned axis)
{
    return event_source_camera(v, axis);
}

static void field_camera_set(EventVm *v, unsigned axis, int pixel)
{
    unsigned at = 0x1d0a + axis * 4;
    v->system[at] = (uint8_t)(pixel >> 3);
    v->system[at + 2] = (uint8_t)((pixel >> 3) + (axis ? 28 : 32));
    v->system[0x1d93 + axis * 3] = (uint8_t)(pixel & 15);
}

static void field_camera_center(EventVm *v, int x, int y, int rows)
{
    const uint8_t *bounds = v->system + 0x1d1a;
    int tx = x >> 4, ty = (y - 1) >> 4;
    int anchor = rows / 2 + 1;
    /* C0:7506/7553 uses the entrance tile and asymmetric far edges. */
    if (tx <= bounds[0] + 8) {
        tx = bounds[0];
    } else if (tx > bounds[1] - 8) {
        tx = bounds[1] + 1 - 16;
    } else {
        tx -= 8;
    }
    if (ty <= bounds[2] + anchor) {
        ty = bounds[2];
    } else if (ty > bounds[3] - (rows - anchor)) {
        ty = bounds[3] + 1 - rows;
    } else {
        ty -= anchor;
    }
    field_camera_set(v, 0, tx * 16);
    field_camera_set(v, 1, ty * 16);
}

static void field_camera_enter(EventVm *v, int x, int y)
{
    enum { SNES_VIEW_ROWS = 14 };

    field_camera_center(v, x, y, SNES_VIEW_ROWS);
}

static void field_camera_step(WorldState *w, int dx, int dy)
{
    enum { SHAKE = 8 };

    EventVm *v = &w->events;
    const uint8_t *bounds = v->system + 0x1d1a;
    const EventActor *lead = v->player_actor < v->actor_count ? v->actors + v->player_actor : 0;
    unsigned axis;
    if (w->scene->world_map) {
        return;
    }
    for (axis = 0; axis < 2; axis++) {
        int at = field_camera_pixel(v, axis), delta = axis ? dy : dx;
        if (v->system[0x1d00] == 1) {
            int target = v->system[0x1d02 + axis] * 8;
            field_camera_set(v, axis, at + (target > at) - (target < at));
        } else if (delta && lead) {
            int foot = (axis ? lead->fixed_y : lead->fixed_x) >> 4;
            int edge = axis ? 136 : 128;
            int lo = bounds[axis * 2] * 16;
            int hi = (bounds[axis * 2 + 1] + 1) * 16 - (axis ? 224 : 256) - 1;
            /* C0:99DE gates the collision-adjusted follow speed on the
               128/136 pixel deadzone and on the map edges. */
            if ((delta > 0 && at < hi && foot - at > edge) ||
                (delta < 0 && at > lo && foot - at < edge)) {
                field_camera_set(v, axis, clamp(at + delta, lo, hi));
            }
            /* F4's shake moves the view by a pixel or two and stays. */
            if (absolute(view_scroll(w, axis)) > SHAKE &&
                absolute(foot - field_camera_pixel(v, axis) - edge) <= absolute(delta)) {
                view_scroll_spend(w, axis);
            }
        }
    }
}

/* Frames until the source view reaches an E7 seek's place. C0/91AC moves it
   one pixel per field frame on each axis. */
static int camera_seek_frames(const EventVm *v)
{
    int left_x = absolute(v->system[0x1d02] * 8 - field_camera_pixel(v, 0));
    int left_y = absolute(v->system[0x1d03] * 8 - field_camera_pixel(v, 1));

    return left_x > left_y ? left_x : left_y;
}

/* E7 completes once the source view arrives. The handheld crop, which may
   have farther to go, glides on by itself (camera_glide). */
static void camera_seek_step(WorldState *w)
{
    EventVm *v = &w->events;

    if (v->system[0x1d00] == 1 && !camera_seek_frames(v)) {
        v->system[0x1d00] = 2;
    }
}

/* Lower Truce Canyon, arriving from the east: one entry in eight an Imp Hawk
   (object 12: 7F 11, 67 07 11, 12 11 01 00 04, then 90) perches at (392,143)
   and flies off the top of the view. The SNES view, 100 rows above the
   arrival point, shows it whole; the crop centred on the lead cuts it at the
   top edge. While it is shown, crop from the source view's top as long as
   that still holds the lead. Once it has gone the view stays there until the lead
   climbs to its middle, or walks further down than the arrival row: gliding back at
   once would carry a lead who is climbing the stairs down the screen. */
enum { CANYON_HAWK_SCENE = 112 };

static void canyon_hawk_framing(WorldState *w)
{
    enum {
        CANYON_HAWK_OBJECT = 12,
        LEAD_ROWS_ABOVE_BOTTOM = 150,
        RAISED_LEAST = 4,
        STAIRS_FOOT_Y = 208,
        ARRIVAL_ROW_LAST = 220
    };

    const EventVm *v = &w->events;
    int shown, raised = w->camera_y - w->camera_base_y;

    if (w->visit_room || w->scene->id != CANYON_HAWK_SCENE) {
        return;
    }
    /* The hawk keeps its shown flag after it has flown above the view; it
       matters only while its feet are inside the SNES view, and not to a lead
       on the stairs, whose climb raises the view past it again. */
    shown = w->player.y >= STAIRS_FOOT_Y && CANYON_HAWK_OBJECT < v->actor_count &&
            v->actors[CANYON_HAWK_OBJECT].visible &&
            v->actors[CANYON_HAWK_OBJECT].y > field_camera_pixel(v, 1);
    if (shown) {
        int source_top = field_camera_pixel(v, 1);
        if (source_top < w->camera_y && w->player.y - source_top < LEAD_ROWS_ABOVE_BOTTOM) {
            w->camera_y = (int16_t)source_top;
        }
    } else if (raised > RAISED_LEAST && w->player.y < ARRIVAL_ROW_LAST) {
        w->camera_y = w->camera_base_y;
    }
}

/* Cursed Woods (scene 140). Object $19 waits at 0595..059C for the lead to
   reach row $27, then has the snakes $17 and $18 rise from bushes six rows
   behind the lead; they fight on contact only. */
enum {
    WOODS_SCENE = 140,
    WOODS_TRIGGER = 0x19,
    WOODS_POLL_FIRST = 0x0595,
    WOODS_POLL_LAST = 0x059c,
    WOODS_TRIGGER_Y = 0x27 * 16,
    WOODS_TRIGGER_LEAD = 4,
    WOODS_FIRST_SNAKE = 0x17,
    WOODS_LAST_SNAKE = 0x18
};

/* The ambush can still be sprung: its trigger is alive and waiting. A lead coming from
   the north has the bushes ahead and needs no hold before that row. It counts from two
   running steps earlier: the trigger may fire on the very frame the lead gets there. */
static int woods_ambush_armed(const EventVm *v)
{
    unsigned pc = v->threads[WOODS_TRIGGER].pc;

    return !v->actors[WOODS_TRIGGER].dead &&
           v->actors[v->player_actor].y >= WOODS_TRIGGER_Y - WOODS_TRIGGER_LEAD &&
           pc >= WOODS_POLL_FIRST && pc <= WOODS_POLL_LAST;
}

/* The rows the living snakes take up, hidden ones included. Returns 0 without
   any; `leaping` tells whether a shown one still runs the function that
   brings it out. */
static int woods_snake_rows(const EventVm *v, int *top, int *bottom, int *leaping)
{
    enum { SNAKE_H = 24, ROWS_BELOW_FEET = 4, IDLE_PRIORITY = 7 };

    int found = 0;

    *leaping = 0;
    for (unsigned i = WOODS_FIRST_SNAKE; i <= WOODS_LAST_SNAKE; i++) {
        const EventActor *a = &v->actors[i];
        if (a->dead) {
            continue;
        }
        if (!found || a->y - SNAKE_H < *top) {
            *top = a->y - SNAKE_H;
        }
        if (!found || a->y + ROWS_BELOW_FEET > *bottom) {
            *bottom = a->y + ROWS_BELOW_FEET;
        }
        found = 1;
        *leaping |= a->visible && v->threads[i].priority < IDLE_PRIORITY;
    }
    return found;
}

/* The crop centred on the lead leaves the bushes before the snakes rise. While
   the ambush is armed or the snakes are coming out, the crop stays where it
   shows them and the lead walks on towards its upper edge, which then takes
   the crop along. The view goes back to the lead a moment after half of the
   last snake has left it or both have come to rest. A sprung ambush does not
   hold it again. Returns 1 on the frame that lets go, with the row the crop
   would have kept in `from_y`. */
static int woods_ambush_framing(WorldState *w, int *from_y)
{
    enum { VIEW_H = 160, LEAD_ROW_HIGHEST = 40, HOLD_FRAMES = 24, SNAKE_ROWS_SEEN = 12 };

    const EventVm *v = &w->events;
    int farthest = w->player.y - LEAD_ROW_HIGHEST, top = 0, bottom = 0, leaping, held;

    if (w->visit_room || w->scene->id != WOODS_SCENE ||
        !woods_snake_rows(v, &top, &bottom, &leaping)) {
        w->camera_ambush = 0;
        return 0;
    }
    /* Only the hold may leave the source view, not the shot it starts from. */
    source_crop_bound(w, field_camera_pixel(v, 0), field_camera_pixel(v, 1));
    if (woods_ambush_armed(v)) {
        w->camera_ambush = HOLD_FRAMES;
        held = bottom - VIEW_H;
    } else if (w->camera_ambush) {
        /* The cry leaves a few frames between the trigger and the leap, well
           inside the countdown. A fight that starts meanwhile takes the view
           over from here. */
        if ((!leaping || top + SNAKE_ROWS_SEEN > farthest + VIEW_H) && !v->player_locked) {
            w->camera_ambush--;
        } else {
            w->camera_ambush = HOLD_FRAMES;
        }
        held = camera_pan_fit(w->camera_base_y, top, bottom, VIEW_H);
    } else {
        return 0;
    }
    if (held > farthest) {
        held = farthest;
    }
    held = clamp(held, w->scene->y, w->scene->y + w->scene->height - VIEW_H);
    if (held <= w->camera_y) {
        return 0;
    }
    if (!w->camera_ambush) {
        *from_y = held;
        return 1;
    }
    w->camera_y = (int16_t)held;
    return 0;
}

/* The Queen's descendants (scene 108), shown as Lucca explains them. The lead waits
   outside, and everyone stands on row 175 of the source view. Put that row just above a
   dialogue box at the bottom of the screen, and rise with the kidnapper who carries the
   Queen away, as far as their feet stay in view. */
static void descendants_framing(WorldState *w)
{
    enum { DESCENDANTS_SCENE = 108, FEET_Y = 175, BOX_TOP = 120, VIEW_H = 160, TALLEST = 52 };

    const EventVm *v = &w->events;
    int highest = FEET_Y;
    unsigned i;

    if (w->scene->id != DESCENDANTS_SCENE) {
        return;
    }
    for (i = 0; i < v->actor_count; i++) {
        const EventActor *actor = v->actors + i;

        if (actor->visible && actor->positioned && actor->y < highest) {
            highest = actor->y;
        }
    }
    w->camera_y = (int16_t)clamp(highest - TALLEST, FEET_Y + 1 - VIEW_H, FEET_Y + 1 - BOX_TOP);
}

/* NPC sprite $CA (host sprite $D1) spells "THE END". The ending scenes
   place it for the SNES's 224 lines; Reunion (scene 88) and The Oath
   (scene 165) put it near the bottom, below the handheld crop. While it is
   shown, move the view the least that keeps the words inside it, and in Dino
   Age (scene 271) the reptite that stands below them (object 8). */
static void the_end_framing(WorldState *w)
{
    enum {
        SPRITE_THE_END = 0xD1,
        WORDS_ABOVE_FEET = 12,
        WORDS_BELOW_FEET = 4,
        VIEW_H = 160,
        DINO_AGE_SCENE = 271,
        DINO_AGE_REPTITE = 8
    };

    const EventVm *v = &w->events;
    unsigned i;

    if (w->scene->world_map) {
        return;
    }
    for (i = 0; i < v->actor_count; i++) {
        const EventActor *a = &v->actors[i];
        int bottom, top, lowest, highest;
        if (!a->visible || a->sprite != SPRITE_THE_END) {
            continue;
        }
        bottom = a->y + WORDS_BELOW_FEET;
        top = a->y - WORDS_ABOVE_FEET;
        lowest = w->scene->y;
        highest = w->scene->y + w->scene->height - VIEW_H;
        if (w->scene->id == DINO_AGE_SCENE && v->actors[DINO_AGE_REPTITE].visible) {
            bottom = v->actors[DINO_AGE_REPTITE].y + WORDS_BELOW_FEET;
            highest = bottom - VIEW_H; /* a black scene, without a map to end */
        }
        if (bottom > w->camera_y + VIEW_H) {
            w->camera_y = (int16_t)clamp(bottom - VIEW_H, lowest, highest);
        } else if (top < w->camera_y) {
            w->camera_y = (int16_t)clamp(top, lowest, highest);
        }
        return;
    }
}

/* Without a party object the era scripts move the view (the attract
   demo's worlds). Their scroll wraps at the map's $600x$400; the camera
   takes the shortest step to it instead, so the map streams on across the
   wrap (499's pan past the top) rather than redrawing whole. */
static void script_camera(WorldState *w)
{
    int dx = (world_ambient_camera_x(&w->ambient) + WORLD_AMBIENT_VIEW_X - w->camera_x) % 0x600;
    int dy = (world_ambient_camera_y(&w->ambient) + WORLD_AMBIENT_VIEW_Y - w->camera_y) % 0x400;
    if (dx >= 0x300) {
        dx -= 0x600;
    } else if (dx < -0x300) {
        dx += 0x600;
    }
    if (dy >= 0x200) {
        dy -= 0x400;
    } else if (dy < -0x200) {
        dy += 0x400;
    }
    w->camera_x = (int16_t)(w->camera_x + dx);
    w->camera_y = (int16_t)(w->camera_y + dy);
}

enum {
    CAMERA_SCRIPTED_X = 1,
    CAMERA_SCRIPTED_Y = 2,
    CAMERA_CENTERED_DS = 4,
    CAMERA_HELD_CROP = 8,
    CAMERA_BATTLE_VIEW = 16,
    CAMERA_SCENERY_PAN = 32,
    CAMERA_STRENGTH_BELL = 64,
    CAMERA_CUT = 3,
    DS_VIEW_ROWS = 12,
    DS_CROP_Y = 20
};

enum { SOURCE_MIDDLE_X = 8, SOURCE_MIDDLE_Y = 36 };

/* A return to a lead who may be walking or running: two pixels a frame at most on top
   of the lead's own steps, and one for the first and the last ten frames. */
enum { GENTLE_RETURN_FRAMES = 36, GENTLE_RETURN_EASE = 10 };

static int crop_span_y(const WorldState *w)
{
    enum { FULL_SPAN = 224 - CROP_H };

    return source_crop_applies(w) ? CROP_SPAN_Y : FULL_SPAN;
}

/* A scripted reveal scrolls while the locked lead remains stationary.
   Actors already staged for combat retain the battle opening's crop. */
static int camera_scenery_pan(const WorldState *w, int vertical)
{
    enum { SOURCE_HEIGHT = 224, SOURCE_WIDTH = 256 };

    const EventVm *v = &w->events;
    int source_x = field_camera_pixel(v, 0), source_y = field_camera_pixel(v, 1);
    if (!vertical || !v->player_locked || v->player_actor >= v->actor_count ||
        v->actors[v->player_actor].moving || w->attract_demo ||
        (w->camera_scripted & (CAMERA_CENTERED_DS | CAMERA_BATTLE_VIEW))) {
        return 0;
    }
    for (unsigned i = 0; i < v->actor_count; ++i) {
        const EventActor *actor = v->actors + i;
        if (actor->visible && actor->positioned && !actor->dead && actor->x >= source_x &&
            actor->x < source_x + SOURCE_WIDTH && actor->y >= source_y &&
            actor->y < source_y + SOURCE_HEIGHT && battle_enemy_record(actor->sprite)) {
            return 0;
        }
    }
    return 1;
}

/* E6 scrolls layer 0: the source view takes the axis it scrolls. A vertical pan holds
   the horizontal position as well, so a lead the script walks during the pan does not
   drag the view sideways. The view glides there from the handheld framing. */
static void camera_scroll_begin(WorldState *w, int horizontal, int vertical)
{
    unsigned axes = 0;
    if (vertical) {
        axes = CAMERA_SCRIPTED_X | CAMERA_SCRIPTED_Y;
    } else if (horizontal) {
        axes = CAMERA_SCRIPTED_X;
    }
    if ((axes & ~(unsigned)w->camera_scripted) && !w->attract_demo) {
        w->camera_returning = 2;
    }
    /* Keep the entering crop throughout a reveal, including its pauses and reversals. */
    if (!(w->camera_scripted & CAMERA_SCENERY_PAN) && camera_scenery_pan(w, vertical)) {
        w->camera_hold_y =
            (uint8_t)clamp(w->camera_base_y - w->camera_source_y, 0, crop_span_y(w));
        axes |= CAMERA_SCENERY_PAN;
    }
    w->camera_scripted |= (uint8_t)axes;
}

/* The lead's place in a crop that follows it. */
enum { LEAD_COLUMN = 120, LEAD_ROW = 100, LEAD_ROW_SEEN_FIRST = 40, LEAD_ROW_SEEN_LAST = 152 };

/* A script has begun to walk the lead. C0:99DE moves the source view for the
   lead's manual steps only, so it stands still meanwhile, and so does the
   crop. Following the lead instead would shake the whole room by its uneven
   steps: scripted speeds are fractions of a pixel and differ by axis. The crop's place is
   taken from the source view it was made from: E6 may have scrolled that view since. */
static void camera_hold_begin(WorldState *w)
{
    if (w->camera_held || w->camera_seeking || w->scene->world_map ||
        battle_magus_stage(&w->events)) {
        return;
    }
    w->camera_held = 1;
    w->camera_hold_x = (uint8_t)clamp(w->camera_base_x - w->camera_source_x, 0, CROP_SPAN_X);
    w->camera_hold_y = (uint8_t)clamp(w->camera_base_y - w->camera_source_y, 0, crop_span_y(w));
}

/* The held crop. When the lead walks on out of its middle rows, it moves once,
   far enough ahead to leave room for the rest of the walk. A lead coming back
   towards them needs only to be in view. */
static void camera_hold_frame(WorldState *w)
{
    enum {
        LEAD_ROW_HIGHEST = 68,
        LEAD_ROW_LOWEST = 132,
        LEAD_ROW_GOING_UP = 112,
        LEAD_ROW_GOING_DOWN = 88,
        LEAD_COLUMN_LEFT = 24,
        LEAD_COLUMN_RIGHT = 216
    };

    int source_x = field_camera_pixel(&w->events, 0), source_y = field_camera_pixel(&w->events, 1);
    int column = w->player.x - source_x - w->camera_hold_x,
        row = w->player.y - source_y - w->camera_hold_y;
    int hold_x = w->camera_hold_x, hold_y = w->camera_hold_y;

    if (!(w->events.system[0x119] & 15)) {
        /* Nobody sees the view move in the dark: centre the lead. */
        hold_x += column - LEAD_COLUMN;
        hold_y += row - LEAD_ROW;
    } else {
        if (column < LEAD_COLUMN_LEFT) {
            hold_x += column - LEAD_COLUMN_LEFT;
        } else if (column > LEAD_COLUMN_RIGHT) {
            hold_x += column - LEAD_COLUMN_RIGHT;
        }
        if (row < LEAD_ROW_HIGHEST && w->camera_lead_way < 0) {
            hold_y += row - LEAD_ROW_GOING_UP;
        } else if (row > LEAD_ROW_LOWEST && w->camera_lead_way > 0) {
            hold_y += row - LEAD_ROW_GOING_DOWN;
        } else if (row < LEAD_ROW_SEEN_FIRST) {
            hold_y += row - LEAD_ROW_SEEN_FIRST;
        } else if (row > LEAD_ROW_SEEN_LAST) {
            hold_y += row - LEAD_ROW_SEEN_LAST;
        }
    }
    if (w->camera_scripted & CAMERA_SCENERY_PAN) {
        hold_y = w->camera_hold_y;
    }
    hold_x = clamp(hold_x, 0, CROP_SPAN_X);
    hold_y = clamp(hold_y, 0, crop_span_y(w));
    /* An axis E6 scrolls does not show the held place. */
    if ((hold_x != w->camera_hold_x && !(w->camera_scripted & CAMERA_SCRIPTED_X)) ||
        (hold_y != w->camera_hold_y && !(w->camera_scripted & CAMERA_SCRIPTED_Y))) {
        w->camera_returning = 2;
    }
    w->camera_hold_x = (uint8_t)hold_x;
    w->camera_hold_y = (uint8_t)hold_y;
    w->camera_x = (int16_t)(source_x + hold_x);
    w->camera_y = (int16_t)(source_y + hold_y);
}

/* Manual steps retain the current crop as they take over a scripted view. The
   held crop follows the source camera and only moves when the lead needs room. */
static void camera_release(WorldState *w)
{
    if (w->camera_scripted) {
        int battle_view = w->camera_scripted & CAMERA_BATTLE_VIEW;
        w->camera_scripted = 0;
        w->camera_held = 0;
        if (!battle_view) {
            camera_hold_begin(w);
        }
        w->camera_returning = 2;
    }
}

/* A script can park the lead outside the source view, as Crono waits below the
   courtroom (scene 27) while the view opens on its window. The source view does
   not follow the lead there, so it is the picture to show. */
static int lead_outside_source_view(const WorldState *w)
{
    enum { VIEW_W = 256, VIEW_H = 224, LEAD_HALF_WIDTH = 8, LEAD_HEIGHT = 32 };

    int column = w->player.x - field_camera_pixel(&w->events, 0);
    int row = w->player.y - field_camera_pixel(&w->events, 1);

    return !w->scene->world_map &&
           (column < -LEAD_HALF_WIDTH || column >= VIEW_W + LEAD_HALF_WIDTH || row < 0 ||
            row >= VIEW_H + LEAD_HEIGHT);
}

/* The crop's place while nothing holds or scripts it: the lead in its middle, or the
   middle of the source view when the lead is not in it. */
static void camera_follow_frame(WorldState *w)
{
    int x = w->player.x - LEAD_COLUMN, y = w->player.y - LEAD_ROW;
    int scroll_x = view_scroll(w, 0), scroll_y = view_scroll(w, 1);

    if (lead_outside_source_view(w)) {
        x = field_camera_pixel(&w->events, 0) + SOURCE_MIDDLE_X;
        y = field_camera_pixel(&w->events, 1) + SOURCE_MIDDLE_Y;
        scroll_x = scroll_y = 0; /* the source view already has E6's scroll */
    }
    w->camera_x =
        (int16_t)(clamp(x, w->scene->x, w->scene->x + w->scene->width - CROP_W) + scroll_x);
    w->camera_y =
        (int16_t)(clamp(y, w->scene->y, w->scene->y + w->scene->height - CROP_H) + scroll_y);
}

/* The spiked hall above the Cathedral's stairs (scene 131). Its fight begins with E6
   raising the view, which keeps the column where the lead came through the door. A party
   that enters from the side of the balcony is up to eight pixels off that door's middle,
   and the hall would stay off centre until E7 $0E10 starts the fight. Draw level with E7's
   column during the rise and stay there while the script seats the party; the lead is free
   for three frames before that, with the view still high above. */
static void spiked_hall_framing(WorldState *w)
{
    enum { CATHEDRAL_STAIRS_SCENE = 131, HALL_X = 232, BALCONY_Y = 332, DOOR_WIDTH = 16 };

    int away = HALL_X - w->camera_base_x;
    int risen = w->player.y - w->camera_base_y > LEAD_ROW + DOOR_WIDTH;

    if (w->scene->id == CATHEDRAL_STAIRS_SCENE && (w->events.player_locked || risen) &&
        w->camera_base_y <= BALCONY_Y && absolute(away) <= DOOR_WIDTH) {
        w->camera_x = (int16_t)(w->camera_base_x + clamp(away, -1, 1));
    }
}

/* A scripted scroll keeps its middle crop unless that cuts off the lead and the
   held crop can show it whole. Keep that choice until the script gives up the view. */
static int camera_scripted_crop(WorldState *w, int middle)
{
    if (w->camera_scripted & CAMERA_SCENERY_PAN) {
        return w->camera_hold_y;
    }
    if (w->camera_scripted & (CAMERA_CENTERED_DS | CAMERA_BATTLE_VIEW)) {
        return middle;
    }
    if (w->camera_scripted & CAMERA_HELD_CROP) {
        return w->camera_held ? w->camera_hold_y : middle;
    }
    int row = w->player.y - field_camera_pixel(&w->events, 1);
    int held_row = row - w->camera_hold_y;

    if (w->camera_held &&
        (row - middle < LEAD_ROW_SEEN_FIRST || row - middle > LEAD_ROW_SEEN_LAST) &&
        held_row >= LEAD_ROW_SEEN_FIRST && held_row <= LEAD_ROW_SEEN_LAST) {
        /* An enemy already staged in the view keeps the authored combat opening. */
        for (unsigned i = 0; i < w->events.actor_count; i++) {
            const EventActor *actor = &w->events.actors[i];
            if (actor->visible && actor->positioned && !actor->dead &&
                battle_enemy_record(actor->sprite)) {
                w->camera_scripted |= CAMERA_BATTLE_VIEW;
                return middle;
            }
        }
        w->camera_scripted |= CAMERA_HELD_CROP;
        return w->camera_hold_y;
    }
    return middle;
}

/* Mystic Mountains shows the rescuer crossing a 224-row source view. Move the
   handheld crop down enough to keep her feet in view, until she runs beyond
   that source view; the scene's camera and her path stay unchanged. */
static void mystic_rescue_framing(WorldState *w)
{
    enum { MYSTIC_MOUNTAINS = 274, RESCUER = 6, SOURCE_HEIGHT = 224, FOOT_MARGIN = 8 };

    if (w->scene->id != MYSTIC_MOUNTAINS || w->events.global[0x156] != 1 ||
        !w->events.actors[RESCUER].visible) {
        return;
    }
    int source_y = field_camera_pixel(&w->events, 1);
    int feet = w->events.actors[RESCUER].y;
    if (feet >= source_y && feet < source_y + SOURCE_HEIGHT) {
        int crop = clamp(feet + FOOT_MARGIN - CROP_H, source_y, source_y + CROP_SPAN_Y);
        if (crop > w->camera_y) {
            w->camera_y = (int16_t)crop;
            if (!(w->camera_scripted & CAMERA_SCRIPTED_Y)) {
                camera_hold_begin(w);
                w->camera_hold_y = (uint8_t)(crop - source_y);
            }
        }
    }
}

/* The memories stage Cyrus and Glenn, and Magus above them, across the
   source's 224 rows. Keep their visible bodies inside the handheld crop while
   leaving the source camera and scripted movement unchanged. */
static void cyrus_memory_framing(WorldState *w)
{
    enum {
        FOREST_MEMORY = 119,
        BRIDGE_MEMORY = 135,
        MOUNTAIN_MEMORY = 205,
        CASTLE_MEMORY = 206,
        SOURCE_HEIGHT = 224,
        MARGIN = 4
    };

    unsigned scene = w->scene->id;
    if (scene != FOREST_MEMORY && scene != BRIDGE_MEMORY && scene != MOUNTAIN_MEMORY &&
        scene != CASTLE_MEMORY) {
        return;
    }
    if ((scene == FOREST_MEMORY || scene == BRIDGE_MEMORY) && !(w->events.global[0x57] & 2)) {
        return;
    }
    int source_x = field_camera_pixel(&w->events, 0);
    int source_y = field_camera_pixel(&w->events, 1);
    int top = source_y + SOURCE_HEIGHT, bottom = source_y;
    for (unsigned i = 0; i < w->events.actor_count; ++i) {
        const EventActor *actor = w->events.actors + i;
        unsigned sprite = actor->sprite;
        int principal = sprite == 60 || sprite == 61 ||
                        (scene == MOUNTAIN_MEMORY && (sprite == 6 || sprite == 93)) ||
                        (scene == FOREST_MEMORY && (sprite == 48 || sprite == 53));
        if (!principal || !actor->visible || !actor->positioned || actor->x < source_x ||
            actor->x >= source_x + 256 || actor->y < source_y ||
            actor->y >= source_y + SOURCE_HEIGHT) {
            continue;
        }
        int bounds[4];
        actor_bounds_measure(actor, bounds);
        int actor_top = actor->y + bounds[1] - MARGIN;
        int actor_bottom = actor->y + bounds[3] + MARGIN;
        top = actor_top < top ? actor_top : top;
        bottom = actor_bottom > bottom ? actor_bottom : bottom;
    }
    if (bottom <= top || bottom - top > CROP_H) {
        return;
    }
    int crop = clamp(w->camera_y, bottom - CROP_H, top);
    crop = clamp(crop, source_y, source_y + CROP_SPAN_Y);
    if (crop != w->camera_y) {
        w->camera_y = (int16_t)crop;
        if (!(w->camera_scripted & CAMERA_SCRIPTED_Y)) {
            camera_hold_begin(w);
            w->camera_hold_y = (uint8_t)(crop - source_y);
        }
    }
}

/* The strength game's bell in Leene Square (scene 5). Object $1A's function 1 at
   05EA..0620 locks the party, backs the lead away for as long as A is held, up to
   22 steps, then runs him up to the hammer and sends the marker up the pole. The
   SNES view shows the pole and the whole run at once. The handheld crop has room for
   them too, from the bell's top at row 494 to the lead's feet at row 634, so it eases
   to that place and stands still until the script gives the lead back. The view then
   eases to its usual place around him. Returns 1 while the game has the view. */
static int strength_bell_framing(WorldState *w)
{
    enum {
        LEENE_SQUARE = 5,
        BELL = 0x1A,
        GAME_FIRST = 0x05EA,
        GAME_LAST = 0x0620,
        BELL_AND_RUN_TOP = 484
    };

    const EventVm *v = &w->events;
    unsigned pc = v->threads[BELL].pc;
    int playing = !w->visit_room && w->scene->id == LEENE_SQUARE && v->player_locked &&
                  pc >= GAME_FIRST && pc <= GAME_LAST;
    int shown = w->camera_scripted & CAMERA_STRENGTH_BELL;

    if (!playing && !shown) {
        return 0;
    }
    if (!playing) {
        w->camera_returning = 2;
        w->camera_scripted &= (uint8_t)~CAMERA_STRENGTH_BELL;
        w->camera_held = 0;
        return 0;
    }
    if (!shown) {
        w->camera_returning = 2;
        w->camera_scripted |= CAMERA_STRENGTH_BELL;
    }
    camera_follow_frame(w);
    w->camera_y = BELL_AND_RUN_TOP;
    return 1;
}

/* Scene 8's Marle function calls Lucca's investigation at 04EB, after
   Taban has descended from the apparatus, and finishes at 04FD. Lucca walks down to
   row 195 while Crono and Taban stay above her. Rows 48..207 show all three
   beneath the top dialogue window. Keep this crop when control returns, so
   the next manual step takes over the same view. The apparatus keeps the
   crop eight rows below the top during the demonstration and pendant sequence,
   showing more of the crowd without putting the apparatus actors under the box. */
static void telepod_framing(WorldState *w)
{
    enum {
        TELEPOD_SCENE = 8,
        DEMONSTRATION_CHAPTER = 10,
        MARLE = 14,
        INVESTIGATION_FIRST = 0x04EB,
        INVESTIGATION_LAST = 0x04FD,
        APPARATUS_TOP = 8,
        INVESTIGATION_TOP = 48
    };

    const EventVm *v = &w->events;
    unsigned pc = v->threads[MARLE].pc;

    if (w->visit_room || w->scene->id != TELEPOD_SCENE ||
        v->global[STORY_CHAPTER] < DEMONSTRATION_CHAPTER ||
        (!v->player_locked && !w->iris_active)) {
        return;
    }
    w->camera_y = APPARATUS_TOP;
    if (v->global[STORY_CHAPTER] == DEMONSTRATION_CHAPTER && pc >= INVESTIGATION_FIRST &&
        pc <= INVESTIGATION_LAST) {
        w->camera_y = INVESTIGATION_TOP;
        w->camera_held = 1;
        w->camera_hold_y =
            (uint8_t)clamp(INVESTIGATION_TOP - field_camera_pixel(v, 1), 0, CROP_SPAN_Y);
    }
}

#include "world_speaker_view.inc"

/* The scene's framing, before any move to show a speaker. */
static void camera_scene_frame(WorldState *w)
{
    const EventVm *v = &w->events;
    /* C0:99DE moves the source view only for the lead's manual steps: a
       script that walks the lead leaves it, and E6 scrolls it
       (background_tick). While a script scrolls layer 0, show the middle
       of that view, so the bridge escort starts on the far tower and its
       pan ends on the near one instead of running past the map.
       Nobody plays the attract demo, so its rooms keep the source framing throughout. */
    unsigned scripted =
        w->attract_demo ? CAMERA_SCRIPTED_X | CAMERA_SCRIPTED_Y : w->camera_scripted;

    if (w->camera_seeking) {
        w->camera_x = w->camera_seek_x;
        w->camera_y = w->camera_seek_y;
        cyrus_memory_framing(w);
        return;
    }
    if (strength_bell_framing(w)) {
        return;
    }
    if (w->camera_held) {
        camera_hold_frame(w);
    } else {
        camera_follow_frame(w);
    }
    /* The Ocean Palace fight opens on the center of the source arena.
       Keep that horizontal crop while the handheld HUD sets the height. */
    if ((scripted & CAMERA_SCRIPTED_X) ||
        (w->scene->id == 467 &&
         v->global[STORY_LAVOS_ARRIVAL] == STORY_LAVOS_ARRIVAL_OCEAN_PALACE)) {
        w->camera_x = (int16_t)(field_camera_pixel(v, 0) + SOURCE_MIDDLE_X);
    }
    if (scripted & CAMERA_SCRIPTED_Y) {
        int middle = scripted & CAMERA_CENTERED_DS ? DS_CROP_Y : SOURCE_MIDDLE_Y;
        w->camera_y = (int16_t)(field_camera_pixel(v, 1) + camera_scripted_crop(w, middle));
    }
    telepod_framing(w);
    /* Keep the arriving character and gate in the handheld viewport. */
    if (w->scene->id == 113 && (v->player_locked || w->iris_active)) {
        w->camera_y = 32;
    }
    mystic_rescue_framing(w);
    cyrus_memory_framing(w);
    canyon_hawk_framing(w);
    descendants_framing(w);
    spiked_hall_framing(w);
    the_end_framing(w);
}

/* The framing wanted this frame, in camera_x and camera_y. */
static void camera_frame(WorldState *w)
{
    enum {
        NEST = 295, FLIGHT = 1, TAKEOFF = 0xF8, DEPART = 0x139,
        LAIR = 301, SUMMIT = 21, AZALA = 10, AFTER_BATTLE = 0x3C2, FADE = 0x44E,
        AZALA_ROW = 96
    };
    const EventVm *v = &w->events;

    camera_scene_frame(w);
    /* The mounts and their riders fly to row zero before E7 shows the
       star. Keep the upper edge of the source shot throughout takeoff. */
    if (v->scene == NEST && v->threads[FLIGHT].pc >= TAKEOFF &&
        v->threads[FLIGHT].pc <= DEPART && !v->system[0x11f]) {
        speaker_view_forget(w);
        w->camera_y = (int16_t)speaker_source_view(w, 1);
        return;
    }
    speaker_framing(w);
    /* After D8 the second Azala walks down three ledges. Keep her above
       the lower dialogue box while E6 scrolls and D9 moves the party. */
    if (v->scene == LAIR && v->threads[SUMMIT].pc >= AFTER_BATTLE &&
        v->threads[SUMMIT].pc < FADE && v->actors[AZALA].visible) {
        int top = speaker_source_view(w, 1);
        w->camera_y = (int16_t)clamp(v->actors[AZALA].y - AZALA_ROW, top, top + SOURCE_MIDDLE_Y);
    }
}

/* A glide that starts under an E6 scroll of a pixel a frame or more keeps the
   scroll's step for this frame; without it the view would stop for that frame. */
static int camera_scroll_step(const WorldState *w, unsigned axis, int moved)
{
    enum { SCROLL_ONE_PIXEL = 16, FASTEST_SCROLL = 8 };

    int speed = absolute((int8_t)w->events.system[0x1d24 + axis]);

    return w->camera_scripted >> axis & 1 && speed >= SCROLL_ONE_PIXEL &&
                   absolute(moved) <= FASTEST_SCROLL
               ? moved
               : 0;
}

/* Show the framing camera_frame chose. Where it differs from the last one by
   more than a step (a seek, a scene's reframe, control handed back, a fight's
   end, a script that warps the lead), the view glides over from old_x,old_y:
   the difference becomes an offset that a pan closes while the framing itself
   may go on moving. A glide that starts now arrives in about `frames`, or as
   soon as it can, given 0, and keeps each speed for `ease` frames. The newly exposed cells then
   stream in; a cut would rebuild the whole view. Dark screens and new scenes do cut. */
static void camera_glide(WorldState *w, int old_x, int old_y, int frames, int ease)
{
    enum { WALK_STEP = 3, SCROLL_STEP = 8, SCROLL_ONE_PIXEL = 16, FARTHEST = 256 };

    int cut = w->camera_returning == CAMERA_CUT;
    int scripted_axes = w->camera_scripted & (CAMERA_SCRIPTED_X | CAMERA_SCRIPTED_Y);
    int jump = scripted_axes || w->attract_demo ? SCROLL_STEP : WALK_STEP;
    int source_x = field_camera_pixel(&w->events, 0), source_y = field_camera_pixel(&w->events, 1);
    int scrolled_x = source_x - w->camera_source_x, scrolled_y = source_y - w->camera_source_y;

    /* The speaker can move the target after the scene shot. E6 and E7 can
       also move the source out from under a glide. The snakes of the Cursed
       Woods rise below the source view, so their hold keeps its row. */
    int held_y = w->camera_y;
    source_crop_bound(w, source_x, source_y);
    if (w->camera_ambush) {
        w->camera_y = (int16_t)held_y;
    }
    int x = w->camera_x, y = w->camera_y, away_x = old_x - x, away_y = old_y - y;
    int moved[2] = {x - w->camera_base_x, y - w->camera_base_y};

    w->camera_source_x = (int16_t)source_x;
    w->camera_source_y = (int16_t)source_y;
    if (!cut && (absolute(moved[0]) > jump || absolute(moved[1]) > jump)) {
        w->camera_returning = 2;
    }
    w->camera_base_x = (int16_t)x;
    w->camera_base_y = (int16_t)y;
    if (!w->camera_returning) {
        return;
    }
    if (cut || w->transitioned || w->scene->world_map || !(w->events.system[0x119] & 15) ||
        absolute(away_x) > FARTHEST || absolute(away_y) > FARTHEST) {
        camera_pan_reset(&w->camera_pan, 0, 0);
        w->camera_returning = 0;
        return;
    }
    if (w->camera_returning == 2) {
        camera_pan_place(&w->camera_pan, away_x + camera_scroll_step(w, 0, scrolled_x),
                         away_y + camera_scroll_step(w, 1, scrolled_y));
        camera_pan_retarget(&w->camera_pan, 0, 0, frames);
        w->camera_ease = (uint8_t)ease;
        w->camera_returning = 1;
    } else {
        /* A scroll slower than a pixel a frame moves on some frames only, and
           would show through the glide as a beat: take it up in the offset. */
        for (unsigned axis = 0; axis < 2; axis++) {
            if (absolute((int8_t)w->events.system[0x1d24 + axis]) < SCROLL_ONE_PIXEL &&
                absolute(moved[axis]) == 1 && w->camera_scripted >> axis & 1) {
                w->camera_pan.axis[axis].at = (int16_t)(w->camera_pan.axis[axis].at - moved[axis]);
            }
        }
    }
    camera_pan_step(&w->camera_pan, w->camera_ease);
    w->camera_x = (int16_t)(x + w->camera_pan.axis[0].at);
    w->camera_y = (int16_t)(y + w->camera_pan.axis[1].at);
    if (w->camera_ambush) {
        /* The hold's row lies outside the limits; the glide to it must pass them. */
        source_crop_approach(w, source_x, source_y, old_x, w->camera_y);
    } else if (w->scene->id == WOODS_SCENE) {
        source_crop_approach(w, source_x, source_y, old_x, old_y);
    } else {
        source_crop_bound(w, source_x, source_y);
    }
    if (camera_pan_settled(&w->camera_pan)) {
        w->camera_returning = 0;
    }
}

static void camera(WorldState *w)
{
    int old_x = w->camera_x, old_y = w->camera_y, frames = 0, ease = CT_PAN_HOLD;

    /* The opening's script owns the view; the SNES view is centred. */
    if (w->world_intro ||
        (w->scene->world_map && w->ambient.active && world_ambient_vehicle_mode(&w->ambient))) {
        w->camera_x = (int16_t)(world_ambient_camera_x(&w->ambient) + WORLD_AMBIENT_VIEW_X);
        w->camera_y = (int16_t)(world_ambient_camera_y(&w->ambient) + WORLD_AMBIENT_VIEW_Y);
        return;
    }
    if (w->scene->world_map && w->ambient.active && !world_ambient_has_party(&w->ambient)) {
        script_camera(w);
        return;
    }
    /* The Ocean Palace cutscene draws FE's beam in screen coordinates.
       Crop the source camera so the beam, Lavos and the actors share an origin. */
    if (w->scene->id == 423) {
        w->camera_x = (int16_t)(field_camera_pixel(&w->events, 0) + 8);
        w->camera_y = (int16_t)(field_camera_pixel(&w->events, 1) + 32);
        w->camera_base_x = w->camera_x;
        w->camera_base_y = w->camera_y;
        w->camera_returning = 0;
        return;
    }
    if (w->camera_seeking && !w->events.system[0x1d00] && w->events.system[0x11f]) {
        /* Handing the view back to the player: no cut from the seek's crop. */
        w->camera_seeking = 0;
        if (!(w->camera_scripted & CAMERA_BATTLE_VIEW)) {
            w->camera_held = 0;
            camera_hold_begin(w);
        }
        w->camera_returning = 2;
        view_scroll_spend(w, 0);
        view_scroll_spend(w, 1);
    }
    camera_frame(w);
    if (w->camera_seeking) {
        frames = camera_seek_frames(&w->events);
        w->camera_after_fight = 0;
    } else {
        if (woods_ambush_framing(w, &old_y)) {
            w->camera_returning = 2;
        }
        if (w->camera_after_fight || w->scene->id == CANYON_HAWK_SCENE ||
            w->scene->id == WOODS_SCENE) {
            frames = GENTLE_RETURN_FRAMES;
            ease = GENTLE_RETURN_EASE;
        }
        w->camera_after_fight -= w->camera_after_fight != 0;
    }
    camera_glide(w, old_x, old_y, frames, ease);
}
