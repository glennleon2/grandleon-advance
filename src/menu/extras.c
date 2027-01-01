#include "extras.h"
#include "battle_data.h"
#include <string.h>
#include "audio.h"
#include "game.h"
#include "menu_sound.h"
#include "music.h"
#include "name_letters.h"
#include "settings.h"
#include "shop.h"
#include "extras_content_assets.h"

CtExtrasState g_extras;

enum {
    NO_SONG = 0xFF,
    BESTIARY_SONG = 81 /* "Battle 2" */
};

/* The DS order without the Art Gallery, which has no viewer. */
static const uint8_t home_sections[CT_EXTRAS_HOME_COUNT] = {
    CT_EXTRA_THEATER, CT_EXTRA_MUSIC,   CT_EXTRA_DOJO,    CT_EXTRA_BESTIARY,
    CT_EXTRA_ITEMS,   CT_EXTRA_ENDINGS, CT_EXTRA_TREASURE};

unsigned extras_home_section(unsigned row)
{
    return row < CT_EXTRAS_HOME_COUNT ? home_sections[row] : CT_EXTRA_COUNT;
}

static unsigned home_row(unsigned section)
{
    unsigned row = CT_EXTRAS_HOME_COUNT;
    while (row && home_sections[--row] != section) {}
    return row;
}

static const CtExtrasEntry atlas_eras[CT_EXTRAS_ERAS] = {
    {"Prehistory", "", 0}, {"Antiquity", "", 1},   {"Middle Ages", "", 2}, {"Present", "", 3},
    {"Future", "", 4},     {"End of Time", "", 5}, {"Black Omen", "", 6},  {"Bonus Areas", "", 7},
    {"1999 A.D.", "", 8}};

const CtExtraAtlasMap *extras_atlas_map(const CtExtrasState *s, unsigned slot)
{
    unsigned i;
    for (i = 0; i < ct_extras_atlas_count; i++) {
        if (ct_extras_atlas_maps[i].era == s->atlas_era) {
            if (!slot) {
                return ct_extras_atlas_maps + i;
            }
            --slot;
        }
    }
    return 0;
}

void extras_set_collection_flags(CtExtrasState *s, const uint8_t flags[CT_EXTRAS_COLLECTION_BYTES])
{
    unsigned i;
    for (i = 0; i < CT_EXTRAS_COLLECTION_BYTES; i++) {
        s->collection_flags[i] = flags[i];
    }
    ++s->revision;
}

void extras_set_view_flags(CtExtrasState *s, const uint8_t flags[CT_EXTRAS_VIEW_FLAGS_BYTES])
{
    unsigned i;
    for (i = 0; i < CT_EXTRAS_VIEW_FLAGS_BYTES; i++) {
        s->view_flags[i] = flags[i];
    }
    extras_refresh_view_flags(s->view_flags, s->collection_flags, s->music_flags);
    ++s->revision;
}

/* The DS's eight eras have a byte; 1999 A.D. has a bit of its own. */
static int era_discovered(const CtExtrasState *s, unsigned era)
{
    unsigned bit = era < 8 ? CT_EXTRAS_ERA_FLAGS * 8 + era : CT_EXTRAS_VISIT_ERA_BIT;

    return era < CT_EXTRAS_ERAS && (s->view_flags[bit >> 3] & (1u << (bit & 7))) != 0;
}

int extras_section_unlocked(const CtExtrasState *s, unsigned section)
{
    unsigned i, count;
    if (section == CT_EXTRA_TREASURE) {
        for (i = 0; i < CT_EXTRAS_ERAS; i++) {
            if (era_discovered(s, i)) {
                return 1;
            }
        }
        return 0;
    }
    if (section == CT_EXTRA_MUSIC) {
        for (i = 0; i < 69; i++) {
            if (extras_music_discovered(s, i)) {
                return 1;
            }
        }
        return 0;
    }
    CtExtrasState copy = *s;
    copy.root = (uint8_t)section;
    count = extras_entry_count(&copy);
    for (i = 0; i < count; i++) {
        if (extras_entry_discovered(&copy, i)) {
            return 1;
        }
    }
    return 0;
}

