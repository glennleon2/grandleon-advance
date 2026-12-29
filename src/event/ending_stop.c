/* Where the original endings' scripts stop. */
#include "ending_stop.h"

enum { SPRITE_THE_END = 0xD1, OBJECT_BY_SPRITE = 0xFF };

typedef struct EndingStop {
    uint16_t scene, pc;
    uint8_t object;
} EndingStop;

/* Most endings pass through their last scene several times. "THE END" as a sprite is shown
   on the last visit alone; elsewhere an object rests on an instruction only then. */
static const EndingStop ending_stops[] = {
    {37, 0, OBJECT_BY_SPRITE},  /* The Legendary Hero, The Unknown Past */
    {87, 432, 0},               /* The Successor of Guardia */
    {88, 18, 0},                /* Reunion */
    {95, 284, 1},               /* People of the Times */
    {165, 0, OBJECT_BY_SPRITE}, /* The Oath */
    {239, 958, 14},             /* Memory Lane, whose sprite is there from the start */
    {240, 1141, 1},             /* Good Night */
    {271, 669, 7},              /* Dino Age, whose sprite is shown before its words fade in */
    {400, 0, OBJECT_BY_SPRITE}, /* What the Prophet Seeks */
};

static int the_end_shown(const EventVm *vm)
{
    unsigned i;

    for (i = 0; i < vm->actor_count; i++) {
        const EventActor *actor = vm->actors + i;

        if (actor->sprite == SPRITE_THE_END && actor->visible && !actor->dead) {
            return 1;
        }
    }
    return 0;
}

int ending_stopped(const EventVm *vm)
{
    unsigned i;

    for (i = 0; i < sizeof(ending_stops) / sizeof(ending_stops[0]); i++) {
        const EndingStop *stop = ending_stops + i;

        if (vm->scene != stop->scene) {
            continue;
        }
        if (stop->object == OBJECT_BY_SPRITE) {
            return the_end_shown(vm);
        }
        return stop->object < vm->actor_count && vm->threads[stop->object].pc == stop->pc;
    }
    return 0;
}
