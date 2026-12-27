#ifndef CTA_WORLD_AMBIENT_H
#define CTA_WORLD_AMBIENT_H
#include <stdint.h>
#include "world_ambient_assets.h"
#include "world_registers.h"
#include "world_light.h"
struct CtWorldTravel;

/* The original overworld object engine (bank C2): the era's object script
   (C2:0F63 VM, opcodes C2:0F91), its 64-slot object array $0B30-$1B2F, the
   BG3 drift classes, palette-cycle and fade classes and the C2:0B53 sprite
   records. The engine's registers (world_registers.h) are kept in the blocks
   below, one per run of addresses the scripts and the engine reach; a script
   operand finds its register with world_ambient_register. Addresses between
   the blocks belong to parts of C2 the port does not run and are not kept.
   Classes and routines owned by the port's native world (player, labels,
   year placard, music) keep their slot but do nothing. Map edits use the
   field map buffers while in an overworld. See docs/world-ambient.md. */
enum { WORLD_AMBIENT_SPRITES = 48, WORLD_AMBIENT_AUDIO = 4 };

enum {
    OW_DIRECT_BYTES = 0x100,  /* $0000-$00FF */
    OW_LOCATION_BYTES = 0x10, /* $0100-$010F */
    OW_TRANSIT = 0x0270,
    OW_TRANSIT_BYTES = 0x50, /* $0270-$02BF: screen mode, party, vehicles */
    OW_PALETTE_ROWS = 16,
    OW_PALETTE_COLOURS = 16, /* $0920-$0B1F */
    OW_OBJECT_COUNT = 64,
    OW_OBJECT_BYTES = 0x40, /* $0B30-$1B2F */
    OW_GLOBALS = 0x1B30,
    OW_GLOBAL_BYTES = 0xD0 /* $1B30-$1BFF */
};

/* SNES 256x224 view centred on the GBA 240x160 one: GBA camera = SNES
   camera (BG2's scroll, $22/$28) + this offset. */
enum { WORLD_AMBIENT_VIEW_X = 8, WORLD_AMBIENT_VIEW_Y = 32 };

enum { WORLD_OBJ_ANIM_ROWS = 2, WORLD_OBJ_ANIM_PAIRS_PER_ROW = 3 };

typedef struct WorldAmbientSprite {
    int16_t x, y;         /* world pixels, object +14/+18 */
    uint16_t tile_offset; /* object +10/+11 (bit 14: 32x32 pieces) */
    uint16_t descriptor;  /* C3 address of the C2:0D08 piece list */
    uint8_t attr;         /* object +0F: priority, palette, world bit 7 */
} WorldAmbientSprite;

/* $0920-$1BFF, laid out as the original is, so one range test finds any of
   it: the palette staging, the object records and the engine's globals. */
typedef struct WorldEngineBlock {
    uint16_t palette_staging[OW_PALETTE_ROWS][OW_PALETTE_COLOURS]; /* $0920 */
    uint8_t palette_users[OW_PALETTE_ROWS];                        /* $0B20 */
    uint8_t objects[OW_OBJECT_COUNT * OW_OBJECT_BYTES];            /* $0B30 */
    uint8_t globals[OW_GLOBAL_BYTES];                              /* $1B30 */
} WorldEngineBlock;

/* What BG3 and the OBJ sheet hold: the era's own graphics, or what a story
   scene loaded over them. WORLD_CLOUDS_LIGHT is the solid layer a shaped
   light is drawn with. */
typedef enum WorldCloudMode {
    WORLD_CLOUDS_ERA,
    WORLD_CLOUDS_RECORDING,
    WORLD_CLOUDS_STORM,
    WORLD_CLOUDS_LIGHT
} WorldCloudMode;

typedef enum WorldObjMode { WORLD_OBJ_ERA, WORLD_OBJ_RECORDING, WORLD_OBJ_WRECK } WorldObjMode;

/* The story scenes' lights and swaying layers (world_effects.inc). */
enum { WORLD_SWELL_STEPS = 8 };

