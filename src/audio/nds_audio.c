/* Native Nitro sequencer for the four source DS-only Music Box programs.
   Format facts: NitroStudio2 sequence specification and ndspy Nitro layouts.
   Implementation is independent; source SSEQ events and converted source
   waveforms remain in ROM. No DS CPU or software renderer runs on the GBA. */
#include "nds_audio.h"
#include "audio.h"
#include <string.h>
#define IWRAM __attribute__((section(".iwram"), target("arm"), noinline))

enum { UPDATE_PHASE = (AUDIO_RATE * 65536u) / 192u, ENV_FLOOR = -723 * 128 };

int nds_audio_has_song(unsigned id)
{
    return id >= 92 && id <= 95;
}

void nds_audio_stop(CtNdsAudio *s)
{
    s->active = 0;
}

static void track_begin(CtNdsTrack *t, unsigned pc)
{
    memset(t, 0, sizeof(*t));
    t->active = 1;
    t->pc = (uint16_t)pc;
    t->volume = t->expression = 127;
    t->pan = 64;
    t->priority = 64;
    t->bend_range = 2;
    t->mod_speed = 16;
    t->note_wait = 1;
}

void nds_audio_start(CtNdsAudio *s, unsigned id, int mono)
{
    memset(s, 0, sizeof(*s));
    if (!nds_audio_has_song(id)) {
        return;
    }
    s->song = ct_nds_songs + (id - 92);
    s->tempo = 120;
    s->volume = s->song->volume;
    s->mono = (uint8_t)(mono != 0);
    s->active = 1;
    track_begin(s->tracks, 0);
}

static unsigned read8(CtNdsAudio *s, CtNdsTrack *t)
{
    if (t->pc >= s->song->length) {
        s->fault = 1;
        t->active = 0;
        return 0;
    }
    return s->song->data[t->pc++];
}

static unsigned read16(CtNdsAudio *s, CtNdsTrack *t)
{
    unsigned a = read8(s, t);
    return a | (read8(s, t) << 8);
}

static unsigned read24(CtNdsAudio *s, CtNdsTrack *t)
{
    unsigned a = read16(s, t);
    return a | (read8(s, t) << 16);
}

static unsigned vl(CtNdsAudio *s, CtNdsTrack *t)
{
    unsigned n = 0, i;
    for (i = 0; i < 4; i++) {
        unsigned b = read8(s, t);
        n = (n << 7) | (b & 127);
        if (!(b & 128)) {
            return n;
        }
    }
    s->fault = 2;
    return 0;
}

static void note(CtNdsAudio *s, unsigned track, unsigned key, unsigned velocity, unsigned duration)
{
    CtNdsTrack *t = s->tracks + track;
    CtNdsVoice *v = 0;
    unsigned i, zone;
    if (t->program >= s->song->programs_count || key > 127) {
        s->fault = 3;
        return;
    }
    zone = s->song->programs[t->program * 128 + key];
    if (zone == 0xffff) {
        return;
    }
    for (i = 0; i < 16; i++) {
        if (!s->voices[i].active) {
            v = s->voices + i;
            break;
        }
    }
    if (!v) {
        v = s->voices;
        for (i = 1; i < 16; i++) {
            if (s->voices[i].priority < v->priority ||
                (s->voices[i].priority == v->priority && s->voices[i].envelope < v->envelope)) {
                v = s->voices + i;
            }
        }
        if (t->priority < v->priority) {
            return;
        }
    }
    memset(v, 0, sizeof(*v));
    v->zone = ct_nds_zones + zone;
    v->active = 1;
    v->track = (uint8_t)track;
    v->key = (uint8_t)key;
    v->velocity = (uint8_t)velocity;
    v->duration = (uint16_t)duration;
    v->envelope = ENV_FLOOR;
    v->priority = t->priority;
    v->cached_pitch = -32768;
    ++s->notes;
}

