#ifndef CHRONO_ADVANCE_FIELD_IRIS_H
#define CHRONO_ADVANCE_FIELD_IRIS_H
#include <stdint.h>

enum { FIELD_IRIS_LINES = 224 };

/* Original C3/0077 circular window. Each word is left | (right << 8),
   with inclusive SNES edges. 0x0001 denotes an empty line. Generate this
   in original screen coordinates before cropping/translating for GBA. */
void field_iris_build(uint16_t lines[FIELD_IRIS_LINES], uint8_t center_x, uint8_t center_y,
                      uint8_t radius);
/* C3/0077 mode1: the original colour-window lower half mirrors every
   second upper row. Source bit7 preserves rows outside the current circle. */
void field_iris_build_mode(uint16_t lines[FIELD_IRIS_LINES], uint8_t center_x, uint8_t center_y,
                           uint8_t radius, uint8_t mode);
/* Original C3/0EFA quad color window. Eight bytes are four ordered XY
   vertices; edges use the source carry-dependent raster walk. */
void field_quad_build(uint16_t lines[FIELD_IRIS_LINES], const uint8_t xy[8]);

/* C3/01E4 updates the 224-edge accumulator for one wipe visit.
   C3/02DD supplies the starting index in the source random table. */
void field_wipe_step(uint8_t edges[FIELD_IRIS_LINES], int closing, uint8_t seed,
                     const uint8_t random[256]);
void field_wipe_build(uint16_t lines[161], const uint8_t edges[FIELD_IRIS_LINES], unsigned kind);

#endif