unsigned extras_entry_count(const CtExtrasState *s)
{
    if (s->root == CT_EXTRA_TREASURE) {
        unsigned i, n = 0;
        if (s->page != CT_EXTRAS_PAGE_ATLAS_LIST && s->page != CT_EXTRAS_PAGE_ATLAS_MAP) {
            return CT_EXTRAS_ERAS;
        }
        for (i = 0; i < ct_extras_atlas_count; i++) {
            n += ct_extras_atlas_maps[i].era == s->atlas_era;
        }
        return n;
    }
    return s->root == CT_EXTRA_BESTIARY  ? ct_extras_enemy_count
           : s->root == CT_EXTRA_ITEMS   ? ct_extras_item_count
           : s->root == CT_EXTRA_ENDINGS ? ct_extras_ending_count
           : s->root == CT_EXTRA_DOJO    ? ct_extras_dojo_count
           : s->root == CT_EXTRA_THEATER ? ct_extras_theater_count
                                         : 0;
}

const CtExtrasEntry *extras_entry(const CtExtrasState *s, unsigned slot)
{
    if (slot >= extras_entry_count(s)) {
        return 0;
    }
    if (s->root == CT_EXTRA_TREASURE) {
        if (s->page != CT_EXTRAS_PAGE_ATLAS_LIST && s->page != CT_EXTRAS_PAGE_ATLAS_MAP) {
            return atlas_eras + slot;
        }
        const CtExtraAtlasMap *map = extras_atlas_map(s, slot);
        return map ? &map->entry : 0;
    }
    return s->root == CT_EXTRA_BESTIARY  ? ct_extras_enemies + slot
           : s->root == CT_EXTRA_ITEMS   ? ct_extras_items + slot
           : s->root == CT_EXTRA_DOJO    ? ct_extras_dojo + slot
           : s->root == CT_EXTRA_THEATER ? ct_extras_theater + slot
                                         : ct_extras_endings + slot;
}

int extras_entry_discovered(const CtExtrasState *s, unsigned slot)
{
    const CtExtrasEntry *entry = extras_entry(s, slot);
    unsigned base, bits, index;
    if (!entry) {
        return 0;
    }
    if (s->root == CT_EXTRA_TREASURE) {
        index = (s->page == CT_EXTRAS_PAGE_ATLAS_LIST || s->page == CT_EXTRAS_PAGE_ATLAS_MAP)
                    ? s->atlas_era
                    : entry->discovery_index;
        return era_discovered(s, index);
    }
    if (s->root == CT_EXTRA_ART || s->root == CT_EXTRA_DOJO || s->root == CT_EXTRA_THEATER) {
        base = s->root == CT_EXTRA_ART ? 2 : s->root == CT_EXTRA_DOJO ? 6 : 0;
        bits = s->root == CT_EXTRA_ART ? 30 : s->root == CT_EXTRA_DOJO ? 116 : 10;
        index = entry->discovery_index;
        return index < bits && (s->view_flags[base + (index >> 3)] & (1u << (index & 7))) != 0;
    }
    base = s->root == CT_EXTRA_BESTIARY ? 0 : s->root == CT_EXTRA_ITEMS ? 48 : 92;
    bits = s->root == CT_EXTRA_BESTIARY ? 384 : s->root == CT_EXTRA_ITEMS ? 352 : 16;
    index = entry->discovery_index;
    return index < bits && (s->collection_flags[base + (index >> 3)] & (1u << (index & 7))) != 0;
}

const char *extras_list_title(const CtExtrasState *s)
{
    if (s->page == CT_EXTRAS_PAGE_ATLAS_LIST &&
        s->atlas_era < sizeof atlas_eras / sizeof *atlas_eras) {
        return atlas_eras[s->atlas_era].name;
    }
    return ct_extra_labels[s->root];
}

void extras_set_names(CtExtrasState *s, const char names[][CT_EXTRAS_NAME_BYTES])
{
    for (unsigned pc = 0; pc < CT_EXTRAS_NAMES; ++pc) {
        for (unsigned i = 0; i < CT_EXTRAS_NAME_BYTES; ++i) {
            s->names[pc][i] = i + 1 < CT_EXTRAS_NAME_BYTES ? names[pc][i] : 0;
        }
    }
    ++s->revision;
}

static int line_ends(char c)
{
    return !c || c == '\n' || c == '\f';
}

