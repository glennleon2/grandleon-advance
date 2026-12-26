#ifndef CTA_BATTLE_LAYER_MOTION_H
#define CTA_BATTLE_LAYER_MOTION_H
#include "battle_program.h"

/* The ops this file runs. */
enum {
    CT_PROGRAM_OP_TAIL = 0xB3,          /* CD/1FC8 */
    CT_PROGRAM_OP_ORBIT_ARENA = 0xC4,   /* CD/1C7B */
    CT_PROGRAM_OP_ORBIT_POINT = 0xC5,   /* CD/1C63 */
    CT_PROGRAM_OP_JITTER = 0xD7,        /* CD/19E5 */
    CT_PROGRAM_OP_SCATTER = 0xDF,       /* D1/F47C */
    CT_PROGRAM_OP_RIPPLE = 0xEB,        /* D1/EFE3 */
    CT_PROGRAM_OP_STRETCH = 0xEC,       /* D1/EEA5 */
    CT_PROGRAM_OP_RIPPLE_BROKEN = 0xED, /* D1/EEC4 */
    CT_PROGRAM_OP_RIPPLE_SETTLE = 0xF3  /* D1/EFD0 */
};

/* Run a BG3 motion op at `at` for `slot`; returns 0 when op is not one of them. */
int battle_layer_op(CtBattleProgram *program, CtProgramSlot *slot, unsigned op, unsigned at,
                    const uint8_t *points);
/* Run op 80's scroll-table sub-commands 04 and 14-16; returns 0 for any other. */
int battle_layer_table_command(CtBattleProgram *program, unsigned command);
/* Begin a frame's scroll table from the one shown, which later ops change in part. */
void battle_layer_carry_lines(CtBattleProgram *program);
/* The frame's BG3 scroll, x and y, on SNES lines 0-211 while raster_mode is CT_PROGRAM_LINE_SCROLL.
 */
const int16_t (*battle_layer_lines(const CtBattleProgram *program))[2];
#endif
