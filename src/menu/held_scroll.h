#ifndef CTA_HELD_SCROLL_H
#define CTA_HELD_SCROLL_H
#include <stdint.h>

/* One menu update's button presses with a held direction repeated: the
   directions in `repeating` press again at a steady rate after a short hold.
   Call it once per update of the open menu, with the keys that are down and
   those that went down in this update. */
uint16_t held_scroll(uint16_t keys, uint16_t pressed, uint16_t repeating);

#endif
