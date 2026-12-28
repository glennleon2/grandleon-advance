#include "visit_rooms.h"

/* The room whose program runs, or 0 in every other scene. */
static const CtVisitRoom *running_room(const EventVm *vm)
{
    for (unsigned i = 0; i < ct_visit_room_count; ++i) {
        if (vm->program == &ct_visit_rooms[i].program) {
            return ct_visit_rooms + i;
        }
    }
    return 0;
}

unsigned visit_enemy_find(const EventVm *vm, unsigned enemy)
{
    if (!running_room(vm)) {
        return 0;
    }
    for (unsigned i = 0; i < ct_visit_enemy_count; ++i) {
        if (ct_visit_enemies[i].enemy == enemy) {
            return i + 1;
        }
    }
    return 0;
}

unsigned visit_enemy_source(unsigned record)
{
    for (unsigned i = 0; i < ct_visit_enemy_count; ++i) {
        if (ct_visit_enemies[i].record == record) {
            return ct_visit_enemies[i].enemy;
        }
    }
    return record;
}
