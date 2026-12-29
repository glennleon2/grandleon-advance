#ifndef CTA_RACE_H
#define CTA_RACE_H
#include "sequence_core.h"
unsigned CtRaceStep485D(uint8_t *low, const CtRaceIo *io);
/* After a win: the ride past the line, the wait for its song, the camera. */
unsigned CtRaceTask4677(uint8_t *low, const CtRaceIo *io);
unsigned CtRaceTask4755(uint8_t *low, const CtRaceIo *io);
void CtRaceTask416D(uint8_t *low);
void CtRaceTask4339(uint8_t *low);
int CtRaceScript(uint8_t *low, unsigned page, const CtRaceIo *io);
void CtRaceTask42BD(uint8_t *low);
void CtRaceTask4F54(uint8_t *low);
int CtRaceTask44CE(uint8_t *low);
/* Source low-RAM projection/scroll math, before the GBA visual callback. */
void CtRaceTask428B(uint8_t *low);
void CtRaceTask4447(uint8_t *low, const CtRaceIo *io);
void CtRaceHook449C(uint8_t *low);
int CtRaceStageOpen(uint8_t *low, uint8_t operand, const CtRaceIo *io);
int CtRaceStagePrepare(uint8_t *low, uint8_t operand, const CtRaceIo *io);
int CtRaceStagePrime(uint8_t *low, uint16_t joy, const CtRaceIo *io);
int CtRaceStageFrame(uint8_t *low, uint16_t joy, const CtRaceIo *io);
void CtRaceStageClose(uint8_t *low, const CtRaceIo *io);
#endif
