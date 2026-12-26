#include "battle_escape.h"

/* Native expression of original CF:E706-E73A and C1:81EC-81F6, checked against
   pinned BelthasarProject 9dcdf626 src/battle/battle.c battleFleeCounterFrame / end
   dispatch (MIT: third_party/belthasar/LICENSE). No RNG or work-RAM image. */
void ct_battle_escape_init(CtBattleEscape *s)
{
    s->frames = 0;
    s->previous_held = 0;
}

int ct_battle_escape_tick(CtBattleEscape *s, int lr_held, int action_active, uint8_t flags)
{
    unsigned held = s->previous_held;
    s->previous_held = (uint8_t)(lr_held != 0);
    if (action_active) {
        return 0;
    }
    if (!held) {
        s->frames = 0;
        return 0;
    }
    ++s->frames;
    return s->frames >= 120u && !(flags & 0xA0);
}
