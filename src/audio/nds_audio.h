#ifndef CTA_NDS_AUDIO_H
#define CTA_NDS_AUDIO_H
#include <stdint.h>

typedef struct {
    const int8_t *pcm;
    uint32_t length, loop;
} CtNdsWave;

typedef struct {
    uint16_t wave, rate;
    uint8_t key, pan;
    uint16_t attack_rate, decay_rate, release_rate, sustain_index, pitch_base;
    uint32_t pitch_remainder;
} CtNdsZone;

typedef struct {
    const uint8_t *data;
    const uint16_t *programs;
    uint16_t length;
    uint8_t programs_count, id, volume;
} CtNdsSong;

typedef struct {
    uint16_t pc, wait, returns[8];
    uint8_t active, sp, program, volume, pan, expression, priority, note_wait;
    int8_t bend;
    uint8_t bend_range, mod_depth, mod_speed, mod_phase, mod_type;
} CtNdsTrack;

typedef struct {
    const CtNdsWave *wave;
    const CtNdsZone *zone;
    uint32_t position, step;
    int32_t envelope;
    uint16_t duration;
    int16_t gain_l, gain_r;
    uint8_t active, track, key, velocity, stage, priority;
    int16_t cached_pitch;
} CtNdsVoice;

typedef struct {
    const CtNdsSong *song;
    CtNdsTrack tracks[16];
    CtNdsVoice voices[16];
    int32_t phase;
    uint32_t updates, ticks, notes, fault;
    uint16_t tempo, tempo_acc;
    uint8_t active, volume, mono;
} CtNdsAudio;

extern const CtNdsWave ct_nds_waves[][3];
extern const CtNdsZone ct_nds_zones[];
extern const CtNdsSong ct_nds_songs[4];
extern const uint16_t ct_nds_env_gain[724];
extern const uint32_t ct_nds_semitone[13];
extern const int8_t ct_nds_sine[128];
int nds_audio_has_song(unsigned id);
void nds_audio_start(CtNdsAudio *s, unsigned id, int mono);
void nds_audio_stop(CtNdsAudio *s);
void nds_audio_frame(CtNdsAudio *s, int32_t *mix, unsigned samples);
#endif
