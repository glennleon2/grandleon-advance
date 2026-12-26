#ifndef CTA_ENDING_SEQUENCE_H
#define CTA_ENDING_SEQUENCE_H
#include <stdint.h>
#include "sequence_core.h"

/* Parent-owned, alongside the frozen64KiB sequence scratch. No global stage
   state, high-WRAM image, native CPU emulator or PPU is allocated here. */
typedef struct CtEndingSequence {
    int16_t song_hold;
    uint8_t reset, operand, active;
} CtEndingSequence;

enum {
    CT_END_VISUAL_ENTRY7_SETUP_A = 0x100,
    CT_END_VISUAL_ENTRY7_SETUP_B,
    CT_END_VISUAL_ENDING_SETUP_A,
    CT_END_VISUAL_ENDING_SETUP_B,
    CT_END_VISUAL_CALL,
    CT_END_VISUAL_TASK,
    CT_END_VISUAL_HOOK,
    CT_END_VISUAL_THREAD,
    CT_END_VISUAL_QUAD,
    CT_END_VISUAL_SPRITE_LIST,
    CT_END_VISUAL_STARS_SETUP,
    CT_END_VISUAL_PAGE, /* the staff page at `address`, before its letters are placed */
    /* CT_END_VISUAL_SPRITE_LIST's slot for $7E:A03D; the others are C3:0D5E's. */
    CT_END_LIST_WITHIN_PICTURE = 1
};

/* Exact source selector families: entry7,10/11/13/14/15; bit6 attract calls
   remain outside these story hosts. A supported selector still needs every
   requested native visual consumer; missing services return-1 with io.fault. */
int ending_sequence_has(uint8_t operand);
int ending_sequence_open(CtEndingSequence *stage, uint8_t *low, uint8_t operand,
                         const CtRaceIo *io);
/* 0running,1originalEND/return,2originalreset,-1explicit unsupported/fault. */
int ending_sequence_frame(CtEndingSequence *stage, uint8_t *low, uint16_t source_joy,
                          const CtRaceIo *io);
void ending_sequence_close(CtEndingSequence *stage, uint8_t *low, const CtRaceIo *io);

/* Shared original leaves, also used by other nativeC3 entries. */
void CtSeqPalFade6439(uint8_t *low);
void CtSeqMul33D6(uint8_t *low, unsigned direct_page);
void CtSeqStars5777(uint8_t *low, uint8_t a, int carry);
/* In PLATFORM_BANK_ENDING, which must be loaded. */
void CtSeqStars579B(uint8_t *low, unsigned task_slot, int carry);
void CtSeqMatrix56B4(uint8_t *low, const CtRaceIo *io);
/* Original text/OAM composition exposed for the native display host. */
int CtSeqText64CA(uint8_t *low, unsigned text_address);
void CtSeqOamHigh3870(uint8_t *low);
void CtSeqOam0DBC(uint8_t *low, unsigned record);
/* FD/FFF7: one pass of the colour animations at $0520 into $7E:2200. */
void CtSeqColourAnimations(uint8_t *low, const CtRaceIo *io);
/* $7E:37FA: the same pass, after its `LDX $4202 / STX $F0` (the open bus). */
void CtSeqPaletteService(uint8_t *low, const CtRaceIo *io, unsigned direct_page);
#endif
