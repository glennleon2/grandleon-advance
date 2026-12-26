#ifndef CTA_ARENA_CABLE_H
#define CTA_ARENA_CABLE_H

#include "arena_rfu.h"

/* Open a two-player cable session using the Pokemon multiplayer framing. */
int arena_cable_begin(int host);
/* Advance discovery without blocking the foreground or VBlank audio. */
enum CtRfuStatus arena_cable_connect(void);
/* Publish the latest application packet for the next cable frame. */
int arena_cable_send(const uint32_t data[CT_RFU_PACKET_WORDS]);
/* Consume one checksum-validated application packet, if available. */
int arena_cable_receive(uint32_t data[CT_RFU_PACKET_WORDS]);
/* Disable serial interrupts and release the cable port. */
void arena_cable_close(void);

#endif
