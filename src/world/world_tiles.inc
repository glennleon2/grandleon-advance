/* Edits of the map: tile priority, treasure chests, doors and copied blocks. Part of world.c. */

/* The source keeps two committed OBJ priorities, $0C00/$0C01. The loader,
   player step, script placement and velocity setup are distinct writers. In
   particular 4B9F/4C8B CROSS the property planes, whereas 9D62/ADCA do not. */
static void priority_store(WorldState *w, unsigned actor, unsigned pair)
{
    if (actor >= EVENT_MAX_ACTORS) {
        return;
    }
    w->actor_priority[actor] = (uint8_t)pair;
    w->events.system[0x0C00 + actor * 2] = (uint8_t)((pair & 3) << 4);
    w->events.system[0x0C01 + actor * 2] = (uint8_t)(pair & 0x30);
}

static void priority_tile(WorldState *w, unsigned actor, int32_t fx, int32_t fy, int crossed)
{
    unsigned top = 2, bottom = 2;
    int index = field_property_index(w->scene, fx >> 8, fy >> 8);
    if ((w->scene->shape || w->scene->properties) && index >= 0) {
        unsigned flags = w->collision_tiles[index].zflags;
        top = 2 + ((flags >> 5) & 1);
        bottom = 2 + ((flags >> 4) & 1);
    }
    priority_store(w, actor, crossed ? bottom | (top << 4) : top | (bottom << 4));
}

static void priority_commit(void *context, unsigned actor, unsigned operation)
{
    WorldState *w = context;
    EventActor *a;
    if (actor >= w->events.actor_count) {
        return;
    }
    a = w->events.actors + actor;
    if (operation == EVENT_PRIORITY_RESTORE) {
        priority_store(w, actor,
                       ((w->events.system[0x0C00 + actor * 2] >> 4) & 3) |
                           (w->events.system[0x0C01 + actor * 2] & 0x30));
    } else if (operation == EVENT_PRIORITY_PLACE && !(a->priority & 0x80)) {
        return;
    } else if (operation == EVENT_PRIORITY_VELOCITY && (a->priority & 0x80)) {
        priority_tile(w, actor, a->fixed_x + a->velocity_x, a->fixed_y + a->velocity_y, 0);
    } else if (a->priority & 0x80) {
        priority_tile(w, actor, a->fixed_x, a->fixed_y, operation != EVENT_PRIORITY_MOVE);
    } else {
        priority_store(w, actor, a->priority & 0x33); /* C0:4CB7 low ->0C00, high ->0C01. */
    }
}

CollisionTile *world_edit_properties(WorldState *w)
{
    unsigned count = (unsigned)w->scene->map_w * w->scene->map_h;
    if (count > WORLD_MAX_TILES) {
        count = WORLD_MAX_TILES;
    }
    if (w->collision_tiles && w->collision_tiles != w->properties) {
        platform_copy32(w->collision_tiles, w->properties, count);
    }
    w->collision_tiles = w->properties;
    return w->properties;
}

static void edit_layer(WorldState *w, unsigned layer)
{
    const CtOpeningLayer *l = &w->scene->layers[layer];
    unsigned count = l->width * l->height;
    if (w->tile_map[layer] == w->tiles[layer]) {
        return;
    }
    if (w->tile_map[layer] && count <= WORLD_MAX_TILES) {
        if (!((uintptr_t)w->tile_map[layer] & 3) && !(count & 1)) {
            platform_copy32(w->tile_map[layer], w->tiles[layer], count / 2);
        } else {
            platform_copy16(w->tile_map[layer], w->tiles[layer], count);
        }
    }
    w->tile_map[layer] = w->tiles[layer];
}

const CtOpeningTreasure *world_treasures(const WorldState *w, unsigned *count)
{
    if (w->visit_room) {
        const CtVisitRoom *room = ct_visit_rooms + w->visit_room - 1;
        *count = room->treasure_count;
        return room->treasures;
    }
    *count = w->scene->treasure_count;
    return w->scene->treasures;
}

