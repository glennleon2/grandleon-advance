#ifndef CTA_DIALOGUE_PORTRAIT_H
#define CTA_DIALOGUE_PORTRAIT_H
#include "event_vm.h"

/* The speakers' portraits and the wide dialogue window
   (tools/make_dialogue_portraits.py, docs/dialogue-portraits.md). */
enum {
    CT_PORTRAIT_SIZE = 32,
    CT_PORTRAIT_WORDS = CT_PORTRAIT_SIZE * CT_PORTRAIT_SIZE / 4,
    CT_PORTRAIT_COLOURS = 32,
    /* The OBJ palette entry of the first colour: rows 12 and 13. */
    CT_PORTRAIT_FIRST_COLOUR = 192,
    CT_WIDE_WINDOW_EDGE_WORDS = 320,
    DIALOGUE_NO_PORTRAIT = -1,
    /* The portrait of a row for a text that nobody in the room speaks. */
    DIALOGUE_NOBODY = 255,
    DIALOGUE_ANY_ID = 0xFFFF
};

#define DIALOGUE_ANY_BANK 0xFFFFFFFFu

/* 8x8 tiles of 256 colours, row by row; colour 0 shows the window behind. */
typedef struct CtDialoguePortrait {
    uint16_t colours[CT_PORTRAIT_COLOURS];
    uint32_t tiles[CT_PORTRAIT_WORDS];
} CtDialoguePortrait;

/* A speaker's name as the message text spells it, or 0 for a message that names
   nobody, and what the row is limited to: a dialogue bank, a message of the bank, a
   scene, the speaking actor's sprite and the message's pages from `first_page` on. */
typedef struct CtDialogueSpeaker {
    const char *name;
    uint32_t bank;
    uint16_t scene, sprite;
    uint8_t portrait, first_page;
    uint16_t message;
} CtDialogueSpeaker;

extern const CtDialoguePortrait ct_dialogue_portraits[];
extern const unsigned ct_dialogue_portraits_count;
extern const CtDialogueSpeaker ct_dialogue_speakers[];
/* The rows are grouped by the name's first character, 0 without a name: those of character c are first[c] up to
   first[c + 1]. */
extern const uint16_t ct_dialogue_speaker_first[257];
/* The portrait of an actor's sprite, for a message that names nobody and has no
   row of its own; DIALOGUE_NOBODY without one. */
extern const uint8_t ct_dialogue_sprite_portraits[];
extern const unsigned ct_dialogue_sprite_portraits_count;
/* The 240-pixel window's last column, by window colour. Its first column is the
   192-pixel window's, and that window's middle column fills the rest. */
extern const uint32_t ct_wide_window_edge[8][CT_WIDE_WINDOW_EDGE_WORDS];

/* The eyes of a portrait, shown before the words an enemy speaks in battle: 4x2 tiles
   of 16 colours, of which the first `width` columns and twelve rows are used. */
enum { CT_BATTLE_FACE_WORDS = 4 * 2 * 8 };

typedef struct CtBattleFace {
    uint16_t colours[16];
    uint32_t tiles[CT_BATTLE_FACE_WORDS];
    uint8_t width;
} CtBattleFace;

typedef struct CtBattleFaceSprite {
    uint16_t sprite;
    uint8_t face;
} CtBattleFaceSprite;

extern const CtBattleFace ct_battle_faces[];
extern const unsigned ct_battle_faces_count;
extern const CtBattleFaceSprite ct_battle_face_sprites[];
extern const unsigned ct_battle_face_sprites_count;

/* The eyes of the enemy with this sprite, or 0. */
const CtBattleFace *battle_face(unsigned sprite);
/* The portrait of whoever speaks the message page on screen, or
   DIALOGUE_NO_PORTRAIT. */
int dialogue_portrait(const EventVm *v);
/* The object on screen that speaks the message page: the one that opened it, or whoever
   has the page's portrait. The object that opened it when nobody shown matches. */
unsigned dialogue_speaker(const EventVm *v);
#endif
