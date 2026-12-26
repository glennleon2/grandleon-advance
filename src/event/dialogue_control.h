#ifndef CTA_DIALOGUE_CONTROL_H
#define CTA_DIALOGUE_CONTROL_H

enum {
    DIALOGUE_PAUSE = 3,
    DIALOGUE_DS_PAUSE = 5,
    DIALOGUE_SNES_PAUSE_UNIT = 15,
    DIALOGUE_DS_PAUSE_UNIT = 32,
};

/* Both pause markers carry a count encoded as two letters A through P. */
static inline int dialogue_is_pause(unsigned control)
{
    return control == DIALOGUE_PAUSE || control == DIALOGUE_DS_PAUSE;
}

/* Preserve each source interpreter's frame units in the shared text window. */
static inline unsigned dialogue_pause_frames(unsigned control, unsigned count)
{
    return count *
           (control == DIALOGUE_DS_PAUSE ? DIALOGUE_DS_PAUSE_UNIT : DIALOGUE_SNES_PAUSE_UNIT);
}

#endif
