/* The sequencer: tracks, events, slides and modulation. Part of audio.c. */

/* pass runs notes and common event bytes in IWRAM. Other events run from ROM. */

static Keys *keys_of(const Track *t)
{
    return t->sfx ? &fx.k : &seq.k;
}

static uint8_t track_read(Track *t)
{
    if (!t->data || t->ptr >= t->length) {
        seq.ended = 1;
        return 0xEB;
    }
    return t->data[t->ptr++];
}

static uint16_t song_offset(uint8_t lo, uint8_t hi)
{
    return (uint16_t)(((uint16_t)hi << 8 | lo) - seq.song->base);
}

/* $1BBC: an effect table word; returns 0 when its high byte is 0 (no track). */
static uint16_t sfx_pointer(uint8_t effect, unsigned word)
{
    const uint8_t *e = fx.set + effect * 4 + word * 2;
    return e[1] ? (uint16_t)((e[0] | e[1] << 8) - CT_MUSIC_SFX_BASE) : 0;
}

static uint16_t pitch_of(const Track *t, uint8_t note)
{
    uint8_t octave = (uint8_t)((note * 171u) >> 11),
            semi = (uint8_t)(note - octave * 12); /* exact n/12 for bytes */
    uint16_t word = ct_music_semitone[semi], v;
    uint8_t lo = (uint8_t)word, hi = (uint8_t)(word >> 8), mul = (uint8_t)(t->tune + t->fine);
    v = (uint16_t)(hi * mul + ((lo * mul) >> 8));
    if (t->tune >> 8) {
        v = (uint16_t)(v + (((v >> 8) * (t->tune >> 8)) >> 8));
    }
    if (!(mul & 0x80)) {
        v = (uint16_t)(v + word);
    }
    if (octave < 4) {
        v = (uint16_t)(v >> (4 - octave));
    } else if (octave > 4) {
        v = (uint16_t)(v << (octave - 4));
    }
    return v;
}

/* $0E5F: (difference * 256) / ticks, signed by direction. */
static uint16_t slide_step(uint8_t diff, int up, uint8_t ticks)
{
    uint16_t v;
    if (!up) {
        diff = (uint8_t)(-diff);
    }
    v = (uint16_t)((diff / ticks) << 8 | (((diff % ticks) << 8) / ticks));
    return up ? v : neg16(v);
}

static uint16_t mod_step(uint8_t depth, uint8_t rate)
{
    uint8_t a = (uint8_t)((depth & 0x3F) + 1);
    uint16_t v = rate ? (uint16_t)((a / rate) << 8 | (((a % rate) << 8) / rate)) : a;
    v >>= 2;
    if (!v) {
        v = 1;
    }
    return (uint16_t)(v << 2);
}

static uint8_t mod_start(uint16_t *step, uint8_t base, int delayed, uint8_t depth)
{
    if (delayed) {
        *step >>= 2;
    }
    if (depth >= 0x80 && depth < 0xC0) {
        *step = neg16(*step);
    }
    return delayed ? (uint8_t)(base | 7) : base;
}

/* $18A2. On effect audio_tracks the "delay" byte indexes the vibrato depth scale. */
static void vib_reset(Track *t, uint8_t depth)
{
    uint16_t step = t->vib_step;
    uint8_t delay = t->sfx ? 0 : t->vib_delay;
    t->vib_acc = 0;
    t->vib_rate_n = t->vib_rate;
    t->vib_delay_n = delay;
    t->phase = mod_start(&step, (uint8_t)(t->phase & 0x70), delay != 0, depth);
    t->vib_cur = step;
}

static void trem_reset(Track *t, uint8_t depth)
{
    uint16_t step = t->trem_step;
    t->trem_rate_n = t->trem_rate;
    t->trem_delay_n = t->trem_delay;
    t->phase = xcn(mod_start(&step, xcn((uint8_t)(t->phase & 7)), t->trem_delay != 0, depth));
    t->trem_cur = step;
}

