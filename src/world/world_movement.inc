/* Walking: exits, collision, doors, conveyors and entrances. Part of world.c. */

/* C0:9CF5 marks a field exit pending ($0117 bit 7) once the step that
   reached it is committed. C0:0C8A then dims the screen a step a frame
   while the field runs on, the lead still walking, and loads the
   destination at black. */
static void exit_begin(WorldState *w, uint16_t scene, int x, int y, uint8_t facing)
{
    w->exit_scene = scene;
    w->exit_x = (int16_t)x;
    w->exit_y = (int16_t)y;
    w->exit_facing = facing;
    w->exit_fading = 1;
    w->events.system[0x117] |= 0x80;
}

static void movement_foot(const WorldState *w, int x, int y, int32_t *fx, int32_t *fy)
{
    *fx = (int32_t)x * 16;
    *fy = (int32_t)y * 16 - 1;
    if (w->events.player_actor < w->events.actor_count) {
        const EventActor *lead = w->events.actors + w->events.player_actor;
        *fx += lead->fixed_x - (int32_t)lead->x * 16;
        *fy += lead->fixed_y - ((int32_t)lead->y * 16 - 1);
    }
}

/* C0:9CDD: the wrapped grid only names the exit; its record's own tile
   must then match the lead's unwrapped tile, by column within 63 rows or
   by row. A map that scrolls past its height (the Ocean Palace stairs,
   409) repeats its grid, and this keeps an exit to the copy it is in. */
static int exit_record_matches(const CtOpeningExit *e, int tile_x, int tile_y)
{
    enum { EXIT_COLUMN_ROWS = 0x3F };

    uint8_t exit_x = (uint8_t)(e->x >> 4), exit_y = (uint8_t)(e->y >> 4);
    uint8_t rows;
    if (exit_x == (uint8_t)tile_x) {
        rows = (uint8_t)(exit_y - (uint8_t)tile_y);
        if (rows & 0x80) {
            rows = (uint8_t)-rows;
        }
        return rows < EXIT_COLUMN_ROWS;
    }
    return exit_y == (uint8_t)tile_y;
}

