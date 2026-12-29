#ifndef CTA_SEQUENCE_HOST_H
#define CTA_SEQUENCE_HOST_H
#include "sequence_core.h"
#include "sequence_display.h"
#include "ending_sequence.h"
#include "world.h"

typedef struct CtSequenceHost {
    CtSequenceDisplay display;
    CtEndingSequence ending;
    CtSeqFaultState fault;
    uint32_t frames;
    uint8_t operand, active;
    uint8_t phase, wait;
    uint8_t song_load; /* frames until the won race's song is heard */
    uint8_t opening_cut, closing_cut; /* sequence_host_race_cuts() */
} CtSequenceHost;

int sequence_host_has(uint8_t operand);
int sequence_host_begin(CtSequenceHost *host, WorldState *world, uint8_t operand);
/* Leave refreshes out of the race's black loading and of its return. Zero after a begin. */
void sequence_host_race_cuts(CtSequenceHost *host, uint8_t opening, uint8_t closing);
/* 0running,1field restored,2cold reset,-1explicit fault. */
int sequence_host_tick(CtSequenceHost *host, WorldState *world, uint16_t keys);
void sequence_host_render(CtSequenceHost *host, WorldState *world);
/* After catching up through `ticks` updates in one pass, whether to show the
   previous picture once more instead of drawing this one. */
int sequence_host_skip_render(const CtSequenceHost *host, unsigned ticks);
int sequence_host_finish_thread(CtSequenceHost *host, WorldState *world);
/* Whether a sequence that closes an ending has come to its last picture, which it holds. */
int sequence_host_ended(const CtSequenceHost *host, const WorldState *world);
/* Leave such a sequence: the field is restored, unseen, so its data can be saved. */
int sequence_host_leave(CtSequenceHost *host, WorldState *world);
extern volatile uint32_t g_sequence_debug[16];
#endif
