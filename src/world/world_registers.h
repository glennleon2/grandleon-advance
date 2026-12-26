#ifndef CTA_WORLD_REGISTERS_H
#define CTA_WORLD_REGISTERS_H

/* The overworld engine's variables (bank C2), named by their original
   address. The era object scripts are ROM data and name these addresses in
   their operands (C2:0F91 ops 10-19, 22-27, 48, 49, 4C, 4D), so the address
   is the register's identity; C code uses the name. Words are little-endian.
   A register the port writes for the scripts' sake but whose original reader
   it does not run says so. See docs/world-ambient.md and
   docs/snes-memory-translation.md. */
enum {
    /* Direct page: routine temporaries and the display register shadows. */
    OW_SCRATCH = 0x00,      /* $00-$1B: temporaries; natives hand scripts results here */
    OW_FORCED_BLANK = 0x1C, /* INIDISP shadow, bit 7: screen off */
    OW_BRIGHTNESS = 0x1D,   /* INIDISP shadow, 0-15 */
    OW_MOSAIC = 0x1F,       /* MOSAIC shadow: size high nibble, layers low */
    OW_BG1_SCROLL_X = 0x20, /* word; the land, or 12000 B.C.'s clouds */
    OW_BG2_SCROLL_X = 0x22, /* word; the land and the camera; sprites are drawn relative to it */
    OW_BG3_SCROLL_X = 0x24, /* word; the cloud or mist layer */
    OW_BG1_SCROLL_Y = 0x26,
    OW_BG2_SCROLL_Y = 0x28,
    OW_BG3_SCROLL_Y = 0x2A,
    OW_BG12_WINDOW = 0x38,        /* W12SEL shadow: bits 3 and 7 mask BG1/BG2 inside window 2 */
    OW_COLOR_WINDOW = 0x3A,       /* WOBJSEL shadow: bits 5 and 7 put math in window 1/2 */
    OW_COLOR_WINDOW_LOGIC = 0x40, /* WOBJLOG shadow: bit 3 keeps only one window's side */
    OW_MAIN_LAYERS = 0x41,        /* TM shadow */
    OW_SUB_LAYERS = 0x42,         /* TS shadow */
    OW_COLOR_CONTROL = 0x45,      /* CGWSEL shadow */
    OW_COLOR_MATH = 0x46,         /* CGADSUB shadow: bit 6 halves, bit 2 BG3 */
    OW_FIXED_BLUE = 0x47,         /* COLDATA shadows (C2:029B) */
    OW_FIXED_RED = 0x48,
    OW_FIXED_GREEN = 0x49,
    OW_HDMA_ENABLE = 0x4A,   /* HDMAEN shadow */
    OW_VRAM_REQUESTS = 0x4C, /* bit 1: send the CGRAM staging */
    OW_BG1_COLUMN = 0xE3,    /* word: BG1 scroll X / 8 */
    OW_BG2_COLUMN = 0xE5,
    OW_BG1_ROW = 0xE7, /* word: BG1 scroll Y / 8 */
    OW_BG2_ROW = 0xE9,
    OW_PAD_PRESSED = 0xF4, /* word: buttons that went down this frame */
    OW_PAD_HELD = 0xF6,    /* word */
    OW_PAD_ACTIVE = 0xF8,  /* word the vehicles steer by; fed the held buttons */

    /* Where the party is and how it arrived. */
    OW_LOCATION = 0x0100, /* word: scene id, $1F0 + era on a world map */
    OW_ENTRY_X = 0x0102,  /* arrival tile */
    OW_ENTRY_Y = 0x0103,
    OW_ARRIVAL = 0x0104, /* bits 0-1 facing, bit 7 the New Game opening */