static int check_exit(WorldState *w, int x, int y)
{
    unsigned i;
    int mask_x, mask_y, tile_x, tile_y;
    int32_t foot_x, foot_y;
    /* C0:9CA1 never tests $11F: a belt takes the lead through an exit while a
       script holds control. Nor does it test $29: a lead who walks on while a
       message is open leaves the room under it. */
    if (w->exit_cooldown || w->events.fault || w->events.special_active) {
        return 0;
    }
    if (w->scene->world_map) {
        CtWorldTravelHit hit;
        const uint8_t *record;
        unsigned destination;
        if (w->events.dialogue_active) {
            return 0;
        }
        world_travel_scan(&w->travel, (unsigned)x, (unsigned)y, &hit);
        if ((hit.found & 4) || w->travel.busy) {
            return 0;
        }
        /* DS portal cells are armed by Event_0000/0002/0006. The original
           world collision data does not carry their entrance property bit. */
        if (!w->world_stepping) {
            const CtDreamPortal *portal = dream_world_portal(
                w->era, dream_portal_flags(w->events.global), (unsigned)x, (unsigned)y);
            if (portal) {
                enum { FIELD_TILE_PIXELS = 16, FOOT_X = 8, FOOT_Y = 15 };

                return enter(w, portal->scene, portal->arrival_x * FIELD_TILE_PIXELS + FOOT_X,
                             portal->arrival_y * FIELD_TILE_PIXELS + FOOT_Y, portal->facing);
            }
        }
        if (!w->world_entrance_gate || !(hit.found & 1)) {
            return 0;
        }
        record = w->travel.assets->records[0] + hit.offset[0];
        destination = record[3] | record[4] << 8;
        if (destination & CT_VISIT_ROOM_RECORD) {
            return visit_room_enter(w, CT_VISIT_ROOM_FIRST + (destination & 511) - 1);
        }
        return enter(
            w, (uint16_t)(destination & 511), record[5] * 16 + 8 - ((destination & 0x800) ? 8 : 0),
            record[6] * 16 + 15 - ((destination & 0x1000) ? 8 : 0), (uint8_t)(destination >> 9));
    }
    /* C0:9CA1: no exit while one is pending. */
    if (w->exit_fading) {
        return 0;
    }
    /* C0:A6BE writes exit spans in the same wrapped field grid. The lead's
       tile is the high byte of its 12.4 foot point, as for the movement
       box (C0/5B63): a foot at y*16-1 already stands in the row above y>>4
       when y is a multiple of 16, which is the only row an exit against
       the box's top edge can be reached in. */
    movement_foot(w, x, y, &foot_x, &foot_y);
    tile_x = (int)(foot_x >> 8);
    tile_y = (int)(foot_y >> 8);
    if (w->visit_room) {
        return visit_room_exit(w, tile_x, tile_y);
    }
    source_divergence_exit_tile(w->scene->id, &tile_x, &tile_y);
    mask_x = field_grid_mask(w->scene->map_w);
    mask_y = field_grid_mask(w->scene->map_h);
    for (i = 0; i < w->scene->exit_count; i++) {
        const CtOpeningExit *e = w->scene->exits + i;
        if (((tile_x - (e->x >> 4)) & mask_x) >= (e->width >> 4) ||
            ((tile_y - (e->y >> 4)) & mask_y) >= (e->height >> 4)) {
            continue;
        }
        if (!exit_record_matches(e, tile_x, tile_y)) {
            continue;
        }
        exit_begin(w, (uint16_t)(e->world ? 496 + e->destination : e->destination), e->dest_x,
                   e->dest_y, e->facing);
        return 0;
    }
    return 0;
}

static int movement_probe(const WorldState *w, int x, int y, CollisionResult *result)
{
    int32_t fx, fy;
    unsigned i, count;
    int index;
    if (result) {
        memset(result, 0, sizeof(*result));
    }
    movement_foot(w, x, y, &fx, &fy);
    index = field_property_index(w->scene, fx >> 8, fy >> 8);
    if (index < 0) {
        return 1;
    }
    const CtOpeningTreasure *chests = world_treasures(w, &count);
    for (i = 0; i < count; i++) {
        if (chests[i].x == (unsigned)(fx >> 8) && chests[i].y == (unsigned)(fy >> 8)) {
            return 1;
        }
    }
    if (!w->scene->shape && !w->scene->properties) {
        return 0;
    }
    return collision_probe(w->collision_tiles + index, (uint8_t)fx, (uint8_t)fy, w->plane, result);
}

static int actor_solid(WorldState *w, int x, int y, int dx, int dy)
{
    unsigned contact;
    int32_t probe_x, probe_y;
    int front = dx > 0 ? 7 : dx < 0 ? -7 : 0;
    /* Source diagonal contact uses the outer forward corner. Cardinal X
       instead uses Y-4; Up uses Y-7 and Down the feet. */
    movement_foot(w, x + front, y - (dy < 0 ? 7 : dx && !dy ? 4 : 0), &probe_x, &probe_y);
    contact = event_actor_contact(&w->events, probe_x, probe_y);
    return contact < w->events.actor_count && w->events.actors[contact].solid;
}

static int commit_step(WorldState *w, int x, int y)
{
    CollisionResult result;
    int32_t fx, fy;
    if (movement_probe(w, x, y, &result)) {
        return 0;
    }
    /* C0:9D54 only gates on ignore-plane.9D58/9D5A copy the complete
       result to0155; plane3 is the bridge between ordinary planes1/2. */
    if (!result.ignore_plane) {
        w->plane = result.plane;
        w->events.system[0x155] = w->plane;
    }
    if (!result.ignore_plane) {
        movement_foot(w, x, y, &fx, &fy);
        priority_tile(w, w->events.player_actor, fx, fy, 0);
    }
    return 1;
}