static void set_instrument(Track *t, uint8_t srcn)
{
    const CtMusicVoice *v = srcn_voice(srcn);
    t->instr = srcn;
    t->tune = v ? v->tune : 0;
    t->adsr = v ? v->adsr : 0xE0FF;
}

/* $1D4C: the music's last track ends the song; an effect gives its voice back. */
static uint8_t end_event;

static void end_track(Track *t, uint8_t bit)
{
    Keys *k = keys_of(t);
    if (!t->sfx) {
        unsigned i = (unsigned)(t - audio_tracks);
        if (!i) {
            g_audio_debug[19] = end_event | (uint32_t)t->ptr << 8 | (seq.ticks & 0xFF) << 24;
        }
        seq.playing &= (uint8_t)~bit;
        if (!seq.playing) {
            seq.id = 0xFF;
        }
    } else {
        fx.voices &= (uint8_t)~bit;
    }
    k->noise &= (uint8_t)~bit;
    k->eon &= (uint8_t)~bit;
    k->pmon &= (uint8_t)~bit;
    seq.ended = 1;
}

static void loop_pop(Track *t)
{
    t->loop_sp = (uint8_t)((t->loop_sp - 1) & 3);
}

/* Less common event handlers run from the cartridge. */
static __attribute__((noinline)) int event_cold(Track *t, uint8_t bit, uint8_t ev, uint8_t a)
{
    Keys *k = keys_of(t);
    uint8_t b, c8;
    int up;

    switch (ev) {
    case 0xC5:
        t->vol_n = a;
        b = (uint8_t)(track_read(t) & 0x7F);
        if (!a) {
            t->vol = (uint16_t)(b << 8);
            t->vol_n = 0;
            break;
        }
        up = b >= (t->vol >> 8);
        c8 = (uint8_t)(b - (t->vol >> 8));
        if (!c8) {
            t->vol_n = 0;
        } else {
            t->vol_step = slide_step(c8, up, a);
        }
        break;
    case 0xC7:
        b = track_read(t);
        if (t->sfx) {
            break;
        }
        t->pan_n = a;
        if (!a) {
            t->pan = (uint16_t)((uint8_t)(b << 1) << 8);
            t->pan_n = 0;
            break;
        }
        b = (uint8_t)(b << 1);
        up = b >= (t->pan >> 8);
        c8 = (uint8_t)(b - (t->pan >> 8));
        if (!c8) {
            t->pan_n = 0;
        } else {
            t->pan_step = slide_step(c8, up, a);
        }
        break;
    case 0xC9:
        t->vib_delay = t->sfx ? (uint8_t)(a % 12) : a;
        t->vib_rate = track_read(t);
        t->vib_depth = track_read(t);
        t->vib_step = mod_step(t->vib_depth, t->vib_rate);
        t->vib_ofs = 0;
        vib_reset(t, t->vib_depth);
        break;
    case 0xCB:
        t->trem_delay = a;
        t->trem_rate = track_read(t);
        t->trem_depth = track_read(t);
        t->trem_step = mod_step(t->trem_depth, t->trem_rate);
        t->trem_acc = 0;
        trem_reset(t, t->trem_depth);
        break;
    case 0xCD: {
        uint8_t p = (uint8_t)(a + 1), h, dep, v;
        int carry = 0, neg;
        uint16_t st;
        if (!p) {
            carry = 1;
        } else {
            p &= 0xFE;
            if (!p) {
                p = 2;
            }
        }
        t->sweep_rate = p;
        h = (uint8_t)(carry << 7 | p >> 1);
        t->sweep_rate_n = h;
        dep = track_read(t);
        neg = dep >> 7;
        v = (uint8_t)(dep & 0x7F);
        if (neg) {
            v ^= 0x7F;
        }
        if (h & 0x80) {
            st = v;
        } else {
            st = (uint16_t)((v / h) << 8 | (((v % h) << 8) / h));
            if (!st) {
                st = 1;
            }
        }
        t->sweep_step = neg ? neg16(st) : st;
        t->sweep = dep;
        t->sweep_acc = 0;
        break;
    }
    case 0xCE:
        t->sweep = 0;
        t->sweep_acc = 0;
        break;
    case 0xCF: {
        uint8_t *clock = t->sfx ? &fx.noise_clock : &seq.noise_clock;
        b = (uint8_t)(a & 0x1F);
        if (b != a) {
            b = (uint8_t)((b + *clock) & 0x1F);
        }
        *clock = b;
        break;
    }
    case 0xD0:
        k->noise |= bit;
        break;
    case 0xD1:
        k->noise &= (uint8_t)~bit;
        break;
    case 0xD9:
        t->transpose = a;
        break;
    case 0xDA:
        t->transpose = (uint8_t)(t->transpose + a);
        break;
    case 0xDB:
        t->fine = a;
        break;
    case 0xDD:
        t->adsr = (uint16_t)((t->adsr & 0xFF00) | (t->adsr & 0x70) | (a & 0x0F) | 0x80);
        break;
    case 0xDE:
        t->adsr = (uint16_t)((t->adsr & 0xFF00) | (t->adsr & 0x0F) | xcn((uint8_t)(a & 7)) | 0x80);
        break;
    case 0xDF:
        t->adsr = (uint16_t)((t->adsr & 0x1FFF) | ((xcn((uint8_t)(a & 7)) << 1) & 0xFF) << 8);
        break;
    case 0xE0:
        t->adsr = (uint16_t)((t->adsr & 0xE0FF) | (a & 0x1F) << 8);
        break;
    case 0xE1: {
        const CtMusicVoice *v = srcn_voice(t->instr);
        t->adsr = v ? v->adsr : 0xE0FF;
        break;
    }
    case 0xE9:
    case 0xEA: { /* continue in an effect's first or second track */
        uint16_t p = sfx_pointer(a, ev == 0xEA);
        if (!p) {
            end_track(t, bit);
            return 1;
        }
        t->data = fx.set;
        t->length = 6144;
        t->ptr = p;
        break;
    }
    case 0xF1:
        seq.tempo_n = a;
        b = track_read(t);
        if (!a) {
            seq.tempo = (uint16_t)((uint8_t)(((b * 20) >> 8) + b) << 8);
            seq.tempo_n = 0;
            break;
        }
        c8 = (uint8_t)(((b * 20) >> 8) + b);
        up = c8 >= (seq.tempo >> 8);
        c8 = (uint8_t)(c8 - (seq.tempo >> 8));
        if (!c8) {
            seq.tempo_n = 0;
        } else {
            seq.tempo_step = slide_step(c8, up, a);
        }
        break;
    case 0xF2:
        seq.evol = (uint16_t)(a << 8);
        seq.evol_n = 0;
        break;
    case 0xF3:
        seq.evol_n = a;
        b = track_read(t);
        if (!a) {
            seq.evol = (uint16_t)(b << 8);
            break;
        }
        up = (uint8_t)(b ^ 0x80) >= (uint8_t)((seq.evol >> 8) ^ 0x80);
        c8 = (uint8_t)(b - (seq.evol >> 8));
        if (!c8) {
            seq.evol_n = 0;
        } else {
            seq.evol_step = slide_step(c8, up, a);
        }
        break;
    case 0xF4:
        seq.volume = a;
        break;
    case 0xF7:
        seq.efb_n = a;
        b = track_read(t);
        if (!a) {
            seq.efb = (uint16_t)(b << 8);
            break;
        }
        up = (uint8_t)(b ^ 0x80) >= (uint8_t)((seq.efb >> 8) ^ 0x80);
        c8 = (uint8_t)(b - (seq.efb >> 8));
        seq.efb_step = slide_step(c8, up, a);
        break;
    case 0xF8:
        seq.fir = (uint8_t)(track_read(t) & 3);
        break; /* coefficient slides apply at once */
    case 0xFA: {
        uint8_t v = (uint8_t)(a & 0x0F);
        if (v >= seq.cond_max) {
            seq.cond_max = v;
        }
        if (seq.cond >= v) {
            uint8_t lo = track_read(t), hi = track_read(t);
            t->ptr = song_offset(lo, hi);
        } else {
            t->ptr = (uint16_t)(t->ptr + 2);
        }
        break;
    }
    case 0xFB:
        seq.perc |= bit;
        break;
    case 0xFC:
        seq.perc &= (uint8_t)~bit;
        break;
    case 0xF9:
        seq.marker = (uint8_t)(a & 0x0F);
        break; /* SPC $1CF6: $7B, output port2's low nibble. */
    case 0xF5: {
        uint8_t lo = track_read(t), hi = track_read(t);
        if (t->loop_count[t->loop_sp] != a) {
            break;
        }
        if ((uint8_t)(t->loop_left[t->loop_sp] - 1) == 0) {
            loop_pop(t);
        }
        t->ptr = song_offset(lo, hi);
        break;
    }
    case 0xD2:
        if (!t->sfx || !(bit & 0x50)) {
            k->pmon |= bit;
        }
        break; /* $1A98: effects never modulate voices 6 and 4 */
    case 0xD3:
        k->pmon &= (uint8_t)~bit;
        break;
    case 0xE2: /* effects keep no loop counter */
        t->loop_sp = (uint8_t)((t->loop_sp + 1) & 3);
        t->loop_left[t->loop_sp] = a ? (uint8_t)(a + 1) : 0;
        if (!t->sfx) {
            t->loop_count[t->loop_sp] = 1;
        }
        t->loop_ptr[t->loop_sp] = t->ptr;
        break;
    case 0xE4:
        k->slur |= bit;
        k->sluron &= (uint8_t)~bit;
        break;
    case 0xE6:
        k->roll |= bit;
        break;
    default:
        end_track(t, bit);
        return 1; /* EB-EF, FE, FF */
    }
    return 0;
}

