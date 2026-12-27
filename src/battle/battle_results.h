#ifndef CTA_BATTLE_RESULTS_H
#define CTA_BATTLE_RESULTS_H
#include "event_vm.h"
#include <stdint.h>

enum CtBattleResultKind {
    CT_BATTLE_RESULT_EXPERIENCE,
    CT_BATTLE_RESULT_TECH,
    CT_BATTLE_RESULT_GOLD
};

/* Compose one complete victory message ("Got 6 experience points!").
   out must hold 48 bytes. Returns the number of characters, excluding the
   terminating zero. An invalid kind produces an empty line. */
unsigned battle_result_format(char out[48], enum CtBattleResultKind kind, uint32_t value);

/* The DS message for a new tech: "Crono learned Cyclone!", "Learned X Strike dual tech!"
   or "Learned Delta Force triple tech!". out must hold 48 bytes. */
void battle_result_learned(char out[48], const EventVm *vm, unsigned tech);
#endif
