#ifndef CTA_LAVOS_RESUME_H
#define CTA_LAVOS_RESUME_H
#include "event_vm.h"

/* Once a frame while the player has control: between two forms of Lavos's shell, start the
   next one after a pause. `held` starts the pause again, for a menu that is opening. */
void lavos_resume_tick(EventVm *vm, int held);
#endif