void extras_set_translation(CtExtrasState *s, unsigned gauge_options)
{
    s->snes_items = (gauge_options >> CT_SCRIPT_BIT) & 1;
    ++s->revision;
}

/* Copy a line with each DS item name replaced by its SNES name; returns its length. */
static unsigned snes_item_names(const char *line, char out[CT_EXTRAS_LINE_BYTES])
{
    unsigned n = 0;
    char before = ' ';

    while (*line && n + 1 < CT_EXTRAS_LINE_BYTES) {
        int word_start = *line >= 'A' && *line <= 'Z' && (unsigned char)before <= ' ';
        unsigned length = 0;
        const char *name = word_start ? shop_snes_name_at(line, &length) : 0;

        if (!name && (word_start || before == '(')) {
            name = shop_snes_sword_at(line, &length);
        }
        if (!name) {
            before = *line++;
            out[n++] = before;
            continue;
        }
        for (; *name && n + 1 < CT_EXTRAS_LINE_BYTES; ++name) {
            out[n++] = *name;
        }
        line += length;
        before = line[-1];
    }
    out[n] = 0;
    return n;
}

unsigned extras_expand(const CtExtrasState *s, const char *text, char out[CT_EXTRAS_LINE_BYTES])
{
    char line[CT_EXTRAS_LINE_BYTES];

    /* A music track may share an item's name. */
    if (!s->snes_items || s->root == CT_EXTRA_MUSIC) {
        return name_letters_expand(s->names, text, out, CT_EXTRAS_LINE_BYTES);
    }
    /* The Dojo indexes techs from zero, without the empty CC:15C4 row. */
    if (s->root == CT_EXTRA_DOJO) {
        for (unsigned i = 0; i < ct_extras_dojo_count; ++i) {
            if (text == ct_extras_dojo[i].name) {
                unsigned prefix = text[0] == 1 ? 2 : 0;
                memcpy(out, text, prefix);
                const char *name = ct_snes_tech_names[i + 1];
                return prefix + name_letters_expand(s->names, name ? name : ct_battle_tech_names[i + 1],
                                                    out + prefix, CT_EXTRAS_LINE_BYTES - prefix);
            }
        }
    }
    if (s->root == CT_EXTRA_BESTIARY) {
        for (unsigned i = 0; i < ct_extras_enemy_count; ++i) {
            const CtExtrasEntry *enemy = ct_extras_enemies + i;
            unsigned id = enemy->discovery_index;
            if (text == enemy->name && id < 256 && ct_snes_enemy_names[id] &&
                !strcmp(text, ct_battle_enemy_names[id])) {
                return name_letters_expand(s->names, ct_snes_enemy_names[id], out,
                                           CT_EXTRAS_LINE_BYTES);
            }
        }
    }
    (void)name_letters_expand(s->names, text, line, sizeof line);
    return snes_item_names(line, out);
}

/* The Dojo lists single, dual and triple techs in turn, from these rows. */
enum { TECH_KINDS = 3 };

static const uint8_t tech_kind_rows[TECH_KINDS + 1] = {0, 56, 101, 116};

static int tech_list(const CtExtrasState *s)
{
    return s->root == CT_EXTRA_DOJO && s->page == CT_EXTRAS_PAGE_LIST;
}

static unsigned tech_kind(unsigned row)
{
    unsigned kind = 0;
    while (kind + 1 < TECH_KINDS && row >= tech_kind_rows[kind + 1]) {
        ++kind;
    }
    return kind;
}

void extras_list_range(const CtExtrasState *s, unsigned *first, unsigned *end)
{
    *first = 0;
    *end = s->page == CT_EXTRAS_PAGE_HOME    ? (unsigned)CT_EXTRAS_HOME_COUNT
           : s->page == CT_EXTRAS_PAGE_MUSIC ? ct_music_box_track_count
                                             : extras_entry_count(s);
    if (s->root == CT_EXTRA_DOJO && s->page != CT_EXTRAS_PAGE_HOME) {
        unsigned kind = tech_kind(s->cursor);
        *first = tech_kind_rows[kind];
        *end = tech_kind_rows[kind + 1];
    }
}

