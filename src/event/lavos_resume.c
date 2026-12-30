/* The next form of Lavos's shell, without a walk up to it (DIV-051). */
#include "lavos_resume.h"
#include "lavos_stage.h"
#include "story_state.h"

/* Scene 467's object 0A waits at body+0C07 until its variable 0A is set. Touching the form
   or pressing A at it does that (body+0CCB); it then places the party and starts the fight. */
enum { VARIABLE_TOUCHED = 0x0A, VARIABLE_BYTES = 2, PAUSE_FRAMES = 120 };

void lavos_resume_tick(EventVm *vm, int held)
{
    static uint8_t waited;

    uint8_t *touched = vm->local + VARIABLE_TOUCHED * VARIABLE_BYTES;

    if (held || vm->scene != LAVOS_SHELL_SCENE || !vm->global[STORY_LAVOS_FORM] || *touched) {
        waited = 0;
        return;
    }
    if (++waited == PAUSE_FRAMES) {
        waited = 0;
        *touched = 1;
    }
}
