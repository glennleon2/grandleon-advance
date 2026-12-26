#ifndef CTA_DIALOGUE_PORTRAIT_H
#define CTA_DIALOGUE_PORTRAIT_H
#include "event_vm.h"

/* The speakers' portraits and the wide dialogue window
   (tools/make_dialogue_portraits.py, docs/dialogue-portraits.md). */
enum {
    CT_PORTRAIT_SIZE = 32,
    CT_PORTRAIT_WORDS = CT_PORTRAIT_SIZE * CT_PORTRAIT_SIZE / 8,
    CT_WIDE_WINDOW_EDGE_WORDS = 320,
    DIALOGUE_NO_PORTRAIT = -1,
    DIALOGUE_ANY_ID = 0xFFFF
};

#define DIALOGUE_ANY_BANK 0xFFFFFFFFu

/* One 4bpp OBJ; colour 0 shows the window behind it. */
typedef struct CtDialoguePortrait {
    uint16_t colours[16];
    uint32_t tiles[CT_PORTRAIT_WORDS];
} CtDialoguePortrait;

/* A speaker's name as the message text spells it, or 0 for a message that names
   nobody, and what the row is limited
   to: a dialogue bank, a scene and the speaking actor's sprite. */
typedef struct CtDialogueSpeaker {
    const char *name;
    uint32_t bank;
    uint16_t scene, sprite;
    uint8_t portrait;
} CtDialogueSpeaker;

extern const CtDialoguePortrait ct_dialogue_portraits[];
extern const unsigned ct_dialogue_portraits_count;
extern const CtDialogueSpeaker ct_dialogue_speakers[];
extern const unsigned ct_dialogue_speakers_count;
/* The 240-pixel window's last column, by window colour. Its first column is the
   192-pixel window's, and that window's middle column fills the rest. */
extern const uint32_t ct_wide_window_edge[8][CT_WIDE_WINDOW_EDGE_WORDS];

/* The portrait of whoever speaks the message page on screen, or
   DIALOGUE_NO_PORTRAIT. */
int dialogue_portrait(const EventVm *v);
#endif
