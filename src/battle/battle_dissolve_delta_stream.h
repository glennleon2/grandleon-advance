#ifndef CT_BATTLE_DISSOLVE_DELTA_STREAM_H
#define CT_BATTLE_DISSOLVE_DELTA_STREAM_H
#include <stdint.h>
#include "battle_dissolve_deltas.h"

typedef struct CtDissolveDeltaStream {
    const CtDissolveDeltaFrame *frame;
    const uint8_t *cursor, *end;
    unsigned produced, head, literals, match, distance, match_code, phase, step, error;
    uint8_t history[256];
} CtDissolveDeltaStream;

void ct_dissolve_delta_begin(CtDissolveDeltaStream *s, const CtDissolveDeltaFrame *frame);
/* Advance an initially intact tile raster through one or more ordered steps.
   The caller restores the intact tiles and restarts this stream on a frame or
   destination change. 0=success; nonzero=malformed data or invalid step. */
int ct_dissolve_delta_advance(CtDissolveDeltaStream *s, uint32_t *tiles, unsigned tile_count,
                              unsigned step);
#endif
