/* The stage's curtain, camera moves and effects placed on its floor. Part of render_stage.inc. */

/* One visit; returns 1 once every edge has reached its end. */
static int stage_curtain_step(int closing)
{
    uint8_t *edges = (uint8_t *)(void *)iris_source;
    unsigned y, done = 1;
    stage_curtain_seed = event_random_table[(uint8_t)(stage_curtain_seed + 0x5B)];
    field_wipe_step(edges, closing, stage_curtain_seed, event_random_table);
    iris_page ^= 1;
    quad_lines_kept = 0;
    field_wipe_build(iris_lines[iris_page], edges, 0);
    stage_curtain_lines = iris_lines[iris_page];
    for (y = 0; y < FIELD_IRIS_LINES; y++) {
        if (edges[y] != (closing ? 0 : 255)) {
            done = 0;
            break;
        }
    }
    return (int)done;
}

/* CF/F503 accumulates each signed 8.8 step in a wrapping 16-bit word.
   Recover its sign from the step so a flight can span more than 127 pixels. */
static int stage_slide_distance(uint16_t accumulator, int step)
{
    return step < 0 ? -(int)(uint16_t)(0u - accumulator) : accumulator;
}

/* Where a slide starts or lands: placed by the participants' home points, as a caster can
   jump or run as soon as the projectile leaves (Frog in Water). Magus counts where he
   hovers, and an overhead goal above him stays at stage depth. */
static void stage_fx_endpoint(const CtBattle *battle, int landing, int *x, int *y)
{
    const CtBattleScript *script = &battle->script;
    int16_t anchor_x[sizeof(script->home_x) + 1], anchor_y[sizeof(script->home_x) + 1];
    unsigned anchors = 0;
    int above_boss = 0;

    if (stage_boss_on) {
        anchor_x[anchors] = stage_boss_x;
        anchor_y[anchors++] = stage_boss_y;
        above_boss =
            __builtin_abs(*x - stage_boss_x) < STAGE_EFFECT_UNIT_REACH && *y < stage_boss_y;
    }
    for (unsigned role = 0; role < sizeof(script->home_x) && !(landing && above_boss); ++role) {
        int unit = script->role[role];
        if (unit < 0 || (stage_boss_on && battle->units[unit].actor == stage_boss_actor)) {
            continue;
        }
        anchor_x[anchors] = (int16_t)(battle->arena_x + script->home_x[role]);
        anchor_y[anchors++] = (int16_t)(battle->arena_y + script->home_y[role]);
    }
    stage_blend_anchors(anchor_x, anchor_y, anchors, x, y);
}

/* The shift from the flat arena to the stage at one end of an object's slide. It holds while
   the end, the camera and Magus do, so it is worked out again only when one moves or the
   object appears anew (stage_place_fx). */
typedef struct {
    int16_t boss_x, boss_y, dx, dy;
    uint8_t x, y, generation;
} StageFxEnd;

static StageFxEnd stage_fx_ends[CT_SCRIPT_OBJECTS][2];

static void stage_fx_end_shift(const CtBattle *battle, StageFxEnd *end, int landing, int x, int y,
                               int *dx, int *dy)
{
    if (end->generation != stage_point_generation || end->x != x || end->y != y ||
        end->boss_x != stage_boss_x || end->boss_y != stage_boss_y) {
        int from_x = battle->arena_x + x, from_y = battle->arena_y + y;
        int to_x = from_x, to_y = from_y;

        stage_fx_endpoint(battle, landing, &to_x, &to_y);
        end->x = (uint8_t)x;
        end->y = (uint8_t)y;
        end->boss_x = stage_boss_x;
        end->boss_y = stage_boss_y;
        end->dx = (int16_t)(to_x - from_x);
        end->dy = (int16_t)(to_y - from_y);
        end->generation = stage_point_generation;
    }
    *dx = end->dx;
    *dy = end->dy;
}

/* The last arena row above every combatant, and the screen row at which the centre of an
   effect puts all of it above the screen. */
enum { STAGE_SKY_ROW = 32, STAGE_OFF_SCREEN_Y = -24 };

enum { STAGE_FIRST_OBJECT_TRACK = CT_SCRIPT_TRACKS - CT_SCRIPT_OBJECTS };

/* Whether a slide's upper end is only the sky over its lower end: straight up or down, from
   or to a row above every combatant. */
