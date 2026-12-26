#ifndef CTA_SEQUENCE_DISPLAY_H
#define CTA_SEQUENCE_DISPLAY_H
#include "sequence_core.h"

/* All presentation buffers borrow the existing frozen menu canvas. */
typedef struct CtSequenceDisplay {
    uint16_t joy, cx, cy, hofs, vofs, sky_x[3], sky_y[3];
    uint8_t operand, thread, page, ready, brightness;
    uint8_t sky_lines[2];
    uint8_t bike_page, bike_upload[2], hud_loaded, hud_dirty, oam_dirty;
    uint8_t defer_thread, thread_pending;
    uint8_t catching_up;        /* another logic tick follows before this state is shown */
    uint8_t palette_brightness; /* the brightness the race's shown palette holds */
} CtSequenceDisplay;

void sequence_display_begin(CtSequenceDisplay *display, uint8_t operand);
int sequence_display_visual(CtSequenceDisplay *display, uint8_t *low, const CtRaceIo *io,
                            unsigned kind, unsigned address, unsigned slot);
void sequence_display_frame(CtSequenceDisplay *display, const uint8_t *low);
int sequence_display_finish_thread(CtSequenceDisplay *display, uint8_t *low, const CtRaceIo *io);
void sequence_display_presented(CtSequenceDisplay *display);
#endif
