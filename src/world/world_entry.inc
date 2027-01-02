/* Entering a scene or the overworld. Part of world.c. */

static void bind_world_ambient(WorldState *w)
{
    unsigned index = (unsigned)(w->scene - ct_opening_scenes);
    uint16_t *maps = (uint16_t *)(void *)w->tiles;
    world_ambient_bind_maps(&w->ambient, ct_gba_scenes[index].maps[0], ct_gba_scenes[index].maps[1],
                            maps);
    w->tile_map[0] = maps;
    w->tile_map[1] = maps + 6144;
    world_travel_begin(&w->travel, w->era);
    w->ambient.travel = &w->travel;
    world_ambient_write(&w->ambient, 0x283, (uint8_t)w->player.x);
    world_ambient_write(&w->ambient, 0x284, (uint8_t)(w->player.x >> 8));
    world_ambient_write(&w->ambient, 0x285, (uint8_t)w->player.y);
    world_ambient_write(&w->ambient, 0x286, (uint8_t)(w->player.y >> 8));
    world_ambient_vehicle_load(&w->ambient, w->events.system, w->events.global);
}

/* Map writes and story mirrors are part of the same original object pass.
   Publish both before collision, Save, or the next field initializer reads them. */
static void ambient_changes(WorldState *w)
{
    WorldAmbient *a = &w->ambient;
    unsigned i, k;
    world_ambient_vehicle_store(a, w->events.system);
    for (i = 0; i < 2; i++) {
        if (a->map_dirty & (1u << i)) {
            for (k = 0; k < 2; k++) {
                if (a->map_damage[i][k] < w->tile_damage[i][k]) {
                    w->tile_damage[i][k] = a->map_damage[i][k];
                }
                if (a->map_damage[i][k + 2] > w->tile_damage[i][k + 2]) {
                    w->tile_damage[i][k + 2] = a->map_damage[i][k + 2];
                }
            }
        }
    }
    if (a->map_dirty) {
        ++w->tile_revision;
        w->changed_tiles = 1;
        a->map_dirty = 0;
    }
    w->events.global[STORY_CHAPTER] = world_ambient_read(a, 0x1BA6);
    for (i = 0; i < 16; i++) {
        w->events.global[STORY_WORLD_FLAGS + i] = world_ambient_read(a, 0x1BA7 + i);
    }
}

static int enter(WorldState *w, uint16_t id, int x, int y, uint8_t facing);
static void exit_begin(WorldState *w, uint16_t scene, int x, int y, uint8_t facing);

/* A 1999 A.D. room, for a scene number at or past CT_VISIT_ROOM_FIRST. */
static const CtVisitRoom *visit_room_find(unsigned id)
{
    unsigned index = id - CT_VISIT_ROOM_FIRST;

    return id >= CT_VISIT_ROOM_FIRST && index < ct_visit_room_count ? ct_visit_rooms + index : 0;
}

static int visit_room_enter(WorldState *w, unsigned id)
{
    enum { FIELD_TILE = 16, FOOT_X = 8, FOOT_Y = 15, SNES_FACING_UP = 0 };

    const CtVisitRoom *room = visit_room_find(id);

    if (!room) {
        return 0;
    }
    return enter(w, (uint16_t)id, room->arrival_x * FIELD_TILE + FOOT_X,
                 room->arrival_y * FIELD_TILE + FOOT_Y, SNES_FACING_UP);
}

const char *world_place_name(const WorldState *w)
{
    return w->visit_room ? ct_location_names[CT_VISIT_ROOM_FIRST_NAME + w->visit_room - 1]
                         : w->scene->name;
}

static unsigned visit_room_colour(unsigned colour, const uint8_t tone[3])
{
    enum { CHANNEL_BITS = 5, CHANNEL_MAX = 31 };

    unsigned channel, toned = 0;

    for (channel = 0; channel < 3; channel++) {
        unsigned shift = channel * CHANNEL_BITS;
        unsigned level =
            (((colour >> shift) & CHANNEL_MAX) * tone[channel] + CT_VISIT_TONE_ONE / 2) /
            CT_VISIT_TONE_ONE;
        toned |= (level > CHANNEL_MAX ? CHANNEL_MAX : level) << shift;
    }
    return toned;
}

/* True for a colour one of the map's palette sequences drives: the lamps,
   screens and flames, which keep their own light. */