/* The saved byte of a chest's opened bit: story page 01-1F, or the native
   bytes of the DS chests and of the 1999 A.D. rooms' chests. */
static uint8_t *treasure_byte(EventVm *v, const CtOpeningTreasure *chest)
{
    if (chest->flag_index >= CT_VISIT_FIRST_CHEST) {
        return v->system + CT_VISIT_STATE_OFFSET + CT_VISIT_CHEST_STATE +
               (chest->flag_index - CT_VISIT_FIRST_CHEST) / 8;
    }
    if (chest->flag_index >= CT_SANCTUM_FIRST_CHEST) {
        return sanctum_chest_byte(v->system, chest->flag_index);
    }
    return v->global + 1 + ((chest->flag_index >> 3) & 0x3f);
}

int world_treasure_opened(const WorldState *w, const CtOpeningTreasure *chest)
{
    return (*treasure_byte((EventVm *)&w->events, chest) >> (chest->flag_index & 7)) & 1;
}

/* Widen a layer's pending redraw bounds to include one 16-pixel cell.
   noipa here and on door_cell_open: GCC14's interprocedural register
   allocation misses the Thumb interworking return (pop {r0}; bx r0), so a
   caller could keep its WorldState pointer in r0 across the call
   (docs/bug-ledger.md, native inline copy4E). */
static __attribute__((noipa)) void tile_damage_cell(WorldState *w, unsigned layer, unsigned x,
                                                    unsigned y)
{
    uint16_t *damage = w->tile_damage[layer];
    if (x < damage[0]) {
        damage[0] = (uint16_t)x;
    }
    if (y < damage[1]) {
        damage[1] = (uint16_t)y;
    }
    if (x + 1 > damage[2]) {
        damage[2] = (uint16_t)(x + 1);
    }
    if (y + 1 > damage[3]) {
        damage[3] = (uint16_t)(y + 1);
    }
}

/* True when layer 0's map can be edited in place (edit_layer's buffer). */
static int field_layer0_editable(const WorldState *w)
{
    const CtOpeningLayer *layer = w->scene->layers;
    return layer->tiles && (unsigned)layer->width * layer->height <= WORLD_MAX_TILES;
}

static void treasure_tile(WorldState *w, const CtOpeningTreasure *chest)
{
    const CtOpeningLayer *layer = w->scene->layers;
    unsigned index, old;
    if (!field_layer0_editable(w) || chest->x >= layer->width || chest->y >= layer->height) {
        return;
    }
    edit_layer(w, 0);
    index = chest->y * layer->width + chest->x;
    old = w->tiles[0][index];
    /* C0/1705, A782: the closed/open graphics are adjacent metatiles. */
    if ((old & 255) != 0xe0 && (old & 255) != 0xfe) {
        return;
    }
    w->tiles[0][index] = (uint16_t)(old + 1);
    ++w->tile_revision;
    w->changed_tiles = 1;
    tile_damage_cell(w, 0, chest->x, chest->y);
}

static void lead_sound(WorldState *w, unsigned sound);

static int treasure_probe(WorldState *w)
{
    enum { CHEST_SOUND = 0x65 }; /* C0:0C54 stores it in $01FB; C0:1BA7 plays it */

    EventVm *v = &w->events;
    unsigned i, count, step, facing = world_original_facing(w->player.facing);
    const CtOpeningTreasure *chests = world_treasures(w, &count);
    int x = w->player.x / 16, y = (w->player.y - 1) / 16;
    if (v->dialogue_active || !v->system[0x11f] || !count) {
        return 0;
    }
    for (step = 1; step <= (facing == 0 ? 2u : 1u); step++) {
        int tx = x + (facing == 2   ? -1
                      : facing == 3 ? 1
                                    : 0),
            ty = y + (facing == 0   ? -(int)step
                      : facing == 1 ? 1
                                    : 0);
        for (i = 0; i < count; i++) {
            const CtOpeningTreasure *chest = chests + i;
            int empty;
            if (tx != chest->x || ty != chest->y) {
                continue;
            }
            empty = world_treasure_opened(w, chest);
            if (!empty) {
                *treasure_byte(v, chest) |= (uint8_t)(1u << (chest->flag_index & 7));
                treasure_tile(w, chest);
                lead_sound(w, CHEST_SOUND);
            }
            event_treasure_award(v, chest->payload, empty);
            w->suppress_a = 1;
            w->dialogue_view_offset = w->dialogue_next_offset = 0;
            return 1;
        }
    }
    return 0;
}