static int stage_slide_from_sky(int span_x, int upper_y)
{
    enum { UPRIGHT = 3 };

    return __builtin_abs(span_x) >> 8 <= UPRIGHT && upper_y <= STAGE_SKY_ROW;
}

/* The vertical shift of a slide's end in the sky: the one of the end below it, or as much
   more as takes the effect off the top of the screen. */
static int stage_sky_shift(int world_y, int below_dy)
{
    return world_y + below_dy > STAGE_OFF_SCREEN_Y ? STAGE_OFF_SCREEN_Y - world_y : below_dy;
}

/* The arena row whose shift a slide starts with: the root's, when the object rose straight up
   from there to where the slide begins. The offsets lead from the object to its centre. */
static int stage_launch_row(unsigned index, const CtScriptTrack *track, int centre_from_x,
                            int centre_from_y)
{
    const StageFxShift *shift = &stage_fx_shift[index];
    int root_x = shift->root_x - centre_from_x;
    int root_y = shift->root_y - centre_from_y;

    if (!shift->on_flame && __builtin_abs(root_x - track->base_x) <= 1 && root_y > track->base_y &&
        root_y <= UINT8_MAX) {
        return root_y;
    }
    return track->base_y;
}

static __attribute__((noinline)) int stage_project_fx_slide(const WorldState *w, unsigned index,
                                                            int *x, int *y)
{
    enum { NO_POSITION_LINK = 0x80, SLIDE_ROUNDING = 3, PROJECTION_ONE = 256 };

    const CtBattle *battle = &w->battle;
    const CtBattleScript *script = &battle->script;
    const CtScriptObject *object = &script->object[index];
    const CtScriptTrack *track = &script->track[STAGE_FIRST_OBJECT_TRACK + index];
    if ((!track->mv_on && !track->mv_done) || object->moving ||
        !(object->link & NO_POSITION_LINK)) {
        return 0;
    }

    int step_x = (int16_t)track->step_x;
    int step_y = (int16_t)track->step_y;
    int travelled_x = stage_slide_distance(track->acc_x, step_x);
    int travelled_y = stage_slide_distance(track->acc_y, step_y);
    int span_x = travelled_x + step_x * track->mv_n;
    int span_y = travelled_y + step_y * track->mv_n;
    int goal_x = (uint8_t)(track->base_x + (span_x >> 8));
    int goal_y = (uint8_t)(track->base_y + (span_y >> 8));
    int width = __builtin_abs(span_x);
    int height = __builtin_abs(span_y);
    unsigned distance = (unsigned)(width >= height ? width : height) >> 8;
    if (!distance || distance > UINT8_MAX ||
        (!track->mv_on && (__builtin_abs(object->x - goal_x) > SLIDE_ROUNDING ||
                           __builtin_abs(object->y - goal_y) > SLIDE_ROUNDING))) {
        return 0;
    }

    /* Blend the projection at launch and landing along the unraised slide.
       Apply only the resulting translation to the artwork so the script's
       hops and frame offsets survive without crossing another unit's anchor.
       An end in the sky takes the other end's translation: the perspective would draw it
       toward the vanishing point, and the slide would lean instead of dropping straight. */
    unsigned travelled = (unsigned)__builtin_abs(width >= height ? travelled_x : travelled_y) >> 8;
    unsigned progress = PROJECTION_ONE;
    if (travelled < distance) {
        progress = travelled * ct_battle_window_reciprocal[distance] >> 8;
    }
    int launch_dx, launch_dy, landing_dx, landing_dy;
    int rises_to_sky = goal_y < track->base_y && stage_slide_from_sky(span_x, goal_y);
    if (progress == PROJECTION_ONE && !rises_to_sky) {
        /* At rest where it landed, only that end's translation is left. */
        stage_fx_end_shift(battle, &stage_fx_ends[index][1], 1, goal_x, goal_y, &landing_dx,
                           &landing_dy);
        *x += landing_dx;
        *y += landing_dy;
        return 1;
    }
    int launch_y = stage_launch_row(index, track, *x - object->x, *y - object->y);
    stage_fx_end_shift(battle, &stage_fx_ends[index][0], 0, track->base_x, launch_y, &launch_dx,
                       &launch_dy);
    stage_fx_end_shift(battle, &stage_fx_ends[index][1], 1, goal_x, goal_y, &landing_dx,
                       &landing_dy);
    if (track->base_y < goal_y && stage_slide_from_sky(span_x, track->base_y)) {
        launch_dx = landing_dx;
        launch_dy = stage_sky_shift(battle->arena_y + track->base_y, landing_dy);
    } else if (rises_to_sky) {
        landing_dx = launch_dx;
        landing_dy = stage_sky_shift(battle->arena_y + goal_y, launch_dy);
    }
    *x += launch_dx + ((landing_dx - launch_dx) * (int)progress >> 8);
    *y += launch_dy + ((landing_dy - launch_dy) * (int)progress >> 8);
    return 1;
}

