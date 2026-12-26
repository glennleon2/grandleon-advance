#include "dream_progress.h"
#include "dream_vm.h"
#include "sanctum.h"

void dream_progress_story_reset(uint8_t *s)
{
    unsigned i;
    for (i = 0; i < 0x50; i++) {
        s[CT_DREAM_SERVICE_OFFSET + i] = 0;
    }
    for (i = 0; i < CT_SANCTUM_SAVED_BYTES; ++i) {
        s[CT_SANCTUM_CHEST_OFFSET + i] = 0;
    }
    s[CT_DREAM_SERVICE_OFFSET] = 1;
    s[CT_DREAM_PROGRESS_OFFSET] = s[CT_DREAM_PROGRESS_OFFSET + 1] = 0;
}

unsigned dream_portal_flags(const uint8_t *story)
{
    enum { OMEN_STORY = 0xD4 };

    unsigned flags = story[CT_DREAM_PORTAL_OFFSET] & CT_DREAM_PORTAL_ALL;
    return flags || story[0] >= OMEN_STORY ? flags | CT_DREAM_PORTAL_SANCTUM : 0;
}

void dream_progress_restore_portals(uint8_t *story, const uint8_t *system)
{
    enum { ENDINGS_LOW = 0x2F5C, ENDINGS_HIGH = 0x2F5D, LAVOS_ENDINGS_HIGH = 0x0F };

    if (!(story[CT_DREAM_PORTAL_OFFSET] & CT_DREAM_PORTAL_ALL) &&
        (system[ENDINGS_LOW] || (system[ENDINGS_HIGH] & LAVOS_ENDINGS_HIGH))) {
        story[CT_DREAM_PORTAL_OFFSET] |= CT_DREAM_PORTAL_ALL;
    }
}

unsigned dream_gate_stage(const uint8_t *s)
{
    unsigned bits = s[CT_DREAM_PROGRESS_OFFSET];
    return bits & 8 ? 4 : bits & 4 ? 3 : bits & 2 ? 2 : bits & 1 ? 1 : 0;
}

int dream_gaspar_warning_ready(const uint8_t *s, int completed)
{
    return completed && dream_gate_stage(s) == 1 && (s[CT_DREAM_PROGRESS_OFFSET + 1] & 7) == 7;
}

unsigned dream_gaspar_rumour(const uint8_t *system, const uint8_t *story, int completed)
{
    enum { OMEN_STORY = 0xD4, RIFTS = 3 };

    unsigned closed = system[CT_DREAM_PROGRESS_OFFSET + CT_DREAM_VORTEX_MASK];
    unsigned rumour = 1;

    for (unsigned rift = 0; rift < RIFTS; ++rift) {
        rumour += closed >> rift & 1;
    }
    if (!completed || story[0] < OMEN_STORY || rumour > RIFTS ||
        system[CT_DREAM_RUMOUR_OFFSET] >= rumour) {
        return 0;
    }
    return rumour;
}

int dream_bucket_available(const uint8_t *s, int completed)
{
    return completed && (s[CT_DREAM_PROGRESS_OFFSET + 1] & 7) == 7 && dream_gate_stage(s) >= 2;
}

int dream_progress_source_write(uint8_t *s, unsigned script, unsigned pc, unsigned won,
                                unsigned portal_flags)
{
    uint8_t *p;
    if ((portal_flags & CT_DREAM_PORTAL_ALL) != CT_DREAM_PORTAL_ALL) {
        return 0;
    }
    p = s + CT_DREAM_PROGRESS_OFFSET;
    if (won && ((script == 645 && pc == 0x35B) || (script == 646 && pc == 0x333) ||
                (script == 647 && pc == 0x328))) {
        unsigned bit = script == 645 ? 0 : script == 646 ? 2 : 1;
        p[1] |= (uint8_t)(1u << bit);
        return 1;
    }
    if ((p[1] & 7) == 7 && ((script == 645 && pc == 0x363) || (script == 646 && pc == 0x33B) ||
                            (script == 647 && pc == 0x330))) {
        if (!won) {
            return 0;
        }
        /* Decode the stage here rather than copying it into
           an unrelated original story byte. */
        p[0] |= 1;
        return 1;
    }
    if (script == 283 && pc == 0x1429 && dream_gate_stage(s) == 1 && (p[1] & 7) == 7) {
        p[0] = 3;
        return 1;
    }
    if (script == 591 && pc == 0x27F && dream_gate_stage(s) >= 2 && (p[1] & 7) == 7) {
        p[0] |= 7;
        return 1;
    }
    if (script == 591 && pc == 0x2DE && dream_gate_stage(s) >= 3 && (p[1] & 7) == 7) {
        p[0] |= 15;
        return 1;
    }
    return 0;
}