/* Field doors (C0:0D3E). The closed BG1 metatile under a door-flagged cell
   names the door's shape; every cell of the door steps to the next metatile,
   its open frame. A door stays open until the next scene load clears the
   open-door list at $7F:1CC8 (C0:0091 -> C0:28AA); menus and battles keep
   this map, so they need no copy of that list (C0:28E1). */
enum {
    DOOR_FLAG = 8,              /* zflags bit 3: property byte 1 bit 4 ($7E7000 & $10) */
    LEAD_SOUND_COMMAND = 0x19,  /* C0:1B9D: effect on voices 5-4 */
    DOOR_SOUND = 0x53,          /* C0:0C50 stores it in $01FC */
    SNES_VIEW_CENTRE_OFFSET = 8 /* (256 - 240) / 2: GBA view x to SNES screen x */
};

typedef struct DoorShape {
    uint8_t metatile;
    int8_t second_column; /* 0, or the side of the door's second column */
    uint8_t rows;         /* upward from the probed cell */
} DoorShape;

static const DoorShape door_shapes[] = {
    {0xE6, 0, 2},  /* C0:0D78 */
    {0xEC, 1, 2},  /* C0:0E5F */
    {0xEE, -1, 2}, /* C0:1014 */
    {0xFA, 1, 3},  /* C0:11C9 */
    {0xFC, -1, 3}, /* C0:1454 */
};

static const DoorShape *door_shape(unsigned metatile)
{
    unsigned i;
    for (i = 0; i < sizeof(door_shapes) / sizeof(door_shapes[0]); i++) {
        if (door_shapes[i].metatile == metatile) {
            return &door_shapes[i];
        }
    }
    return 0;
}

/* INC on the map byte only: the ninth metatile bit is a separate plane. */
static __attribute__((noipa)) void door_cell_open(WorldState *w, int x, int y)
{
    const CtOpeningLayer *layer = w->scene->layers;
    unsigned index;
    uint16_t old;
    if (x < 0 || y < 0 || x >= layer->width || y >= layer->height) {
        return;
    }
    index = (unsigned)y * layer->width + (unsigned)x;
    old = w->tiles[0][index];
    w->tiles[0][index] = (uint16_t)((old & 0xFF00) | ((old + 1) & 0xFF));
    tile_damage_cell(w, 0, (unsigned)x, (unsigned)y);
}

/* C0:1B90: an effect panned at the lead's SNES screen X ($0A00). */
static void lead_sound(WorldState *w, unsigned sound)
{
    int screen_x = w->player.x - w->camera_x + SNES_VIEW_CENTRE_OFFSET;
    audio_request(w, 0xEC, LEAD_SOUND_COMMAND, (uint8_t)sound, (uint8_t)clamp(screen_x, 0, 255));
}

static void door_open(WorldState *w, int x, int y)
{
    const CtOpeningLayer *layer = w->scene->layers;
    const DoorShape *shape;
    int row;
    if (!field_layer0_editable(w) || x >= layer->width || y >= layer->height) {
        return;
    }
    shape = door_shape(w->tile_map[0][(unsigned)y * layer->width + (unsigned)x] & 0xFF);
    if (!shape) {
        return;
    }
    edit_layer(w, 0);
    for (row = 0; row < shape->rows; row++) {
        door_cell_open(w, x, y - row);
        if (shape->second_column) {
            door_cell_open(w, x + shape->second_column, y - row);
        }
    }
    ++w->tile_revision;
    w->changed_tiles = 1;
    lead_sound(w, DOOR_SOUND);
}

