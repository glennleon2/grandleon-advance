#ifndef CTA_VISIT_ROOMS_H
#define CTA_VISIT_ROOMS_H
/* The interiors of the 1999 A.D. locations (tools/visit_rooms.py,
   docs/world-1999.md). Each shows the map of one ROM scene, or its part of the
   small domes' shared map, and brings its own people, dialogue, song and exit
   as an ordinary event program. */
#include "event_vm.h"
#include "opening_assets.h"

/* World entrance records mark a room with a destination bit that no ROM
   record sets; the low nine bits then hold the room, from 1. */
enum { CT_VISIT_ROOM_RECORD = 0x2000, CT_VISIT_ROOM_FIRST = 0x0300 };

/* The first room's entry in ct_location_names; the rest follow in order. */
enum { CT_VISIT_ROOM_FIRST_NAME = 112 };

/* Saved quest stages and cleared ordinary encounters, outside the source flags. */
enum { CT_VISIT_STATE_OFFSET = 0x2E70, CT_VISIT_STATE_BYTES = 16 };

/* The rooms' own chests. Their opened bits follow the DS chests' in number and
   have a state byte to themselves, so a chest never shares a bit with the scene
   whose map its room borrows, nor with another room on the same map. */
enum { CT_VISIT_FIRST_CHEST = 344, CT_VISIT_CHESTS = 8, CT_VISIT_CHEST_STATE = 8 };

/* A room's tone scales its map colours, per channel, in sixteenths. */
enum { CT_VISIT_TONE_ONE = 16 };

/* The round displays are switched on in this era: their glass, a colour that no
   other part of the map uses, is lit in the green of the domes' own readouts. */
enum { CT_VISIT_DISPLAY_LIT = 4 | 24 << 5 | 16 << 10 };

/* A person's clothes of the era are a sprite of their own, this far above theirs. */
enum { CT_VISIT_SPRITE_OFFSET = 768, CT_VISIT_SPRITE_SOURCES = 256 };

/* A room's part of a map it shares, in field tiles; no width where it has the map alone. */
typedef struct CtVisitRoomArea {
    uint8_t x, y, width, height;
} CtVisitRoomArea;

/* How the party leaves by an exit: over its tiles, or by the room's own script,
   which sinks with a lift or climbs through a doorway in the wall. */
enum { CT_VISIT_WALK_OUT, CT_VISIT_LIFT, CT_VISIT_DOORWAY };

/* The location number such a script leaves for; its column is the exit's index. */
enum { CT_VISIT_EXIT_SCENE = 0x1FF };

/* A walkable door or stair rectangle and the room entered through it.
   Destination zero returns to this location's overworld door. */
typedef struct CtVisitExit {
    uint8_t x, y, width, height;
    uint8_t destination, arrival_x, arrival_y, facing;
    uint8_t way;
} CtVisitExit;

/* A ROM enemy as this era has it, a little weaker than Mount Woe's: its CC:4700
   and CC:5E00 rows with strength and rewards of its own. One that stands for
   another species has a name and a Bestiary record too; the name is 0 otherwise. */
enum { CT_VISIT_STAT_BYTES = 23, CT_VISIT_REWARD_BYTES = 7 };

typedef struct CtVisitEnemy {
    uint16_t record;
    uint8_t enemy;
    uint8_t stats[CT_VISIT_STAT_BYTES];
    uint8_t rewards[CT_VISIT_REWARD_BYTES];
    const char *name;
} CtVisitEnemy;

typedef struct CtVisitRoom {
    uint16_t scene; /* whose map it shows */
    uint8_t song;
    uint8_t exit_x, exit_y, exit_width; /* field tiles */
    uint8_t arrival_x, arrival_y;       /* field tiles */
    uint8_t world_x, world_y;           /* where the lead stands at its door, in 8-pixel cells */
    uint8_t tone[3];                    /* red, green, blue */
    uint8_t shell_tone[3];              /* the same for ct_visit_shell_colours */
    uint8_t display_colour;             /* the map colour of the round displays' glass, or 0 */
    CtVisitRoomArea area;
    EventProgram program;
    uint8_t exit_count;
    const CtVisitExit *exits;
    uint8_t treasure_count;
    const CtOpeningTreasure *treasures;
} CtVisitRoom;

/* The map of the small domes, a location number the ROM leaves empty. */
enum { CT_VISIT_DOME_SCENE = 463 };

extern const CtVisitRoom ct_visit_rooms[];
extern const unsigned ct_visit_room_count;
extern const CtVisitEnemy ct_visit_enemies[];
extern const unsigned ct_visit_enemy_count;

/* The row of ct_visit_enemies, from 1, that `enemy` stands for while a room of
   this era runs, or 0. */
unsigned visit_enemy_find(const EventVm *vm, unsigned enemy);

/* The ROM enemy whose picture a Bestiary record shows. */
unsigned visit_enemy_source(unsigned record);

/* The colours of the dome's own walls and floor on the small domes' map
   (tools/visit_maps.py), a bit each. The furniture has the others. */
extern const uint8_t ct_visit_shell_colours[16];
#endif
