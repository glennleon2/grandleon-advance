#ifndef CTA_ENDING_STOP_H
#define CTA_ENDING_STOP_H
#include "event_vm.h"

/* Whether an ending has played out and only holds its last picture. The original stays
   there until the power is turned off. Endings that close with a recorded sequence are
   sequence_host_ended()'s. */
int ending_stopped(const EventVm *vm);
#endif