unsigned extras_tech_users(const CtExtrasEntry *tech, uint8_t *users, unsigned limit)
{
    unsigned count = 0;
    /* A tech's page names each user in place of its name letter, ahead of the
       description. */
    for (const char *p = tech->details; *p && !(p[0] == '\n' && p[1] == '\n') && count < limit;
         ++p) {
        unsigned pc = (unsigned char)*p - (unsigned)CT_EXTRAS_NAME_FIRST;
        if (pc < CT_EXTRAS_NAMES) {
            users[count++] = (uint8_t)pc;
        }
    }
    return count;
}

/* The tabs of each section's detail pages, and of the Dojo's list; a page
   without any has one. */
enum { TAB_LIMIT = 3 };

static const char *const *page_tabs(const CtExtrasState *s)
{
    static const char *const none[TAB_LIMIT] = {0};
    static const char *const enemies[TAB_LIMIT] = {"Stats", "Places", "Techs"};
    static const char *const items[TAB_LIMIT] = {"Info", "Location"};
    static const char *const endings[TAB_LIMIT] = {"Timing", "Notes"};
    static const char *const techs[TAB_LIMIT] = {"Single", "Dual", "Triple"};
    if (s->page != CT_EXTRAS_PAGE_DETAIL) {
        return tech_list(s) ? techs : none;
    }
    switch (s->root) {
    case CT_EXTRA_BESTIARY:
        return enemies;
    case CT_EXTRA_ITEMS:
        return items;
    case CT_EXTRA_ENDINGS:
        return endings;
    default:
        return none;
    }
}

unsigned extras_tab_count(const CtExtrasState *s)
{
    const char *const *tabs = page_tabs(s);
    unsigned count = 0;
    while (count < TAB_LIMIT && tabs[count]) {
        ++count;
    }
    return count;
}

const char *extras_tab_label(const CtExtrasState *s, unsigned tab)
{
    return page_tabs(s)[tab];
}

unsigned extras_open_tab(const CtExtrasState *s)
{
    return tech_list(s) ? tech_kind(s->cursor) : s->tab;
}

int extras_page_pictured(const CtExtrasState *s)
{
    return s->root == CT_EXTRA_BESTIARY || s->root == CT_EXTRA_DOJO;
}

unsigned extras_page_rows(const CtExtrasState *s)
{
    enum { COLUMN_ROWS = 10, WIDE_ROWS = 8 };

    return extras_page_pictured(s) ? COLUMN_ROWS : WIDE_ROWS;
}

/* The first line of the open tab. */
static const char *page_text(const CtExtrasState *s, const CtExtrasEntry *e)
{
    const char *p = e->details;
    for (unsigned tab = s->tab; tab && *p; ++p) {
        tab -= *p == '\f';
    }
    return p;
}

unsigned extras_page_line_count(const CtExtrasState *s, const CtExtrasEntry *e)
{
    const char *p = page_text(s, e);
    unsigned count = 1;
    for (; *p && *p != '\f'; ++p) {
        count += *p == '\n';
    }
    return count;
}

int extras_page_line(const CtExtrasState *s, const CtExtrasEntry *e, unsigned line,
                     char out[CT_EXTRAS_LINE_BYTES])
{
    const char *p = page_text(s, e);
    for (; line; --line) {
        while (!line_ends(*p)) {
            ++p;
        }
        if (*p != '\n') {
            out[0] = 0;
            return 0;
        }
        ++p;
    }
    (void)extras_expand(s, p, out);
    return 1;
}

void extras_set_music_flags(CtExtrasState *s, const uint8_t flags[CT_EXTRAS_MUSIC_FLAGS_BYTES])
{
    unsigned i;
    for (i = 0; i < CT_EXTRAS_MUSIC_FLAGS_BYTES; i++) {
        s->music_flags[i] = flags[i];
    }
    ++s->revision;
}

int extras_music_discovered(const CtExtrasState *s, unsigned slot)
{
    unsigned index;
    if (slot >= ct_music_box_track_count) {
        return 0;
    }
    index = ct_music_box_tracks[slot].source_index;
    return index < CT_EXTRAS_MUSIC_FLAGS_BYTES * 8 &&
           (s->music_flags[index >> 3] & (1u << (index & 7))) != 0;
}

int extras_music_playable(unsigned slot)
{
    return slot < ct_music_box_track_count && ct_music_box_tracks[slot].gba_song >= 0 &&
           (ct_music_box_tracks[slot].gba_song < CT_MUSIC_SONG_COUNT ||
            (ct_music_box_tracks[slot].gba_song >= 92 && ct_music_box_tracks[slot].gba_song <= 95));
}

