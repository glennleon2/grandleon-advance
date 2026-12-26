#ifndef CTA_PARTY_H
#define CTA_PARTY_H
#include "event_vm.h"

/* C0:9E3F/A26B/A2CE use velocities, not a history of absolute positions.
   The cursors retain their original $01AB/$01AC/$01AD addresses in EventVm. */
typedef struct PartyEntry {
    int8_t dx, dy; /* Signed original 12.4 displacement for one field tick. */
    uint8_t facing, animation, priority, priority_pair;
    uint8_t climb; /* The lead's $1D34 for this tick (7F:0F00 trail). */
} PartyEntry;

typedef struct PartyTrail {
    PartyEntry entries[128];
    uint16_t scene;
    uint16_t clear_serial;
    uint8_t actors[3], roster[3], initialized;
} PartyTrail;

/* Nonzero while object's script left it to the field controller (B0/AF). */
int party_roaming(const EventVm *vm, unsigned object);
/* Reset after a scene load. Does not place actors or change script ownership. */
void party_reset(PartyTrail *trail, EventVm *vm);
/* Call after the VM's tick. dx/dy are ONLY the lead's successful manual field
   displacement, measured around event_move_player before event_tick, in
   sixteenths of a pixel. Pass zero for a blocked or script-controlled tick.
   keys supplies the B-button run animation; followers never acquire VM movers.
   The VM's field_dispatch_mask must describe B0/AF dispatched THIS tick. */
void party_tick(PartyTrail *trail, EventVm *vm, int16_t dx, int16_t dy, uint16_t keys);
#endif