static int step_allowed(WorldState *w, int *px, int *py, int dx, int dy)
{
    int x = *px, y = *py, left, right, edge;
    /* The original checks person contact before terrain, so a blocked walk
       still supplies the correct object for its touch function. */
    if (actor_solid(w, x, y, dx, dy)) {
        return 0;
    }
    if (!w->scene->world_map) {
        if (dx) {
            int front = dx > 0 ? 7 : -7;
            edge = x + front;
            left = movement_probe(w, edge, y - 7, 0);
            right = movement_probe(w, edge, y, 0);
            if (left && right) {
                return 0;
            }
            if (left) {
                y++;
            } else if (right) {
                y--;
            }
            if (movement_probe(w, edge, y - 7, 0) || movement_probe(w, edge, y, 0)) {
                /* C0/8D11 corner fallback cancels the forward component and
                   commits the lateral nudge at the old forward coordinate. */
                int side = y - *py, side_edge = side < 0 ? y - 7 : y;
                x -= dx;
                if (!side || movement_probe(w, x + front, side_edge, 0)) {
                    return 0;
                }
            }
        } else {
            edge = y - (dy < 0 ? 7 : 0);
            left = movement_probe(w, x - 7, edge, 0);
            right = movement_probe(w, x + 7, edge, 0);
            if (left && right) {
                return 0;
            }
            if (left) {
                x++;
            } else if (right) {
                x--;
            }
            if (movement_probe(w, x - 7, edge, 0) || movement_probe(w, x + 7, edge, 0)) {
                int side = x - *px, side_edge = x + (side < 0 ? -7 : 7);
                y -= dy;
                if (!side || movement_probe(w, side_edge, y - (dy < 0 ? 7 : 0), 0)) {
                    return 0;
                }
            }
        }
    }
    if (!commit_step(w, x, y)) {
        return 0;
    }
    *px = x;
    *py = y;
    return 1;
}

static int diagonal_allowed(WorldState *w, int *px, int *py, int dx, int dy)
{
    int x = *px, y = *py, front = dx > 0 ? 7 : -7, edge = y - (dy < 0 ? 7 : 0);
    int corner, across_x, across_y;
    /* C0/8E21,8EF1,8FC1,909C check the complete requested vector first.
       Serial X-then-Y probes can alternate slide directions and sample the
       wrong person feeler. A blocked corner cannot be cut diagonally. */
    if (actor_solid(w, x, y, dx, dy)) {
        return 0;
    }
    corner = movement_probe(w, x + front, edge, 0);
    across_x = movement_probe(w, x - front, edge, 0);
    across_y = movement_probe(w, x + front, y - (dy < 0 ? 0 : 7), 0);
    if (across_x && across_y) {
        return 0;
    }
    if (across_x) {
        *py -= dy;
        return step_allowed(w, px, py, dx, 0);
    }
    if (across_y) {
        *px -= dx;
        return step_allowed(w, px, py, 0, dy);
    }
    if (corner || !commit_step(w, x, y)) {
        return 0;
    }
    return 1;
}