/* Native song bindings are unique. Keep their lookup across frames, but write
   the supplied collection on every call, including after loading or clearing it. */
enum { MUSIC_INDEX_NONE = 0xFF, MUSIC_SONG_LIMIT = 0xFF };

static uint8_t heard_song = MUSIC_SONG_LIMIT;
static uint8_t heard_index = MUSIC_INDEX_NONE;

void extras_register_song(uint8_t flags[CT_EXTRAS_MUSIC_FLAGS_BYTES], unsigned song)
{
    if (song > MUSIC_SONG_LIMIT) {
        return;
    }
    if (song != heard_song) {
        const CtMusicBoxTrack *track = ct_music_box_tracks;
        const CtMusicBoxTrack *end = track + ct_music_box_track_count;

        heard_song = (uint8_t)song;
        heard_index = MUSIC_INDEX_NONE;
        for (; track != end; ++track) {
            if (track->gba_song == (int)song &&
                track->source_index < CT_EXTRAS_MUSIC_FLAGS_BYTES * 8) {
                heard_index = (uint8_t)track->source_index;
                break;
            }
        }
    }
    if (heard_index != MUSIC_INDEX_NONE) {
        flags[heard_index >> 3] |= (uint8_t)(1u << (heard_index & 7));
    }
}

/* Return to the caller's music at its own level. A song the Bestiary saved
   resumes where it was, over the driver's sixteen-step fade. */
static void music_restore(CtExtrasState *s)
{
    enum { RESUME_FADE_STEPS = 16 };

    unsigned fade = 0;

    if (!s->audio_owned) {
        return;
    }
    audio_command(0xF1, 0, 0, 0);
    if (s->previous_song < CT_MUSIC_SONG_COUNT ||
        (s->previous_song >= 92 && s->previous_song <= 95)) {
        audio_command(0x10, s->previous_song, 0, 0);
        fade = RESUME_FADE_STEPS;
    }
    audio_command(0x81, (uint8_t)fade, s->previous_level, 0);
    s->audio_owned = 0;
    s->playing_slot = CT_EXTRAS_NO_TRACK;
}

/* Command $14 saves the playing song for music_restore, as a battle does.
   The driver holds one saved song; one a script already saved is left alone,
   and the interrupted song then starts over. */
static void bestiary_music_begin(CtExtrasState *s)
{
    int save = s->previous_song != NO_SONG && audio_saved_song() == NO_SONG;

    audio_command(save ? 0x14 : 0x10, BESTIARY_SONG, 0, 0);
    audio_command(0x81, 0, 0xFF, 0);
    s->audio_owned = 1;
    extras_register_song(s->music_flags, BESTIARY_SONG);
}

static void section_begin(CtExtrasState *s, unsigned section)
{
    s->root = (uint8_t)section;
    s->cursor = 0;
    s->scroll = 0;
    s->message = CT_EXTRAS_READY;
    s->page = (uint8_t)(section == CT_EXTRA_MUSIC ? CT_EXTRAS_PAGE_MUSIC
                        : extras_entry_count(s)   ? CT_EXTRAS_PAGE_LIST
                                                  : CT_EXTRAS_PAGE_UNAVAILABLE);
    s->detail_line = 0;
    s->atlas_era = 0xFF;
    if (section == CT_EXTRA_MUSIC) {
        audio_command(0xF1, 0, 0, 0);
        s->audio_owned = 1;
        s->playing_slot = CT_EXTRAS_NO_TRACK;
    } else if (section == CT_EXTRA_BESTIARY) {
        bestiary_music_begin(s);
    }
}