/* Read the first operand and run the event. Return 1 when the track ends. */
static int event(Track *t, uint8_t bit, uint8_t ev)
{
    Keys *k = keys_of(t);
    uint8_t a = 0, b, n;

    end_event = ev;
    if (ct_music_opcount[ev - 0xC4]) {
        a = track_read(t);
    }
    if (seq.ended) {
        end_track(t, bit);
        return 1;
    }
    switch (ev) {
    case 0xC4:
        t->vol = (uint16_t)((a & 0x7F) << 8);
        t->vol_n = 0;
        break;
    case 0xC6:
        if (!t->sfx) {
            t->pan = (uint16_t)((uint8_t)(a << 1) << 8);
            t->pan_n = 0;
        }
        break; /* effects keep the command's pan */
    case 0xC8:
        t->pslide_n = (uint8_t)(a + 1);
        t->pslide_semis = track_read(t);
        break;
    case 0xCA:
        t->vib_depth = 0;
        t->vib_ofs = 0;
        break;
    case 0xCC:
        t->trem_depth = 0;
        t->trem_acc = 0;
        break;
    case 0xD4:
        k->eon |= bit;
        break;
    case 0xD5:
        k->eon &= (uint8_t)~bit;
        break;
    case 0xD6:
        t->octave = (uint8_t)(a * 12);
        break;
    case 0xD7:
        t->octave = (uint8_t)(t->octave + 12);
        break;
    case 0xD8:
        t->octave = (uint8_t)(t->octave - 12);
        break;
    case 0xDC:
        set_instrument(t, a);
        break;
    case 0xE3:
        if (!t->sfx) {
            ++t->loop_count[t->loop_sp];
        }
        n = t->loop_left[t->loop_sp];
        if (n) {
            if (!--n) {
                loop_pop(t);
                break;
            }
            t->loop_left[t->loop_sp] = n;
        }
        t->ptr = t->loop_ptr[t->loop_sp];
        break;
    case 0xE5:
    case 0xE7:
        break;
    case 0xE8:
        t->cnt = a;
        break;
    case 0xF0:
        seq.tempo = (uint16_t)((uint8_t)(((a * 20) >> 8) + a) << 8);
        seq.tempo_n = 0;
        break;
    case 0xF6:
        b = track_read(t);
        t->ptr = song_offset(a, b);
        break;
    case 0xFD:
        t->expr = (uint8_t)(a << 1);
        break;
    default:
        if (event_cold(t, bit, ev, a)) {
            return 1;
        }
        break;
    }
    if (seq.ended) {
        end_track(t, bit);
        return 1;
    }
    return 0;
}