static void overworld_movement(WorldState *w, uint16_t keys)
{
    EventActor *a = w->events.actors;
    int dx = 0, dy = 0;
    if (!w->world_stepping) {
        if (keys & GAME_KEY_UP) {
            dy = -1;
            w->player.facing = GAME_FACE_UP;
        } else if (keys & GAME_KEY_DOWN) {
            dy = 1;
            w->player.facing = GAME_FACE_DOWN;
        } else if (keys & GAME_KEY_LEFT) {
            dx = -1;
            w->player.facing = GAME_FACE_LEFT;
        } else if (keys & GAME_KEY_RIGHT) {
            dx = 1;
            w->player.facing = GAME_FACE_RIGHT;
        }
        if (!dx && !dy) {
            goto still;
        }
        w->world_still = 0; /* C2:3697: any direction, a refused one too */
        w->world_target_x = (int16_t)(w->player.x + dx * 8);
        w->world_target_y = (int16_t)(w->player.y + dy * 8);
        if (w->world_target_x < w->scene->x + 8 || w->world_target_y < w->scene->y + 8 ||
            w->world_target_x >= w->scene->x + w->scene->width - 8 ||
            w->world_target_y >= w->scene->y + w->scene->height - 8) {
            goto idle;
        }
        if (world_probe(w, w->world_target_x, w->world_target_y, 0)) {
            goto idle;
        }
        w->world_stepping = 1;
    }
    dx = w->world_target_x > w->player.x ? 1 : w->world_target_x < w->player.x ? -1 : 0;
    dy = w->world_target_y > w->player.y ? 1 : w->world_target_y < w->player.y ? -1 : 0;
    w->player.x += (int16_t)dx;
    w->player.y += (int16_t)dy;
    /* C2:3953 selects the source miniature's walk;3987 selects its idle.
       The renderer follows this explicit action; ticking
       the idle action alone leaves the miniature sliding across the map.
       Source byte+26 alternates the starting leg on a restart or turn.
       The world-only actor's frame byte retains that parity while idle. */
    if (a->animation != 1 || a->facing != world_original_facing(w->player.facing)) {
        a->animation_tick = (uint16_t)(a->frame ? 16 : 0);
    }
    a->animation = 1;
    a->animation_mode = 0;
    w->manual_walk = 1;
    ++a->animation_tick;
    a->frame = (uint8_t)((a->animation_tick & 31) < 16);
    w->player.last_action = GAME_ACTION_MOVE;
    ++w->player.movement_steps;
    if (w->player.x == w->world_target_x && w->player.y == w->world_target_y) {
        w->world_stepping = 0;
    }
    return;
still:
    /* C2:35BD counts frames with no direction held ($02B1); at 240 C2:35CB
       starts animation A2 once -- the miniature turns to the camera and
       raises its arms, 8/8/8/8/24 frames round -- and parks the count so
       it runs until the next press. */
    if (w->world_still < 0xF0) {
        ++w->world_still;
    }
    if (w->world_still >= 0xF0) {
        if (a->animation != 2) {
            a->animation = 2;
            a->animation_tick = 0;
        } else {
            ++a->animation_tick;
        }
        a->animation_mode = 0;
        return;
    }
idle:
    /* C2:35D7 and36D9 select idle on release or a refused terrain step.
       A released direction still completes its current8px target first. */
    a->animation = 0;
    a->animation_mode = 0;
    a->animation_tick = 0;
}