typedef struct WorldEffects {
    WorldLight light[WORLD_LIGHTS];
    uint8_t levels; /* WorldLevels */
    uint8_t dither; /* C2:7BD8's tiles stand in the OBJ sheet */
    uint8_t sway;   /* BG1's lines rise and fall (C6:E5C5) */
    uint8_t swell;  /* BG2 swells (C2:7CD8/7D5E) */
    uint8_t swell_strength;
    uint8_t swell_age[WORLD_SWELL_STEPS]; /* frames since each raise of the strength */
    uint8_t sky_serial;                   /* CGRAM 0-3 written by a script */
    uint16_t level_line;                  /* the first line of the levels' ramp */
    uint16_t sway_angle, swell_angle;     /* C2:225E units */
} WorldEffects;

/* Who shifts the cloud layer line by line. */
enum WorldWave {
    WORLD_WAVE_NONE,
    WORLD_WAVE_MIST,  /* C2:7652, 600 A.D.: WorldAmbient.wave */
    WORLD_WAVE_RIPPLE /* C2:7759, 2300 A.D.: world_ambient_ripple() */
};

typedef struct WorldAmbient {
    uint8_t direct_page[OW_DIRECT_BYTES];
    uint8_t location[OW_LOCATION_BYTES];
    uint8_t transit[OW_TRANSIT_BYTES];
    WorldEngineBlock block;
    uint8_t palette_serial[16]; /* bumped on each CGRAM staging row write */
    /* C2:7652's BG3 H offsets ($7E:A925, 64 words) and the HDMA window's
       first word ($7E:A916), which C2:75FD moves with the camera. */
    int16_t wave[64];
    uint16_t ripple_angle; /* C2:7759's sine angle on the view's first shifted line */
    uint8_t wave_top;
    uint8_t wave_active; /* WorldWave */
    WorldAmbientSprite sprites[WORLD_AMBIENT_SPRITES];
    uint8_t sprite_count, era, active, intro;
    /* C2:2D91: one more than the first OBJ tile holding the Black Omen's
       graphics, 0 on a world without it. */
    uint8_t omen_tile;
    /* Op 05: location $0100, arrival flags $0104 and tile X/Y. */
    uint16_t exit_scene;
    uint8_t exit_flags, exit_x, exit_y, exit_pending;
    uint8_t audio[WORLD_AMBIENT_AUDIO][4], audio_count;
    uint8_t party[3], song_lock; /* $7E:2980-2982, $7F:01ED */
    uint16_t skipped;            /* original operations the port leaves native */
    /* Original recording resource handoffs; data remain in cartridge ROM. */
    uint8_t cloud_mode, cloud_serial, obj_mode, obj_serial;
    uint8_t data_buffer, palette_buffer, shake_mode, pad_recording;
    /* C6:E241's request: the C3/01E4 curtain's mode from the calling
       object's +$22 (1 closes, 2 opens), 0 when none is pending. */
    uint8_t curtain_start;
    uint16_t shake_phase, shake_phase2;
    /* Reuse the world host's otherwise idle 3x4096 tile words: exactly two
       complete96x64 source maps, with no additional full-map allocation. */
    uint16_t *maps;
    uint32_t map_revision;
    uint16_t map_damage[2][4]; /* changed16px cells: left,top,right,bottom */
    uint8_t map_dirty;
    struct CtWorldTravel *travel; /* source entrance/event/transition records */
    /* Vehicle machines share the existing source-addressed arena. The host
       binds story bytes so trip programs update the persistent event state. */
    uint8_t *vehicle_global;
    /* The time gauge screen (world_gauge.inc): its step, the frames left in
       it, the needle's three corners as C2:6CC1 puts them at $1BB8 (x,y
       each), the swirl's angle at its top line, and the object slots the
       gauge started. */
    uint8_t gauge_screen, gauge_wait;
    uint8_t gauge_needle[6];
    uint16_t gauge_swirl;
    uint32_t gauge_slots[2];
    uint8_t vehicle_unmapped, vehicle_song;
    /* C2:0F00 uploads 64-byte pairs into the two animated OBJ rows. */
    uint8_t obj_anim_source[WORLD_OBJ_ANIM_ROWS * WORLD_OBJ_ANIM_PAIRS_PER_ROW];
    WorldEffects effects;
} WorldAmbient;