/* A value led toward another by no more than step. */
static int clamp_step(int from, int to, int step)
{
    return to > from + step ? from + step : to < from - step ? from - step : to;
}

/* Whether one of the action's own combatants stands above an arena point, in its column. */
static int stage_target_above(const WorldState *w, int x, int y)
{
    enum { COLUMN_REACH = 24 };

    const CtBattle *battle = &w->battle;

    for (unsigned unit = 0; unit < BATTLE_UNITS; ++unit) {
        const EventActor *actor = &w->events.actors[battle->units[unit].actor];
        if (battle->units[unit].present && battle_script_owns(&battle->script, unit) &&
            __builtin_abs(actor->x - x) < COLUMN_REACH && actor->y < y) {
            return 1;
        }
    }
    return 0;
}

/* Whether the object's track is about to slide: its next op but for sounds. */
static int stage_slide_next(const CtBattleScript *script, unsigned index)
{
    enum {
        SLIDE_TO = 0x10,
        SLIDE_TO_STORED = 0x11,
        SLIDE_TO_ROLE = 0x12,
        SOUND_18 = 0x78,
        SOUND_19 = 0x79,
        SOUND_LENGTH = 2
    };

    const uint8_t *op =
        ct_battle_bank_ce + (uint16_t)script->track[STAGE_FIRST_OBJECT_TRACK + index].ip;

    while (*op == SOUND_18 || *op == SOUND_19) {
        op += SOUND_LENGTH;
    }
    return *op == SLIDE_TO || *op == SLIDE_TO_STORED || *op == SLIDE_TO_ROLE;
}

/* Keeps an effect that rises straight up over the spot it left: its root stays at the foot of
   the column, and follows it when it moves aside, sinks lower or has a target above it.
   Only the forward move (C1/69C3) rises with no goal to place it by. */
static void stage_root_fx(const WorldState *w, StageFxShift *shift, const CtScriptObject *object,
                          int centre_x, int centre_y)
{
    enum { UPRIGHT = 1, FORWARD_MOVER = 2, BEARING_UP = 0xC0 };

    if (object->mover != FORWARD_MOVER || object->bearing != BEARING_UP ||
        __builtin_abs(centre_x - shift->root_x) > UPRIGHT || centre_y >= shift->root_y ||
        stage_target_above(w, shift->root_x, shift->root_y)) {
        shift->root_x = (int16_t)centre_x;
        shift->root_y = (int16_t)centre_y;
    }
}

/* An effect object's place on the stage. One that appears on a room flame is drawn at that
   flame's rim spot and leaves it evenly; a party tech never belongs to a flame. The rest
   keep to their slide's path or to the combatants near their root. The shift from the flat arena
   to the stage changes by a few pixels a frame at most, so an effect handed from a path to
   a leaping combatant does not jump. One the script moves far at once, or that was above the
   screen, is placed anew. One that appears in the sky, about to slide, waits above the screen
   for the slide to begin. */