/* $075E: the next note, tie or rest, read past events without running them. */
static uint8_t look_ahead(const Track *t, uint8_t bit)
{
    Keys *k = keys_of(t);
    const uint8_t *d = t->data;
    uint16_t p = t->ptr, len = t->length;
    uint8_t sp = t->loop_sp, guard = 0;
    if (!d) {
        return 0xEB;
    }
    while (++guard) {
        uint8_t a;
        if (p >= len) {
            return 0xEB;
        }
        a = d[p];
        if (a < 0xC4) {
            return a;
        }
        ++p;
        switch (a) {
        case 0xEB:
            return 0xEB;
        case 0xDC:
        case 0xE4:
        case 0xE5:
        case 0xE6:
        case 0xE7:
            k->slur &= (uint8_t)~bit;
            k->roll &= (uint8_t)~bit;
            break; /* operand deliberately not skipped */
        case 0xE3: {
            uint8_t n = t->loop_left[sp];
            if (!n || (uint8_t)(n - 1)) {
                p = t->loop_ptr[sp];
            } else {
                sp = (uint8_t)((sp - 1) & 3);
            }
            break;
        }
        case 0xE9:
        case 0xEA:
            if (p >= len || !t->sfx) {
                return 0xEB;
            }
            p = sfx_pointer(d[p], a == 0xEA);
            if (!p) {
                return 0xEB;
            }
            d = fx.set;
            len = 6144;
            break;
        case 0xF5:
            if (p + 2 >= len) {
                return 0xEB;
            }
            if (t->loop_count[sp] != d[p]) {
                p = (uint16_t)(p + 3);
                break;
            }
            if ((uint8_t)(t->loop_left[sp] - 1) == 0) {
                sp = (uint8_t)((sp - 1) & 3);
            }
            p = song_offset(d[p + 1], d[p + 2]);
            break;
        case 0xF6:
            if (p + 1 >= len) {
                return 0xEB;
            }
            p = song_offset(d[p], d[p + 1]);
            break;
        case 0xFA:
            if (p + 2 >= len) {
                return 0xEB;
            }
            if (seq.cond >= d[p]) {
                p = song_offset(d[p + 1], d[p + 2]);
            } else {
                p = (uint16_t)(p + 3);
            }
            break;
        default:
            p = (uint16_t)(p + ct_music_opcount[a - 0xC4]);
            break;
        }
    }
    return 0xEB;
}