static int visit_room_colour_moves(const uint8_t *system, unsigned index)
{
    enum {
        SEQUENCES = 0x520,
        SEQUENCE_BYTES = 12,
        SEQUENCE_COUNT = 6,
        MODE = 0,
        FIRST = 1,
        COUNT = 2
    };

    unsigned slot;

    for (slot = 0; slot < SEQUENCE_COUNT; slot++) {
        const uint8_t *sequence = system + SEQUENCES + slot * SEQUENCE_BYTES;
        if (sequence[MODE] && index >= sequence[FIRST] &&
            index <= (unsigned)sequence[FIRST] + sequence[COUNT]) {
            return 1;
        }
    }
    return 0;
}

/* Set the borrowed map apart from its original by the room's tone, in both
   palette pages, and mark the changed colours for upload. On the small domes'
   map the walls and floor have a tone apart from the furniture's. */
static void visit_room_tone(uint8_t *system, const CtVisitRoom *room)
{
    enum { BASE_PAGE = 0x2000, LIVE_PAGE = 0x2200, MARKS = 0x3A00, MAP_COLOURS = 128 };

    unsigned index;

    for (index = 0; index < MAP_COLOURS; index++) {
        uint8_t *base = system + BASE_PAGE + index * 2, *live = system + LIVE_PAGE + index * 2;
        int shell = room->scene == CT_VISIT_DOME_SCENE &&
                    ct_visit_shell_colours[index / 8] >> (index & 7) & 1;
        unsigned colour;
        if (visit_room_colour_moves(system, index)) {
            continue;
        }
        colour = visit_room_colour(base[0] | (unsigned)base[1] << 8,
                                   shell ? room->shell_tone : room->tone);
        if (index && index == room->display_colour) {
            colour = CT_VISIT_DISPLAY_LIT;
        }
        base[0] = live[0] = (uint8_t)colour;
        base[1] = live[1] = (uint8_t)(colour >> 8);
        system[MARKS + index / 8] |= (uint8_t)(1u << (index & 7));
    }
}

/* Connected rooms use their own doors and stairs, never the borrowed exits. */
static void visit_room_leave(WorldState *w, const CtVisitRoom *room, const CtVisitExit *exit)
{
    enum { WORLD_1999 = 503, WORLD_CELL = 8, FIELD_TILE = 16, FOOT_X = 8, FOOT_Y = 15 };

    if (!exit->destination) {
        exit_begin(w, WORLD_1999, room->world_x * WORLD_CELL, room->world_y * WORLD_CELL,
                   exit->facing);
    } else if (exit->destination <= ct_visit_room_count) {
        exit_begin(w, (uint16_t)(CT_VISIT_ROOM_FIRST + exit->destination - 1),
                   exit->arrival_x * FIELD_TILE + FOOT_X, exit->arrival_y * FIELD_TILE + FOOT_Y,
                   exit->facing);
    }
}

static int visit_room_exit(WorldState *w, int tile_x, int tile_y)
{
    enum { SNES_FACING_DOWN = 1 };

    const CtVisitRoom *room = ct_visit_rooms + w->visit_room - 1;
    unsigned index;

    for (index = 0; index < room->exit_count; index++) {
        const CtVisitExit *exit = room->exits + index;
        if (exit->way == CT_VISIT_WALK_OUT && tile_x >= exit->x && tile_x < exit->x + exit->width && tile_y >= exit->y &&
            tile_y < exit->y + exit->height) {
            visit_room_leave(w, room, exit);
            return 0;
        }
    }
    if (!room->exit_count && tile_y == room->exit_y && tile_x >= room->exit_x &&
        tile_x < room->exit_x + room->exit_width) {
        const CtVisitExit exit = {0, 0, 0, 0, 0, 0, 0, SNES_FACING_DOWN, CT_VISIT_WALK_OUT};
        visit_room_leave(w, room, &exit);
    }
    return 0;
}

/* A room's script has taken the party down a lift or through a doorway. */
static void visit_room_way_taken(WorldState *w)
{
    enum { WORLD_CELL = 8 };

    const CtVisitRoom *room = ct_visit_rooms + w->visit_room - 1;
    unsigned index = (unsigned)w->events.transition_x / WORLD_CELL;

    if (index < room->exit_count) {
        visit_room_leave(w, room, room->exits + index);
    }
}

