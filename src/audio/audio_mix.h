#ifndef CTA_AUDIO_MIX_H
#define CTA_AUDIO_MIX_H

#include <stdint.h>

struct Voice;

typedef struct AudioModRun {
    const void *pcm;
    uint32_t pos, end, step;
    int32_t gain_l, gain_r, mod_gain;
    uint32_t step_max, loop;
} AudioModRun;

/* Advance a plain voice and initialize the stereo row when first is set. */
void audio_mix_voice(struct Voice *voice, int32_t *mix, unsigned samples, unsigned first);

/* Zero samples interleaved stereo pairs in a slice buffer. */
void audio_mix_clear(int32_t *mix, unsigned samples);

/* Mix pitch-modulated samples, wrapping at the loop, and return the number mixed: fewer
   than asked only when a wave without a loop ends. */
unsigned audio_mix_mod_run(int32_t *mix, unsigned samples, const int16_t *in, int16_t *out,
                           AudioModRun *run);

/* Mix pitch-modulated samples without interpolation and return the number mixed. */
unsigned audio_mix_mod_run_nearest(int32_t *mix, unsigned samples, const int16_t *in, int16_t *out,
                                   AudioModRun *run);

/* Apply pass-through FIR echo over stereo samples that fit before the line wraps. */
void audio_echo_run(int32_t *mix, int32_t *send, int16_t *line, unsigned samples, int32_t evol,
                    int32_t efb);

/* Process a contiguous zero-send echo span and report whether it wrote nonzero samples. */
unsigned audio_echo_tail_run(int32_t *mix, int16_t *line, unsigned samples, int32_t evol,
                             int32_t efb);

/* Convert the stereo accumulators to DirectSound bytes, `shift` bits down, and return the
   clip count. */
unsigned audio_finish_run(int32_t *mix, int8_t *left, int8_t *right, unsigned samples,
                          const uint8_t *soft, unsigned shift);

/* Round and soft-clip stereo accumulator samples into the DirectSound byte pages. */
unsigned audio_quantize_run(int32_t *mix, int8_t *left, int8_t *right, unsigned samples,
                            const uint8_t *soft, unsigned shift);

#endif