static void step(Track *t, uint8_t bit)
{
    Keys *k = keys_of(t);
    uint8_t a, y;
    for (;;) {
        a = track_read(t);
        if (seq.ended) {
            end_event = 0;
            end_track(t, bit);
            return;
        }
        if (a < 0xC4) {
            break;
        }
        if (event(t, bit, a)) {
            return;
        }
    }
    if (!t->cnt) {
        t->cnt = ct_music_lengths[a % 14];
    }
    if (a >= 0xA8) {
        if (a >= 0xB6) {
            return; /* rest */
        }
        goto ahead; /* tie */
    }
    {
        uint8_t semi = (uint8_t)(a / 14), n;
        if (!t->sfx && (seq.perc & bit)) {
            const uint8_t *p = seq.song->percussion + semi * 3;
            if (!(p[2] & 0x80)) {
                t->pan = (uint16_t)((t->pan & 0xFF) | (uint8_t)(p[2] << 1) << 8);
            }
            n = p[1];
            set_instrument(t, p[0]);
        } else {
            n = (uint8_t)(t->octave + semi);
        }
        n = (uint8_t)(n + t->transpose - 10);
        t->note = n;
        t->pitch = pitch_of(t, n);
        if (t->vib_depth) {
            uint8_t m = ct_music_vibscale[t->sfx ? t->vib_delay : 0];
            vib_reset(t, t->vib_depth);
            t->vib_scale =
                m ? (uint16_t)(m * (t->pitch >> 8) + ((m * (t->pitch & 0xFF)) >> 8)) : t->pitch;
        }
        if (t->trem_depth) {
            trem_reset(t, t->trem_depth);
        }
        t->vib_ofs = 0;
        t->trem_acc = 0;
        t->pslide = 0;
        t->pitch_lo = 0;
        k->keyed |= bit;
        if (!t->sfx && (fx.voices & bit)) {
            goto ahead; /* an effect owns this voice */
        }
        if (!(k->roll & bit) && (k->slur & bit)) {
            if (k->sluron & bit) {
                goto ahead;
            }
            k->sluron |= bit;
        }
        k->kon |= bit;
    }
ahead:
    y = look_ahead(t, bit);
    if (y >= 0xB6) {
        k->slur &= (uint8_t)~bit;
        k->roll &= (uint8_t)~bit;
    } else if (y >= 0xA8) {
        k->tie |= bit;
        goto slide;
    }
    k->tie &= (uint8_t)~bit;
    k->tie |= (uint8_t)((k->slur | k->roll) & bit);
slide:
    if (t->pslide_semis) {
        uint16_t target, delta;
        uint32_t d24;
        int up;
        t->note = (uint8_t)(t->note + t->pslide_semis);
        target = pitch_of(t, t->note);
        up = target >= t->pitch;
        delta = (uint16_t)(target - t->pitch);
        if (!up) {
            delta = neg16(delta);
        }
        d24 = t->pslide_n ? ((uint32_t)delta << 8) / t->pslide_n : delta;
        if (!up) {
            d24 = (uint32_t)(-(int32_t)d24) & 0xFFFFFFu;
        }
        t->pslide = d24 & 0xFFFFFFu;
        t->pslide_semis = 0;
        t->pitch_lo = 0;
    }
}

