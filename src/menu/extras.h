#ifndef CTA_EXTRAS_H
#define CTA_EXTRAS_H
#include <stdint.h>
#include "extras_assets.h"
#include "extras_viewer_assets.h"
#include "extras_discovery.h"

enum {
    CT_EXTRAS_HOME = CT_EXTRA_COUNT,
    CT_EXTRAS_VISIBLE_ROWS = 8,
    CT_EXTRAS_NO_TRACK = 0xFFFF,
    CT_EXTRAS_NO_MOVIE = 0xFF
};

/* Port-owned collection bytes inside the existing serialized system span.
   These are not DS offsets and do not overlap the SNES bag or sheets. */
enum { CT_EXTRAS_MUSIC_FLAGS_OFFSET = 0x2FF0, CT_EXTRAS_MUSIC_FLAGS_BYTES = 9 };

enum {
    CT_EXTRAS_COLLECTION_OFFSET = 0x2F00,
    CT_EXTRAS_COLLECTION_BYTES = 94,
    CT_EXTRAS_ENEMY_FLAGS_OFFSET = 0,
    CT_EXTRAS_ITEM_FLAGS_OFFSET = 48,
    CT_EXTRAS_ENDING_FLAGS_OFFSET = 92
};

enum {
    CT_EXTRAS_PAGE_HOME,
    CT_EXTRAS_PAGE_MUSIC,
    CT_EXTRAS_PAGE_UNAVAILABLE,
    CT_EXTRAS_PAGE_LIST,
    CT_EXTRAS_PAGE_DETAIL,
    CT_EXTRAS_PAGE_ATLAS_LIST,
    CT_EXTRAS_PAGE_ATLAS_MAP
};

enum {
    CT_EXTRAS_READY,
    CT_EXTRAS_PLAYING,
    CT_EXTRAS_STOPPED,
    CT_EXTRAS_UNMAPPED,
    CT_EXTRAS_UNDISCOVERED
};

/* CT_EXTRAS_LINE_BYTES holds any laid-out line with its names expanded.
   CT_EXTRAS_NAME_BYTES is one entry of the event machine's name table. */
enum { CT_EXTRAS_LINE_BYTES = 48, CT_EXTRAS_NAME_BYTES = 8 };

typedef struct CtExtrasState {
    uint32_t revision;
    uint16_t cursor, scroll, selected_slot, playing_slot;
    uint8_t page, root, message, direct_entry, previous_song, previous_level, audio_owned;
    uint8_t music_flags[CT_EXTRAS_MUSIC_FLAGS_BYTES];
    uint8_t collection_flags[CT_EXTRAS_COLLECTION_BYTES];
    uint16_t detail_line;
    uint8_t view_flags[CT_EXTRAS_VIEW_FLAGS_BYTES];
    uint8_t atlas_era;
    uint8_t snes_items;
    uint8_t movie; /* the DS number of a movie to play now, or CT_EXTRAS_NO_MOVIE */
    uint8_t tab;   /* the open tab of a detail page; a list's follows its hand */
    char names[CT_EXTRAS_NAMES]
              [CT_EXTRAS_NAME_BYTES]; /* the file's names, the time machine's last */
} CtExtrasState;

extern CtExtrasState g_extras;

/* HOME opens the title's choices. A section opens directly and B exits
   to its caller. selected_slot identifies the chosen save; this module never
   reads DS state offsets from the port's unrelated SNES inventory/save data. */
void extras_begin(CtExtrasState *state, unsigned entry_section, unsigned selected_slot);
/* The directions that repeat while held: every one in a list, and in a detail
   page only those with more of the page to show. */
uint16_t extras_repeating_keys(const CtExtrasState *s);
/* Returns 1 only when leaving the entire modal. B wins over simultaneous A. */
unsigned extras_input(CtExtrasState *state, uint16_t pressed);

enum { CT_EXTRAS_HOME_COUNT = 7 };

unsigned extras_home_section(unsigned row);
/* From the home page, open the Theater list at a row, as after a movie. */
void extras_open_theater(CtExtrasState *state, unsigned cursor, unsigned scroll);
int extras_music_playable(unsigned slot);
/* Mark a song's Music Box titles as heard in a nine-byte collection. */
void extras_register_song(uint8_t flags[CT_EXTRAS_MUSIC_FLAGS_BYTES], unsigned song);
void extras_set_music_flags(CtExtrasState *state, const uint8_t flags[CT_EXTRAS_MUSIC_FLAGS_BYTES]);
int extras_music_discovered(const CtExtrasState *state, unsigned slot);
void extras_set_collection_flags(CtExtrasState *state,
                                 const uint8_t flags[CT_EXTRAS_COLLECTION_BYTES]);
void extras_set_view_flags(CtExtrasState *state, const uint8_t flags[CT_EXTRAS_VIEW_FLAGS_BYTES]);
int extras_section_unlocked(const CtExtrasState *state, unsigned section);
struct CtExtraAtlasMap;
const struct CtExtraAtlasMap *extras_atlas_map(const CtExtrasState *state, unsigned slot);
unsigned extras_entry_count(const CtExtrasState *state);
const CtExtrasEntry *extras_entry(const CtExtrasState *state, unsigned slot);
int extras_entry_discovered(const CtExtrasState *state, unsigned slot);
/* The heading of a list page: its section, or the era of an Atlas room list. */
const char *extras_list_title(const CtExtrasState *state);
/* The names that guide texts show in place of their name letters. */
void extras_set_names(CtExtrasState *state, const char names[][CT_EXTRAS_NAME_BYTES]);
/* Take the item names' translation from a file's gauge option byte ($2992). */
void extras_set_translation(CtExtrasState *state, unsigned gauge_options);
/* Copy text up to a line or page break with names expanded; returns its length. */
unsigned extras_expand(const CtExtrasState *state, const char *text,
                       char out[CT_EXTRAS_LINE_BYTES]);
/* The rows [first, end) that the open list shows as one: all of them, or the
   Dojo's single, dual or triple techs. */
void extras_list_range(const CtExtrasState *state, unsigned *first, unsigned *end);
/* The party members who use a tech, at most `limit`; returns how many. */
unsigned extras_tech_users(const CtExtrasEntry *tech, uint8_t *users, unsigned limit);
/* The tabs of the open page, the open one, and whether a detail page puts a
   picture beside a narrow column. */
unsigned extras_tab_count(const CtExtrasState *state);
unsigned extras_open_tab(const CtExtrasState *state);
const char *extras_tab_label(const CtExtrasState *state, unsigned tab);
int extras_page_pictured(const CtExtrasState *state);
/* The lines of the open tab, and how many the page shows at once. */
unsigned extras_page_rows(const CtExtrasState *state);
unsigned extras_page_line_count(const CtExtrasState *state, const CtExtrasEntry *entry);
int extras_page_line(const CtExtrasState *state, const CtExtrasEntry *entry, unsigned line,
                     char out[CT_EXTRAS_LINE_BYTES]);
#endif
