/* Native GBA music runtime.
 *
 * The sequencer interprets the original Chrono Trigger song bytecode (events
 * $C4-$FF, notes/ties/rests below $C4) with the original driver's arithmetic:
 * tempo accumulator, note lengths, look-ahead ties, loops, slides, vibrato,
 * tremolo, pan sweep and fades. Semantics follow BelthasarProject's
 * reverse-engineered driver (src/sound/driver.c and disasm/notes/audio_*.md at
 * commit 9dcdf62, MIT). Sound effects run the same bytecode from the
 * driver's two effect sets on voices 4-7, borrowing them from the music as
 * the original does, including S-DSP pitch modulation. The S-DSP echo is
 * modelled with its delay, feedback, wet level and per-voice send, its 8-tap
 * FIR approximated by one pole; see docs/audio.md.
 *
 * Every voice plays the original sample, converted to 8 bits. Everything
 * runs from the VBlank interrupt (src/core/irq.s): the ARM mixer in IWRAM sums eight
 * voices into DirectSound A (left) and B (right), one 224-sample frame per
 * VBlank, so music keeps real time even when a game frame is late.
 */
#include "audio.h"
#include "audio_mix.h"
#include "dream_routes.h"
#include "music.h"
#include "nds_audio.h"
#include "platform.h"
#include <stddef.h>
#include <string.h>
#ifndef CT_MUSIC_NEAREST_SAMPLE_BYTES
#error "Regenerate music assets with tools/extract_music.py"
#endif
/* Config Mono ($2990 bit 3): every voice centred (voice_update). */
static uint8_t audio_mono;

void audio_set_mono(int mono)
{
    audio_mono = (uint8_t)(mono != 0);
}

/* noinline: an inlined copy would run as Thumb from cartridge ROM. */
#define IWRAM      __attribute__((section(".iwram"), target("arm"), noinline))
#define IWRAM_DATA __attribute__((section(".iwram.data"), aligned(4)))

enum { TICK_SAMPLES_Q16 = 4603218, MIX_SLICE_MAX = (TICK_SAMPLES_Q16 + 0xFFFF) >> 16 };

/* The soft curve handles rare peaks after the mixer's fixed 2x output gain. */
static uint8_t soft_clip[417]; /* EWRAM: read only on rare peaks */

enum { ENV_ATTACK, ENV_DECAY, ENV_SUSTAIN, ENV_RELEASE };

volatile uint32_t g_audio_debug[24];

/* Per-voice flags; music and effects each keep one set, indexed by voice bit. */
typedef struct Keys {
    uint8_t keyed, tie, slur, sluron, roll, noise, eon, pmon, kon, koff;
} Keys;

typedef struct Track {
    const uint8_t *data; /* song sequence, or an effect set */
    uint16_t length;
    uint8_t sfx; /* effect track: original x >= $10 */
    uint16_t ptr, loop_ptr[4];
    uint8_t cnt, loop_sp, loop_left[4], loop_count[4];
    uint8_t octave, transpose, fine, instr, note, expr;
    uint16_t tune, adsr;
    uint16_t vol, vol_step, pan, pan_step;
    uint8_t vol_n, pan_n;
    uint16_t pitch;
    uint8_t pitch_lo;
    uint8_t pslide_n, pslide_semis;
    uint32_t pslide; /* 24-bit signed step */
    uint8_t vib_delay, vib_delay_n, vib_rate, vib_rate_n, vib_depth, phase;
    uint16_t vib_step, vib_cur, vib_acc, vib_ofs, vib_scale;
    uint8_t trem_delay, trem_delay_n, trem_rate, trem_rate_n, trem_depth;
    uint16_t trem_step, trem_cur, trem_acc;
    uint8_t sweep, sweep_rate, sweep_rate_n;
    uint16_t sweep_step, sweep_acc;
    uint8_t out_l, out_r;
    uint16_t out_pitch;
} Track;

typedef struct Voice {
    const void *pcm;
    uint32_t pos, step, end, loop; /* Q14 sample positions */
    int32_t gain_l, gain_r;
    const CtMusicZone *zone;
    uint16_t snes_env, snes_count, adsr;
    uint16_t ramp_from; /* snes_env when this tick began */
    int32_t
        mod_gain; /* output after envelope, before volume (Q15 scale): pitch modulation source */
    uint8_t sstage, active, noise, level_l, level_r, interp; /* sstage: the S-DSP ADSR stage */
    uint8_t ramping; /* RAMP_*: the level moves audibly during this tick */
} Voice;

static struct {
    const CtMusicSong *song;
    Keys k;
    uint8_t id, playing, perc;
    uint16_t tempo, tempo_step;
    uint8_t tempo_acc, tempo_n;
    uint8_t volume, fade_n, fade_div, cond, cond_max, noise_clock, ended, marker;
    uint16_t fade, fade_step;
    uint8_t slots[16];
    int32_t tick_phase;
    uint32_t ticks;
    /* S-DSP echo: wet level and feedback (8.8, high byte signed), FIR set
       (0xFF = never set: coefficients zero, echo silent). */
    uint8_t evol_n, efb_n, fir;
    uint16_t evol, evol_step, efb, efb_step;
} seq;

/* Sound effects ($18 on voices 7-6, $19 on voices 5-4). `voices` is the
   driver's $86: voices an effect owns, where the music stays silent. */
static struct {
    Keys k;
    const uint8_t *set;
    uint8_t voices, acc, noise_clock, pitch;
    uint16_t fade[2], fade_step[2];
    uint8_t fade_n[2]; /* [0] voices 7-6, [1] voices 5-4 */
} fx;

enum {
    SFX_TRACK = AUDIO_TRACKS,
    ALL_TRACKS = AUDIO_TRACKS * 2
}; /* effect track for voice v: SFX_TRACK+v */

/* Music Box DS playback and the original SPC audio_tracks are mutually exclusive.
   Share their state allocation; the field can never advance during Extras. */
static union {
    Track snes[ALL_TRACKS];
    CtNdsAudio nds;
} track_storage;

#define audio_tracks track_storage.snes
typedef char
    CtNdsAudioFitsTrackStorage[(sizeof(CtNdsAudio) <= sizeof(Track) * ALL_TRACKS) ? 1 : -1];
static uint8_t nds_mode;

/* $13A9: commands $14/$15 save the playing song (its sequencer state; the
   driver copies $F200-$F7FF and the zero page) for a later start of the same
   id to resume (the battle song, then the field song again). */
static struct {
    uint8_t id;
    __typeof__(seq) seq;
    Track tracks[AUDIO_TRACKS];
} saved;

/* $0FBE: command $F5 pauses: every voice's volume is 0 and new effects are
   refused ($87 bit 4); the sequencer keeps time. The SPC lets the echo
   ring out; the port fades it (DIV-004). */
static uint8_t paused;
static uint8_t ticked_paused; /* the last tick's pause: a change of it is faded over a tick */
static Voice voices[AUDIO_TRACKS] IWRAM_DATA;
/* The accumulators hold one sequencer slice: audio_vblank applies the echo
   and converts each slice to 8 bits as soon as it is mixed, and a slice
   never passes a tick (MIX_SLICE_MAX samples). */
static int32_t mix_buf[MIX_SLICE_MAX * 2] IWRAM_DATA;   /* interleaved left, right */
static int32_t echo_send[MIX_SLICE_MAX * 2] IWRAM_DATA; /* audio_tracks with echo enabled */

/* Echo delay line: EDL x 16 ms like the S-DSP buffer, stereo, accumulator/4. */
/* ECHO_FIR_LATENCY: the S-DSP's FIR multiplies C0 with the oldest of its eight
   samples, and CT's pass-through set 0 is C0 = 127: the echo returns seven
   32 kHz samples (0.22 ms) after the EDL delay. With strong feedback that
   decides which partials the comb favours (Leene's Bell, song $12). */
enum {
    ECHO_UNIT = 214,
    ECHO_FIR_LATENCY = 3,
    ECHO_MAX_DELAY = 15,
    ECHO_MAX = ECHO_MAX_DELAY * ECHO_UNIT + ECHO_FIR_LATENCY,
    ECHO_CHANNELS = 2,
    ECHO_DELAY_NONE = 0xFF,
};

static int16_t echo_mem[ECHO_MAX * ECHO_CHANNELS] __attribute__((aligned(4)));
/* Adjacent voices exchange pitch modulation across one sequencer slice. */
static int16_t mod_out[2][MIX_SLICE_MAX] IWRAM_DATA;
static uint16_t echo_len, echo_pos;
/* After reset, the next echo_unwritten slots read as zero. Initialize them
   as they are processed, so changing songs never clears the whole line in an IRQ. */
static uint16_t echo_unwritten;
/* A possible nonzero write requires a full circuit of zero writes before
   the line can be skipped. FIR history can also keep the line active. */
