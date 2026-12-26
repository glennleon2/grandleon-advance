#ifndef CTA_ACTOR_COLLISION_H
#define CTA_ACTOR_COLLISION_H
#include "event_vm.h"
/* C0/9923: find the first source contact at a directional foot probe, in
   original 12.4 coordinates. Returns 0xff if none and updates $01EB.
   Only source-active sprites ($0F00 != 0) are candidates. The original
   SBC carry is retained at fixed-point boundaries. Contact is retained
   for touch events even when the actor is non-solid.
   The caller uses the selected actor's solid bit to decide whether to stop. */
unsigned event_actor_contact(EventVm *vm, int32_t probe_x, int32_t probe_y);
/* C0/5B95: source target-move deflection, gated by $1C80 bit1 and the
   activation latches. This is independent of the manual player feeler. */
int event_actor_mover_contact(const EventVm *vm, unsigned mover, unsigned facing);
#endif