/* Host tests link no mixer: no location has a song of its own there. */
__attribute__((weak)) uint8_t audio_scene_song(uint16_t scene)
{
    (void)scene;
    return AUDIO_SONG_KEEP;
}

/* C0/1B53 issues a location's song before its script runs. While 7F:01ED is set
   it repeats the song in $29AE instead, at the volume there is: the attract demo
   and the cutscenes that span several locations keep one song that way. Otherwise
   a field location's song becomes the one in $29AE. Overworlds follow the same
   rule (C2/2F10) but leave $29AE alone. */
static void enter_music(WorldState *w, uint16_t id, const CtVisitRoom *room, int world_map)
{
    enum { PLAY_SONG = 0x10, FULL_VOLUME = 0xff };

    uint8_t *held_song = w->events.system + SAVED_WORLD_SONG;

    if (w->events.global[STORY_SONG_HELD]) {
        audio_request(w, 0xec, PLAY_SONG, *held_song, 0);
        return;
    }
    if (room) {
        *held_song = room->song;
        audio_request(w, 0xeb, 0, FULL_VOLUME, 0);
        audio_request(w, 0xea, room->song, 0, 0);
        return;
    }
    if (!world_map && !(audio_scene_song(id) & AUDIO_SONG_KEEP)) {
        *held_song = audio_scene_song(id);
    }
    audio_request(w, WORLD_AUDIO_SCENE, (uint8_t)id, (uint8_t)(id >> 8), 0);
}

/* An overworld's object script plays its song (op 3D, C2:18F1, and C2:2F0F), so its
   load names none. The recordings of Arris Dome play no song: the computer's
   effect sounds on through both. */
static void world_script_music(WorldState *w)
{
    enum { MUSIC_FADE = 0x81, FULL_VOLUME = 0xff };

    audio_request(w, 0xec, MUSIC_FADE, 0, FULL_VOLUME);
}

enum { FULL_BRIGHTNESS = 15 }; /* $0119, INIDISP's */

