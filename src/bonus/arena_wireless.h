#ifndef CTA_ARENA_WIRELESS_H
#define CTA_ARENA_WIRELESS_H

#include "arena_match.h"
#include "event_vm.h"

enum CtArenaWirelessPage {
    CT_WIRELESS_ROLE,
    CT_WIRELESS_WAGER,
    CT_WIRELESS_WAITING,
    CT_WIRELESS_OFFER,
    CT_WIRELESS_BATTLE,
    CT_WIRELESS_RESULT,
    CT_WIRELESS_ERROR,
};

typedef struct CtArenaWirelessView {
    unsigned revision;
    uint8_t page, side, wager, rival_wager;
    uint8_t ready, rival_species, won, can_leave;
    uint8_t cable, other_version;
} CtArenaWirelessView;

extern CtArenaWirelessView g_arena_wireless;

/* Open the DS-style challenge flow for the current stable. */
void arena_wireless_begin(EventVm *vm, uint32_t seed);
/* Process one cable or Wireless Adapter menu or agreed combat tick. */
int arena_wireless_tick(EventVm *vm, uint16_t pressed);
/* Return the home fighter's current in-match item count. */
unsigned arena_wireless_supply(const EventVm *vm, unsigned item);
/* Report whether a packet comes from an Arena with other match rules. */
int arena_wireless_other_version(uint32_t packet_id);
/* Return the other console's fighter once its profile has arrived, or 0. */
const CtArenaFighter *arena_wireless_rival(void);
/* Return the local cheer on its way to the match, for its immediate answer. */
enum CtArenaCheer arena_wireless_pending_cheer(void);
/* Return the pending or committed local item for the match's highlight. */
unsigned arena_wireless_queued_item(void);

#endif
