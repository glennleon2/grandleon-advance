#ifndef CTA_EXTRAS_ASSETS_H
#define CTA_EXTRAS_ASSETS_H
#include <stdint.h>

enum {
    CT_EXTRA_THEATER,
    CT_EXTRA_ART,
    CT_EXTRA_MUSIC,
    CT_EXTRA_DOJO,
    CT_EXTRA_BESTIARY,
    CT_EXTRA_ITEMS,
    CT_EXTRA_ENDINGS,
    CT_EXTRA_TREASURE,
    CT_EXTRA_COUNT
};

typedef struct CtMusicBoxTrack {
    const char *name;
    uint16_t source_index;
    int16_t gba_song;
} CtMusicBoxTrack;

extern const char *const ct_extra_labels[CT_EXTRA_COUNT];
extern const CtMusicBoxTrack ct_music_box_tracks[];
extern const unsigned ct_music_box_track_count;
#endif