static void manual_animation(WorldState *w, uint16_t keys, int moved, int climb)
{
    EventVm *vm = &w->events;
    EventActor *a;
    unsigned action = 0;
    int valid = (keys & 0xf0) != 0 &&
                (keys & (GAME_KEY_RIGHT | GAME_KEY_LEFT)) != (GAME_KEY_RIGHT | GAME_KEY_LEFT) &&
                (keys & (GAME_KEY_UP | GAME_KEY_DOWN)) != (GAME_KEY_UP | GAME_KEY_DOWN);
    if (vm->player_actor >= vm->actor_count) {
        return;
    }
    a = vm->actors + vm->player_actor;
    /* Prison object 7, function 3 runs with input enabled (unlike the
       E3 00 strike in room 71). AB and AC own the lead until AE. */
    enum { PRISON = 72, CRONO = 7, STRIKE_START = 0x236, STRIKE_END = 0x274 };
    if (vm->scene == PRISON && vm->player_actor == CRONO &&
        vm->threads[CRONO].pc >= STRIKE_START && vm->threads[CRONO].pc <= STRIKE_END &&
        a->animation_mode >= 2) {
        return;
    }
    /* C0:9E84: on a climbing face the input table is skipped. Vertical
       motion selects 1B (A254); otherwise the current pose stays on its
       first frame (9EA4). Neither path turns the lead. */
    if (climb >= 0) {
        if (climb) {
            action = 0x1B;
        } else {
            a->animation_tick = 0;
            a->frame = 0;
            vm->system[0x1681 + vm->player_actor * 2] = 0;
            vm->system[0x1601 + vm->player_actor * 2] = 0;
            a->animation_mode = 0;
            w->manual_walk = 1;
            return;
        }
    }
    /* A171 walks from intent even when blocked. A18C uses06 while a
       running component survives; its blocked lead arm selects17 HEX. */
    else if (valid) {
        action = (keys & GAME_KEY_B) ? (moved ? 6 : 0x17) : 1;
    }
    if (a->animation != action) {
        a->animation = (uint8_t)action;
        a->animation_tick = 0;
        a->frame = 0;
        vm->system[0x1680 + vm->player_actor * 2] = (uint8_t)action;
        vm->system[0x1681 + vm->player_actor * 2] = 0;
        vm->system[0x1601 + vm->player_actor * 2] = 0;
    }
    /* Only the manual-control path calls here. A later script instruction
       can take animation ownership again during the same event tick. */
    a->animation_mode = 0;
    w->manual_walk = action != 0;
}

/* C0:8838 skips only the pad while a script holds control ($11F clear). The
   walk routine still runs from the lead's B0/AF, so a belt keeps carrying it:
   a slide's touch object ends control and leaves the fall to the belt. */
static int belt_carries_lead(const WorldState *w)
{
    const EventVm *vm = &w->events;

    return !vm->system[0x11F] && (vm->system[0x1d2a] || vm->system[0x1d2b]) && !vm->fault &&
           !vm->special_active && !vm->pending_transition && !w->scene->world_map &&
           party_roaming(vm, vm->player_actor);
}

/* The controller's walk ends with the controller: when dialogue or a cutscene
   takes over, the player stands until a script poses it. Nothing else clears
   this pose, which would otherwise loop for the whole scene. */
static void manual_walk_release(WorldState *w)
{
    EventVm *vm = &w->events;
    EventActor *a;
    if (!w->manual_walk) {
        return;
    }
    w->manual_walk = 0;
    if (vm->player_actor >= vm->actor_count) {
        return;
    }
    a = vm->actors + vm->player_actor;
    if (a->animation_mode) {
        return;
    }
    a->animation = 0;
    a->animation_tick = 0;
    a->frame = 0;
    vm->system[0x1680 + vm->player_actor * 2] = 0;
    vm->system[0x1681 + vm->player_actor * 2] = 0;
    vm->system[0x1601 + vm->player_actor * 2] = 0;
}

/* C2:3757-376E: each 8-pixel arrival latches whether both of the top pair of
   property cells carry bit 2. C2:329F drops the name and the entrance while
   it is clear, so a label shows on those cells, not across the 16-pixel record.
   This is the walking party's routine: what a vehicle flies over has no label. */
static void world_entrance_latch(WorldState *w)
{
    unsigned cx, cy;
    if (!w->scene->world_map || w->world_stepping) {
        return;
    }
    if (world_ambient_vehicle_mode(&w->ambient)) {
        w->world_entrance_gate = 0;
        return;
    }
    cx = (unsigned)w->player.x / 8;
    cy = (unsigned)w->player.y / 8;
    w->world_entrance_gate = (uint8_t)(cx && cy &&
                                       (world_ambient_property(&w->ambient, cx - 1, cy - 1) &
                                        world_ambient_property(&w->ambient, cx, cy - 1) & 4));
}