/* $07AF: per sequencer step. */
static void slides(Track *t)
{
    if (t->vib_delay_n) {
        --t->vib_delay_n;
    }
    if (t->trem_delay_n) {
        --t->trem_delay_n;
    }
    if (t->vol_n) {
        --t->vol_n;
        t->vol = (uint16_t)(t->vol + t->vol_step);
    }
    if (t->pan_n) {
        --t->pan_n;
        t->pan = (uint16_t)(t->pan + t->pan_step);
    }
    if (t->pslide) {
        uint32_t acc = ((uint32_t)t->pitch << 8 | t->pitch_lo) + t->pslide;
        uint8_t n = (uint8_t)(t->pslide_n - 1);
        if (!n) {
            t->pslide = 0;
        }
        t->pslide_n = n;
        t->pitch_lo = (uint8_t)acc;
        t->pitch = (uint16_t)(acc >> 8);
    }
    if (t->sweep) {
        uint8_t n;
        t->sweep_acc = (uint16_t)(t->sweep_acc + t->sweep_step);
        n = (uint8_t)(t->sweep_rate_n - 1);
        if (!n) {
            t->sweep_step = neg16(t->sweep_step);
            n = t->sweep_rate;
        }
        t->sweep_rate_n = n;
    }
}

/* $0ADE: a modulation's waveform turn. `mode` is the depth byte. */
static uint16_t wave_step(uint8_t ph, uint16_t step, uint16_t cur, uint8_t mode, uint8_t *nph)
{
    uint8_t was = (uint8_t)(cur >> 8);
    *nph = 0;
    if (mode < 0xC0) {
        cur = neg16(cur);
        if (!ph) {
            return cur;
        }
        *nph = (uint8_t)(ph - 1);
        if (mode < 0x80) {
            return (cur & 0x8000) ? cur : (uint16_t)((step >> 2) + cur);
        }
        return (cur & 0x8000) ? (uint16_t)(neg16((uint16_t)(step >> 2)) + cur) : cur;
    }
    if (!ph) {
        return neg16(cur);
    }
    *nph = (uint8_t)(ph - 1);
    if (cur & 0x8000) {
        cur = neg16(cur);
    }
    cur = (uint16_t)((step >> 2) + cur);
    return (was & 0x80) ? cur : neg16(cur);
}

