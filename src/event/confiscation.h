#ifndef CTA_CONFISCATION_H
#define CTA_CONFISCATION_H
#include "event_vm.h"

/* The Blackbird takes the party's gear, items and gold. Its scripts keep what
   is still missing in $7F00B4-BA: one byte per member from Crono to Ayla, set
   until that member holds a weapon again, and the flags below. */
enum {
    DISARMED_MEMBERS = 0xB4,
    DISARMED_MEMBER_COUNT = 6, /* Magus is not in the party yet */
    CONFISCATION_FLAGS = STORY_BLACKBIRD,
    CONFISCATION_ACTIVE = 1,
    CONFISCATION_ITEMS_BACK = 2
};

static inline int confiscation_active(const EventVm *vm)
{
    return vm->global[CONFISCATION_FLAGS] & CONFISCATION_ACTIVE;
}

/* CF:FBB8 ($A09B): the member cannot fight for want of a weapon. */
static inline int member_disarmed(const EventVm *vm, unsigned character)
{
    return confiscation_active(vm) && character < DISARMED_MEMBER_COUNT &&
           vm->global[DISARMED_MEMBERS + character];
}

/* CF:FBD6 ($A0A7), C2:988D ($0D7E): the bag keeps its contents, but no menu
   and no battle can reach them. */
static inline int items_withheld(const EventVm *vm)
{
    return confiscation_active(vm) && !(vm->global[CONFISCATION_FLAGS] & CONFISCATION_ITEMS_BACK);
}
#endif