static uint16_t echo_dirty_left;
static uint8_t echo_delay = ECHO_DELAY_NONE;
static int32_t echo_state[4];

/* DIV-004 (docs/source-divergences.md): when a song stops or another
   starts, the S-DSP lets the old song's echo ring on with its feedback.
   Here the old song's content still in the line (echo_stale samples, one
   delay's worth) returns once under a 100 ms fade and never feeds back.
   Whatever the new song sends meanwhile is untouched, and it is due back
   exactly when the stale samples run out. A new delay length clears the
   line, so its fade is cut to 20 ms (no click) and the next song's first
   sends wait at most that long. ECHO_FADE_CHUNK samples share one gain. */
enum {
    ECHO_FADE_SAMPLES = AUDIO_RATE / 10,
    ECHO_RESIZE_FADE_SAMPLES = AUDIO_RATE / 50,
    ECHO_FADE_CHUNK = 28,
    ECHO_GAIN_ONE = 256
};

static uint16_t echo_stale, echo_fade_left, echo_fade_total;
static uint8_t echo_next_delay = ECHO_DELAY_NONE;

/* DMA1/2 may read these during any foreground bank. Keep them resident. The pages after
   them are the reserve's, in memory its caller lends (audio_prepare_present). */
enum { FAST_PAGES = 3 };

static int8_t out_l[FAST_PAGES][AUDIO_FRAME_SAMPLES] IWRAM_DATA;
static int8_t out_r[FAST_PAGES][AUDIO_FRAME_SAMPLES] IWRAM_DATA;
static AudioReservePage *reserve_pages;

/* ROM: each page once. */
static __attribute__((noinline)) int8_t *page_left(unsigned page)
{
    return page < FAST_PAGES ? out_l[page] : reserve_pages[page - FAST_PAGES].left;
}

static __attribute__((noinline)) int8_t *page_right(unsigned page)
{
    return page < FAST_PAGES ? out_r[page] : reserve_pages[page - FAST_PAGES].right;
}

static volatile uint8_t out_playing, out_mixed;
static int8_t *mixed_left = out_l[0], *mixed_right = out_r[0]; /* out_mixed's two channels */

/* Pages mixed ahead by the foreground, oldest first. PREFILL_VBLANK: the page being mixed
   is owed to a VBlank that found none ready. */
enum { PREFILL_IDLE, PREFILL_MIXING, PREFILL_VBLANK };

enum {
    DMA_PAGE_SHIFT = 8,
    DMA_EXPLICIT_PAGE = 1u << 16,
    DMA_HALF_VOLUME_SHIFT = 17,
    VBLANK_IRQ = 1,
    /* Use the remaining foreground time even when the mix may cross one
       VBlank. The pending DMA page already covers that refresh. */
    PREFILL_SCANLINES = 3,
    LINE_CYCLES = 1232,
    REFRESH_LINES = 228,
    /* What the frame after a reserve page may need beyond this frame's work. */
    RESERVE_MARGIN_LINES = 48,
    PAGES_AHEAD = 1 + AUDIO_RESERVE_PAGES,
};

enum { PREFILL_PREPARED, PREFILL_CROSSED, PREFILL_MISSED, PREFILL_REJECTED, PREFILL_CYCLES };

static volatile uint8_t prefill_state, ready_count, ready_page[PAGES_AHEAD];
volatile uint32_t g_audio_prefill[PREFILL_CYCLES + 1];

/* Commands from the game loop, drained by the VBlank mixer (single producer). */
enum { COMMAND_QUEUE = 16 };

static volatile uint8_t command_queue[COMMAND_QUEUE][4], command_head, command_tail;
static uint8_t sound_test; /* set by a debugger song request, see docs/debugging.md */
static volatile uint16_t sound_status;
static volatile uint8_t sound_port2;

static uint8_t xcn(uint8_t a)
{
    return (uint8_t)(a << 4 | a >> 4);
}

static uint16_t neg16(uint16_t v)
{
    return (uint16_t)(~v + 1);
}

/* ---------------------------------------------------------------- mixer -- */

/* The hot loop keeps everything in registers; -O2 here only. */
#define HOT __attribute__((optimize("O2")))

/* Voice layout used by audio_mix_voice in audio_mix.s. */
_Static_assert(offsetof(AudioModRun, step_max) == 28, "AudioModRun.step_max");
_Static_assert(offsetof(AudioModRun, loop) == 32, "AudioModRun.loop");
_Static_assert(offsetof(Voice, pcm) == 0, "Voice.pcm");
_Static_assert(offsetof(Voice, pos) == 4, "Voice.pos");
_Static_assert(offsetof(Voice, step) == 8, "Voice.step");
_Static_assert(offsetof(Voice, end) == 12, "Voice.end");
_Static_assert(offsetof(Voice, loop) == 16, "Voice.loop");
_Static_assert(offsetof(Voice, gain_l) == 20, "Voice.gain_l");
_Static_assert(offsetof(Voice, gain_r) == 24, "Voice.gain_r");
_Static_assert(offsetof(Voice, active) == 45, "Voice.active");
_Static_assert(offsetof(Voice, interp) == 49, "Voice.interp");

enum { PITCH_MAX = 0x3FFF };

/* An S-DSP pitch as a zone's Q14 source step. */
static inline uint32_t zone_step(const CtMusicZone *z, uint16_t pitch)
{
    return (uint32_t)(((uint64_t)(pitch & PITCH_MAX) * z->spp) >> CT_MUSIC_SPP_SHIFT);
}

/* The same for the zone a voice plays. */
static inline uint32_t pitch_step(const Voice *v, uint16_t pitch)
{
    return zone_step(v->zone, pitch);
}

/* S-DSP pitch modulation, per sample: voice v's step grows by
   step * out(v-1) / 32768, where out is the previous voice's output after its
   envelope and before its volume ($0F/$xF OUTX). `in` is that output for this
   slice (0 = none); `out` records this voice's own for the next voice. The
   S-DSP decodes at most four source samples per output, which caps the bent
   step; its noise ignores pitch altogether. */
static inline void mod_run_begin(const Voice *v, AudioModRun *r)
{
    r->pcm = v->pcm;
    r->pos = v->pos;
    r->end = v->end;
    r->step = v->step;
    r->gain_l = v->gain_l;
    r->gain_r = v->gain_r;
    r->mod_gain = v->mod_gain;
    r->step_max = pitch_step(v, PITCH_MAX);
    r->loop = v->loop;
}

/* Mix n samples of r, wrapping at the wave's loop. An ended wave silences the voice. */
static inline void mod_run_mix(Voice *v, AudioModRun *r, int32_t *m, unsigned n, const int16_t *in,
                               int16_t *out)
{
    unsigned (*run)(int32_t *, unsigned, const int16_t *, int16_t *, AudioModRun *) =
        v->interp ? audio_mix_mod_run : audio_mix_mod_run_nearest;

    if (v->noise) {
        in = NULL;
    }
    unsigned done = run(m, n, in, out, r);
    if (done == n) {
        return;
    }
    v->active = 0;
    if (out) {
        memset(out + done, 0, (n - done) * sizeof(*out));
    }
}

static void mix_voice_mod(Voice *v, int32_t *m, unsigned n, const int16_t *in, int16_t *out)
{
    AudioModRun r;

    mod_run_begin(v, &r);
    mod_run_mix(v, &r, m, n, in, out);
    v->pos = r.pos;
}

/* Keep the fractional envelope through the sample normalization gain. The three
   factors fit signed 32 bits: 255 * (2047 << 4) * 255 < INT32_MAX. */
static inline int32_t voice_gain(unsigned level, int32_t env, unsigned volume)
{
    enum { ENVELOPE_SHIFT = 15, SAMPLE_VOLUME_SHIFT = 7 };

    return (int32_t)((level * (uint32_t)env * volume) >> (ENVELOPE_SHIFT + SAMPLE_VOLUME_SHIFT));
}

static inline __attribute__((always_inline)) void voice_gains(Voice *v, int32_t env)
{
    v->gain_l = voice_gain(v->level_l, env, v->zone->volume);
    v->gain_r = voice_gain(v->level_r, env, v->zone->volume);
}

/* The S-DSP steps an envelope within a tick; one gain step per tick would
   click at a note's attack and release. RAMP_CHUNK samples share a gain on
   the line from the last tick's envelope to this one's. ROM: only the ticks
   that need it. The caller has initialized the row. */
enum {
    RAMP_CHUNK = 8,
    RAMP_MIN_STEP = 192, /* of 2047: a smaller step does not click */
    RAMP_RECIPROCAL_SHIFT = 16,
    /* Voice.ramping */
    RAMP_NONE = 0,
    RAMP_ENVELOPE = 1,
    RAMP_TO_SILENCE = 2, /* the pause's first tick */
    /* 1 / (2 * samples per tick), for a position counted in half samples. */
    RAMP_RECIPROCAL = (int)((1ull << (RAMP_RECIPROCAL_SHIFT + 15)) / TICK_SAMPLES_Q16),
};