static __attribute__((noinline)) void stage_place_fx(const WorldState *w, unsigned index, int box_x,
                                                     int box_y, int *x, int *y)
{
    enum { SHIFT_STEP = 3, MOVED_FAR = 24, FLAME_HOLD = 12, FLAME_REACH = 64 };

    StageFxShift *shift = &stage_fx_shift[index];
    const int from_x = *x, from_y = *y;
    int centre_x = from_x + box_x, centre_y = from_y + box_y;
    int moved = __builtin_abs(from_x - shift->x) + __builtin_abs(from_y - shift->y);
    int appears = (uint16_t)(stage_fx_frame - shift->frame) != 1 || moved > MOVED_FAR;
    int unseen = shift->y + shift->dy + box_y <= STAGE_OFF_SCREEN_Y;
    int sliding;
    int dx, dy;

    if (appears) {
        int flame_x = from_x, flame_y = from_y;

        stage_fx_ends[index][0].generation = stage_fx_ends[index][1].generation = 0;
        shift->on_flame =
            w->battle.script.kind != CT_SCRIPT_PC_TECH && stage_flame_spot(&flame_x, &flame_y);
        shift->root_x = (int16_t)(shift->on_flame ? from_x : centre_x);
        shift->root_y = (int16_t)(shift->on_flame ? from_y : centre_y);
    }
    dx = -centre_x;
    dy = -centre_y;
    sliding = stage_project_fx_slide(w, index, &centre_x, &centre_y);
    if (!sliding) {
        if (!shift->on_flame) {
            stage_root_fx(w, shift, &w->battle.script.object[index], centre_x, centre_y);
            centre_x = shift->root_x;
            centre_y = shift->root_y;
            dx = -centre_x;
            dy = -centre_y;
        }
        field_to_screen(w, &centre_x, &centre_y);
    }
    dx += centre_x;
    dy += centre_y;
    if (appears && !sliding && !shift->on_flame &&
        from_y + box_y - w->battle.arena_y <= STAGE_SKY_ROW &&
        stage_slide_next(&w->battle.script, index)) {
        dy = stage_sky_shift(from_y + box_y, dy);
    }
    if (shift->on_flame) {
        int away = __builtin_abs(from_x - shift->root_x) + __builtin_abs(from_y - shift->root_y);
        int flame_x = shift->root_x, flame_y = shift->root_y;
        if (away < FLAME_REACH && stage_flame_spot(&flame_x, &flame_y)) {
            int hold = away <= FLAME_HOLD ? FLAME_REACH - FLAME_HOLD : FLAME_REACH - away;
            dx += (flame_x - from_x - dx) * hold / (FLAME_REACH - FLAME_HOLD);
            dy += (flame_y - from_y - dy) * hold / (FLAME_REACH - FLAME_HOLD);
        }
    }
    if (!appears && !unseen) {
        int step = SHIFT_STEP + moved;
        dx = clamp_step(shift->dx, dx, step);
        dy = clamp_step(shift->dy, dy, step);
    }
    shift->frame = stage_fx_frame;
    shift->x = (int16_t)from_x;
    shift->y = (int16_t)from_y;
    shift->dx = (int16_t)dx;
    shift->dy = (int16_t)dy;
    *x = from_x + dx;
    *y = from_y + dy;
}

/* The script's points mapped for the stage (battle_script_point_map): each arena point,
   placed as field_to_screen places an effect (at the combatant it belongs to, staged), is
   moved to the arena point the stage's effect shift (stage_effect_dx/dy) carries to that
   screen place. So a beam from an attacker to Magus (X-Strike, Fire Whirl) starts where
   the attacker is drawn, not where the flat arena has it; the target's own point maps
   to itself. The values are last frame's, as the logic runs before the frame is drawn. */
static int16_t stage_map_arena_x, stage_map_arena_y, stage_map_camera_x, stage_map_camera_y;

static void stage_map_points(uint8_t *points, unsigned count)
{
    unsigned i;
    platform_work_bank(PLATFORM_WORK_BATTLE);
    for (i = 0; i < count; i++) {
        int x = points[i * 2] + stage_map_arena_x, y = points[i * 2 + 1] + stage_map_arena_y;
        field_to_screen(0, &x, &y);
        x += stage_map_camera_x - stage_map_arena_x - stage_effect_dx;
        y += stage_map_camera_y - stage_map_arena_y - stage_effect_dy;
        points[i * 2] = (uint8_t)(x < 0 ? 0 : x > 255 ? 255 : x);
        points[i * 2 + 1] = (uint8_t)(y < 0 ? 0 : y > 255 ? 255 : y);
    }
}

/* Where the party's present members sit, for the boss shot (stage_camera_tick). */
static __attribute__((noinline)) void stage_party_seats(const CtBattle *b, CtStageSeats *seats)
{
    seats->count = 0;
    for (unsigned k = 0; k < 3; ++k) {
        const CtBattleUnit *unit = b->units + k;
        if (unit->present) {
            seats->x[seats->count] = unit->saved.x;
            seats->y[seats->count++] = unit->saved.y;
        }
    }
}

static int lavos_stage_tick(WorldState *w);