/* C0:9C6E..9D51: after a committed step the lead looks one row ahead of its
   foot, up while moving up and otherwise down, and a door-flagged cell there
   requests C0:0D3E ($0117 bit 4). An exit pending by then takes the frame
   instead (C0:0C8F), and its scene load drops the request. */
static void door_probe(WorldState *w, int x, int y, int moving_up)
{
    int32_t foot_x, foot_y;
    int index;
    if (w->exit_fading || (!w->scene->shape && !w->scene->properties)) {
        return;
    }
    movement_foot(w, x, y, &foot_x, &foot_y);
    index = field_property_index(w->scene, foot_x >> 8, (foot_y >> 8) + (moving_up ? -1 : 1));
    if (index < 0 || !(w->collision_tiles[index].zflags & DOOR_FLAG)) {
        return;
    }
    door_open(w, index % w->scene->map_w, index / w->scene->map_w);
}

/* C0:9D54..9DC1, the tail of the committed-step probe: the lead's foot tile
   sets the conveyor vector $1D2A/$1D2B, which C0/882C seeds into the next
   frame's step. Prop1 bits 2..3 select no belt or a speed of 8, $10 or $20
   (12.4 units), bits 0..1 the direction (up, down, left, right). A belt also
   sets $1D34 bit 3, the ride flag the trail records with each step. */
enum { CONVEYOR_RIDE_FLAG = 8 };

static unsigned conveyor_probe(WorldState *w, int x, int y)
{
    static const uint8_t speeds[4] = {0, 0x08, 0x10, 0x20};
    uint8_t *vector = w->events.system + 0x1d2a;
    int32_t foot_x, foot_y;
    unsigned nibble, speed;
    int index;

    vector[0] = vector[1] = 0;
    if (!w->scene->shape && !w->scene->properties) {
        return 0;
    }
    movement_foot(w, x, y, &foot_x, &foot_y);
    index = field_property_index(w->scene, foot_x >> 8, foot_y >> 8);
    if (index < 0) {
        return 0;
    }
    nibble = (unsigned)(w->collision_tiles[index].mover & COLLISION_CONVEYOR_MASK) >>
             COLLISION_CONVEYOR_SHIFT;
    speed = speeds[nibble >> 2];
    if (!speed) {
        return 0;
    }
    switch (nibble & 3) {
    case 0:
        vector[1] = (uint8_t)-speed;
        break;
    case 1:
        vector[1] = (uint8_t)speed;
        break;
    case 2:
        vector[0] = (uint8_t)-speed;
        break;
    default:
        vector[0] = (uint8_t)speed;
        break;
    }
    return CONVEYOR_RIDE_FLAG;
}