static int enter(WorldState *w, uint16_t id, int x, int y, uint8_t facing)
{
    const CtVisitRoom *room = visit_room_find(id);
    if (room) {
        id = room->scene;
    }
    const CtOpeningScene *scene = world_find_scene(id);
    /* Skyway scripts 60, 65 and 66 test $7F0064.7 on arrival. Their
       FE beam spans source columns 122..134 and the pad straddles two
       cells, so the usual half-cell entrance bias misses its centre. */
    enum { SKYWAY_SOUTH = 337, SKYWAY_NORTH = 354, SKYWAY_WEST = 356, PAD_X = 128 };
    if ((id == SKYWAY_SOUTH || id == SKYWAY_NORTH || id == SKYWAY_WEST) &&
        (w->events.global[0x64] & 0x80) && x == PAD_X + 8) {
        x = PAD_X;
    }
    int arrival_x = x, arrival_y = y;
    unsigned i, chest_count;
    uint32_t started = platform_work_cycles(), stamp;
    if (!scene) {
        w->frontier_scene = id;
        return 0;
    }
    /* World scripts edit their source story mirrors. Commit before a fresh
       field initializer branches on the recording's completion flags. */
    if (w->scene && w->scene->world_map && w->ambient.active) {
        world_ambient_vehicle_store(&w->ambient, w->events.system);
        w->events.global[STORY_CHAPTER] = w->ambient.block.globals[OW_STORY - OW_GLOBALS];
        for (i = 0; i < 16; i++) {
            w->events.global[STORY_WORLD_FLAGS + i] =
                w->ambient.block.globals[OW_STORY_FLAGS - OW_GLOBALS + i];
        }
    }
    w->world_intro = 0;
    w->travel.busy = 0;
    w->wipe_held = 0;
    w->visit_room = (uint8_t)(room ? room - ct_visit_rooms + 1 : 0);
    /* A load ends any exit still dimming and any fade-in still to run. C0:0B96
       clears all of $0117, so a battle asked for during the fade is dropped. */
    w->exit_fading = w->entry_fade = w->entry_waits = 0;
    w->events.system[0x117] = 0;
    w->scene = scene;
    w->menu = 0;
    w->exit_cooldown = 12;
    w->changed_tiles = 0;
    w->background_frame = 0;
    for (i = 0; i < 3; i++) {
        w->tile_damage[i][0] = w->tile_damage[i][1] = 0xffff;
        w->tile_damage[i][2] = w->tile_damage[i][3] = 0;
    }
    w->iris_active = w->iris_radius = 0;
    memset(w->events.system + 0x139, 0, 5);
    field_sequence_reset(&w->sequence);
    field_caption_reset(&w->caption);
    memset(w->background_scroll, 0, sizeof(w->background_scroll));
    memset(w->view_scroll_spent, 0, sizeof(w->view_scroll_spent));
    memset(w->events.system + 0x1d24, 0, 6);
    memset(w->events.system + 0x1d3b, 0, 6);
    w->events.system[0x1d4d] = 0;
    w->world_stepping = w->world_idle = w->world_date_shown = w->world_still =
        0; /* C2:2C3B STZ $02B1 */
    /* $0282 bit 1 still holds the entrance the party left by. The SNES
       relatches it on the arrival frame while the screen is black; the GBA
       draws that frame, so the stale latch would show the old name once. */
    w->world_entrance_gate = 0;
    w->dialogue_view_offset = w->dialogue_next_offset = 0;
    w->reward_music_state = WORLD_REWARD_MUSIC_OFF;
    if (scene->world_map && !room && !w->events.global[STORY_SONG_HELD]) {
        world_script_music(w);
    } else {
        enter_music(w, id, room, scene->world_map != 0);
    }
    ++w->tile_revision;
    w->transitioned = 1;
    w->transitions++;
    memset(w->actor_priority, 0x22, sizeof(w->actor_priority));
    w->events.priority_commit = priority_commit;
    w->events.priority_context = w;
    w->events.mover_blocked = mover_blocked;
    w->events.mover_context = w;
    stamp = platform_work_cycles();
    g_scene_load_profile[1] = stamp - started;
    w->collision_tiles = w->properties;
    if (scene->packed_maps & CT_SCENE_PACKED_PROPERTIES) {
        ct_storage_unpack(w->properties,
                          (unsigned)scene->map_w * scene->map_h * sizeof(CollisionTile),
                          scene->properties);
    } else if (scene->properties && !scene->world_map) {
        w->collision_tiles = (const CollisionTile *)scene->properties;
    } else if (scene->shape && !scene->world_map) {
        for (i = 0; i < (unsigned)scene->map_w * scene->map_h && i < WORLD_MAX_TILES; i++) {
            w->properties[i].shape = scene->shape[i];
            w->properties[i].zplane = scene->zplane[i];
            w->properties[i].zflags = scene->zflags[i];
            w->properties[i].mover = scene->mover[i];
        }
    }
    g_scene_load_profile[2] = platform_work_cycles() - stamp;
    stamp = platform_work_cycles();
    /* Packed maps expand into the buffers script edits use anyway, so a
       packed scene needs no RAM beyond what an edited raw scene takes. */
    for (i = 0; i < 3; i++) {
        const CtOpeningLayer *layer = scene->layers + i;
        if (scene->packed_maps & (CT_SCENE_PACKED_LAYER0 << i)) {
            ct_storage_unpack(w->tiles[i],
                              (unsigned)layer->width * layer->height * sizeof(uint16_t),
                              layer->tiles);
            w->tile_map[i] = w->tiles[i];
        } else {
            w->tile_map[i] = layer->tiles ? layer->tiles : w->tiles[i];
        }
    }
    /* The high BG1 rocks share a plane with lit BG2 in Heckran Cave.
       Block the waterfall light at the solid rock and use the partial
       mask from _heckran_rocks at the broken one. */
    enum { HECKRAN_CAVE = 49, WATER = 2, MASKED_WATER = 255 };
    if (id == HECKRAN_CAVE) {
        unsigned width = scene->layers[WATER].width;
        edit_layer(w, WATER);
        w->tiles[WATER][46 * width + 30] = 0;
        w->tiles[WATER][50 * width + 25] = MASKED_WATER;
    }
    const CtOpeningTreasure *chests = world_treasures(w, &chest_count);
    for (i = 0; i < chest_count; i++) {
        if (world_treasure_opened(w, chests + i)) {
            treasure_tile(w, chests + i);
        }
    }
    g_scene_load_profile[3] = platform_work_cycles() - stamp;
    stamp = platform_work_cycles();
    if (scene->world_map) {
        EventVm *vm = &w->events;
        w->era = (uint8_t)(id - 0x1F0);
        arena_visit_era(w->events.system, w->era);
        vm->system[0x105] = (uint8_t)vm->scene;
        vm->system[0x106] = (uint8_t)(vm->scene >> 8);
        vm->system[0x107] = vm->system[0x102];
        vm->system[0x108] = vm->system[0x103];
        vm->system[0x109] = vm->system[0x104];
        vm->system[0x100] = (uint8_t)id;
        vm->system[0x101] = (uint8_t)(id >> 8);
        vm->system[0x102] = (uint8_t)(x >> 3);
        vm->system[0x103] = (uint8_t)(y >> 3);
        vm->system[0x104] = facing;
        vm->scene = id;
        vm->program = 0;
        vm->actor_count = 1;
        vm->player_actor = 0;
        vm->player_locked = vm->dialogue_active = vm->pending_transition = vm->effect_count = 0;
        vm->special_active = vm->fault = 0;
        vm->system[0x11F] = 1;
        vm->system[0x110] = vm->system[0x111] = 0;
        vm->system[0x150] = vm->system[0x151] = 0;
        vm->system[0x118] = 0;
        vm->system[0x119] = 15;
        vm->system[0x121] = vm->system[0x122] = 0xE0;
        vm->field_dispatch_mask[0] = vm->field_dispatch_mask[1] = 0;
        memset(vm->local, 0, sizeof(vm->local));
        memset(vm->actors, 0, sizeof(vm->actors));
        memset(vm->threads, 0, sizeof(vm->threads));
        vm->actors[0].sprite = 0;
        vm->actors[0].visible = vm->actors[0].defined = vm->actors[0].positioned = 1;
        vm->actors[0].priority = 0x80;
        priority_store(w, 0, 0x22);
        event_set_player(vm, (int16_t)x, (int16_t)y, facing);
    } else {
        if (!event_enter_program(&w->events, room ? &room->program : event_find_program(id), id,
                                 (int16_t)x, (int16_t)y, facing)) {
            return 0;
        }
        if (room) {
            visit_room_tone(w->events.system, room);
        }
        lavos_stage_colours(w->events.system, id, w->events.global);
        memset(&w->battle.core, 0, sizeof(w->battle.core));
        effects(w);
        if (w->events.player_actor < w->events.actor_count) {
            EventActor *a = w->events.actors + w->events.player_actor;
            x = a->x;
            y = a->y;
            facing = a->facing;
        }
    }
    g_scene_load_profile[4] = platform_work_cycles() - stamp;
    stamp = platform_work_cycles();
    /* event_enter clears the source1D page, so load the map's scroll
       configuration after its actor initialization. E6 speeds are separate. */
    w->events.system[0x1d36] =
        (uint8_t)(((scene->scroll[0] & 0x20) ? 4 : 0) | ((scene->scroll[0] & 0x10) ? 2 : 0));
    w->events.system[0x1d35] = w->events.system[0x1d36];
    for (i = 0; i < 2; i++) {
        unsigned b = scene->scroll[i + 1], xc = b & 7, yc = (b >> 4) & 7;
        int sx = xc ? 1 << (xc - 1) : 0, sy = yc ? 1 << (yc - 1) : 0;
        w->events.system[0x1d37 + i * 2] = (uint8_t)((b & 8) ? -sx : sx);
        w->events.system[0x1d38 + i * 2] = (uint8_t)((b & 128) ? -sy : sy);
        if (b) {
            w->events.system[0x1d35] |= (uint8_t)(2u << i);
        }
    }
    w->player.x = (int16_t)x;
    w->player.y = (int16_t)y;
    w->player.facing = world_game_facing(facing);
    w->plane = 1;
    /* C0:9DC3 initializes all present party members from the arrival tile
       after the scene's script placements and8E commands have run. */
    for (i = 0; i < 3; i++) {
        if (w->events.party_actors[i] < w->events.actor_count) {
            priority_tile(w, w->events.party_actors[i], (int32_t)arrival_x * 16,
                          (int32_t)arrival_y * 16 - 1, 0);
        }
    }
    if ((scene->shape || scene->properties) && !scene->world_map) {
        int index = field_property_index(scene, w->events.system[0x102], w->events.system[0x103]);
        if (index >= 0) {
            CollisionResult initial;
            /* C0:9DE5 reads0102/0103 (the source entry tile, whose Y is
               (feet-1)/16), then probes subcoords80/FF. C0:9DF8 accepts
               every nonzero plane, including transitional plane3. */
            collision_probe(w->collision_tiles + index, 0x80, 0xFF, 1, &initial);
            if (initial.plane) {
                w->plane = initial.plane;
            }
        }
    }
    w->events.system[0x155] = w->plane;
    for (i = 0; i < CT_OPENING_SCENE_COUNT && i < 32; i++) {
        if (ct_opening_scenes[i].id == id) {
            w->visited |= 1u << i;
        }
    }
    party_reset(&w->party, &w->events);
    w->camera_returning = 0; /* a new scene cuts */
    w->camera_seeking = 0;
    w->camera_scripted = 0;
    w->camera_held = 0;
    speaker_view_forget(w);
    w->events.system[0x1d00] = 0;
    camera_pan_reset(&w->camera_pan, 0, 0);
    if (!scene->world_map) {
        field_camera_enter(&w->events, arrival_x, arrival_y);
    }
    w->events.system[0x1bc] = 0; /* the room load ends F4's shake */
    camera(w);
    w->background_origin[0] = w->camera_x;
    w->background_origin[1] = w->camera_y;
    g_scene_load_profile[5] = platform_work_cycles() - stamp;
    g_scene_load_profile[0] = platform_work_cycles() - started;
    /* Each world load (C2:2C5C) starts the era's object script; $0104 is
       the arrival byte the field exit wrote. */
    if (scene->world_map && w->era < CT_WORLD_AMBIENT_ERAS) {
        world_ambient_begin(&w->ambient, w->era, w->events.system[0x104],
                            w->camera_x - WORLD_AMBIENT_VIEW_X, w->camera_y - WORLD_AMBIENT_VIEW_Y,
                            w->events.global, w->events.system + SAVED_PARTY);
        bind_world_ambient(w);
        /* The port lights its own arrivals; the attract demo runs the
           original's, whose world scripts fade in from black. */
        if (w->attract_demo) {
            world_ambient_load_black(&w->ambient);
        }
        /* The first picture is drawn before the era's scripts have set up its
           clouds, its blending and the party's vehicle. It stays dark, and
           their first tick gives the brightness. */
        w->events.system[0x119] = 0;
        /* Arrival80 gives the world object program its camera and input,
           for New Game and the Arris Dome's original map recordings. */
        if (facing & 0x80) {
            w->world_intro = 1;
            w->events.actors[0].visible = 0;
            w->events.player_locked = 1;
            w->events.system[0x11f] = 0;
            camera(w);
        }
    } else {
        world_ambient_end(&w->ambient);
    }
    /* A location loads dark (C0/0BA2) and C0:2826 brightens it a step a frame, so what its
       script does first, such as blackening its actors for their own fade, is not seen. It
       stays dark when the script that changed to it asked so ($011E, set by opcodes DE and
       DF): its own script brightens it. Either way the flag is spent. */
    if (!scene->world_map) {
        /* Scene 474 enters the inner body with DF at body062C. A direct
           reload has no transient $011E, but scene 475 still owns its F0/FF reveal. */
        w->entry_fade = w->events.system[0x11e] || id == LAVOS_INNER_SCENE ? 0 : FULL_BRIGHTNESS;
        w->events.system[0x119] = 0;
        w->events.system[0x11e] = 0;
    }
    /* 7E:0100-0104 name the location just entered until a script stages
       another. A C3 overlay that returns with none staged reloads this one:
       433's FF60 after the attract race, whose program then steps on. */
    w->events.transition_scene = id;
    w->events.transition_x = (int16_t)x;
    w->events.transition_y = (int16_t)y;
    w->events.transition_facing = facing;
    return 1;
}

/* The overworld objects' sound requests ($1E00), the world's song among them. */
static void ambient_audio(WorldState *w)
{
    unsigned i;
    for (i = 0; i < w->ambient.audio_count; i++) {
        const uint8_t *q = w->ambient.audio[i];
        audio_request(w, 0xec, q[0], q[1], q[2]);
    }
}