static __attribute__((noinline, optimize("O2"))) void
mix_voice_ramp(Voice *v, int32_t *row, unsigned n, const int16_t *in, int16_t *out)
{
    const int32_t target = v->ramping == RAMP_TO_SILENCE ? 0 : v->snes_env;
    const int32_t half_sample = (v->ramp_from - target) * RAMP_RECIPROCAL;
    const int32_t level_l = v->level_l, level_r = v->level_r, volume = v->zone->volume;
    int left = (seq.tick_phase + 0xFFFF) >> 16; /* samples until the next tick */
    AudioModRun modulated;

    mod_run_begin(v, &modulated);
    while (n) {
        unsigned run = n < RAMP_CHUNK ? n : RAMP_CHUNK;
        int32_t env = (target + ((half_sample * (left * 2 - (int)run)) >> RAMP_RECIPROCAL_SHIFT))
                      << 4;
        v->gain_l = modulated.gain_l = voice_gain((unsigned)level_l, env, (unsigned)volume);
        v->gain_r = modulated.gain_r = voice_gain((unsigned)level_r, env, (unsigned)volume);
        if (in || out) {
            mod_run_mix(v, &modulated, row, run, in, out);
            v->pos = modulated.pos;
        } else {
            audio_mix_voice(v, row, run, 0);
        }
        row += run * 2;
        in = in ? in + run : in;
        out = out ? out + run : out;
        left -= (int)run;
        n -= run;
    }
}

enum { MIX_DRY = 1, MIX_SEND = 2 };

static IWRAM unsigned mix(unsigned n)
{
    /* With no echo line, echo-enabled voices use the dry row. */
    unsigned pending = echo_len ? MIX_DRY | MIX_SEND : MIX_DRY;
    /* Effects own the echo send and modulation bits for the voices they borrow. A pause
       sends nothing: its fading notes would come back from the line after the silence. */
    unsigned eon = echo_len && !paused ? (seq.k.eon & ~fx.voices) | fx.k.eon : 0;
    unsigned pmon = (seq.k.pmon & ~fx.voices) | fx.k.pmon;
    const int16_t *previous = NULL;
    unsigned i;

    for (i = 0; i < AUDIO_TRACKS; i++, eon >>= 1, pmon >>= 1) {
        Voice *v = voices + i;
        if (!v->active || !v->step) {
            previous = NULL;
            continue;
        }
        unsigned bit = MIX_DRY + (eon & 1);
        int32_t *row = bit == MIX_SEND ? echo_send : mix_buf;
        unsigned first = pending & bit;
        const int16_t *in = (pmon & 1) ? previous : NULL;
        int16_t *out = (pmon & 2) ? mod_out[i & 1] : NULL;
        previous = out;
        if (in || out || v->ramping) {
            if (first) {
                audio_mix_clear(row, n);
            }
            (v->ramping ? mix_voice_ramp : mix_voice_mod)(v, row, n, in, out);
        } else if (v->gain_l | v->gain_r) {
            audio_mix_voice(v, row, n, first);
        } else {
            v->pos += v->step * n; /* Silent voices keep time. */
            continue;
        }
        pending &= ~bit;
    }
    if (pending & MIX_DRY) {
        audio_mix_clear(mix_buf, n);
    }
    return (pending & MIX_SEND) == 0;
}

/* Quiet passages: a song's opening, a pause, the end of a jingle. A step of the 8-bit
   output is large beside a faint note, which turns into noise or drops out. While every
   sample fits, the pages hold twice the level and DirectSound plays them at half its
   volume, which halves the step. The first page that does not fit ends this until a song
   starts out of silence, more than FAINT_PAGES in a row are faint or more than SOFT_PAGES
   in a row are soft. A song that stays under the limit keeps the finer step throughout:
   each change of volume is heard in a steady sound. */
enum {
    DIRECT_SOUND_FULL = 0x120C, /* A left, B right, both 100%, timer 0 */
    DIRECT_SOUND_HALF = 0x1200,
    FULL_SHIFT = 7, /* accumulator to output byte */
    HALF_SHIFT = 6,
    SILENT_LEVEL = 1,
    FAINT_PAGES = 3,
    SOFT_PAGES = 60,
    /* What the FIFOs still hold of a page when the VBlank sets the volume of the next. The
       sample before them is playing at that moment, partly at either volume. */
    FIFO_SAMPLES = 21,
    SPLIT_SAMPLE = AUDIO_FRAME_SAMPLES - FIFO_SAMPLES - 1,
    SPLIT_LEVEL = 2
};

static struct {
    uint32_t shift; /* HALF_SHIFT during a quiet passage */
    uint8_t pages;  /* bit set: that page holds twice the level */
    uint8_t last;   /* the page mixed last */
    uint8_t faint;  /* faint pages in a row at full volume */
    uint8_t soft;   /* soft pages in a row at full volume */
} opening = {FULL_SHIFT, 0, 0, 0, 0};

/* A slice came too close to the limit: finish it again at full volume and halve what the
   page held before it. */
static __attribute__((noinline)) unsigned opening_ends(int8_t *left, int8_t *right,
                                                       unsigned samples)
{
    unsigned page = 0;

    while (left < page_left(page) || left >= page_left(page) + AUDIO_FRAME_SAMPLES) {
        page++;
    }
    for (int8_t *value = page_left(page); value < left; value++) {
        *value /= 2;
    }
    for (int8_t *value = page_right(page); value < right; value++) {
        *value /= 2;
    }
    opening.shift = FULL_SHIFT;
    return audio_finish_run(mix_buf, left, right, samples, soft_clip, FULL_SHIFT);
}

/* Carry fractional DAC steps through an unvoiced echo tail instead of dropping its
   quiet waveform into isolated rounded steps. Source samples and envelopes stay intact. */
static int16_t tail_error[2];

static __attribute__((noinline)) void mix_tail_precision(int32_t *mixed, unsigned samples)
{
    enum { CHANNELS = 2, ROUND = 1 << (HALF_SHIFT - 1), STEP = 1 << HALF_SHIFT };

    if (nds_mode || opening.shift != HALF_SHIFT) {
        tail_error[0] = tail_error[1] = 0;
        return;
    }
    for (unsigned voice = 0; voice < AUDIO_TRACKS; voice++) {
        if (voices[voice].active) {
            tail_error[0] = tail_error[1] = 0;
            return;
        }
    }
    for (unsigned sample = 0; sample < samples * CHANNELS; sample++) {
        unsigned channel = sample & 1;
        int32_t value = mixed[sample];
        if (!value) {
            tail_error[channel] = 0;
            continue;
        }
        value += tail_error[channel];
        int32_t rounded = (value + ROUND) >> HALF_SHIFT;
        tail_error[channel] = (int16_t)(value - rounded * STEP);
        mixed[sample] = value;
    }
}

__attribute__((noinline)) unsigned audio_finish_run(int32_t *mixed, int8_t *left, int8_t *right,
                                                    unsigned samples, const uint8_t *soft,
                                                    unsigned shift)
{
    mix_tail_precision(mixed, samples);
    return audio_quantize_run(mixed, left, right, samples, soft, shift);
}

#include "audio_echo.inc"

/* ------------------------------------------------------------- voices -- */

static const CtMusicVoice *srcn_voice(uint8_t srcn)
{
    unsigned index = 0xFF;
    if (srcn >= 0x20 && srcn < 0x30) {
        index = seq.slots[srcn - 0x20];
    } else if (srcn < 9) {
        index = CT_MUSIC_BOOT_VOICE + srcn;
    } else if (srcn == 0x10) {
        index = CT_MUSIC_PULSE_VOICE;
    }
    return index < CT_MUSIC_VOICE_COUNT ? ct_music_voices + index : 0;
}

/* The S-DSP's noise: one LFSR and one clock for every voice, an effect's
   clock while any effect noise plays. Each clock has its zone (band-limited
   tables from 4 kHz, else the stepped LFSR); a voice joins at the time since
   boot, so noise voices stay in step as on the S-DSP. */
static void noise_tune(Voice *v) /* ROM: on key-on and while a noise note is held */
{
    unsigned clock = (fx.k.noise ? fx.noise_clock : seq.noise_clock) & 31u;
    const CtMusicZone *z = ct_music_zones + ct_music_noise_zone[clock];
    v->step = ct_music_noise_step[clock];
    if (z != v->zone) {
        const CtMusicWave *w = ct_music_waves + z->wave;
        uint64_t now = ((uint64_t)seq.ticks * TICK_SAMPLES_Q16) >> 16;
        v->zone = z;
        v->pcm = w->pcm;
        v->end = v->loop = w->length << 14;
        v->pos = (uint32_t)((now * v->step) % v->end);
    }
}