void extras_begin(CtExtrasState *s, unsigned entry_section, unsigned selected_slot)
{
    unsigned i;
    ++s->revision;
    s->cursor = s->scroll = 0;
    s->selected_slot = (uint16_t)(selected_slot < 3 ? selected_slot : 0);
    s->playing_slot = CT_EXTRAS_NO_TRACK;
    s->audio_owned = 0;
    /* Music fading to silence stops there, so it is not brought back. */
    s->previous_level = audio_music_level();
    s->previous_song = s->previous_level ? audio_song() : NO_SONG;
    s->message = CT_EXTRAS_READY;
    s->root = 0;
    s->movie = CT_EXTRAS_NO_MOVIE;
    s->snes_items = 0;
    s->direct_entry = (uint8_t)(entry_section < CT_EXTRA_COUNT);
    s->page = CT_EXTRAS_PAGE_HOME;
    for (i = 0; i < CT_EXTRAS_MUSIC_FLAGS_BYTES; i++) {
        s->music_flags[i] = 0;
    }
    for (i = 0; i < CT_EXTRAS_COLLECTION_BYTES; i++) {
        s->collection_flags[i] = 0;
    }
    for (i = 0; i < CT_EXTRAS_VIEW_FLAGS_BYTES; i++) {
        s->view_flags[i] = 0;
    }
    s->view_flags[0] = 1;
    if (s->direct_entry) {
        section_begin(s, entry_section);
    }
}

void extras_open_theater(CtExtrasState *s, unsigned cursor, unsigned scroll)
{
    section_begin(s, CT_EXTRA_THEATER);
    if (cursor < extras_entry_count(s) && scroll <= cursor &&
        cursor < scroll + CT_EXTRAS_VISIBLE_ROWS) {
        s->cursor = (uint16_t)cursor;
        s->scroll = (uint16_t)scroll;
    }
    ++s->revision;
}

/* Keep the row under the hand on the list's page, among the rows of its tab. */
static void list_follow(CtExtrasState *s)
{
    const unsigned rows = CT_EXTRAS_VISIBLE_ROWS;
    unsigned first, end;
    extras_list_range(s, &first, &end);
    if (end - first <= rows || s->scroll < first) {
        s->scroll = (uint16_t)first;
    } else if (s->scroll + rows > end) {
        s->scroll = (uint16_t)(end - rows);
    }
    if (s->cursor < s->scroll) {
        s->scroll = s->cursor;
    } else if (s->cursor >= s->scroll + rows) {
        s->scroll = (uint16_t)(s->cursor - rows + 1);
    }
}

/* Turn the list by a page, the hand keeping its place on it. A tab's list
   ends at its first and last rows. */
static void list_page(CtExtrasState *s, int forward)
{
    const unsigned rows = CT_EXTRAS_VISIBLE_ROWS;
    unsigned first, end;
    extras_list_range(s, &first, &end);
    if (forward) {
        s->cursor = (uint16_t)(s->cursor + rows < end ? s->cursor + rows : end - 1);
        s->scroll = (uint16_t)(s->scroll + rows);
    } else {
        s->cursor = (uint16_t)(s->cursor >= first + rows ? s->cursor - rows : first);
        s->scroll = (uint16_t)(s->scroll >= first + rows ? s->scroll - rows : first);
    }
    list_follow(s);
}

/* L and R turn a list's tabs where it has them, and its pages where it has
   none. Left and Right always turn its pages. */
static void list_turn(CtExtrasState *s, uint16_t pressed)
{
    unsigned tabs = extras_tab_count(s);
    int forward = (pressed & (GAME_KEY_R | GAME_KEY_RIGHT)) != 0;
    if (tabs > 1 && pressed & (GAME_KEY_L | GAME_KEY_R)) {
        s->cursor = tech_kind_rows[(extras_open_tab(s) + (forward ? 1 : tabs - 1)) % tabs];
        list_follow(s);
        s->scroll = s->cursor;
        return;
    }
    list_page(s, forward);
}

/* Open the next discovered entry at the same tab, `step` rows on; the list
   wraps, as it does under the hand. */
static void detail_turn(CtExtrasState *s, unsigned step)
{
    unsigned count = extras_entry_count(s);
    unsigned slot = s->cursor;
    do {
        slot = (slot + step) % count;
    } while (slot != s->cursor && !extras_entry_discovered(s, slot));
    if (slot != s->cursor) {
        s->cursor = (uint16_t)slot;
        s->detail_line = 0;
        list_follow(s);
        ++s->revision;
    }
}

/* A detail page: only L and R turn its tabs. Up and Down move the lines of a long
   page, and at its ends go to the entry before or after. */