static void movement(WorldState *w, uint16_t keys, int *fine_x, int *fine_y)
{
    int old_x = w->player.x, old_y = w->player.y, x, y, dx, dy, allowed, climb;
    int exit_x, exit_y, vx, vy;
    unsigned ride = w->events.system[0x1d34] & CONVEYOR_RIDE_FLAG;
    uint8_t old_facing = w->player.facing;
    int32_t fx, fy;
    unsigned mask;
    w->events.system[0x1eb] = 0x80;
    w->events.system[0x1ec] = 0;
    if (w->scene->world_map) {
        overworld_movement(w, keys);
        return;
    }
    climb = field_climb_at(w, old_x, old_y);
    if (settings_get(w->events.system, CT_SETTING_AUTO_RUN)) {
        keys ^= GAME_KEY_B;
    }
    game_move_in_bounds(&w->player, keys, INT16_MIN, INT16_MAX, INT16_MIN, INT16_MAX);
    if (climb && w->player.x - old_x > 1) {
        w->player.x = (int16_t)(old_x + 1);
    }
    if (climb && w->player.x - old_x < -1) {
        w->player.x = (int16_t)(old_x - 1);
    }
    x = w->player.x;
    y = w->player.y;
    dx = x - old_x;
    dy = y - old_y;
    /* C0/882C seeds the candidate 12.4 bytes before C0/8902 adds input.
       Source conveyors keep moving on an idle or opposite-direction visit. */
    vx = (int8_t)(uint8_t)(w->events.system[0x1d2a] + dx * 16);
    vy = (int8_t)(uint8_t)(w->events.system[0x1d2b] + dy * 16);
    if (!dx && !dy && !vx && !vy) {
        w->events.system[0x1d34] = (uint8_t)(climb ? 4 : 0);
        if (climb) {
            w->player.facing = old_facing;
        }
        manual_animation(w, keys, 0, climb ? 0 : -1);
        return;
    }
    movement_foot(w, old_x, old_y, &fx, &fy);
    if (vx != dx * 16 || vy != dy * 16) {
        dx = ((fx + vx) >> 4) - (fx >> 4);
        dy = ((fy + vy + 1) >> 4) - ((fy + 1) >> 4);
        x = old_x + dx;
        y = old_y + dy;
    }
    mask = game_field_motion_mask(
        w->events.system + 0x1d1a, (uint8_t)((uint16_t)fx >> 8), (uint8_t)((uint16_t)fy >> 8),
        dream_route_program(w->scene->id) ? FIELD_TOP_MARGIN_DS : FIELD_TOP_MARGIN_SNES);
    exit_x = (mask & (dx < 0 ? GAME_KEY_LEFT : GAME_KEY_RIGHT)) ? x : old_x;
    exit_y = (mask & (dy < 0 ? GAME_KEY_UP : GAME_KEY_DOWN)) ? y : old_y;
    if ((exit_x != old_x || exit_y != old_y) && check_exit(w, exit_x, exit_y)) {
        return;
    }
    allowed = dx && dy   ? diagonal_allowed(w, &x, &y, dx, dy)
              : dx || dy ? step_allowed(w, &x, &y, dx, dy)
                         : 1;
    if (!allowed) {
        x = old_x;
        y = old_y;
    } else {
        /* C0/9175 filters the collision-adjusted components independently. */
        unsigned mx = (x < old_x || (x == old_x && vx < 0)) ? GAME_KEY_LEFT : GAME_KEY_RIGHT;
        unsigned my = (y < old_y || (y == old_y && vy < 0)) ? GAME_KEY_UP : GAME_KEY_DOWN;
        if (!(mask & mx)) {
            x = old_x;
        } else if (x == old_x + dx) {
            *fine_x = vx - dx * 16;
        }
        if (!(mask & my)) {
            y = old_y;
        } else if (y == old_y + dy) {
            *fine_y = vy - dy * 16;
        }
        door_probe(w, x, y, my == GAME_KEY_UP);
        ride = conveyor_probe(w, x, y);
    }
    w->player.x = (int16_t)x;
    w->player.y = (int16_t)y;
    if ((x != old_x || y != old_y) && w->player.last_action != GAME_ACTION_MOVE) {
        ++w->player.movement_steps;
        w->player.last_action = GAME_ACTION_MOVE;
    } else if (x == old_x && y == old_y && w->player.last_action == GAME_ACTION_MOVE) {
        --w->player.movement_steps;
        w->player.last_action = GAME_ACTION_NONE;
    }
    climb = field_climb_at(w, x, y);
    w->events.system[0x1d34] = (uint8_t)((climb ? 4 : 0) | ride);
    if (climb) {
        w->player.facing = old_facing;
    }
    manual_animation(w, keys, x != old_x || y != old_y, climb ? y != old_y : -1);
}

/* The object the lead walked against, chosen by C0/9923; actor_count for none. */
static unsigned contact_object(const WorldState *w)
{
    enum { CONTACT = 0x1EB, NO_CONTACT = 0x80 };

    unsigned contact = w->events.system[CONTACT];

    /* Object 0 is the scene's controller, which nothing touches. */
    return !contact || contact & NO_CONTACT ? w->events.actor_count : contact / 2;
}