enum { MIP_STEP_MAX = 23000 }; /* Q14: 1.4 samples */

/* Q14: 0.65 samples. A drum read slower than this without interpolation gains an image of
   its whole band above half the sample's rate, a hiss that the S-DSP does not have. */
enum { LOW_STEP_MAX = 10650 };

/* The zone that plays a note: the interpolated one of a drum's low note, else the copy at
   1/2^L rate whose step is at most MIP_STEP_MAX. Reading faster folds content above 6.7 kHz
   into the output, and a slower copy adds images of its own top octave. ROM: it runs once a
   note, while voice_key_on lands in IWRAM with its caller. */
static __attribute__((noinline)) const CtMusicZone *note_zone(const CtMusicVoice *voice,
                                                              uint16_t pitch)
{
    const CtMusicZone *z = ct_music_zones + voice->zone;
    uint32_t step = zone_step(z, pitch);
    unsigned level = 0;

    if (voice->low_zone && step <= LOW_STEP_MAX) {
        return ct_music_zones + voice->low_zone;
    }
    while (level < CT_MUSIC_MIP_LEVELS && step > MIP_STEP_MAX) {
        step >>= 1;
        ++level;
    }
    return z + level * CT_MUSIC_ZONE_LEVEL;
}

static void voice_key_on(Voice *v, const Track *t, uint8_t noise) /* ROM: a few key-ons a tick */
{
    const CtMusicVoice *cv = srcn_voice(t->instr);
    const CtMusicZone *z;
    const CtMusicWave *w;
    if (!cv) {
        v->active = 0;
        return;
    }
    z = note_zone(cv, t->out_pitch);
    if (noise) {
        /* The S-DSP's noise replaces the sample entirely: full scale times the
           envelope, whatever the instrument's own sample level. */
        v->zone = 0;
        noise_tune(v);
    } else {
        w = ct_music_waves + z->wave;
        v->pcm = w->pcm;
        v->end = w->length << 14;
        v->loop = w->loop < w->length ? (w->length - w->loop) << 14 : 0;
        v->pos = 0;
        v->zone = z;
    }
    v->noise = noise;
    v->adsr = t->adsr;
    v->interp = (uint8_t)(v->zone->interp && !noise);
    v->sstage = ENV_ATTACK;
    v->snes_env = 0;
    v->snes_count = 0;
    v->active = 1;
}

/* S-DSP ADSR, advanced by the 168 output samples of one original tick. */
static IWRAM void snes_envelope(Voice *v)
{
    static const uint16_t period[32] = {0,   2048, 1536, 1280, 1024, 768, 640, 512, 384, 320, 256,
                                        192, 160,  128,  96,   80,   64,  48,  40,  32,  24,  20,
                                        16,  12,   10,   8,    6,    5,   4,   3,   2,   1};
    uint8_t a1 = (uint8_t)v->adsr, a2 = (uint8_t)(v->adsr >> 8);
    int32_t env = v->snes_env;
    unsigned rate, steps, count;
    v->ramp_from = (uint16_t)env;
    if (v->sstage == ENV_RELEASE) {
        if (!env) {
            v->active = 0; /* the last ramp has reached zero */
        }
        env -= 8 * 168;
        if (env < 0) {
            env = 0;
        }
        v->snes_env = (uint16_t)env;
        return;
    }
    if (!(a1 & 0x80)) {
        return; /* GAIN mode with the driver's rate-0 GAIN: hold */
    }
    rate = v->sstage == ENV_ATTACK  ? (a1 & 15) * 2 + 1u
           : v->sstage == ENV_DECAY ? ((a1 >> 4) & 7) * 2 + 16u
                                    : a2 & 31u;
    if (!period[rate]) {
        return;
    }
    /* steps = count / period without a software divide in the usual cases:
       long periods give at most one step a tick, rate 31 steps every sample. */
    count = v->snes_count + 168u;
    if (period[rate] > 168u) {
        steps = count >= period[rate];
        count -= steps * period[rate];
    } else if (period[rate] == 1u) {
        steps = count;
        count = 0;
    } else {
        steps = count / period[rate];
        count -= steps * period[rate];
    }
    v->snes_count = (uint16_t)count;
    /* Each stage has its own rate: a stage change ends this tick's steps, and
       the next tick continues at the new stage's rate. */
    while (steps--) {
        if (v->sstage == ENV_ATTACK) {
            env += rate == 31 ? 1024 : 32;
            if (env >= 0x7FF) {
                env = 0x7FF;
                v->sstage = ENV_DECAY;
                v->snes_count = 0;
                if (rate == 31) {
                    v->ramp_from = 0x7FF; /* full level within two samples */
                }
                break;
            }
        } else {
            env -= ((env - 1) >> 8) + 1;
            if (env < 0) {
                env = 0;
            }
            if (v->sstage == ENV_DECAY && (env >> 8) == (a2 >> 5)) {
                v->sstage = ENV_SUSTAIN;
                v->snes_count = 0;
                break;
            }
        }
    }
    v->snes_env = (uint16_t)env;
}

/* Voice i plays its effect track while an effect owns it, else its music track. */
static IWRAM void voice_update(unsigned i)
{
    Voice *v = voices + i;
    uint8_t bit = (uint8_t)(1u << i);
    int owned = (fx.voices & bit) != 0;
    const Track *t = audio_tracks + (owned ? SFX_TRACK + i : i);
    const Keys *k = owned ? &fx.k : &seq.k;
    int32_t env;
    if ((seq.k.koff | fx.k.koff) & bit) {
        v->sstage = ENV_RELEASE;
    }
    if (k->kon & bit) {
        voice_key_on(v, t, (uint8_t)((k->noise & bit) != 0));
    }
    if (!v->active) {
        return;
    }
    if (k->keyed & bit) {
        v->level_l = t->out_l;
        v->level_r = t->out_r;
        v->adsr = t->adsr;
        if (v->noise) {
            noise_tune(v); /* a CF clock change takes effect on held notes */
        } else {
            v->step = pitch_step(v, t->out_pitch);
        }
    }
    /* The original ADSR: the instrument default plus the sequence's DD-E1 changes. */
    snes_envelope(v);
    env = (int32_t)v->snes_env << 4;
    if (!v->active) {
        v->gain_l = v->gain_r = 0;
        return;
    }
    if (!paused && ticked_paused) {
        v->ramp_from = 0;
    }
    v->ramping = (unsigned)(v->snes_env - v->ramp_from + RAMP_MIN_STEP) > 2 * RAMP_MIN_STEP;
    if (paused) {
        v->ramping = ticked_paused ? RAMP_NONE : RAMP_TO_SILENCE;
        env = 0; /* $0FBE: VOL 0 until resumed; held notes sound again then */
    }
    voice_gains(v, env);
    v->mod_gain = (env * v->zone->volume) >> 7;
    if (v->mod_gain > 32767) {
        v->mod_gain = 32767; /* keeps out within int16 */
    }
}

#include "audio_sequencer.inc"

static void stop_music(void)
{
    if (nds_mode) {
        nds_audio_stop(&track_storage.nds);
        nds_mode = 0;
        memset(audio_tracks, 0, sizeof(audio_tracks));
        for (unsigned voice = 0; voice < AUDIO_TRACKS; voice++) {
            audio_tracks[SFX_TRACK + voice].sfx = 1;
        }
    }
    uint8_t music = (uint8_t)~fx.voices;
    seq.k.koff |= music;
    seq.k.kon = 0;
    seq.playing = 0;
    seq.k.keyed = 0;
    seq.k.noise = 0;
    seq.k.pmon = 0;
    seq.id = 0xFF;
    /* DIV-004: the releasing notes no longer feed the fading echo. */
    seq.k.eon = 0;
    echo_tail_fade();
}

/* $0F3F/$0F71: an effect group stops; its voices are keyed off and freed. */
static void stop_sfx(unsigned group)
{
    uint8_t mask = group ? 0x30 : 0xC0, a = (uint8_t)(fx.voices & mask);
    unsigned v;
    fx.k.koff |= a;
    fx.k.kon &= (uint8_t)~a;
    fx.k.keyed &= (uint8_t)~a;
    for (v = 4; v < 8; v++) {
        if (a >> v & 1) {
            end_track(audio_tracks + SFX_TRACK + v, (uint8_t)(1u << v));
        }
    }
}

static uint8_t fade_step(uint16_t *fade, uint16_t step, uint8_t *n)
{
    if (!*n) {
        return 0;
    }
    --*n;
    *fade = (uint16_t)(*fade + step);
    return !(*fade >> 8) && !*n;
}

