#include "nds_audio.h"
#include "audio.h"
#include <string.h>
uint32_t nds_audio_test_count, nds_audio_test_fail_line;
static CtNdsAudio test_state;
static int32_t test_mix[AUDIO_FRAME_SAMPLES * 2];
extern uint32_t nds_mix_voice_run(int32_t *, const int8_t *, uint32_t, uint32_t, unsigned, uint32_t,
                                  uint32_t, int, int);
#define CHECK(c)                                 \
    do {                                         \
        ++nds_audio_test_count;                  \
        if (!(c)) {                              \
            nds_audio_test_fail_line = __LINE__; \
            return 1;                            \
        }                                        \
    } while (0)

uint32_t nds_audio_run_tests(void)
{
    unsigned id, frame, i;
    nds_audio_test_count = nds_audio_test_fail_line = 0;
    {
        static const int8_t pcm[8] = {-128, -64, 0, 64, 127, 32, -32, -96};
        int32_t expected[64];
        for (unsigned looping = 0; looping < 2; looping++) {
            for (unsigned start = 0; start < 3; start++) {
                uint32_t pos = start ? start == 1 ? 7 * 4096 + 2048 : 8 * 4096 * 3 : 0;
                uint32_t cursor = pos, end = 8 * 4096, loop = looping ? 2 * 4096 : end;
                for (i = 0; i < 64; i++) {
                    expected[i] = test_mix[i] = 17;
                }
                for (i = 0; i < 32; i++) {
                    while (cursor >= end && loop < end) {
                        cursor -= end - loop;
                    }
                    if (cursor >= end) {
                        cursor = 0xffffffffu;
                        break;
                    }
                    unsigned p = cursor >> 12, next = p + 1;
                    if (next >= 8) {
                        next = loop < end ? loop >> 12 : p;
                    }
                    int sample = pcm[p] + (((pcm[next] - pcm[p]) * (int)(cursor & 4095)) >> 12);
                    expected[i * 2] += sample * 35;
                    expected[i * 2 + 1] += sample * 61;
                    cursor += 5376;
                }
                CHECK(nds_mix_voice_run(test_mix, pcm, pos, 5376, 32, end, loop, 35, 61) == cursor);
                for (i = 0; i < 64; i++) {
                    CHECK(test_mix[i] == expected[i]);
                }
            }
        }
    }
    CHECK(!nds_audio_has_song(91) && !nds_audio_has_song(96));
    for (id = 92; id <= 95; id++) {
        uint32_t energy = 0;
        nds_audio_start(&test_state, id, 0);
        CHECK(test_state.active && test_state.song->id == id);
        CHECK(test_state.volume == test_state.song->volume);
        for (frame = 0; frame < 3600; frame++) {
            memset(test_mix, 0, sizeof(test_mix));
            nds_audio_frame(&test_state, test_mix, AUDIO_FRAME_SAMPLES);
            CHECK(!test_state.fault);
            for (i = 0; i < AUDIO_FRAME_SAMPLES * 2; i++) {
                if (test_mix[i]) {
                    energy = 1;
                }
            }
        }
        CHECK(energy && test_state.notes > 10 && test_state.ticks > 100);
        nds_audio_stop(&test_state);
        CHECK(!test_state.active);
    }
    return 0;
}
