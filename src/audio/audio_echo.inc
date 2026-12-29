/* A delay slot spans more samples than any sequencer slice. */
static inline void echo_advance(unsigned samples)
{
    unsigned next = echo_pos + samples;
    if (next >= echo_len) {
        next -= echo_len;
    }
    echo_pos = (uint16_t)next;
}

static inline unsigned echo_before_wrap(unsigned samples)
{
    unsigned remaining = echo_len - echo_pos;
    return samples < remaining ? samples : remaining;
}

/* Only the first pass after a resize can encounter uninitialized slots.
   The CPU owns these writes while the video IRQ can use DMA3. */
static __attribute__((noinline)) void echo_initialize_span(unsigned samples)
{
    if (samples > echo_unwritten) {
        samples = echo_unwritten;
    }
    unsigned first = echo_before_wrap(samples);
    memset(echo_mem + echo_pos * ECHO_CHANNELS, 0, first * ECHO_CHANNELS * sizeof(echo_mem[0]));
    if (first < samples) {
        memset(echo_mem, 0, (samples - first) * ECHO_CHANNELS * sizeof(echo_mem[0]));
    }
    echo_unwritten -= (uint16_t)samples;
}

enum {
    ECHO_FIR_PASS = 0,
    ECHO_FIR_LOW_PASS = 1,
    ECHO_FIR_HIGH_PASS = 2,
    ECHO_FIR_HIGH_PASS_ALT = 3,
    ECHO_FIR_UNSET = 0xFF,
    ECHO_LINE_SCALE = 4,
    ECHO_FEEDBACK_SCALE = 128,
    ECHO_WET_SHIFT = 6,
    ECHO_LOW_PASS_SHIFT = 2,
    ECHO_HIGH_PASS_SHIFT = 1,
};

/* S-DSP echo over one slice: the delayed signal returns at EVOL/$40
   and feeds back at EFB/$80. The 8-tap FIR is approximated per set. */
static IWRAM HOT void echo_span(unsigned offset, unsigned samples, int32_t evol, int32_t efb)
{
    int32_t *mix_row = mix_buf + offset * ECHO_CHANNELS;
    int32_t *send = echo_send + offset * ECHO_CHANNELS;
    int16_t *line = echo_mem + echo_pos * ECHO_CHANNELS;
    int16_t *wrap = echo_mem + echo_len * ECHO_CHANNELS;
    unsigned fir = seq.fir;

    if (echo_unwritten) {
        echo_initialize_span(samples);
    }
    if (fir == ECHO_FIR_PASS || fir == ECHO_FIR_UNSET) {
        unsigned first = echo_before_wrap(samples);
        audio_echo_run(mix_row, send, line, first, evol, efb);
        if (first < samples) {
            audio_echo_run(mix_row + first * ECHO_CHANNELS, send + first * ECHO_CHANNELS, echo_mem,
                           samples - first, evol, efb);
        }
        echo_advance(samples);
        return;
    }

    int32_t low_left = echo_state[0], low_right = echo_state[1];
    int32_t last_left = echo_state[2], last_right = echo_state[3];
    for (unsigned i = 0; i < samples; ++i) {
        if (line == wrap) {
            line = echo_mem;
        }
        int32_t left = line[0] * ECHO_LINE_SCALE;
        int32_t right = line[1] * ECHO_LINE_SCALE;
        if (fir == ECHO_FIR_LOW_PASS) {
            low_left += (left - low_left) >> ECHO_LOW_PASS_SHIFT;
            low_right += (right - low_right) >> ECHO_LOW_PASS_SHIFT;
            left = low_left;
            right = low_right;
        } else if (fir == ECHO_FIR_HIGH_PASS || fir == ECHO_FIR_HIGH_PASS_ALT) {
            int32_t delta_left = (left - last_left) >> ECHO_HIGH_PASS_SHIFT;
            int32_t delta_right = (right - last_right) >> ECHO_HIGH_PASS_SHIFT;
            last_left = left;
            last_right = right;
            left = delta_left;
            right = delta_right;
        }
        /* Round feedback and the stored samples toward zero so the tail decays. */
        int32_t next_left = (send[0] + (left * efb) / ECHO_FEEDBACK_SCALE) / ECHO_LINE_SCALE;
        int32_t next_right = (send[1] + (right * efb) / ECHO_FEEDBACK_SCALE) / ECHO_LINE_SCALE;
        if ((uint32_t)(next_left - INT16_MIN) > UINT16_MAX) {
            next_left = next_left < 0 ? INT16_MIN : INT16_MAX;
        }
        if ((uint32_t)(next_right - INT16_MIN) > UINT16_MAX) {
            next_right = next_right < 0 ? INT16_MIN : INT16_MAX;
        }
        line[0] = (int16_t)next_left;
        line[1] = (int16_t)next_right;
        mix_row[0] += send[0] + ((left * evol) >> ECHO_WET_SHIFT);
        mix_row[1] += send[1] + ((right * evol) >> ECHO_WET_SHIFT);
        mix_row += ECHO_CHANNELS;
        send += ECHO_CHANNELS;
        line += ECHO_CHANNELS;
    }
    echo_advance(samples);
    echo_state[0] = low_left;
    echo_state[1] = low_right;
    echo_state[2] = last_left;
    echo_state[3] = last_right;
}

