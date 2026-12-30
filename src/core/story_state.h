#ifndef CTA_STORY_STATE_H
#define CTA_STORY_STATE_H

/* Names for the story bytes and save variables that C code reads or writes.

   The field scripts are ROM data and address these bytes by number, so the
   offset is each byte's identity and the arrays stay byte arrays. C code uses
   the name. A comment gives the scenes or routine that show the meaning; a
   byte whose bits serve unrelated scenes says so. Bytes no C code touches are
   not listed: tools/checks/story_timeline.py reads those from the scripts.
   See docs/snes-memory-translation.md. */

/* EventVm.global: $7F:0000-01FF, kept by the save. */
enum StoryByte {
    STORY_CHAPTER = 0x000,         /* main progress counter (ops 18, 5A) */
    STORY_FAIR_DEEDS = 0x054,      /* Millennial Fair conduct the trial weighs (scenes 439, 27) */
    STORY_FAIR_MARLE = 0x055,      /* what was said and done with Marle at the Fair (439, 5, 27) */
    STORY_TELEPOD_EXHIBIT = 0x056, /* scene 8's demonstration */
    STORY_OPENING_STATE = 0x061,   /* scene 0 tests it; 1 in a new game */
    STORY_ATTRACT_STEP = 0x062,    /* scenes 431 and 433 hand the demo on through it */
    STORY_LAVOS_SCENES =
        0x0AA, /* scenes 432, 466, 467, 472, 474 and 476; bit 0 from the overworld (C2:7B44) */
    STORY_BLACKBIRD = 0x0BA, /* confiscation bits 0 and 1 (confiscation.h), the wings in bit 7 */
    STORY_HANGAR_ANSWER =
        0x0CD, /* the time gauge's answer for the hangar (C2:EE31), then its scene step */
    STORY_LAVOS_ARRIVAL =
        0x0CE, /* how the party reaches scene 467 (C2:7C48, scenes 415, 432, 466, 472) */
    STORY_BLACK_OMEN_STEP = 0x0DA,  /* scenes 102-107, then 467 (C2:7C4F) */
    STORY_OCEAN_PALACE = 0x0DD,     /* results of the Ocean Palace Lavos fight (467) */
    STORY_LAVOS_FORM = 0x0DE,       /* scene 467: the form its shell takes next, 0 for none */
    STORY_HANGAR = 0x0EC,           /* Arris Dome and Keeper's Dome (219, 236, 241-243) */
    STORY_ZEAL = 0x0F7,             /* bit 1 set in Zeal Palace (401) and the Commons (424) */
    STORY_CRONOS_HOUSE = 0x140,     /* scene 1; bit 0 first talk, bit 1 allowance */
    STORY_BYTE_19A = 0x19A,         /* unrelated bits of scenes 40, 49, 134 and 135 */
    STORY_PRICE_SCALE = 0x1CD,      /* word, 8.8 fixed point; $100 is the listed price */
    STORY_SAVE_POINT = 0x1CF,       /* bit 7 while the party stands on a save point */
    STORY_PARTY_LOCKS = 0x1DF,      /* 0x80 >> character: may not leave the active party */
    STORY_MAGIC_TAUGHT = 0x1E0,     /* 1 << character: Spekkio's lesson (465) */
    STORY_BATTLE_LOST = 0x1EC,      /* the last fight's result (C1:813D) */
    STORY_SONG_HELD = 0x1ED,        /* 1 keeps the song across a location change */
    STORY_BATTLE_DEFEATED = 0x1EE,  /* bit n: enemy n fell in the last fight (FD:AAB0) */
    STORY_WORLD_FLAGS = 0x1F0,      /* 16 bytes the overworld mirrors at $1BA7-$1BB6 */
    STORY_WORLD_600AD = 0x1F1,      /* bit 7: the Black Omen's other palette row */
    STORY_WORLD_YEAR_KNOWN = 0x1F6, /* bit 0: the 600 A.D. date has been learned (scene 120) */
};

enum { STORY_WORLD_FLAG_COUNT = 16 };

enum StoryBits {
    STORY_LAVOS_SCENES_WORLD = 0x01,
    STORY_LAVOS_ARRIVAL_OCEAN_PALACE = 3,
    STORY_OCEAN_PALACE_WON = 0x02,
    STORY_BLACKBIRD_WINGS = 0x80,
    STORY_HANGAR_EPOCH_PARKED = 0x04,
    STORY_ZEAL_WORLD = 0x02,
    STORY_19A_SCENE_49 = 0x08,
    STORY_SAVE_POINT_SHELTER = 0x80,
    STORY_SAVE_POINT_NEW_GAME_PLUS = 0x10, /* opens the bucket and the Telepod to Lavos (475, 8) */
    STORY_WORLD_600AD_OMEN = 0x80,
};

/* Values of STORY_CHAPTER that C code compares with. */
enum StoryChapter {
    STORY_CHAPTER_RESERVE_SWAP = 0x49, /* C0:1985: the reserve opens at the End of Time */
    STORY_CHAPTER_BLACK_OMEN = 0xD4,
};

/* EventVm.system: $7E:2400-2FFF, the block the save writes. */
enum SavedByte {
    SAVED_ITEM_IDS = 0x2400,    /* 256 inventory slots */
    SAVED_ITEM_COUNTS = 0x2500, /* the count held in each slot */
    SAVED_SHEETS = 0x2600,      /* 80 bytes for each character */
    SAVED_TECH_COUNTS = 0x2830, /* single techs learned, by character */
    SAVED_TECHS = 0x2837,       /* 0x80 >> tech: single techs learned, by character */
    SAVED_COMBOS = 0x283E,      /* 0x80 >> member: dual and triple techs learned, by group */
    SAVED_COMBOS_END = 0x285C,
    SAVED_PARTY = 0x2980,          /* nine seats, three active; bit 7 is an empty seat */
    SAVED_BATTLE_FLAGS = 0x2989,   /* event op D8's first operand */
    SAVED_BATTLE_OPTIONS = 0x2990, /* speed, sound, cursor memory, Active/Wait: docs/settings.md */
    SAVED_SCREEN_OPTIONS = 0x2991, /* window colour, message speed, cursor memory */
    SAVED_GAUGE_OPTIONS = 0x2992,  /* battle gauge, text speed */
    SAVED_DEMO_BATTLE = 0x29AC,    /* demonstration fight record */
    SAVED_WORLD_SONG = 0x29AE,     /* the field song the overworld holds */
    SAVED_BATTLE_ROOM_FLAGS = 0x2A1F,   /* event op D8's second operand; 0x20 continues the scene
                                           after a loss, 0x40 holds the field song */
    SAVED_BATTLE_RESULT_FLAGS = 0x2A21, /* bits 0 and 4: fanfare fade (CD:03EE); bit 1: keep the
                                           field's palettes (D1:F2DD); bit 7: drop the held song */
    SAVED_GOLD = 0x2C53,                /* three bytes, little-endian */
};

#endif