static void sequence_tick(CtNdsAudio *s)
{
    unsigned i, j;
    ++s->ticks;
    for (i = 0; i < 16; i++) {
        if (s->voices[i].active && s->voices[i].stage != 3 && s->voices[i].duration) {
            if (!--s->voices[i].duration) {
                s->voices[i].stage = 3;
            }
        }
    }
    for (i = 0; i < 16; i++) {
        CtNdsTrack *t = s->tracks + i;
        unsigned budget = 1024;
        if (!t->active) {
            continue;
        }
        if (t->wait && --t->wait) {
            continue;
        }
        while (t->active && !t->wait && budget--) {
            unsigned op = read8(s, t), v;
            if (op < 128) {
                v = read8(s, t);
                j = vl(s, t);
                note(s, i, op, v, j);
                if (t->note_wait) {
                    t->wait = (uint16_t)j;
                }
                continue;
            }
            switch (op) {
            case 0x80:
                t->wait = (uint16_t)vl(s, t);
                break;
            case 0x81:
                t->program = (uint8_t)vl(s, t);
                break;
            case 0x93:
                v = read8(s, t);
                j = read24(s, t);
                if (v < 16) {
                    track_begin(s->tracks + v, j);
                } else {
                    s->fault = 4;
                }
                break;
            case 0x94:
                t->pc = (uint16_t)read24(s, t);
                break;
            case 0x95:
                v = read24(s, t);
                if (t->sp >= 8) {
                    s->fault = 5;
                    t->active = 0;
                } else {
                    t->returns[t->sp++] = t->pc;
                    t->pc = (uint16_t)v;
                }
                break;
            case 0xC0:
                t->pan = (uint8_t)read8(s, t);
                break;
            case 0xC1:
                t->volume = (uint8_t)read8(s, t);
                break;
            case 0xC4:
                t->bend = (int8_t)read8(s, t);
                break;
            case 0xC6:
                t->priority = (uint8_t)read8(s, t);
                break;
            case 0xC7:
                t->note_wait = (uint8_t)read8(s, t);
                break;
            case 0xCA:
                t->mod_depth = (uint8_t)read8(s, t);
                break;
            case 0xCB:
                t->mod_speed = (uint8_t)read8(s, t);
                break;
            case 0xCC:
                t->mod_type = (uint8_t)read8(s, t);
                break;
            case 0xD5:
                t->expression = (uint8_t)read8(s, t);
                break;
            case 0xE1:
                s->tempo = (uint16_t)read16(s, t);
                break;
            case 0xFD:
                if (!t->sp) {
                    t->active = 0;
                    s->fault = 6;
                } else {
                    t->pc = t->returns[--t->sp];
                }
                break;
            case 0xFE:
                (void)read16(s, t);
                break;
            case 0xFF:
                t->active = 0;
                break;
            default:
                t->active = 0;
                s->fault = 0x100 | op;
                break;
            }
            if (s->fault) {
                s->active = 0;
                return;
            }
        }
        if (!budget) {
            s->fault = 7;
            s->active = 0;
            return;
        }
    }
}

