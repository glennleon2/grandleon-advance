#ifndef CTA_DREAM_PROGRESS_H
#define CTA_DREAM_PROGRESS_H
#include <stdint.h>

/* Port-owned quest shadow, outside the persistent Extras collection page.
   Ending discovery journals must never carry a cleared Vortex checkpoint. */
enum { CT_DREAM_PROGRESS_OFFSET = 0x2E80, CT_DREAM_GATE_STAGE = 0, CT_DREAM_VORTEX_MASK = 1 };

/* Native DS inventory-carrying story reset02029C28 clears80 quest bytes,
   seeds byte0=1, and preserves the earlier collection region. */
void dream_progress_story_reset(uint8_t *system);

enum { CT_DREAM_VORTEX_ANTIQUITY = 0, CT_DREAM_VORTEX_FUTURE = 1, CT_DREAM_VORTEX_PRESENT = 2 };

/* Dream service byte 26: the last of those lines he has spoken. */
enum { CT_DREAM_RUMOUR_OFFSET = 0x2E26 };

enum {
    CT_DREAM_PORTAL_OFFSET = 0x1FB,
    CT_DREAM_PORTAL_PRESENT = 0x01,
    CT_DREAM_PORTAL_FUTURE = 0x04,
    CT_DREAM_PORTAL_ANTIQUITY = 0x40,
    /* Never saved: dream_portal_flags derives the Lost Sanctum's two. */
    CT_DREAM_PORTAL_MIDDLE_AGES = 0x02,
    CT_DREAM_PORTAL_PREHISTORY = 0x08,
    CT_DREAM_PORTAL_SANCTUM = CT_DREAM_PORTAL_MIDDLE_AGES | CT_DREAM_PORTAL_PREHISTORY,
    CT_DREAM_PORTAL_ALL = CT_DREAM_PORTAL_PRESENT | CT_DREAM_PORTAL_FUTURE |
        CT_DREAM_PORTAL_ANTIQUITY,
};

/* The open world entrances. The Lost Sanctum opens with the Black Omen, or on a
   completed file, beside the Vortices. */
unsigned dream_portal_flags(const uint8_t *story);
/* Older saves recorded the completed Lavos ending in the collection page. */
void dream_progress_restore_portals(uint8_t *story, const uint8_t *system);
int dream_gaspar_warning_ready(const uint8_t *system, int file_completed);
/* Which of Gaspar's lines about the open rifts is due: one more than the number
   already closed, or 0 when he has nothing new to say of them. */
unsigned dream_gaspar_rumour(const uint8_t *system, const uint8_t *story, int file_completed);
int dream_bucket_available(const uint8_t *system, int file_completed);
unsigned dream_gate_stage(const uint8_t *system);
/* Commit only source-identified successful script continuations. The caller
   supplies actual DS file-PC and battle result; guide/menu visits cannot clear a route. */
int dream_progress_source_write(uint8_t *system, unsigned script, unsigned file_pc,
                                unsigned battle_won, unsigned portal_flags);
#endif
