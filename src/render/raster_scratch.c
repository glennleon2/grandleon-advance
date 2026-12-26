#include "raster_scratch.h"
#include <stdint.h>

static uint32_t scratch[RASTER_SCRATCH_BYTES / 4];

void *raster_scratch(void)
{
    return scratch;
}
