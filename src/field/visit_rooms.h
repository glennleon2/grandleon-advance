#ifndef CTA_VISIT_ROOMS_H
#define CTA_VISIT_ROOMS_H
/* The interiors of the 1999 A.D. locations (tools/visit_rooms.py,
   docs/world-1999.md). Each borrows the map of one ROM scene and brings its
   own people, dialogue, song and exit as an ordinary event program. */
#include "event_vm.h"

/* World entrance records mark a room with a destination bit that no ROM
   record sets; the low nine bits then hold the room, from 1. */
enum { CT_VISIT_ROOM_RECORD = 0x2000, CT_VISIT_ROOM_FIRST = 0x0300 };

/* The first room's entry in ct_location_names; the rest follow in order. */
enum { CT_VISIT_ROOM_FIRST_NAME = 112 };

/* A room's tone scales its map colours, per channel, in sixteenths. */
enum { CT_VISIT_TONE_ONE = 16 };

typedef struct CtVisitRoom {
    uint16_t scene; /* the ROM scene whose map it shows */
    uint8_t song;
    uint8_t exit_x, exit_y, exit_width; /* field tiles */
    uint8_t arrival_x, arrival_y;       /* field tiles */
    uint8_t world_x, world_y;           /* where the lead stands at its door, in 8-pixel cells */
    uint8_t tone[3];                    /* red, green, blue */
    EventProgram program;
} CtVisitRoom;

extern const CtVisitRoom ct_visit_rooms[];
extern const unsigned ct_visit_room_count;
#endif
