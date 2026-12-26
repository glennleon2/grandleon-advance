#ifndef CTA_BATTLE_RESULTS_H
#define CTA_BATTLE_RESULTS_H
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
#endif