/* Reset the cursor and filter state. Delay slots are cleared on first use. */
static void echo_resize(uint8_t delay)
{
    echo_delay = delay;
    echo_next_delay = delay;
    echo_len =
        delay && delay != ECHO_DELAY_NONE ? (uint16_t)(delay * ECHO_UNIT + ECHO_FIR_LATENCY) : 0;
    echo_pos = 0;
    echo_stale = 0;
    echo_fade_left = 0;
    echo_dirty_left = 0;
    echo_unwritten = echo_len;
    memset(echo_state, 0, sizeof(echo_state));
}

/* The song that owns the line stops or is replaced: its echo fades (DIV-004).
   A second change during the fade keeps the gain already reached. */
static void echo_tail_fade(void)
{
    if (!echo_len) {
        return;
    }
    if (!echo_stale) {
        echo_fade_total = echo_len < ECHO_FADE_SAMPLES ? echo_len : ECHO_FADE_SAMPLES;
        echo_fade_left = echo_fade_total;
    }
    echo_stale = echo_len;
}

/* The next song's delay: applied now, or once the old echo has faded out. */
static void echo_request_delay(uint8_t delay)
{
    echo_next_delay = delay;
    if (delay == echo_delay) {
        return;
    }
    if (!echo_fade_left) {
        echo_resize(delay);
        return;
    }
    if (echo_fade_left > ECHO_RESIZE_FADE_SAMPLES) {
        /* Same gain now, silent within ECHO_RESIZE_FADE_SAMPLES. */
        echo_fade_total =
            (uint16_t)(((uint32_t)echo_fade_total * ECHO_RESIZE_FADE_SAMPLES) / echo_fade_left);
        echo_fade_left = ECHO_RESIZE_FADE_SAMPLES;
    }
}

static inline void echo_fade_advance(unsigned samples)
{
    if (echo_stale <= samples) {
        echo_stale = 0;
        echo_fade_left = 0;
    } else {
        echo_stale -= (uint16_t)samples;
        echo_fade_left = echo_fade_left > samples ? (uint16_t)(echo_fade_left - samples) : 0;
    }
}

typedef void EchoSpan(unsigned offset, unsigned samples, int32_t evol, int32_t efb);

/* EVOL and EFB apply from the tick that sets them, as S-DSP register writes do. */
static __attribute__((noinline)) void echo_slice(unsigned samples, EchoSpan *span)
{
    int32_t evol = (int8_t)(seq.evol >> 8);
    int32_t efb = (int8_t)(seq.efb >> 8);
    unsigned done = 0;

    if (seq.fir == ECHO_FIR_UNSET) {
        evol = 0;
        efb = 0;
    }
    while (done < samples) {
        unsigned run = samples - done;
        if (echo_stale) {
            int32_t gain = (int32_t)((echo_fade_left * ECHO_GAIN_ONE) / echo_fade_total);
            if (run > ECHO_FADE_CHUNK) {
                run = ECHO_FADE_CHUNK;
            }
            if (run > echo_stale) {
                run = echo_stale;
            }
            span(done, run, (evol * gain) / ECHO_GAIN_ONE, 0);
            echo_fade_advance(run);
        } else {
            span(done, run, evol, efb);
        }
        done += run;
    }
}

