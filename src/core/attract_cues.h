#ifndef CTA_ATTRACT_CUES_H
#define CTA_ATTRACT_CUES_H
#include <stdint.h>

/* What the attract demo is about to show. */
typedef enum {
    ATTRACT_CUE_ROOM,
    ATTRACT_CUE_CAPTION,
    ATTRACT_CUE_SEQUENCE,
    ATTRACT_CUE_FIGHT,
    ATTRACT_CUE_FIGHT_CLOSE
} AttractCueKind;

/* Refreshes of the race's black loading that the demo leaves out, before and after it: the
   original's demo comes to the race with less left to load than a game does. */
enum { ATTRACT_RACE_OPENING_CUT = 26, ATTRACT_RACE_CLOSING_CUT = 9 };

/* Start the demo's list of cues at this refresh. */
void attract_cues_begin(uint32_t refresh);

/* Whether the demo stays black before showing this part, for its song to reach the point
   where the original shows it. Only the running demo asks. */
int attract_cue_waits(AttractCueKind kind, uint16_t scene, uint32_t refresh);
#endif