static __attribute__((noinline, optimize("O2"))) void stage_update(WorldState *w)
{
    int room = video && stage_shown(w) ? stage_scene_room(w) : -1;
    int wanted = room >= 0;
    if (room > CT_STAGE_MAGUS && !stage_on) {
        return; /* these are raised with their scene, not by a fight */
    }
    if (wanted && !stage_on) {
        if (stage_curtain_close < STAGE_CURTAIN) {
            /* The curtain's random edge is seeded from the field's frame
               count, not the VBlank count, so the same game state draws
               the same edge whatever the cartridge's load times. */
            if (!stage_curtain_close) {
                memset(iris_source, 255, FIELD_IRIS_LINES);
                stage_curtain_seed = (uint8_t)w->events.frame;
            }
            ++stage_curtain_close;
            if (stage_curtain_step(1)) {
                stage_curtain_close = STAGE_CURTAIN;
            }
        } else {
            stage_load();
            memset(iris_source, 0, FIELD_IRIS_LINES);
            stage_curtain_open = STAGE_CURTAIN;
        }
    } else if (!wanted) {
        if (stage_on) {
            stage_release(w);
        }
        battle_script_point_map = 0;
        stage_curtain_close = stage_curtain_open = 0;
        stage_curtain_lines = 0;
    }
    if (stage_on && stage_curtain_open) {
        if (stage_curtain_step(0) || !--stage_curtain_open) {
            stage_curtain_open = 0;
            stage_curtain_lines = 0;
        }
    }
    if (stage_on) {
        int camera_waits = 0;
        ++stage_fx_frame;
        if (room == CT_STAGE_ECLIPSE) {
            eclipse_shell_upload();
            eclipse_swirl_tick(w);
        } else if (room != CT_STAGE_MAGUS) {
            camera_waits = lavos_stage_tick(w);
        }
        platform_work_bank(PLATFORM_WORK_BATTLE);
        stage_committed_uploads = g_background_animation_debug[3];
        const CtBattle *b = &w->battle;
        if (room == CT_STAGE_ECLIPSE && stage_camera_scene(&stage_camera, b->phase != 0)) {
            stage_points_clear();
        }
        int middle = room == CT_STAGE_MAGUS ? STAGE_ROOM_X : STAGE_RAYS_X;
        unsigned shot = CT_STAGE_WIDE;
        int x = middle;
        if (b->phase && b->action && b->actor < BATTLE_UNITS) {
            /* Seats 0-2 are the party. Against one member, the boss shot looks toward
               it so what lands there fits on screen. */
            /* Anchor the shot to the starting seat so movement during an action
               does not keep rebuilding the room's rows. */
            if (b->actor < 3) {
                x = b->units[b->actor].saved.x;
                shot = CT_STAGE_PARTY;
                if (b->action_kind == BATTLE_ACTION_ATTACK && !b->action_counter && x != middle) {
                    shot = CT_STAGE_PARTY_ATTACK;
                }
            } else {
                /* Only a single member: a spell on the whole party stays in the wide view. */
                unsigned party = b->hit_set & 7;
                shot = CT_STAGE_BOSS;
                if (b->victim < 3 && b->units[b->victim].present && !(party & (party - 1))) {
                    x = b->units[b->victim].saved.x;
                }
            }
        }
        {
            int bob = stage_camera.bob;
            /* Geyser names itself in the box; it stays this action's until the action ends. */
            if (!b->action || stage_camera.room != CT_STAGE_MAGUS) {
                stage_geyser = 0;
            } else if (b->box && b->box < CT_BATTLE_MESSAGE_COUNT &&
                       ct_battle_messages[b->box][0] == 'G' &&
                       ct_battle_messages[b->box][1] == 'e' &&
                       ct_battle_messages[b->box][2] == 'y') {
                stage_geyser = 1;
            }
            CtStageSeats seats;
            stage_party_seats(b, &seats);
            if (!camera_waits) {
                stage_camera_tick(&stage_camera, shot, x, &seats);
            }
            if (stage_camera.moved || bob != stage_camera.bob) {
                stage_points_clear();
            }
        }
        {
            unsigned k, aim;
            int boss_present = 0;
            int boss_x = 0, boss_y = 0;
            stage_unit_count = 0;
            for (k = 0; k < BATTLE_UNITS; ++k) {
                const CtBattleUnit *unit = b->units + k;
                if (!unit->present || unit->actor >= w->events.actor_count) {
                    continue;
                }
                const EventActor *actor = &w->events.actors[unit->actor];
                stage_unit_x[stage_unit_count] = actor->x;
                stage_unit_y[stage_unit_count++] = actor->y;
                if (k >= 3 && unit->id == 0xF9) {
                    stage_boss_actor = unit->actor;
                    boss_x = actor->x;
                    boss_y = actor->y;
                    boss_present = 1;
                }
            }
            if (boss_present != stage_boss_on || boss_x != stage_boss_x || boss_y != stage_boss_y) {
                stage_point_forget(stage_boss_x, stage_boss_y);
                stage_point_forget(boss_x, boss_y);
            }
            stage_boss_on = (uint8_t)boss_present;
            stage_boss_x = (int16_t)boss_x;
            stage_boss_y = (int16_t)boss_y;
            aim = b->action && b->victim < BATTLE_UNITS && b->units[b->victim].present ? b->victim
                                                                                       : b->actor;
            {
                /* A Magus tech that changes his barrier first records him as its victim; the
                   member it then strikes is the script's primary target, so his effects are
                   placed on that member (the shadow attack's dome on Crono). */
                int primary = w->battle.script.role[3];
                if (b->action && b->actor >= 3 && w->battle.script.on && primary >= 0 &&
                    primary < 3 && b->units[primary].present) {
                    aim = (unsigned)primary;
                }
            }
            /* Magus's 3-D triangles (Dark Matter) turn about him with a radius near 98 px; the
               field above the HUD leaves 50 below him, so they are drawn at half size. The
               program reads it next frame; the stage's release clears it. */
            battle_window_model_shrink(stage_boss_on && b->action && b->actor < BATTLE_UNITS &&
                                               b->units[b->actor].id == 0xF9
                                           ? STAGE_MODEL_SHRINK
                                           : 0);
            /* Geyser's cylinder stands in for window 1's column, so the program need not draw it.
             */
            battle_window_host_shapes(stage_geyser ? 1 : 0);
            stage_effect_dx = stage_effect_dy = 0;
            if (b->action && aim < BATTLE_UNITS && b->units[aim].present) {
                /* One target: its place. Several (a spell on the whole party): their centroid,
                   so an effect placed on the middle of the arena stays in the middle. */
                int fx = 0, fy = 0, count = 0;
                const StagePoint *p;
                unsigned hits = b->hit_set;
                if (hits & (hits - 1)) {
                    for (k = 0; k < BATTLE_UNITS; ++k) {
                        if ((hits >> k & 1) && b->units[k].present) {
                            const EventActor *actor = &w->events.actors[b->units[k].actor];
                            fx += actor->x;
                            fy += actor->y;
                            ++count;
                        }
                    }
                }
                if (count < 2) {
                    fx = w->events.actors[b->units[aim].actor].x;
                    fy = w->events.actors[b->units[aim].actor].y;
                } else {
                    fx /= count;
                    fy /= count;
                }
                p = stage_point(fx, fy);
                stage_effect_dx = (int16_t)(p->sx - (fx - w->camera_x));
                stage_effect_dy = (int16_t)(p->sy - (fy - w->camera_y));
            }
        }
        stage_map_arena_x = (int16_t)b->arena_x;
        stage_map_arena_y = (int16_t)b->arena_y;
        stage_map_camera_x = (int16_t)w->camera_x;
        stage_map_camera_y = (int16_t)w->camera_y;
        battle_script_point_map = stage_map_points;
        if (room != CT_STAGE_MAGUS) {
            return;
        }
        actor_palettes = STAGE_STAND_PALETTE;

        /* Delta Storm keeps the room's live CGRAM backdrop. Background palette
           animation restores it before drawing, so avoid writing the haze only
           to replace it and rebuild the same faded palette every update. */
        enum { CGRAM_MARKS = 0x3a00, BACKDROP_MARK = 1 };

        int live_delta_backdrop = b->script.on && b->script.program.fx == CT_PROGRAM_DELTA_STORM &&
                                  (w->events.system[CGRAM_MARKS] & BACKDROP_MARK);
        if (!live_delta_backdrop && !stage_backdrop_tint && palette[0] != STAGE_HAZE_COLOUR) {
            palette[0] = STAGE_HAZE_COLOUR;
            palette_dirty = 1;
        }
    }
}
