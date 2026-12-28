#include "extras_discovery.h"
#include "extras_viewer_assets.h"
#include "visit_rooms.h"
#include "battle_data.h"

static int bit(const uint8_t *p, unsigned n)
{
    return (p[n >> 3] >> (n & 7)) & 1;
}

static void mark(uint8_t *p, unsigned n)
{
    p[n >> 3] |= (uint8_t)(1u << (n & 7));
}

static unsigned count(const uint8_t *p, unsigned n)
{
    unsigned i, total = 0;
    for (i = 0; i < n; i++) {
        total += (unsigned)bit(p, i);
    }
    return total;
}

/* The movies are shown only in the Theater, so a story movie is discovered once
   the story counter has passed the scene it illustrates. */
static void discover_story_movies(uint8_t *view, unsigned story)
{
    enum { FIRST_STORY_MOVIE = 3 };

    static const uint8_t passed[] = {
        60,  /* Robo repaired in Proto Dome */
        117, /* Ayla met in the Mystic Mountains */
        135, /* Frog opens the way to the Fiendlord's Keep */
        141, /* after the fight with Magus */
        142, /* the Dactyls carry the party to the Tyrano Lair */
        174, /* the Epoch flown from Keeper's Dome */
        205  /* after the Ocean Palace */
    };
    for (unsigned i = 0; i < sizeof(passed); i++) {
        if (story >= passed[i]) {
            mark(view, FIRST_STORY_MOVIE + i);
        }
    }
}

/* A file that has seen an ending has been through the whole story. The DS adds
   a movie to two endings: Beyond Time and Dream's Epilogue. */
static void discover_ending_movies(uint8_t *view, const uint8_t *endings)
{
    enum { ENDINGS = 13, BEYOND_TIME = 0, DREAMS_EPILOGUE = 12, WHOLE_STORY = 255 };

    if (count(endings, ENDINGS)) {
        discover_story_movies(view, WHOLE_STORY);
    }
    if (bit(endings, BEYOND_TIME)) {
        mark(view, 1);
    }
    if (bit(endings, DREAMS_EPILOGUE)) {
        mark(view, 2);
    }
}

void extras_refresh_view_flags(uint8_t *v, const uint8_t *c, const uint8_t *music)
{
    const uint8_t *items = c + 48;
    uint8_t *art = v + 2;
    unsigned n = 0, i;
    /* Movie0 is the title opening; its native grant is unconditional. */
    mark(v, 0);
    discover_ending_movies(v, c + 92);
    if (bit(c, 154) && bit(c, 188)) {
        v[21] |= 1;
    }
    if (bit(c, 250) || bit(art, 6)) {
        v[21] |= 2;
    }
    if (bit(c, 168) && bit(c, 58) && bit(c, 189) && bit(items, 66)) {
        v[21] |= 4;
    }
    if (bit(items, 85) && bit(items, 222)) {
        v[21] |= 8;
    }
    if (bit(c, 190) && bit(items, 238)) {
        v[21] |= 16;
    }
    if (bit(c, 239)) {
        v[21] |= 32;
    }
    if (bit(c, 176)) {
        v[21] |= 64;
    }
    if (bit(c, 296)) {
        v[21] |= 128;
    }
    for (i = 0; i < ct_visit_enemy_count; i++) {
        if (bit(c, ct_visit_enemies[i].record)) {
            mark(v, CT_EXTRAS_VISIT_ERA_BIT);
        }
    }
    for (i = 0; i < ct_extras_enemy_count; i++) {
        n += (unsigned)bit(c, ct_extras_enemies[i].discovery_index);
    }
    if (n * 100 >= ct_extras_enemy_count * 30 && bit(v, 4)) {
        mark(art, 8);
    }
    if (n * 100 >= ct_extras_enemy_count * 60) {
        mark(art, 12);
    }
    n = count(v + 6, 116);
    if (n * 100 >= 116 * 30) {
        mark(art, 9);
    }
    if (n * 100 >= 116 * 60) {
        mark(art, 13);
    }
    n = count(music, 69);
    if (n * 100 >= 69 * 30) {
        mark(art, 7);
    }
    if (n * 100 >= 69 * 60) {
        mark(art, 11);
    }
    n = count(items, 347);
    if (n * 100 >= 347 * 30 && bit(v, 7)) {
        mark(art, 10);
    }
    if (n * 100 >= 347 * 60 && bit(v, 8)) {
        mark(art, 14);
    }
}

void extras_collect_snapshot(uint8_t *v, const uint8_t *learned, const uint8_t *roster,
                             const uint8_t *collection, const uint8_t *music, unsigned story)
{
    unsigned pc, i, j;
    discover_story_movies(v, story);
    for (i = 0; i < 9; i++) {
        pc = roster[i];
        if (pc < 7) {
            mark(v + 2, pc);
        }
    }
    for (pc = 0; pc < 7; pc++) {
        if (bit(v + 2, pc)) {
            for (i = 0; i < 8; i++) {
                if (learned[pc] & (0x80u >> i)) {
                    mark(v + 6, pc * 8 + i);
                }
            }
        }
    }
    /* Original C1:F258's per-combination byte layout is separate from
       the contiguous single-tech masks; use its actual source records. */
    for (j = 0; j < 64; j++) {
        const uint8_t *r = ct_battle_bank_cc + 0x2778 + j * 5;
        if (r[0] == 0xFF) {
            break;
        }
        if (r[1] == 0xFF) {
            continue;
        }
        for (i = 0; i < r[2] && i < 8; i++) {
            unsigned tech = r[1] + i;
            if (tech && tech <= 116 && (learned[7 + j] & (0x80u >> i))) {
                mark(v + 6, tech - 1);
            }
        }
    }
    extras_refresh_view_flags(v, collection, music);
}

void extras_collect_views(uint8_t *s, unsigned story)
{
    extras_collect_snapshot(s + CT_EXTRAS_VIEW_FLAGS_OFFSET, s + 0x2837, s + 0x2980, s + 0x2F00,
                            s + 0x2FF0, story);
}
