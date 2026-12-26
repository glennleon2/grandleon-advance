#ifndef CTA_ENDING_CANVAS_H
#define CTA_ENDING_CANVAS_H
/* What the endings' display files share: src/sequence/ending_display.c owns it. */
#include <stdint.h>
#include "sequence_core.h"
#include "platform.h"

enum {
    ENDING_CROP_X = 8,
    ENDING_SHOWN_LINES = 160,
    ENDING_CGRAM_COLOURS = 256,
    ENDING_OBJ_COLOURS = 128, /* CGRAM's first sprite colour */
    ENDING_SPRITES = 128,
    ENDING_HIDDEN_SPRITE = 0x200
};

typedef enum EndingScene { ENDING_NO_SCENE, ENDING_STARS, ENDING_WORLD, ENDING_SKY, ENDING_SPACE } EndingScene;

/* The working memory every scene uses, at the start of the render scratch. */
typedef struct EndingCanvas {
    uint16_t oam[ENDING_SPRITES * 4];
    uint16_t cgram[ENDING_CGRAM_COLOURS]; /* as last sent by $388B */
    uint16_t palette[ENDING_CGRAM_COLOURS];
    uint32_t registers[VIDEO_RASTER_WORDS];
    uint16_t clock; /* refreshes since the sequence was called */
    uint8_t scene;  /* an EndingScene: what the picture shows */
    uint8_t loaded; /* the first scene's art is in VRAM */
    uint8_t layers; /* $212C as the script last wrote it */
    uint8_t operand;
    uint8_t opening; /* the setup still runs: its loads need no waiting */
    uint8_t reload;  /* refreshes left of a load inside the sequence, for which the logic waits */
    uint8_t load_due;    /* that load has not started */
    uint8_t oam_dirty, palette_dirty, shown_brightness;
    uint8_t page_x, page_y;
    uint16_t page_text; /* the staff page this refresh, or 0 */
} EndingCanvas;

/* Per-frame loops: ARM code in the endings' IWRAM frame bank. */
#define ENDING_FAST __attribute__((section(".fast_ending"), target("arm"), noinline))

EndingCanvas *ending_canvas(void);
/* The rest of the scratch: the shown scene's state, then room to expand its packets. */
enum { ENDING_SCENE_BYTES = 240 * 160 + 256 - sizeof(EndingCanvas) };
void *ending_scene_memory(void);
/* The next part of an expanded packet straight into VRAM: the screen is black while a scene
   loads. Returns the part after it. */
const uint8_t *ending_load_part(const uint8_t *part, uint32_t address, unsigned bytes);

/* The staff pages' letters, right of the first SNES tile table. `room` holds them once. */
void ending_load_letters(uint32_t *room);
/* The SNES line at the picture's top for the sprites, and the SNES pixel at its corner for the
   staff pages: 224 lines do not fit, and neither belongs to a place in the background. */
typedef struct EndingView {
    int top, page_top, page_left;
} EndingView;
/* Fill the OAM copy: this refresh's staff page in the port's font, then the sprites of $0700
   without the source's own letters. `shape` goes into every sprite's first word. */
void ending_place_sprites(EndingCanvas *canvas, const uint8_t *low, const EndingView *view,
                          unsigned shape);
enum { ENDING_SEMI_TRANSPARENT = 0x400 };
/* $7E:A03D: a list of large sprites, each a tile, an attribute, x and y, at $15 and $17. With
   `skip_below` those under the picture are left out; the shooting stars patch that test away. */
void ending_sprite_list(uint8_t *low, unsigned list, int skip_below);
/* WIN0 from the HDMA list at $9070, the rectangle where sprites are opaque; WIN1 is cleared.
   Returns the line below it. */
int ending_opaque_window(uint32_t *registers, const uint8_t *low, int top);
/* Whether a task belongs to the world. The world's tasks still run once after the call that ends
   it; they only prepare a ground that is no longer shown. */
int ending_ground_task(unsigned address);

/* A Mode 7 plane under one matrix ($211B-$2120, $210D-$210E). */
typedef struct EndingPlane {
    int a, b, c, d;
    unsigned scroll_x, scroll_y, centre_x, centre_y;
} EndingPlane;
/* BG2's affine words for it; the GBA steps the lines itself. */
void ending_show_plane(EndingCanvas *canvas, const EndingPlane *plane, int top);
/* A 13-bit Mode 7 coordinate. */
static inline int16_t ending_signed13(unsigned value)
{
    return (int16_t)((int)(value & 0x1FFF) - (int)((value & 0x1000) << 1));
}

/* FF2D, the stars around "The End". */
int ending_stars_load(void);
int ending_stars_setup(EndingCanvas *canvas, uint8_t *low);
int ending_stars_hook(EndingCanvas *canvas, uint8_t *low, unsigned address);
void ending_stars_render(EndingCanvas *canvas, const uint8_t *low);

/* The world seen from above. */
enum { ENDING_WORLD_LOAD_STEPS = 3 };
/* One refresh's share of the art, by step. */
int ending_world_load(unsigned step);
/* $7E:8538 and $7E:870E: the colours and stars the logic starts from. */
int ending_world_setup(uint8_t *low, const CtRaceIo *io);
int ending_world_arrive(uint8_t *low, const CtRaceIo *io);
/* Script call $87CC or $8790. */
int ending_world_call(EndingCanvas *canvas, uint8_t *low, unsigned address, unsigned page);
int ending_world_hook(EndingCanvas *canvas, uint8_t *low, unsigned address, const CtRaceIo *io);
int ending_world_task(uint8_t *low, unsigned address, const CtRaceIo *io);
/* The second map, on the first refresh of its load. */
int ending_world_reload(void);
/* $7E:8930, the main thread's pass: the ship's size and heading. */
void ending_world_thread(uint8_t *low);
void ending_world_render(EndingCanvas *canvas, const uint8_t *low, int new_colours);

/* FF2A's night sky: the moon, then the moon over the clouds. */
int ending_sky_has_call(unsigned address);
int ending_sky_call(EndingCanvas *canvas, uint8_t *low, unsigned address);
int ending_sky_reload(void);
int ending_sky_hook(EndingCanvas *canvas, uint8_t *low, unsigned address);
void ending_sky_render(EndingCanvas *canvas, const uint8_t *low);
/* The balloons as the view `$A3` shows them ($7E:9CE2), through `room`. */
int ending_balloon_load(uint32_t *room, unsigned view);

/* The screens that follow the world: the stars, the planet, the staff list and "The End". */
/* Whether script call `address` belongs to them; ending_space_call takes it. */
int ending_space_has_call(unsigned address);
int ending_space_call(EndingCanvas *canvas, uint8_t *low, unsigned address);
/* The art of the last call, on the first refresh of its load. */
int ending_space_reload(void);
int ending_space_hook(EndingCanvas *canvas, uint8_t *low, unsigned address);
int ending_space_task(uint8_t *low, unsigned address);
/* $C3:0EFA's window from the four corners at $0360. */
void ending_space_window(const uint8_t *low);
void ending_space_render(EndingCanvas *canvas, const uint8_t *low);
#endif
