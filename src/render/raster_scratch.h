#ifndef CTA_RASTER_SCRATCH_H
#define CTA_RASTER_SCRATCH_H

/* Two pages of display register rows. The battle effect cache, the title's upload staging, the
   Extras pictures and FF9B's portal take turns in it: each fills it when it starts. */
enum { RASTER_SCRATCH_BYTES = 2 * 160 * 22 * 4 };

void *raster_scratch(void);

#endif