static __attribute__((target("arm"), noinline, optimize("O3"))) void update(CtNdsAudio *s)
{
    unsigned i;
    ++s->updates;
    s->tempo_acc = (uint16_t)(s->tempo_acc + s->tempo);
    while (s->tempo_acc >= 240) {
        s->tempo_acc -= 240;
        sequence_tick(s);
        if (!s->active) {
            return;
        }
    }
    for (i = 0; i < 16; i++) {
        s->tracks[i].mod_phase = (uint8_t)(s->tracks[i].mod_phase + s->tracks[i].mod_speed);
    }
    for (i = 0; i < 16; i++) {
        CtNdsVoice *v = s->voices + i;
        const CtNdsZone *z;
        CtNdsTrack *t;
        int pitch, octave, fraction, level, pan;
        uint32_t step, gain;
        unsigned mip = 0;
        if (!v->active) {
            continue;
        }
        z = v->zone;
        t = s->tracks + v->track;
        if (v->stage == 0) {
            v->envelope = (v->envelope * (int)z->attack_rate) / 256;
            if (v->envelope >= -1) {
                v->envelope = 0;
                v->stage = 1;
            }
        } else if (v->stage == 1) {
            int target = -(int)z->sustain_index * 128;
            v->envelope -= (int)z->decay_rate;
            if (v->envelope <= target) {
                v->envelope = target;
                v->stage = 2;
            }
        } else if (v->stage == 3) {
            v->envelope -= (int)z->release_rate;
            if (v->envelope <= ENV_FLOOR) {
                v->active = 0;
                continue;
            }
        }
        pitch = ((int)v->key - z->key) * 128 + t->bend * t->bend_range;
        if (t->mod_depth && !t->mod_type) {
            pitch += (ct_nds_sine[t->mod_phase >> 1] * t->mod_depth) / 127;
        }
        if (pitch != v->cached_pitch || !v->wave) {
            v->cached_pitch = (int16_t)pitch;
            octave = pitch / (12 * 128);
            fraction = pitch % (12 * 128);
            if (fraction < 0) {
                fraction += 12 * 128;
                --octave;
            }
            step = ct_nds_semitone[fraction / 128] +
                   ((ct_nds_semitone[fraction / 128 + 1] - ct_nds_semitone[fraction / 128]) *
                        (fraction & 127) >>
                    7);
            /* Exact reduction of factor*rate/(outputRate*16). The factor is in
               [65536,131072); its fixed quotient/remainder live in the source zone. */
            step = z->pitch_base +
                   (((step & 65535u) * z->rate + z->pitch_remainder) / (AUDIO_RATE * 16u));
            if (octave >= 0) {
                step <<= octave;
            } else {
                step >>= -octave;
            }
            step >>= 1; /* filtered half-rate base; source sample clock remains in zone */
            while (mip < 2 && step > 5120) {
                step >>= 1;
                ++mip;
            }
            if (v->wave && v->wave != ct_nds_waves[z->wave] + mip) {
                unsigned old = (unsigned)(v->wave - ct_nds_waves[z->wave]);
                if (mip > old) {
                    v->position >>= mip - old;
                } else {
                    v->position <<= old - mip;
                }
            }
            v->wave = ct_nds_waves[z->wave] + mip;
            v->step = step;
        }
        level = (-v->envelope) >> 7;
        if (level > 723) {
            level = 723;
        }
        gain = ct_nds_env_gain[level];
        gain = gain * v->velocity / 127;
        gain = gain * t->volume / 127;
        gain = gain * t->expression / 127;
        gain = gain * s->volume / 127;
        pan = s->mono ? 64 : (int)t->pan + (int)z->pan - 64;
        if (pan < 0) {
            pan = 0;
        }
        if (pan > 127) {
            pan = 127;
        }
        v->gain_l = (int16_t)((gain * (127 - pan)) >> 16);
        v->gain_r = (int16_t)((gain * pan) >> 16);
    }
}

extern uint32_t nds_mix_voice_run(int32_t *, const int8_t *, uint32_t, uint32_t, unsigned, uint32_t,
                                  uint32_t, int, int);

static void mix_voices(CtNdsAudio *s, int32_t *out, unsigned n)
{
    for (unsigned i = 0; i < 16; i++) {
        CtNdsVoice *v = s->voices + i;
        if (!v->active || !v->wave || !v->step) {
            continue;
        }
        if (!(v->gain_l | v->gain_r)) {
            uint32_t pos = v->position + v->step * n, end = v->wave->length << 12,
                     loop = v->wave->loop << 12;
            if (pos >= end) {
                if (loop >= end) {
                    v->active = 0;
                    continue;
                }
                pos = loop + (pos - loop) % (end - loop);
            }
            v->position = pos;
            continue;
        }
        uint32_t pos =
            nds_mix_voice_run(out, v->wave->pcm, v->position, v->step, n, v->wave->length << 12,
                              v->wave->loop << 12, v->gain_l, v->gain_r);
        if (pos == 0xffffffffu) {
            v->active = 0;
        } else {
            v->position = pos;
        }
    }
}

void nds_audio_frame(CtNdsAudio *s, int32_t *mix, unsigned samples)
{
    unsigned done = 0;
    while (done < samples && s->active) {
        unsigned run = samples - done, until;
        if (s->phase <= 0) {
            update(s);
            s->phase += (int32_t)UPDATE_PHASE;
            continue;
        }
        until = (unsigned)((s->phase + 65535) >> 16);
        if (run > until) {
            run = until;
        }
        mix_voices(s, mix + done * 2, run);
        done += run;
        s->phase -= (int32_t)(run << 16);
    }
}