static void fades(void)
{
    unsigned g;
    if (fade_step(&seq.fade, seq.fade_step, &seq.fade_n)) {
        stop_music();
    }
    for (g = 0; g < 2; g++) {
        if (fade_step(&fx.fade[g], fx.fade_step[g], &fx.fade_n[g])) {
            stop_sfx(g);
        }
    }
}

/* One sequencer pass over the given audio_tracks, as the driver's $03A3 loop. */
static IWRAM void pass(Track *first, Keys *k, uint8_t mask, uint8_t skip_koff)
{
    unsigned i;
    for (i = 0; i < AUDIO_TRACKS; i++) {
        uint8_t bit = (uint8_t)(1u << i);
        Track *t = first + i;
        if (!(mask & bit)) {
            continue;
        }
        if (!--t->cnt) {
            seq.ended = 0;
            step(t, bit);
            if (seq.ended) {
                continue;
            }
        } else if (t->cnt == 2 && !(k->tie & bit)) {
            k->keyed &= (uint8_t)~bit;
            if (!(skip_koff & bit)) {
                k->koff |= bit;
            }
        }
        slides(t);
    }
}

/* $0B5C, once a tick: the built-in pulse (sample $10) flips one nibble of its
   first two loop blocks between 7 and 0, $D8 walking 2..$23 (headers
   skipped), so its width keeps moving. Each nibble decodes on its own
   (filter 0, shift 12), so the wave's paired 8-bit samples toggle 127 / 0. */
static uint8_t pulse_pos = 2;

static void pulse_flip(unsigned y, unsigned lo)
{
    unsigned i =
        16 + (y < 9 ? (y - 1) * 2 : 16 + (y - 10) * 2) + lo; /* 16 silent attack samples first */
    int16_t *w = ct_music_pulse_pcm;
    uint8_t v = (uint8_t)((w[i] & 0xFF) ^ 127);
    w[i] = (int16_t)((w[i] & ~0xFF) | v);
    w[i - 1] = (int16_t)((w[i - 1] & 0xFF) | (int8_t)v * 256);
    if (i == 16) {
        w[79] = (int16_t)((w[79] & 0xFF) | (int8_t)v * 256); /* the loop's wrap */
    }
}

static void tick_slow(void)
{
    uint8_t a = pulse_pos;
    /* SPC $02C5-$02DE publishes before fades/sequencing, even while paused.
       EE waits on music's low nibble; effect voices occupy only the high. */
    sound_status =
        (uint16_t)(seq.fade_n | (((seq.playing | (seq.playing >> 4)) & 15u) | fx.voices) << 8);
    sound_port2 = (uint8_t)((seq.cond_max << 4) | seq.marker); /* SPC $02D4, before sequencing. */
    if (paused) {
        return;
    }
    if (a == 0x23) {
        pulse_flip(1, 0);
    }
    pulse_flip(a >> 1, a & 1);
    ++a;
    if (a == 0x24) {
        a = 3;
    } else if (!((a >> 1) % 9)) {
        a = (uint8_t)(a + 2);
    }
    pulse_pos = a;
    if (!--seq.fade_div) {
        seq.fade_div = 7;
        fades();
    }
}

static uint32_t step_cycles;

static IWRAM void tick(void)
{
    unsigned i, acc;
    uint32_t step_start;
    ++seq.ticks;
    tick_slow();
    /* SPC $02E2/$02F5: pause holds sequencer/fade counters. Keep applying
       the silent output gains so the mixer does not replay a held voice. */
    if (paused) {
        for (i = 0; i < AUDIO_TRACKS; i++) {
            voice_update(i);
        }
        ticked_paused = 1;
        return;
    }
    step_start = platform_cycles_inline();
    acc = seq.tempo_acc + (seq.tempo >> 8);
    seq.tempo_acc = (uint8_t)acc;
    if (acc > 0xFF && seq.song) {
        pass(audio_tracks, &seq.k, seq.playing,
             fx.voices); /* music never keys off an effect's voice */
        if (seq.tempo_n) {
            --seq.tempo_n;
            seq.tempo = (uint16_t)(seq.tempo + seq.tempo_step);
        }
        if (seq.evol_n) {
            --seq.evol_n;
            seq.evol = (uint16_t)(seq.evol + seq.evol_step);
        }
        if (seq.efb_n) {
            --seq.efb_n;
            seq.efb = (uint16_t)(seq.efb + seq.efb_step);
        }
    }
    /* $03FC: effects step on their own accumulator, $81 a tick. */
    acc = fx.acc + 0x81u;
    fx.acc = (uint8_t)acc;
    if (acc > 0xFF && fx.voices) {
        pass(audio_tracks + SFX_TRACK, &fx.k, fx.voices, 0);
    }
    step_cycles += platform_cycles_inline() - step_start;
    for (i = 0; i < AUDIO_TRACKS; i++) {
        uint8_t bit = (uint8_t)(1u << i);
        if (fx.voices & bit) {
            if (fx.k.keyed & bit) {
                track_output(audio_tracks + SFX_TRACK + i, i);
            }
        } else if (seq.playing & seq.k.keyed & bit) {
            track_output(audio_tracks + i, i);
        }
        voice_update(i);
    }
    seq.k.kon = seq.k.koff = fx.k.kon = fx.k.koff = 0;
    ticked_paused = 0;
}

static void track_init(Track *t)
{
    t->loop_sp = 0;
    t->pslide_semis = 0;
    t->pslide = 0;
    t->vib_depth = 0;
    t->trem_depth = 0;
    t->sweep = 0;
    t->sweep_acc = 0;
    t->fine = 0;
    t->transpose = 0;
    t->vib_scale = 0x1000;
    t->cnt = 1;
}

/* Pages at the two volumes must not meet while anything sounds. */
static void opening_begin(void)
{
    const int8_t *left = page_left(opening.last);
    const int8_t *right = page_right(opening.last);

    for (unsigned i = 0; i < AUDIO_FRAME_SAMPLES; i++) {
        if (left[i] > SILENT_LEVEL || left[i] < -SILENT_LEVEL || right[i] > SILENT_LEVEL ||
            right[i] < -SILENT_LEVEL) {
            return;
        }
    }
    opening.shift = HALF_SHIFT;
}

static void song_start(uint8_t id, int table_b)
{
    opening_begin();
    join_begin();
    const CtMusicSong *s = ct_music_songs + id;
    const uint16_t *table = table_b ? s->tracks_b : s->tracks;
    unsigned i;
    seq.song = s;
    seq.id = id;
    seq.volume = s->volume;
    for (i = 0; i < s->instrument_count; i++) {
        seq.slots[i] = (uint8_t)(s->instruments[i] - 1);
    }
    /* $0BE6: all eight voices keyed off; effects in progress stop too. */
    for (i = 0; i < AUDIO_TRACKS; i++) {
        voices[i].active = 0;
        voices[i].gain_l = voices[i].gain_r = 0;
    }
    seq.playing = seq.perc = 0;
    memset(&seq.k, 0, sizeof(seq.k));
    fx.voices = 0;
    memset(&fx.k, 0, sizeof(fx.k));
    echo_tail_fade();
    echo_request_delay(s->echo_delay);
    seq.cond = seq.cond_max = seq.marker = 0;
    seq.tempo = 0x0100;
    seq.tempo_acc = 0xFF;
    seq.tempo_n = 0;
    for (i = 0; i < AUDIO_TRACKS; i++) {
        Track *t = audio_tracks + i;
        if (table[i] == 0xFFFF) {
            continue;
        }
        seq.playing |= (uint8_t)(1u << i);
        t->data = s->data;
        t->length = s->length;
        t->sfx = 0;
        t->ptr = table[i];
        track_init(t);
        t->expr = 0xFF;
    }
    if (saved.id == id) {
        /* $13E5 / $0C1B: the saved song resumes where it was. Each track's
           note gains a tick, the held notes key on again, and the music
           fades in from $10 by $0EF0 a fade step, sixteen steps. */
        seq = saved.seq;
        memcpy(audio_tracks, saved.tracks, sizeof(saved.tracks));
        /* $0C08 clears D2/D3 before $13E5 restores DP00..7F. The marker
           at7B is saved; condition/maximum atD2/D3 are outside that copy. */
        seq.cond = seq.cond_max = 0;
        saved.id = 0xFF;
        for (i = 0; i < AUDIO_TRACKS; i++) {
            ++audio_tracks[i].cnt;
        }
        seq.k.kon = seq.k.keyed;
        seq.k.koff = 0;
        seq.fade = 0x1000;
        seq.fade_step = 0x0EF0;
        seq.fade_n = 16;
    }
    g_audio_debug[1] = id;
}

static void song_save(void)
{
    saved.id = seq.id;
    saved.seq = seq;
    memcpy(saved.tracks, audio_tracks, sizeof(saved.tracks));
}

