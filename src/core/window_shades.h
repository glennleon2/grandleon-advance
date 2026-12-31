/* The dialogue windows' colours, written while the screen is drawn.
 *
 * A window shades from light to dark over its whole height, in more colours than its two
 * OBJ palettes hold. A line needs seven at most, so entries that the current line does not
 * use take the colours of the next ones (tools/window_shades.py plans which). The writes
 * run from the VCount interrupt, which platform.c shares with its rasters.
 */
#ifndef CT_WINDOW_SHADES_H
#define CT_WINDOW_SHADES_H
#include <stdint.h>

enum {
    CT_WINDOW_PALETTE = 14, /* The OBJ palette of the upper rows; the next has the lower ones. */
    CT_WINDOW_SHADE_PALETTES = 32,
    CT_WINDOW_SHADE_WRITES = 54,
    CT_WINDOW_SHADE_COLOURS = CT_WINDOW_SHADE_PALETTES + CT_WINDOW_SHADE_WRITES,
    CT_WINDOW_SHADE_END = 0xff,
    CT_WINDOW_SHADES_SHOWN = 2,
    CT_WINDOW_SHADE_PAGES = 2,
    WINDOW_SHADES_NO_LINE = 0xff
};

/* The palettes of a window's first line, then one colour for each write. A write is made
 * while the window's line `lines` is drawn, to entry `entries` of the two palettes.
 */
typedef struct CtWindowShades {
    uint16_t colours[CT_WINDOW_SHADE_COLOURS];
    uint8_t lines[CT_WINDOW_SHADE_WRITES + 1];
    uint8_t entries[CT_WINDOW_SHADE_WRITES];
} CtWindowShades;

/* A window on screen: its plan, the plan's colours (the plan's own or a faded copy), and
 * the line its top is at.
 */
typedef struct WindowShades {
    const CtWindowShades *plan;
    const uint16_t *colours;
    int16_t top;
} WindowShades;

/* Show a window's shades with the next presented frame only. */
void window_shades_publish(const CtWindowShades *plan, int top);
/* The windows published for the next frame, highest first, and their number. */
WindowShades *window_shades_published(unsigned *count);
/* The faded-colour page writable until the next presentation latch. */
unsigned window_shades_pending_page(void);
/* VBlank: the published windows replace the shown ones; none are published then. */
void window_shades_latch(void);
/* Every VBlank: the first window's palettes. Returns the line of the next write. */
unsigned window_shades_restart(void);
/* The VCount interrupt at `line`: every write due by then. Returns the line of the next,
 * or WINDOW_SHADES_NO_LINE.
 */
unsigned window_shades_line(unsigned line);
/* Forget all windows, as the screen is blanked. */
void window_shades_clear(void);
#endif
