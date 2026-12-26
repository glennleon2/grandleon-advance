#ifndef CTA_HEALTH_WARNING_H
#define CTA_HEALTH_WARNING_H
#include <stdint.h>

/* The health and safety page shown once at power on, before the title's
   black lead-in. Its art and timing follow the page of later GBA
   cartridges (tools/extract_health_warning.py, docs/health-warning.md). */
enum {
    CT_HEALTH_WARNING_FADE_IN,
    CT_HEALTH_WARNING_WAIT, /* page shown, prompt pulsing once due */
    CT_HEALTH_WARNING_FADE_OUT,
    CT_HEALTH_WARNING_DONE
};

typedef struct CtHealthWarning {
    uint16_t frame;    /* frames since the page appeared */
    uint16_t fade_out; /* frames since a button was accepted */
    uint8_t phase;
    uint8_t prompt_dark; /* prompt ink, 0 paper .. 16 black */
} CtHealthWarning;

/* Reset the page's timing to its first (all white) frame. */
void ct_health_warning_reset(CtHealthWarning *warning);
/* Advance one frame; `pressed` holds newly pressed keys. Returns 1 once the
   page has faded to black. */
int ct_health_warning_tick(CtHealthWarning *warning, uint16_t pressed);
/* Brightness step this frame: positive whitens, negative darkens (0..16). */
int ct_health_warning_fade(const CtHealthWarning *warning);
/* Load the page into VRAM and show it (all white). Uses the render scratch. */
void ct_health_warning_begin(CtHealthWarning *warning);
/* Present the current frame's fade and prompt colour. */
void ct_health_warning_render(const CtHealthWarning *warning);

#endif