/* $0D45/$0D51: effect `id` on voices 7-6 (group 0) or 5-4 (group 1). Its two
   table words fill the group's voices from the top; earlier effects there end. */
static void sfx_start(unsigned group, uint8_t id, uint8_t pan)
{
    const uint8_t *e = fx.set + id * 4;
    unsigned v = group ? 5 : 7, w;
    uint8_t got = 0, a;
    for (w = 2; w-- > 0;) {
        Track *t;
        if (!e[w * 2 + 1]) {
            continue;
        }
        t = audio_tracks + SFX_TRACK + v;
        t->data = fx.set;
        t->length = 6144;
        t->sfx = 1;
        t->ptr = (uint16_t)((e[w * 2] | e[w * 2 + 1] << 8) - CT_MUSIC_SFX_BASE);
        track_init(t);
        t->cnt = 2;
        t->vol = 0x4600;
        t->pan = (uint16_t)(pan << 8);
        t->octave = 0x48;
        t->vol_n = t->pan_n = 0;
        set_instrument(t, 2);
        got |= (uint8_t)(1u << v);
        --v;
    }
    a = (uint8_t)((fx.voices & (group ? 0x30 : 0xC0)) | got);
    fx.k.kon &= (uint8_t)~a;
    fx.k.tie &= (uint8_t)~a;
    fx.k.slur &= (uint8_t)~a;
    fx.k.roll &= (uint8_t)~a;
    fx.k.koff |= a;
    fx.k.keyed &= (uint8_t)~a;
    fx.voices &= (uint8_t)~a;
    fx.k.noise &= (uint8_t)~a;
    fx.k.eon &= (uint8_t)~a;
    fx.k.pmon &= (uint8_t)~a;
    fx.voices |= got;
    seq.k.keyed &= (uint8_t)~got;
    g_audio_debug[6] = (uint32_t)id | (uint32_t)fx.voices << 8 | (group << 16);
}

static void fade_to(uint16_t *fade, uint16_t *step, uint8_t *n, uint8_t ticks, uint8_t target)
{
    /* $0E2F: to target over `ticks` fade steps (one per seven ticks). */
    *n = ticks;
    if (!ticks) {
        *fade = (uint16_t)(target << 8);
        *step = 0;
        return;
    }
    {
        int up = target >= (*fade >> 8);
        uint8_t diff = (uint8_t)(target - (*fade >> 8));
        if (!diff) {
            *n = 0;
            *fade = (uint16_t)(target << 8);
            *step = 0;
        } else {
            *step = slide_step(diff, up, ticks);
            *fade &= 0xFF00;
        }
    }
}

static void run_command(uint8_t command, uint8_t a, uint8_t b)
{
    if ((command == 0x10 || command == 0x11 || command == 0x14 || command == 0x15) &&
        nds_audio_has_song(a)) {
        if (nds_mode && seq.id == a) {
            return;
        }
        stop_music();
        stop_sfx(0);
        stop_sfx(1);
        for (unsigned i = 0; i < AUDIO_TRACKS; i++) {
            voices[i].active = 0;
        }
        echo_request_delay(ECHO_DELAY_NONE);
        seq.song = 0;
        seq.id = a;
        seq.playing = 0;
        fx.voices = 0;
        nds_audio_start(&track_storage.nds, a, audio_mono);
        nds_mode = 1;
        g_audio_debug[1] = a;
        /* The SPC tick that publishes the ports stops here: a fade or a song left in
           them would hold a script's ED/EE poll for good. */
        sound_status = 0;
        return;
    }
    if (nds_mode) {
        if (command == 0x18 || command == 0x19) {
            return;
        }
        if (command == 0x81) {
            if (!a) {
                track_storage.nds.volume =
                    (uint8_t)(((unsigned)(b >> 1) * track_storage.nds.song->volume) / 127);
            }
            return;
        }
        if ((command == 0x10 || command == 0x11 || command == 0x14 || command == 0x15) &&
            a < CT_MUSIC_SONG_COUNT) {
            nds_audio_stop(&track_storage.nds);
            nds_mode = 0;
            seq.id = 0xFF;
            saved.id = 0xFF;
        }
    }
    switch (command) {
    case 0x10:
    case 0x11:
    case 0x14:
    case 0x15:
        /* $0D29: the song already playing is refused, so it continues.
           $14/$15 save the playing one first; $11/$15 use the second track
           table ($0BD8-$0BE3). */
        if (a < CT_MUSIC_SONG_COUNT && a != seq.id) {
            if (command & 4) {
                song_save();
            }
            song_start(a, command & 1);
        }
        break;
    case 0x18:
        if (!paused) {
            sfx_start(0, a, b);
        }
        break; /* $0D5B: refused while paused */
    case 0x19:
        if (!paused) {
            sfx_start(1, a, b);
        }
        break;
    case 0x70:
        fx.set = a ? ct_music_sfx_set_b : ct_music_sfx_set_a;
        break; /* field / battle effect set */
    case 0x80:
        fade_to(&seq.fade, &seq.fade_step, &seq.fade_n, a, b);
        fade_to(&fx.fade[0], &fx.fade_step[0], &fx.fade_n[0], a, b);
        fade_to(&fx.fade[1], &fx.fade_step[1], &fx.fade_n[1], a, b);
        break;
    case 0x81:
        fade_to(&seq.fade, &seq.fade_step, &seq.fade_n, a, b);
        break;
    case 0x82:
        fade_to(&fx.fade[0], &fx.fade_step[0], &fx.fade_n[0], a, b);
        break;
    case 0x83:
        fade_to(&fx.fade[1], &fx.fade_step[1], &fx.fade_n[1], a, b);
        break;
    case 0x88:
        seq.cond = (uint8_t)(a & 0x0F);
        break;
    case 0x89:
        fx.pitch = a;
        break;
    case 0xF0:
        stop_music();
        stop_sfx(0);
        stop_sfx(1);
        break;
    case 0xF1:
        stop_music();
        break;
    case 0xF2:
        stop_sfx(a & 1);
        break;
    case 0xF5:
        /* DIV-004: pausing fades the echo tail like a stop, where the
           SPC lets it ring out. */
        if (a != 0 && !paused) {
            echo_tail_fade();
        }
        paused = a != 0;
        break;
    default:
        break; /* driver mode bytes and meters: not needed */
    }
}

void audio_command(uint8_t command, uint8_t a, uint8_t b, uint8_t c)
{
    uint8_t head = command_head, next = (uint8_t)((head + 1) & (COMMAND_QUEUE - 1));
    (void)c;
    if (next == command_tail) {
        return; /* full: the oldest requests are still pending */
    }
    command_queue[head][0] = command;
    command_queue[head][1] = a;
    command_queue[head][2] = b;
    command_head = next;
}

uint8_t audio_scene_song(uint16_t scene)
{
    enum { SCENE_MUSIC = 0 };

    const CtDreamRouteProgram *bonus = scene >= 512 ? dream_route_program(scene) : 0;
    /* DS ARM9's scene header at 02059E04 starts with the field song ID. */
    return bonus ? bonus->scene_header[SCENE_MUSIC] : ct_music_scene_song[scene & 511];
}

void audio_scene(uint16_t scene)
{
    uint8_t song = audio_scene_song(scene);
    audio_command(0x81, 0, 0xFF, 0xFF);
    if (!(song & AUDIO_SONG_KEEP)) {
        audio_command(0x10, song, 0, 0);
    }
}

void audio_event(uint8_t opcode, uint8_t a, uint8_t b, uint8_t c)
{
    switch (opcode) {
    case 0xE8:
        audio_command(0x18, a, 0x80, 0);
        break; /* C0/3C11: effect on voices 7-6, centred */
    case 0xEA:
        audio_command(0x10, a, 0, 0);
        break;
    case 0xEB:
        audio_command(0x81, a, b, 0xFF);
        break;
    case 0xEC:
        audio_command(a, b, c, 0);
        break;
    default:
        break; /* ED/EE are polled by the field VM, not sound requests. */
    }
}

uint8_t audio_song(void)
{
    return seq.id;
}

uint8_t audio_saved_song(void)
{
    return saved.id;
}

uint8_t audio_music_level(void)
{
    if (nds_mode) {
        return 0xFF;
    }
    return (uint8_t)((uint16_t)(seq.fade + seq.fade_step * seq.fade_n) >> 8);
}

uint16_t audio_status(void)
{
    return sound_status;
}

uint8_t audio_port2(void)
{
    return sound_port2;
}

