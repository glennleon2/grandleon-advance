#ifndef CTA_ARENA_RFU_H
#define CTA_ARENA_RFU_H

#include <stdint.h>

enum CtRfuStatus { CT_RFU_ERROR = -1, CT_RFU_WAITING, CT_RFU_CONNECTED };

enum { CT_RFU_PACKET_WORDS = 4 };

/* Reset and authenticate the GBA Wireless Adapter, then host or search. */
int arena_rfu_begin(int host);
/* Check one discovery or connection step. */
enum CtRfuStatus arena_rfu_connect(void);
/* Send one application packet through the connected adapter. */
int arena_rfu_send(const uint32_t data[CT_RFU_PACKET_WORDS]);
/* Read one packet. Zero means no packet and a negative result means error. */
int arena_rfu_receive(uint32_t data[CT_RFU_PACKET_WORDS]);
/* Release the adapter and disconnect its active participant. */
void arena_rfu_close(void);

#endif
