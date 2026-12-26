#ifndef CTA_ATTRACT_RASTER_PATCH_H
#define CTA_ATTRACT_RASTER_PATCH_H
#include <stdint.h>

/* Rasters coded as changes to the previous one's record (OP_RASTER_PATCH,
   tools/stream_raster_patch.py). The player keeps one record and changes it;
   the result decodes exactly as an op 4 raster. */
enum { OP_RASTER_PATCH = 7 };

/* Apply the command after the opcode byte to the kept record, store the
   record's address in *record and return the next opcode. */
const uint8_t *attract_raster_patch(const uint8_t *command, const uint32_t **record);
#endif