/* $0903 + $09F6: per tick modulation, then the voice's volume and pitch.
   `voice` is the S-DSP voice; effects use their group's fade and no master
   volume or expression, and voices 7-6 take the effect pitch modifier. */
static IWRAM void track_output(Track *t, unsigned voice)
{
    uint8_t pan, v, y, tr, sw;
    unsigned s;
    if (t->vib_depth && (t->sfx || !t->vib_delay_n)) {
        uint16_t cur = t->vib_cur, old = t->vib_acc, acc = (uint16_t)(old + cur);
        uint8_t n;
        t->vib_acc = acc;
        if ((acc >> 8) != (old >> 8)) {
            uint8_t h = (uint8_t)((uint16_t)(acc << 1) >> 8);
            uint16_t sc = t->vib_scale, ofs = (uint16_t)((sc >> 8) * h + (((sc & 0xFF) * h) >> 8));
            if (h & 0x80) {
                ofs = (uint16_t)(ofs - sc);
            }
            t->vib_ofs = ofs;
        }
        n = (uint8_t)(t->vib_rate_n - 1);
        if (!n) {
            uint8_t nph;
            t->vib_cur = wave_step((uint8_t)(t->phase & 7), t->vib_step, cur, t->vib_depth, &nph);
            t->phase = (uint8_t)(nph | (t->phase & 0x70));
            n = t->vib_rate;
        }
        t->vib_rate_n = n;
    }
    if (t->trem_depth && !t->trem_delay_n) {
        uint16_t cur = t->trem_cur;
        uint8_t n;
        t->trem_acc = (uint16_t)(t->trem_acc + cur);
        n = (uint8_t)(t->trem_rate_n - 1);
        if (!n) {
            uint8_t nph;
            t->trem_cur =
                wave_step((uint8_t)(xcn(t->phase) & 7), t->trem_step, cur, t->trem_depth, &nph);
            t->phase = (uint8_t)(xcn(nph) | (t->phase & 7));
            n = t->trem_rate;
        }
        t->trem_rate_n = n;
    }
    sw = (uint8_t)(t->sweep_acc >> 8);
    s = (unsigned)(t->pan >> 8) + sw;
    if (sw & 0x80) {
        pan = s > 0xFF ? (uint8_t)s : 0;
    } else {
        pan = s > 0xFF ? 0xFF : (uint8_t)s;
    }
    pan = (uint8_t)~pan;
    if (audio_mono) {
        pan = 0x80;
    }
    v = (uint8_t)(t->vol >> 8);
    y = v;
    tr = (uint8_t)(t->trem_acc >> 8);
    if (tr) {
        unsigned pr = v * (uint8_t)(tr << 1);
        if (tr & 0x80) {
            y = (uint8_t)(pr >> 8);
        } else {
            s = (pr >> 8) + v;
            y = (uint8_t)s;
            if ((y & 0x80) && s > 0xFF) {
                y = 0x7F;
            }
        }
    }
    if (t->sfx) {
        y = (uint8_t)((y * (fx.fade[voice < 6] >> 8)) >> 8);
    } else {
        y = (uint8_t)((y * (seq.fade >> 8)) >> 8);
        y = (uint8_t)((y * t->expr) >> 8);
        y = (uint8_t)((y * seq.volume) >> 8);
    }
    t->out_l = (uint8_t)((y * pan) >> 8);
    t->out_r = (uint8_t)((y * (uint8_t)~pan) >> 8);
    t->out_pitch = (uint16_t)(t->pitch + t->vib_ofs);
    if (t->sfx && voice >= 6 && fx.pitch) {
        uint16_t p = t->out_pitch;
        t->out_pitch =
            (uint16_t)(((fx.pitch * (p >> 8) + ((fx.pitch * (p & 0xFF)) >> 8)) << 1) + p);
    }
}