static void detail_input(CtExtrasState *s, uint16_t pressed)
{
    const CtExtrasEntry *entry = extras_entry(s, s->cursor);
    unsigned tabs = extras_tab_count(s);
    uint8_t tab = s->tab;
    uint16_t line = s->detail_line;

    if (!entry) {
        return;
    }
    if (tabs > 1 && pressed & GAME_KEY_L) {
        s->tab = (uint8_t)((s->tab + tabs - 1) % tabs);
    } else if (tabs > 1 && pressed & GAME_KEY_R) {
        s->tab = (uint8_t)((s->tab + 1) % tabs);
    }
    if (tab != s->tab) {
        s->detail_line = 0;
    } else if (pressed & GAME_KEY_DOWN) {
        if (line + extras_page_rows(s) >= extras_page_line_count(s, entry)) {
            detail_turn(s, 1);
            return;
        }
        ++s->detail_line;
    } else if (pressed & GAME_KEY_UP) {
        if (!line) {
            detail_turn(s, extras_entry_count(s) - 1);
            return;
        }
        --s->detail_line;
    }
    /* A key that does nothing leaves the drawn page alone. */
    if (tab != s->tab || line != s->detail_line) {
        ++s->revision;
    }
}

/* The Music Box: A plays the track under the hand, or stops it. */
static void music_select(CtExtrasState *s)
{
    if (!extras_music_discovered(s, s->cursor)) {
        s->message = CT_EXTRAS_UNDISCOVERED;
        menu_sound_refused();
        return;
    }
    if (!extras_music_playable(s->cursor)) {
        s->message = CT_EXTRAS_UNMAPPED;
        menu_sound_refused();
        return;
    }
    audio_command(0xF1, 0, 0, 0);
    if (s->playing_slot == s->cursor) {
        s->playing_slot = CT_EXTRAS_NO_TRACK;
        s->message = CT_EXTRAS_STOPPED;
        return;
    }
    /* Full volume restores the field driver's fade state before playback. */
    audio_command(0x81, 0, 0xFF, 0);
    audio_command(0x10, (uint8_t)ct_music_box_tracks[s->cursor].gba_song, 0, 0);
    s->playing_slot = s->cursor;
    s->message = CT_EXTRAS_PLAYING;
}

uint16_t extras_repeating_keys(const CtExtrasState *s)
{
    enum { ROWS = GAME_KEY_UP | GAME_KEY_DOWN, PAGES = GAME_KEY_LEFT | GAME_KEY_RIGHT };

    const CtExtrasEntry *entry;
    unsigned keys = 0;

    if (s->page != CT_EXTRAS_PAGE_DETAIL) {
        return ROWS | PAGES;
    }
    entry = extras_entry(s, s->cursor);
    if (s->detail_line) {
        keys |= GAME_KEY_UP;
    }
    if (entry && s->detail_line + extras_page_rows(s) < extras_page_line_count(s, entry)) {
        keys |= GAME_KEY_DOWN;
    }
    return (uint16_t)keys;
}