/* The register at an original address, or 0 when the engine keeps none
   there. A literal address folds to the field's own address. */
static inline const uint8_t *world_ambient_register(const WorldAmbient *a, unsigned address)
{
    if (address < OW_DIRECT_BYTES) {
        return a->direct_page + address;
    }
    if (address - OW_PALETTE_STAGING < sizeof(a->block)) {
        return (const uint8_t *)(const void *)&a->block + (address - OW_PALETTE_STAGING);
    }
    if (address - OW_TRANSIT < sizeof(a->transit)) {
        return a->transit + (address - OW_TRANSIT);
    }
    if (address - OW_LOCATION < sizeof(a->location)) {
        return a->location + (address - OW_LOCATION);
    }
    return 0;
}

/* A word register; the address must be one the engine keeps. */
static inline unsigned world_ambient_word(const WorldAmbient *a, unsigned address)
{
    const uint8_t *p = world_ambient_register(a, address);
    return p[0] | p[1] << 8;
}

/* Load era's script at $7F:0400 as the object in slot $0C30. `flags` is
   the arrival byte $0104 (bit 7: the New Game opening). camera_x/y: the
   SNES view's top-left. global mirrors story ($1BA6) and $1BA7-$1BB6. */
void world_ambient_begin(WorldAmbient *a, unsigned era, uint8_t flags, int camera_x, int camera_y,
                         const uint8_t *global, const uint8_t party[3]);
void world_ambient_end(WorldAmbient *a);
/* Bind/copy both complete source maps into12288 halfwords owned by the host.
   Call after begin, before the first object pass. */
void world_ambient_bind_maps(WorldAmbient *a, const uint16_t *first, const uint16_t *second,
                             uint16_t *storage);
/* Original8px-cell collision nibble, following the mutable BG2 map. */
unsigned world_ambient_property(const WorldAmbient *a, int col, int row);
/* Source-addressed scratch access shared with the native travel host. */
uint8_t world_ambient_read(WorldAmbient *a, unsigned address);
void world_ambient_write(WorldAmbient *a, unsigned address, uint8_t value);
/* Start an original script in the first free general object slot. */
int world_ambient_start_script(WorldAmbient *a, unsigned address, unsigned bank);
/* Bind original low-WRAM vehicle records once after begin. Store them before
   leaving a world/save; no cartridge writes occur in these functions. */
void world_ambient_vehicle_load(WorldAmbient *a, const uint8_t *system, uint8_t *global);
void world_ambient_party_update(WorldAmbient *a, const uint8_t party[3]);
void world_ambient_vehicle_store(const WorldAmbient *a, uint8_t *system);
/* Inputs use the source SNES bit layout: A0080, B0008, Y0040, X0001,
   Select0004, directions0800/0400/0200/0100. */
void world_ambient_vehicle_input(WorldAmbient *a, uint16_t held, uint16_t pressed);
unsigned world_ambient_vehicle_mode(const WorldAmbient *a);
/* The place sign C2:49CF raises over the Black Omen ($0282 bit 1): the
   index of its name ($1B58), or 0 while none is shown. */
unsigned world_ambient_place_sign(const WorldAmbient *a);
/* Whether a party-member object (C2:3404) exists. Without one, as in the
   attract demo's worlds, C2's camera has nothing to follow and the era
   scripts own BG1's scroll. */
int world_ambient_has_party(const WorldAmbient *a);
/* Starts the world as C2 loads it, in forced blank, for an arrival script
   to light (op 29's C2:2105 fade-in, or C6:E241's curtain). */
void world_ambient_load_black(WorldAmbient *a);
/* Original boarding box has priority over a field entrance on the same cell. */
int world_ambient_vehicle_can_board(WorldAmbient *a);
unsigned world_ambient_vehicle_gauge_world(const WorldAmbient *a, unsigned selection);
/* C2:225E: C0:F900's sine of a 10-bit angle, -255..255; C2:225A is
   world_ambient_sine(angle + 0x100). */
