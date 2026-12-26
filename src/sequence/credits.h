#ifndef CTA_CREDITS_H
#define CTA_CREDITS_H
#include <stdint.h>

typedef struct CtCredits {
    uint16_t frame;
    uint8_t page, brightness, display_brightness, done;
} CtCredits;

/* Preserve page across calls: the original common overlay reset retains $0382.
   A zeroed state starts with page1; page5 wraps back to page1. */
void ct_credits_begin(CtCredits *credits);
/* One source NMI visit. Returns zero on the black completion frame105. */
int ct_credits_tick(CtCredits *credits);
/* Own the display while the field/event world stays frozen. No extra RAM
   buffer is allocated: every upload comes from immutable cartridge data. */
void ct_credits_render_begin(const CtCredits *credits);
void ct_credits_render_frame(const CtCredits *credits);
#endif
