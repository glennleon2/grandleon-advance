/* A way out for files saved on ground of the 1999 A.D. map that is walled now
   (docs/world-1999.md): inside a mountain or a forest, or in a clearing they close off. */
#include "world_refuge.h"
#include "visit_rooms.h"
#include "world_registers.h"

enum { WORLD_1999 = 503, CELL = 8 };
enum { EPOCH_EXISTS = 0x80, EPOCH_IN_USE = 0x40 };

/* The walls close off no clearing of more than 15 places, so a walk of 16 is a way out. */
enum { WAY_OUT = 16 };

typedef struct Place {
    int16_t x, y; /* in cells */
} Place;

typedef struct Clearing {
    Place places[WAY_OUT];
    unsigned count;
} Clearing;

static int holds(const Clearing *clearing, Place place)
{
    unsigned i;
    for (i = 0; i < clearing->count; i++) {
        if (clearing->places[i].x == place.x && clearing->places[i].y == place.y) {
            return 1;
        }
    }
    return 0;
}

static void visit(const WorldState *w, Clearing *clearing, int x, int y)
{
    Place place = {(int16_t)x, (int16_t)y};
    if (clearing->count < WAY_OUT && !holds(clearing, place) &&
        !world_probe(w, x * CELL, y * CELL, 0)) {
        clearing->places[clearing->count++] = place;
    }
}

/* Whether a walk from `start` ends within a few steps, and at no point beside `other`. */
static int enclosed(const WorldState *w, Place start, Place other)
{
    Clearing clearing;
    unsigned i;
    clearing.count = 0;
    visit(w, &clearing, start.x, start.y);
    for (i = 0; i < clearing.count; i++) {
        Place place = clearing.places[i];
        visit(w, &clearing, place.x + 1, place.y);
        visit(w, &clearing, place.x - 1, place.y);
        visit(w, &clearing, place.x, place.y + 1);
        visit(w, &clearing, place.x, place.y - 1);
    }
    return clearing.count < WAY_OUT && !holds(&clearing, other);
}

static Place nearest_door(Place from)
{
    Place nearest = from;
    unsigned index, best = ~0u;
    for (index = 0; index < ct_visit_room_count; index++) {
        const CtVisitRoom *room = ct_visit_rooms + index;
        int dx = room->world_x - from.x, dy = room->world_y - from.y;
        unsigned distance = (unsigned)(dx * dx + dy * dy);
        if (distance < best) {
            best = distance;
            nearest.x = room->world_x;
            nearest.y = room->world_y;
        }
    }
    return nearest;
}

static int16_t word_at(const uint8_t *bytes)
{
    return (int16_t)(bytes[0] | bytes[1] << 8);
}

static void put_word(uint8_t *bytes, int value)
{
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8);
}

int world_refuge_loaded(WorldState *w)
{
    uint8_t *system = w->events.system;
    Place party = {(int16_t)(w->player.x / CELL), (int16_t)(w->player.y / CELL)};
    Place epoch = {-1, -1};
    int parked, party_moves, epoch_moves;
    if (w->scene->id != WORLD_1999 || w->world_intro || system[OW_VEHICLE_MODE]) {
        return 1;
    }
    parked = (system[OW_EPOCH_FLAGS] & (EPOCH_EXISTS | EPOCH_IN_USE)) == EPOCH_EXISTS &&
             word_at(system + OW_EPOCH_WORLD) == WORLD_1999;
    if (parked) {
        epoch.x = (int16_t)(word_at(system + OW_EPOCH_X) / CELL);
        epoch.y = (int16_t)(word_at(system + OW_EPOCH_Y) / CELL);
    }
    party_moves = enclosed(w, party, epoch);
    epoch_moves = parked && enclosed(w, epoch, party);
    if (!party_moves && !epoch_moves) {
        return 1;
    }
    if (epoch_moves) {
        epoch = nearest_door(epoch);
        put_word(system + OW_EPOCH_X, epoch.x * CELL);
        put_word(system + OW_EPOCH_Y, epoch.y * CELL);
    }
    if (party_moves) {
        party = nearest_door(party);
        w->player.x = (int16_t)(party.x * CELL);
        w->player.y = (int16_t)(party.y * CELL);
    }
    /* Entering again would first store the running map's vehicles over the new place. */
    world_ambient_end(&w->ambient);
    return world_resume(w, WORLD_1999, w->player.x, w->player.y, system[OW_ARRIVAL]);
}