int world_ambient_sine(unsigned angle);
/* Whether the time gauge's screen shows instead of the world. */
int world_ambient_gauge_shown(const WorldAmbient *a);
/* Whether the needle rests on 1999 A.D., where Select visits the era and A
   starts the Day of Lavos. */
int world_ambient_gauge_offers_visit(const WorldAmbient *a);

/* Set on the gauge's answer for a visit to 1999 A.D. (OW_GAUGE_WORLD). */
enum { OW_GAUGE_VISIT = 0x0800 };

/* The needle's corners: x,y three times, in SNES screen pixels. */
const uint8_t *world_ambient_gauge_needle(const WorldAmbient *a);
/* The swirl's angle (C2:225E units) on SNES line 0; each line adds 4. */
unsigned world_ambient_gauge_swirl(const WorldAmbient *a);
/* Source C2:2B61's dynamic party tile slots, without a copied8192-byte atlas. */
const uint32_t *world_ambient_object_word(const WorldAmbient *a, unsigned word);
/* One original frame. Outside the opening the native camera owns the view:
   camera_x/y (SNES coordinates) replace BG2's scroll $22/$28, with BG1 moved
   alongside, and their movement since
   the last frame is $1BF1/$1BF3. The opening pans itself and ignores them. */
void world_ambient_tick(WorldAmbient *a, int camera_x, int camera_y);
/* SNES camera (BG2's scroll, $22/$28), BG3 scroll ($24/$2A), brightness ($1C/$1D). */
int world_ambient_camera_x(const WorldAmbient *a);
int world_ambient_camera_y(const WorldAmbient *a);
int world_ambient_bg3_x(const WorldAmbient *a);
int world_ambient_bg3_y(const WorldAmbient *a);
unsigned world_ambient_brightness(const WorldAmbient *a);
/* CGADSUB shadow $46: bit 6 halves, bit 2 enables BG3 color math. */
uint8_t world_ambient_color_math(const WorldAmbient *a);
uint8_t world_ambient_main_layers(const WorldAmbient *a);
uint8_t world_ambient_sub_layers(const WorldAmbient *a);
uint8_t world_ambient_color_control(const WorldAmbient *a);
uint16_t world_ambient_fixed_color(const WorldAmbient *a);

/* Whether a story scene with shaped lights, falling darkness or the storm plays. */
static inline int world_ambient_story_scene(const WorldAmbient *a)
{
    return a->cloud_mode == WORLD_CLOUDS_LIGHT || a->cloud_mode == WORLD_CLOUDS_STORM ||
           a->effects.levels != WORLD_LEVELS_NONE;
}

/* The light on HDMA channel 1 or 2 (index 0 or 1), or 0 when the scene's
   colour math is not limited to it or its channel is off. */
const WorldLight *world_ambient_light(const WorldAmbient *a, unsigned index);
/* Whether colour math applies only inside the lights (CGWSEL bits 4-5). */
int world_ambient_math_windowed(const WorldAmbient *a);
/* Whether the second light hides BG1 and BG2 instead (W12SEL), as the dome over
   Tyrano Lair does at last. Its colour math then covers the whole screen. */
int world_ambient_map_masked(const WorldAmbient *a);
/* BG1's rise (C6:E5C5) and BG2's swell (C2:7CD8/7D5E) on an SNES line. */
int world_ambient_sway(const WorldAmbient *a, unsigned line);
int world_ambient_swell(const WorldAmbient *a, unsigned line);
/* What an SNES line adds to the haze's scroll (WORLD_WAVE_RIPPLE). */
int world_ambient_ripple(const WorldAmbient *a, unsigned line);
/* CGRAM staging row ($7E:0920 + row*32): BG rows 0-7 once C2:1DD4 wrote
   them, OBJ rows 8-15 from the era's palette. */
const uint16_t *world_ambient_palette_row(const WorldAmbient *a, unsigned row);
#endif