    /* The screen manager, the party and the two vehicles. */
    OW_SCREEN_MODE =
        0x027C, /* 0/1 free, 2 leaving, 5/6 map and menu, 7 a script owns it, 8 time gauge */
    OW_VEHICLE_MODE =
        0x027E, /* 0 on foot, 2 in the Epoch, 3 on the Dactyls, 4 boarding, 5 leaving */
    OW_VEHICLE_MODE_SEEN = 0x027F, /* last frame's, so a change restarts the member modules */
    OW_EVENT_MODE = 0x0280,        /* 1: the party objects run event scripts */
    OW_EVENT_MODE_SEEN = 0x0281,
    OW_ARRIVAL_CELL = 0x0282, /* bits 0-1: arrived standing on an entrance's cells */
    OW_MEMBER_X = 0x0283,     /* word, +4 per party slot */
    OW_MEMBER_Y = 0x0285,
    OW_VEHICLE = 0x028F, /* the vehicle being boarded or ridden: 2 Epoch, 3 Dactyl */
    OW_EPOCH_X = 0x0290, /* word */
    OW_EPOCH_Y = 0x0292,
    OW_EPOCH_FLAGS =
        0x0294, /* 7 exists, 6 in use, 5 wings, 4 time trip, 3-2 trip script, 1-0 riders */
    OW_DACTYL_X = 0x029A, /* word */
    OW_DACTYL_Y = 0x029C,
    OW_DACTYL_FLAGS = 0x029E, /* 7 exists, 6 in use, 5 landing, 1-0 riders */
    OW_EPOCH_WORLD = 0x029F,  /* word: the world map the Epoch stands on */
    OW_OMEN_X = 0x02A2,       /* words: the Black Omen on the world map */
    OW_OMEN_Y = 0x02A4,
    OW_MATE1_X = 0x02A6, /* words: the two followers' Dactyls */
    OW_MATE1_Y = 0x02A8,
    OW_MATE2_X = 0x02AA,
    OW_MATE2_Y = 0x02AC,
    OW_SONG = 0x02AE,         /* the song now playing */
    OW_GAUGE_WORLD = 0x02AF,  /* word: the time gauge's answer; $FFFF cancelled, 0 pending */
    OW_MEMBER_STILL = 0x02B1, /* per slot: frames standing still */

    /* Palette staging and the object array. */
    OW_PALETTE_STAGING = 0x0920, /* 16 rows of 16 colours bound for CGRAM */
    OW_PALETTE_USERS = 0x0B20,   /* per row: objects now writing it */
    OW_OBJECTS = 0x0B30,         /* 64 records of 64 bytes */

    /* Engine globals. */
    OW_RANDOM_INDEX = 0x1B30, /* next entry of C0:FE00 */
    OW_MEMBER_LATCH =
        0x1B32, /* three words set to $FFFF as boarding starts (C2/3130); reader not run */
    OW_MEMBER_SCRIPT = 0x1B3B,  /* word per party slot: the event script op 08 gave it */
    OW_GUEST_SCRIPT = 0x1B41,   /* word: op 08's script for character 7 */
    OW_BOARD_LATCH = 0x1B44,    /* cleared as boarding starts (C2/3130); reader not run */
    OW_BOARD_COUNTERS = 0x1B58, /* two bytes cleared as boarding starts; scripts read the first */
    OW_PLACE_SIGN = 0x1B58,     /* the first of them: a place name shown while $0282 bit 1 is set */
    OW_TRAIL_CURSOR = 0x1B5A,   /* byte offset of the lead's newest trail entry */
    OW_TRAIL_X = 0x1B5B,        /* 16 words */
    OW_TRAIL_Y = 0x1B7B,        /* 16 words */
    OW_REGION_SONGS = 0x1B9B,   /* song per map region */
    OW_PARTY_BACKUP = 0x1BA3,   /* three bytes (C2:786F) */
    OW_STORY = 0x1BA6,          /* story counter, $7F:0000 */
    OW_STORY_FLAGS = 0x1BA7,    /* 16 bytes, $7F:01F0-$01FF */
    OW_GAUGE_SELECTION = 0x1BB7,
    OW_SOUND_REQUEST = 0x1BE8, /* command and three operands for C2:2ED9; +5 cleared with it */
    OW_EPOCH_ALOFT = 0x1BEF,
    OW_DACTYL_ALOFT = 0x1BF0,
    OW_CAMERA_STEP_X = 0x1BF1, /* word: the camera's movement the BG3 drift has yet to follow */
    OW_CAMERA_STEP_Y = 0x1BF3,
    OW_FADE_BUSY = 0x1BF6,    /* bit 0 fading in, bit 1 fading out */
    OW_FLIGHT_LATCH = 0x1BF7, /* word cleared as a flight step starts; scripts read it */

    /* Outside the engine's own block; the vehicle code reaches these through wv_ptr. */
    OW_PARTY = 0x2980,      /* $7E:2980: three party slots, bit 7 empty */
    OW_REGION_MAP = 0x7200, /* two region nibbles per byte, 48 bytes a row */
    OW_STORY_PAGE = 0x10000 /* $7F:0000-$01FF, the story flags */
};

#endif