/* The part of an E4/E5 rectangle whose source and destination both lie inside
   a map `size` cells long: offsets 0..count-1 from each start. */
static unsigned copy_span(unsigned source, unsigned source_end, unsigned dest, unsigned size)
{
    unsigned count = source_end - source + 1, start = source > dest ? source : dest;
    if (start >= size) {
        return 0;
    }
    return count < size - start ? count : size - start;
}

/* Original copy rectangles are inclusive and read the mutable map. Rows and
   columns ascend as the source walks them, so overlapping copies smear the
   same way. Bounds are resolved once; the cells are a pointer walk. */
static __attribute__((optimize("O2"))) void copy_tile_rect(WorldState *w, unsigned layer,
                                                           const uint8_t *a, unsigned copy_low,
                                                           unsigned copy_high)
{
    const CtOpeningLayer *l = w->scene->layers + layer;
    unsigned columns = copy_span(a[0], a[2], a[4], l->width),
             rows = copy_span(a[1], a[3], a[5], l->height);
    unsigned x, y, left = columns, right = 0, top = rows, bottom = 0;
    uint16_t *damage = w->tile_damage[layer];
    if (!columns || !rows) {
        return;
    }
    for (y = 0; y < rows; y++) {
        const uint16_t *source = w->tiles[layer] + (a[1] + y) * l->width + a[0];
        uint16_t *dest = w->tiles[layer] + (a[5] + y) * l->width + a[4];
        for (x = 0; x < columns; x++) {
            unsigned src = source[x], old = dest[x], tile = old;
            if (copy_low) {
                tile = (tile & 0x100) | (src & 255);
            }
            if (copy_high) {
                tile = (tile & 255) | (src & 0x100);
            }
            if (tile != old) {
                if (x < left) {
                    left = x;
                }
                if (x >= right) {
                    right = x + 1;
                }
                if (y < top) {
                    top = y;
                }
                bottom = y + 1;
            }
            dest[x] = (uint16_t)tile;
        }
    }
    w->changed_tiles = 1;
    if (right) {
        if (a[4] + left < damage[0]) {
            damage[0] = (uint16_t)(a[4] + left);
        }
        if (a[5] + top < damage[1]) {
            damage[1] = (uint16_t)(a[5] + top);
        }
        if (a[4] + right > damage[2]) {
            damage[2] = (uint16_t)(a[4] + right);
        }
        if (a[5] + bottom > damage[3]) {
            damage[3] = (uint16_t)(a[5] + bottom);
        }
    }
}

static __attribute__((optimize("O2"))) void copy_property_rect(WorldState *w, const uint8_t *a)
{
    unsigned width = w->scene->map_w;
    unsigned columns = copy_span(a[0], a[2], a[4], width),
             rows = copy_span(a[1], a[3], a[5], w->scene->map_h);
    unsigned x, y;
    for (y = 0; y < rows; y++) {
        const CollisionTile *src = w->properties + (a[1] + y) * width + a[0];
        CollisionTile *dest = w->properties + (a[5] + y) * width + a[4];
        for (x = 0; x < columns; x++, src++, dest++) {
            if (a[6] & 8) {
                dest->shape = src->shape;
            }
            if (a[6] & 16) {
                dest->zflags = (uint8_t)((dest->zflags & ~0x28) | (src->zflags & 0x28));
                dest->mover = (uint8_t)((dest->mover & ~COLLISION_PROP1_MOVER_BITS) |
                                        (src->mover & COLLISION_PROP1_MOVER_BITS));
            }
            if (a[6] & 32) {
                dest->zplane = src->zplane;
                dest->mover = (uint8_t)((dest->mover & COLLISION_PROP1_MOVER_BITS) |
                                        (src->mover & ~COLLISION_PROP1_MOVER_BITS));
                dest->zflags = (uint8_t)((dest->zflags & ~0x17) | (src->zflags & 0x17));
            }
        }
    }
}