/* At VBlank entry, start DMA on the previous VBlank's committed page. */
static IWRAM void audio_vblank_dma(void)
{
    /* DMA1 and DMA2 always run here, so platform_dma_stop's two steps are plain writes: no
       more requests, then off. The sound's requests come at a fixed place in the refresh. */
    enum { WITHOUT_REQUESTS = 0x8440, OFF = 0x0440 };

    out_playing = out_mixed;
    REG16(0x040000C6) = WITHOUT_REQUESTS;
    REG16(0x040000D2) = WITHOUT_REQUESTS;
    REG16(0x040000C6) = OFF;
    REG16(0x040000D2) = OFF;
    REG32(0x040000BC) = (uint32_t)mixed_left;
    REG32(0x040000C8) = (uint32_t)mixed_right;
    REG16(0x040000C6) = 0xB640;
    REG16(0x040000D2) = 0xB640;
}

/* Debugger survey breakpoint: called when word 21's VBlank countdown ends. */
static __attribute__((noinline)) void audio_survey_stop(void)
{
    __asm__ volatile("" ::: "memory");
}

/* Debugger sound test: the requested song keeps the music until reset;
   the game's own requests are drained and ignored meanwhile. Word 20
   requests an effect (id + 1) on top of it. ROM: debugger use only. */
static __attribute__((noinline)) void debug_requests(void)
{
    if (g_audio_debug[13]) {
        seq.id = 0xFF;
        run_command(0x10, (uint8_t)(g_audio_debug[13] - 1), 0);
        g_audio_debug[13] = 0;
        sound_test = 1;
    }
    if (g_audio_debug[22] >> 24 == 0xEF) {
        /* Debugger command: 0xEF << 24 | command << 16 | byte 2 << 8 | byte 1.
           Restarts the survey counters: word 14 output energy, word 20 the
           VBlanks until effects free their voices. */
        uint32_t r = g_audio_debug[22];
        g_audio_debug[22] = 0;
        run_command((uint8_t)(r >> 16), (uint8_t)r, (uint8_t)(r >> 8));
        g_audio_debug[14] = 0;
        g_audio_debug[20] = 0;
    }
}

/* The sound test's survey of the frame just mixed. ROM: debugger use only. */
static __attribute__((noinline)) void debug_survey(const int8_t *l, const int8_t *r)
{
    uint32_t energy = 0;
    unsigned i;
    for (i = 0; i < AUDIO_FRAME_SAMPLES; i++) {
        energy += (uint32_t)(l[i] < 0 ? -l[i] : l[i]) + (uint32_t)(r[i] < 0 ? -r[i] : r[i]);
    }
    g_audio_debug[14] += energy;
    if (fx.voices) {
        ++g_audio_debug[20];
    }
    if (g_audio_debug[21] && !--g_audio_debug[21]) {
        audio_survey_stop();
    }
}

/* Publish frame totals and count the active voices once per VBlank. */
static __attribute__((noinline)) void debug_frame_stats(uint32_t start, uint32_t clipped,
                                                        uint32_t tick_cost, uint32_t mix_cost,
                                                        uint32_t output_cost, unsigned page)
{
    unsigned active = 0;
    unsigned i;

    g_audio_debug[12] += clipped & 0xFFFF;
    g_audio_debug[16] = tick_cost;
    g_audio_debug[17] = mix_cost;
    g_audio_debug[18] = output_cost;
    g_audio_debug[23] = step_cycles;
    step_cycles = 0;
    if (nds_mode) {
        for (i = 0; i < sizeof(track_storage.nds.voices) / sizeof(track_storage.nds.voices[0]);
             i++) {
            active += track_storage.nds.voices[i].active;
        }
        g_audio_debug[6] = track_storage.nds.fault;
        g_audio_debug[19] = track_storage.nds.notes;
    } else {
        for (i = 0; i < AUDIO_TRACKS; i++) {
            active += voices[i].active;
        }
    }
    g_audio_debug[2] = seq.playing | (uint32_t)fx.voices << 8;
    g_audio_debug[3] = seq.ticks;
    g_audio_debug[4] = platform_cycles_inline() - start;
    if (g_audio_debug[4] > g_audio_debug[5]) {
        g_audio_debug[5] = g_audio_debug[4];
    }
    g_audio_debug[7] = active;
    g_audio_debug[15] = seq.k.keyed | (uint32_t)fx.k.keyed << 8;
    if (sound_test) {
        debug_survey(page_left(page), page_right(page));
    }
}

/* The bits of a sample that all equal its sign while it lies within -16 and 15 of the full
   steps (faint), or -32 and 31 (soft). A page at half volume holds twice the level. */
enum { FAINT_BITS = 0xE0, SOFT_BITS = 0xC0 };

/* Whether every sample of a page is within the range of `bits`. A loud page answers at its
   first words. */
static int page_within(unsigned page, unsigned bits)
{
    const uint32_t sign_changes = bits * 0x01010101u;
    const uint32_t *left = (const uint32_t *)(const void *)page_left(page);
    const uint32_t *right = (const uint32_t *)(const void *)page_right(page);

    for (unsigned i = 0; i < AUDIO_FRAME_SAMPLES / 4; i++) {
        if (((left[i] ^ left[i] << 1) | (right[i] ^ right[i] << 1)) & sign_changes) {
            return 0;
        }
    }
    return 1;
}

/* The end of a page plays at the volume of the page after it. */
static void rescale_page_end(int8_t *channel, unsigned half)
{
    channel[SPLIT_SAMPLE] = (int8_t)(channel[SPLIT_SAMPLE] * (half ? 4 : 2) / 3);
    for (unsigned i = SPLIT_SAMPLE + 1; i < AUDIO_FRAME_SAMPLES; i++) {
        channel[i] = (int8_t)(half ? channel[i] * 2 : channel[i] / 2);
    }
}

static int split_is_low(const int8_t *channel)
{
    return channel[SPLIT_SAMPLE] <= SPLIT_LEVEL && channel[SPLIT_SAMPLE] >= -SPLIT_LEVEL;
}

/* Called when the mixer has returned: under its frame the calls below would pass the end of
   the stack. */
static __attribute__((noinline)) void opening_page_end(unsigned page)
{
    unsigned half = opening.shift == HALF_SHIFT, last = opening.last;

    if (last != page && (opening.pages >> last & 1u) != half) {
        rescale_page_end(page_left(last), half);
        rescale_page_end(page_right(last), half);
    }
    opening.pages = (uint8_t)((opening.pages & ~(1u << page)) | half << page);
    opening.last = (uint8_t)page;
    if (half || !page_within(page, SOFT_BITS)) {
        opening.faint = opening.soft = 0;
        return;
    }
    opening.soft += opening.soft < SOFT_PAGES;
    opening.faint = (uint8_t)(page_within(page, FAINT_BITS)
                                  ? opening.faint + (opening.faint < FAINT_PAGES)
                                  : 0);
    if ((opening.faint == FAINT_PAGES || opening.soft == SOFT_PAGES) &&
        split_is_low(page_left(page)) && split_is_low(page_right(page))) {
        opening.shift = HALF_SHIFT;
    }
}

/* ROM: the loop is a few steps a page; the mixing it calls is resident. */
static __attribute__((noinline)) uint32_t nds_page(int8_t *left, int8_t *right)
{
    uint32_t clipped = 0;

    for (unsigned done = 0; done < AUDIO_FRAME_SAMPLES;) {
        unsigned run = AUDIO_FRAME_SAMPLES - done;

        if (run > MIX_SLICE_MAX) {
            run = MIX_SLICE_MAX;
        }
        audio_mix_clear(mix_buf, run);
        nds_audio_frame(&track_storage.nds, mix_buf, run);
        clipped += finish(left + done, right + done, run, 0);
        done += run;
    }
    seq.ticks = track_storage.nds.ticks;
    return clipped;
}

static IWRAM void audio_mix_page(unsigned page, unsigned cutoff)
{
    uint32_t start = platform_cycles_inline(), tick_cycles = 0, mix_cycles = 0, output_cycles = 0,
             now, t, result = 0;
    unsigned done = 0;
    int8_t *left, *right;
    if (g_audio_debug[13] | g_audio_debug[22]) {
        debug_requests();
    }
    while (command_tail != cutoff) {
        const volatile uint8_t *q = command_queue[command_tail];
        if (!sound_test) {
            run_command(q[0], q[1], q[2]);
        }
        command_tail = (uint8_t)((command_tail + 1) & (COMMAND_QUEUE - 1));
    }
    left = page_left(page);
    right = page_right(page);
    /* One timer read per step: each reading closes the step before it. */
    t = platform_cycles_inline();
    if (nds_mode) {
        result = nds_page(left, right);
        done = AUDIO_FRAME_SAMPLES;
        now = platform_cycles_inline();
        output_cycles += now - t;
        t = now;
    }
    while (done < AUDIO_FRAME_SAMPLES) {
        unsigned run = AUDIO_FRAME_SAMPLES - done, until;
        if (seq.tick_phase <= 0) {
            tick();
            seq.tick_phase += TICK_SAMPLES_Q16;
            now = platform_cycles_inline();
            tick_cycles += now - t;
            t = now;
            continue;
        }
        until = (unsigned)((seq.tick_phase + 0xFFFF) >> 16);
        if (run > until) {
            run = until;
        }
        unsigned has_send = mix(run);
        now = platform_cycles_inline();
        mix_cycles += now - t;
        t = now;
        result += finish(left + done, right + done, run, has_send);
        now = platform_cycles_inline();
        output_cycles += now - t;
        t = now;
        done += run;
        seq.tick_phase -= (int32_t)(run << 16);
    }
    echo_frame_end();
    debug_frame_stats(start, result, tick_cycles, mix_cycles, output_cycles, page);
}

