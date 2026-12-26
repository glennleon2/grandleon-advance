#ifndef CTA_ATTRACT_RELATIVE_H
#define CTA_ATTRACT_RELATIVE_H
#include <stdint.h>

/* Relative display-stream rasters (OP_RASTER_RELATIVE, see
   tools/stream_relative_raster.py). Each expands the raster at `w` into the
   22-word register row `row` and the line rows `dst`, adding the words of
   relative runs to `previous`, the lines the last raster expanded, and
   returns its column window as first | width << 8. */
enum { RELATIVE_RUN_LINES = 127, RELATIVE_RUN_ABSOLUTE = 128 };

/* A plain raster (header bit 15 clear). */
unsigned attract_relative_raster(const uint32_t *w, const uint32_t *previous, uint32_t *row,
                                 uint32_t *dst);
/* A perspective raster (header bit 15 set): its spans are applied as in
   decode_perspective. */
unsigned attract_relative_perspective(const uint32_t *w, const uint32_t *previous, uint32_t *row,
                                      uint32_t *dst);
#endif
