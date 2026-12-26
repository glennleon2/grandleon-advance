#ifndef CTA_BATTLE_ESCAPE_H
#define CTA_BATTLE_ESCAPE_H
#include <stdint.h>

/* CF:E706-E73A's two-byte held counter and the previous auto-read pad state.
   No probability roll: 120 eligible frames succeeds unless $2989 bit7/demo. */
typedef struct CtBattleEscape {
    uint16_t frames;
    uint8_t previous_held;
} CtBattleEscape;

void ct_battle_escape_init(CtBattleEscape *state);
/* Call once per unpaused render frame, even during an action. lr_held is true
   only when BOTH L and R are held. The previous frame's pad is counted, and
   an action freezes the counter before the release test, as in the ROM.
   Returns 1 on an eligible flee trigger; caller owns outcome/message/handoff. */
int ct_battle_escape_tick(CtBattleEscape *state, int lr_held, int action_active,
                          uint8_t battle_flags);
#endif