static __attribute__((noinline)) void audio_publish(unsigned page)
{
    mixed_left = page_left(page);
    mixed_right = page_right(page);
    out_mixed = (uint8_t)page;
    g_audio_debug[10] = DMA_EXPLICIT_PAGE | out_playing | (page << DMA_PAGE_SHIFT) |
                        (opening.pages >> page & 1u) << DMA_HALF_VOLUME_SHIFT;
    ++g_audio_debug[11];
}

/* ROM: with a page ready it only publishes it. */
static void audio_vblank(void)
{
    REG16(0x04000082) = opening.pages >> out_playing & 1 ? DIRECT_SOUND_HALF : DIRECT_SOUND_FULL;
    if (ready_count) {
        audio_publish(ready_page[0]);
        --ready_count;
        for (unsigned i = 0; i < ready_count; ++i) {
            ready_page[i] = ready_page[i + 1];
        }
        return;
    }
    if (prefill_state == PREFILL_MIXING) {
        /* The prior page is already on DMA. The foreground finishes this mix. */
        prefill_state = PREFILL_VBLANK;
        ++g_audio_prefill[PREFILL_CROSSED];
        return;
    }
    if (prefill_state == PREFILL_VBLANK) {
        /* The mix passed its playback deadline. The current DMA page can repeat. */
        ++g_audio_prefill[PREFILL_MISSED];
        return;
    }
    unsigned page = out_playing == 0;
    audio_mix_page(page, command_head);
    opening_page_end(page);
    audio_publish(page);
}

static int page_taken(unsigned page)
{
    if (page == out_playing || page == out_mixed) {
        return 1;
    }
    for (unsigned i = 0; i < ready_count; ++i) {
        if (page == ready_page[i]) {
            return 1;
        }
    }
    return 0;
}

/* Mix the page after those already ready, `ahead` pages of them at most. */
static void prepare_page(uint32_t vblank, unsigned ahead, unsigned lines)
{
    enum { IRQ_FLAGS_ADDRESS = 0x04000202, IRQ_MASTER_ADDRESS = 0x04000208 };

    uint16_t ime = REG16(IRQ_MASTER_ADDRESS);
    REG16(IRQ_MASTER_ADDRESS) = 0;
    /* A late frame mixes ahead too: its page is for the next VBlank, not the missed one.
       Left to the interrupt, that mix would make the following frame late in turn. */
    if (prefill_state != PREFILL_IDLE || ready_count >= ahead || platform_vblanks() != vblank ||
        sound_test || g_audio_debug[13] || g_audio_debug[22] ||
        platform_lines_to_vblank() < lines || (REG16(IRQ_FLAGS_ADDRESS) & VBLANK_IRQ)) {
        REG16(IRQ_MASTER_ADDRESS) = ime;
        ++g_audio_prefill[PREFILL_REJECTED];
        return;
    }

    /* The frame loop owns command production and waits here until this VBlank.
       Freeze its batch and reserve a page distinct from DMA, the pending page and the ready ones.
     */
    unsigned cutoff = command_head;
    unsigned page = 0;
    while (page_taken(page)) {
        ++page;
    }
    prefill_state = PREFILL_MIXING;
    REG16(IRQ_MASTER_ADDRESS) = ime;

    uint32_t start = platform_cycles_inline();
    audio_mix_page(page, cutoff);
    opening_page_end(page);

    REG16(IRQ_MASTER_ADDRESS) = 0;
    if (prefill_state == PREFILL_VBLANK) {
        audio_publish(page);
    } else {
        ready_page[ready_count] = (uint8_t)page;
        ++ready_count;
    }
    prefill_state = PREFILL_IDLE;
    ++g_audio_prefill[PREFILL_PREPARED];
    g_audio_prefill[PREFILL_CYCLES] += platform_cycles_inline() - start;
    REG16(IRQ_MASTER_ADDRESS) = ime;
}

void audio_prepare_present(uint32_t vblank, AudioReservePage *reserve)
{
    prepare_page(vblank, 1, PREFILL_SCANLINES);
    /* Several frames in a row that each run a little over a refresh add up to a late one.
       Pages put by while there is time pay for them: a frame that finds one ready mixes
       none. Each costs a frame of sound latency, so only a caller that needs them asks. */
    if (!reserve) {
        return;
    }
    reserve_pages = reserve;
    while (ready_count && ready_count < PAGES_AHEAD) {
        unsigned ready = ready_count;
        /* The page may run past this VBlank by what the next frame, which mixes nothing,
           leaves of its refresh if it works as long as this one. */
        int next = (int)(platform_frame_work() / LINE_CYCLES) + RESERVE_MARGIN_LINES;
        int needed = (int)(g_audio_debug[4] / LINE_CYCLES) + next - REFRESH_LINES;
        prepare_page(vblank, PAGES_AHEAD,
                     needed > PREFILL_SCANLINES ? (unsigned)needed : PREFILL_SCANLINES);
        if (ready_count <= ready) {
            return;
        }
    }
}

void audio_init(void)
{
    unsigned i;
    memset(&seq, 0, sizeof(seq));
    memset(&fx, 0, sizeof(fx));
    memset(audio_tracks, 0, sizeof(audio_tracks));
    memset(voices, 0, sizeof(voices));
    saved.id = 0xFF;
    paused = ticked_paused = 0;
    sound_status = 0;
    sound_port2 = 0;
    seq.id = 0xFF;
    seq.fade = 0xFF00;
    seq.fade_div = 7;
    seq.tick_phase = TICK_SAMPLES_Q16;
    seq.fir = ECHO_FIR_UNSET;
    fx.set = ct_music_sfx_set_a;
    fx.fade[0] = fx.fade[1] = 0xFF00;
    for (i = 0; i < AUDIO_TRACKS; i++) {
        audio_tracks[SFX_TRACK + i].sfx = 1;
    }
    echo_delay = ECHO_DELAY_NONE;
    echo_next_delay = ECHO_DELAY_NONE;
    echo_len = 0;
    echo_pos = 0;
    echo_stale = 0;
    echo_fade_left = 0;
    echo_dirty_left = 0;
    memset(echo_send, 0, sizeof(echo_send));
    for (i = 0; i < 16; i++) {
        seq.slots[i] = 0xFF;
    }
    for (i = 0; i < 24; i++) {
        g_audio_debug[i] = 0;
    }
    g_audio_debug[0] = 0x4F445541u; /* "AUDO" */
    g_audio_debug[8] = (uint32_t)out_l;
    g_audio_debug[9] = (uint32_t)out_r;
    memset(out_l, 0, sizeof(out_l));
    memset(out_r, 0, sizeof(out_r));
    out_playing = out_mixed = 0;
    opening.shift = FULL_SHIFT;
    opening.pages = opening.last = 0;
    mixed_left = out_l[0];
    mixed_right = out_r[0];
    command_head = command_tail = 0;
    prefill_state = PREFILL_IDLE;
    ready_count = 0;
    /* Linear to 96, then magnitude 96 + 31x/(x+31): slope 1 at the knee, never past 127. */
    for (i = 0; i < sizeof(soft_clip); i++) {
        soft_clip[i] = (uint8_t)(96 + (31 * i) / (i + 31));
    }
    REG16(0x04000084) = 0x0080; /* master sound on */
    REG16(0x04000080) = 0;      /* PSG channels unused */
    REG16(0x04000082) = 0x9A0C; /* DS A left, DS B right, both 100%, timer 0, FIFOs reset */
    REG16(0x04000102) = 0;
    REG16(0x04000100) = (uint16_t)(65536 - 1254);
    REG16(0x04000102) = 0x0080;
    REG32(0x040000BC) = (uint32_t)out_l[0];
    REG32(0x040000C0) = 0x040000A0;
    REG16(0x040000C6) = 0xB640;
    REG32(0x040000C8) = (uint32_t)out_r[0];
    REG32(0x040000CC) = 0x040000A4;
    REG16(0x040000D2) = 0xB640;
    platform_enable_vblank_irq(audio_vblank_dma, audio_vblank);
}