/* Carry out a press on the open page. Returns 1 when leaving the Extras. */
static unsigned extras_press(CtExtrasState *s, uint16_t pressed)
{
    unsigned count = s->page == CT_EXTRAS_PAGE_HOME    ? CT_EXTRAS_HOME_COUNT
                     : s->page == CT_EXTRAS_PAGE_MUSIC ? ct_music_box_track_count
                                                       : extras_entry_count(s);
    if (pressed & GAME_KEY_B) {
        if (s->page == CT_EXTRAS_PAGE_ATLAS_MAP) {
            s->page = CT_EXTRAS_PAGE_ATLAS_LIST;
            ++s->revision;
            return 0;
        }
        if (s->page == CT_EXTRAS_PAGE_ATLAS_LIST) {
            s->page = CT_EXTRAS_PAGE_LIST;
            s->cursor = s->atlas_era;
            s->scroll = 0;
            s->atlas_era = 0xFF;
            ++s->revision;
            return 0;
        }
        if (s->page == CT_EXTRAS_PAGE_DETAIL) {
            s->page = CT_EXTRAS_PAGE_LIST;
            s->detail_line = 0;
            ++s->revision;
            return 0;
        }
        if (s->page == CT_EXTRAS_PAGE_HOME || s->direct_entry) {
            music_restore(s);
            ++s->revision;
            return 1;
        }
        music_restore(s);
        s->page = CT_EXTRAS_PAGE_HOME;
        s->cursor = (uint16_t)home_row(s->root);
        s->scroll = 0;
        s->message = CT_EXTRAS_READY;
        ++s->revision;
        return 0;
    }
    if (s->page == CT_EXTRAS_PAGE_UNAVAILABLE) {
        return 0;
    }
    if (s->page == CT_EXTRAS_PAGE_ATLAS_MAP) {
        const CtExtraAtlasMap *map = extras_atlas_map(s, s->cursor);
        if (map && map->point_count) {
            if (pressed & (GAME_KEY_DOWN | GAME_KEY_RIGHT | GAME_KEY_R)) {
                s->detail_line = (uint16_t)((s->detail_line + 1) % map->point_count);
            }
            if (pressed & (GAME_KEY_UP | GAME_KEY_LEFT | GAME_KEY_L)) {
                s->detail_line =
                    (uint16_t)(s->detail_line ? s->detail_line - 1 : map->point_count - 1);
            }
        }
        return 0;
    }
    if (s->page == CT_EXTRAS_PAGE_DETAIL) {
        detail_input(s, pressed);
        return 0;
    }
    if (count) {
        if (pressed & GAME_KEY_DOWN) {
            s->cursor = (uint16_t)((s->cursor + 1) % count);
        } else if (pressed & GAME_KEY_UP) {
            s->cursor = (uint16_t)(s->cursor ? s->cursor - 1u : count - 1u);
        } else if (s->page != CT_EXTRAS_PAGE_HOME &&
                   pressed & (GAME_KEY_LEFT | GAME_KEY_RIGHT | GAME_KEY_L | GAME_KEY_R)) {
            list_turn(s, pressed);
        }
        list_follow(s);
    }
    if (s->page == CT_EXTRAS_PAGE_HOME) {
        if (pressed & (GAME_KEY_A | GAME_KEY_START)) {
            if (extras_section_unlocked(s, extras_home_section(s->cursor))) {
                section_begin(s, extras_home_section(s->cursor));
            } else {
                s->message = CT_EXTRAS_UNDISCOVERED;
                menu_sound_refused();
            }
        }
    } else if (s->page == CT_EXTRAS_PAGE_LIST || s->page == CT_EXTRAS_PAGE_ATLAS_LIST) {
        if (pressed & (GAME_KEY_A | GAME_KEY_START)) {
            if (extras_entry_discovered(s, s->cursor)) {
                if (s->root == CT_EXTRA_THEATER) {
                    s->movie = (uint8_t)extras_entry(s, s->cursor)->discovery_index;
                } else if (s->root == CT_EXTRA_TREASURE) {
                    if (s->page == CT_EXTRAS_PAGE_ATLAS_LIST) {
                        s->page = CT_EXTRAS_PAGE_ATLAS_MAP;
                    } else {
                        s->page = CT_EXTRAS_PAGE_ATLAS_LIST;
                        s->atlas_era = (uint8_t)s->cursor;
                        s->cursor = s->scroll = 0;
                    }
                } else {
                    s->page = CT_EXTRAS_PAGE_DETAIL;
                }
                s->detail_line = 0;
                s->tab = 0;
            } else {
                s->message = CT_EXTRAS_UNDISCOVERED;
                menu_sound_refused();
            }
        }
    } else if (pressed & (GAME_KEY_A | GAME_KEY_START)) {
        music_select(s);
    }
    return 0;
}

unsigned extras_input(CtExtrasState *s, uint16_t pressed)
{
    uint16_t cursor = s->cursor, scroll = s->scroll, line = s->detail_line,
             playing = s->playing_slot;
    uint8_t page = s->page, root = s->root, message = s->message, tab = s->tab;
    uint32_t revision = s->revision;
    unsigned left;

    if (!pressed) {
        return 0;
    }
    menu_sound_begin();
    left = extras_press(s, pressed);
    /* A song that starts or stops is its own answer. */
    menu_sound_end(left || cursor != s->cursor || line != s->detail_line || page != s->page ||
                   root != s->root || tab != s->tab || s->movie != CT_EXTRAS_NO_MOVIE);
    /* A press that changes nothing leaves the drawn page alone. */
    if (s->revision == revision && (cursor != s->cursor || scroll != s->scroll ||
                                    line != s->detail_line || playing != s->playing_slot ||
                                    page != s->page || root != s->root || message != s->message)) {
        ++s->revision;
    }
    return left;
}