static void echo_record_writes(unsigned samples, unsigned signal)
{
    if (signal) {
        echo_dirty_left = echo_len;
    } else if (echo_dirty_left > samples) {
        echo_dirty_left -= (uint16_t)samples;
    } else {
        echo_dirty_left = (echo_state[0] | echo_state[1] | echo_state[2] | echo_state[3]) != 0;
    }
}

/* A pass-through tail needs no send row. The loop reports its written pairs
   so extending the zero run costs no second pass over EWRAM. */
static void echo_tail_span(unsigned offset, unsigned samples, int32_t evol, int32_t efb)
{
    if (echo_unwritten) {
        echo_initialize_span(samples);
    }

    int32_t *mix_row = mix_buf + offset * ECHO_CHANNELS;
    unsigned first = echo_before_wrap(samples);
    unsigned signal =
        audio_echo_tail_run(mix_row, echo_mem + echo_pos * ECHO_CHANNELS, first, evol, efb);
    if (first < samples) {
        signal |= audio_echo_tail_run(mix_row + first * ECHO_CHANNELS, echo_mem, samples - first,
                                      evol, efb);
    }
    echo_advance(samples);
    echo_record_writes(samples, signal);
}

static __attribute__((noinline)) void echo_without_send(unsigned samples)
{
    if (!echo_dirty_left) {
        echo_advance(samples);
        echo_fade_advance(samples);
        return;
    }

    if (seq.fir == ECHO_FIR_PASS || seq.fir == ECHO_FIR_UNSET) {
        echo_slice(samples, echo_tail_span);
        return;
    }
    /* A filtered span with feedback can write new signal from its history.
       A span covered by the fade or zero feedback guarantees zero writes. */
    unsigned writes_zero = echo_stale >= samples || (seq.efb >> 8) == 0;
    audio_mix_clear(echo_send, samples);
    echo_slice(samples, echo_span);
    echo_record_writes(samples, !writes_zero);
}

/* A delay requested during the old echo's fade takes effect at the end of
   the frame in which the fade finished. */
static void echo_frame_end(void)
{
    if (echo_len && !echo_fade_left && echo_next_delay != echo_delay) {
        echo_resize(echo_next_delay);
    }
}

/* A new song silences every voice at once ($0BE6). Wherever the waves were cut, the output
   would jump, which is a click. The difference between the last sample played and the first
   one of the new song is added to the start of the song and dies away. */
enum { JOIN_SAMPLES = 64 };

static struct {
    int32_t left, right; /* the last output, then the difference that is left */
    uint8_t samples;     /* still to join */
} join;

static void join_begin(void)
{
    unsigned shift = opening.pages >> opening.last & 1 ? HALF_SHIFT : FULL_SHIFT;

    join.left = page_left(opening.last)[AUDIO_FRAME_SAMPLES - 1] * (1 << shift);
    join.right = page_right(opening.last)[AUDIO_FRAME_SAMPLES - 1] * (1 << shift);
    join.samples = JOIN_SAMPLES;
}

/* ROM: once a song. */
static __attribute__((noinline)) void join_slice(unsigned samples)
{
    int32_t *row = mix_buf;

    if (join.samples == JOIN_SAMPLES) {
        join.left -= row[0];
        join.right -= row[1];
    }
    if (samples > join.samples) {
        samples = join.samples;
    }
    while (samples--) {
        row[0] += join.left * join.samples / JOIN_SAMPLES;
        row[1] += join.right * join.samples / JOIN_SAMPLES;
        row += ECHO_CHANNELS;
        --join.samples;
    }
}

/* Apply echo to the mixed slice and convert it into the DMA page. */
static IWRAM HOT uint32_t finish(int8_t *left, int8_t *right, unsigned samples, unsigned has_send)
{
    if (echo_len) {
        if (has_send) {
            echo_dirty_left = echo_len;
            if (!echo_stale && seq.fir != ECHO_FIR_UNSET) {
                echo_span(0, samples, (int8_t)(seq.evol >> 8), (int8_t)(seq.efb >> 8));
            } else {
                echo_slice(samples, echo_span);
            }
        } else if (!echo_dirty_left && !echo_stale) {
            echo_advance(samples);
        } else {
            echo_without_send(samples);
        }
    }
    if (join.samples) {
        join_slice(samples);
    }
    unsigned clipped = audio_finish_run(mix_buf, left, right, samples, soft_clip, opening.shift);
    if (clipped && opening.shift != FULL_SHIFT) {
        return opening_ends(left, right, samples);
    }
    return clipped;
}
