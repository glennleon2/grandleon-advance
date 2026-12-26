#include "field_sequence.h"

void field_bg3_wave(uint8_t phase, uint16_t source_x, int8_t offsets[16])
{
    /* C0:FF30, copied by FD:C5F3..C6A1 in every other word. The
       source's consecutive ADC instructions carry into the next line. */
    static const int8_t wave[32] = {0, 1,  2,  3,  4,  5,  5,  6,  6,  6,  5,  5,  4,  3,  2,  1,
                                    0, -1, -2, -3, -4, -5, -5, -6, -6, -6, -5, -5, -4, -3, -2, -1};
    unsigned i, carry = 0;
    for (i = 0; i < 16; i++) {
        int step = wave[((phase >> 1) + 2 * i) & 31];
        unsigned sum = (unsigned)source_x + (uint16_t)step + carry;
        offsets[i] = (int8_t)(step + (int)carry);
        carry = sum >> 16;
    }
}

void field_sequence_reset(FieldSequence *s)
{
    s->kind = FIELD_SEQUENCE_NONE;
    s->x = s->y = s->radius = s->stage = s->remaining = 0;
}

int field_sequence_command(FieldSequence *s, EventVm *v, unsigned selector, const uint8_t *p)
{
    uint8_t *m = v->system;
    (void)s;
    switch (selector) {
    case 0x97:
        if (!p) {
            return 0;
        }
        m[0x13a] = p[0];
        m[0x13b] = p[1];
        m[0x13c] = 0;
        m[0x13d] = p[2];
        m[0x139] = 4;
        return 1;
    case 0x98:
        m[0x139] = 5;
        return 1;
    case 0x99:
        m[0x139] = 7;
        return 1;
    case 0x9a:
        m[0x139] = 9;
        return 1;
    case 0x9e:
        s->kind = FIELD_SEQUENCE_NONE;
        s->stage = s->remaining = 0;
        return 1;
    default:
        return 0;
    }
}

static void publish(FieldSequence *s, uint8_t *m, unsigned kind, unsigned x, unsigned y,
                    unsigned radius)
{
    s->kind = (uint8_t)kind;
    s->x = (uint8_t)x;
    s->y = (uint8_t)y;
    s->radius = (uint8_t)radius;
    m[0x350] = (uint8_t)x;
    m[0x352] = (uint8_t)y;
    m[0x354] = (uint8_t)radius;
    m[0x128] |= 0x20;
}

void field_sequence_tick(FieldSequence *s, EventVm *v)
{
    uint8_t *m = v->system;
    unsigned service = m[0x139];
    if (service == 0x0c) {
        /* C0/264F..2724 is an inner blocking loop, not106 passes through
           the actor scheduler. Its five waits are33,20,32,20,1 frames. */
        if (s->stage < 5 || m[0x1df9]) {
            ++m[0x1dfb];
        }
        if (!s->stage) {
            unsigned i;
            s->stage = 1;
            s->remaining = 33;
            s->kind = FIELD_SEQUENCE_NONE;
            for (i = 0; i < 2; i++) {
                m[0x1d9b + i] = m[0x1d8b + i] = m[0x1d8d + i] = m[0x1d9d + i] = m[0x1d8f + i] =
                    m[0x1d91 + i] = 0;
            }
            m[0x146] = 2;
            m[EVENT_FIELD_TM] = 0x13;
            m[EVENT_FIELD_TMW] = m[0x1dfd] = 0x11;
            m[EVENT_FIELD_TSW] = m[0x1d7f];
            m[0x1dff] = 0x20;
        }
        if (s->stage == 1) {
            if (--s->remaining) {
                return;
            }
            s->stage = 2;
            s->remaining = 20;
            m[0x13c] = 1;
            m[0x1dff] = 20;
            return;
        }
        if (s->stage >= 2 && s->stage <= 4) {
            m[0xbd9] = 0x22;
            m[0xbda] = m[0xbdb] = 0;
            publish(s, m, FIELD_SEQUENCE_BG1, 0x78, 0x20, m[0x13c]);
            if (s->stage == 2) {
                m[0x13c] += 2;
            } else if (s->stage == 4) {
                m[0x13c] -= 2;
            }
            m[0x1dff] = --s->remaining;
            if (!s->remaining) {
                ++s->stage;
                s->remaining = (uint8_t)(s->stage == 3 ? 32 : s->stage == 4 ? 20 : 1);
                m[0x1dff] = s->remaining;
            }
            return;
        }
        m[0x139] = 0x0d;
        m[0x1dfd] = 0;
        m[0xbd9] = m[0xbda] = m[0xbdb] = 0;
        m[EVENT_FIELD_TMW] = m[EVENT_FIELD_TSW] = 0;
        m[0x128] &= (uint8_t)~0x20;
        s->kind = FIELD_SEQUENCE_NONE;
        s->stage = FIELD_SEQUENCE_PULSE_RESTORE;
        s->remaining = 0;
        return;
    }
    s->stage = s->remaining = 0;
    if (service == 4 || service == 5) {
        unsigned radius = m[0x13c];
        if (service == 4) {
            /* The zero-limit case deliberately publishes radius255 before
               its byte increment wraps back to0, as C0/2384 does. */
            if (radius >= m[0x13d]) {
                m[0x139] = 0;
                radius = (radius - 1) & 255;
            }
        } else {
            if (!radius) {
                m[0x139] = 0;
                m[0xbd9] = m[0xbda] = m[0xbdb] = 0;
                m[0xbde] = 2;
                m[EVENT_FIELD_TMW] = m[EVENT_FIELD_TSW] = 0;
                m[0x121] = m[0x122] = 0xe0;
                m[0x128] &= (uint8_t)~0x20;
                s->kind = FIELD_SEQUENCE_NONE;
                return;
            }
            radius = (radius - 1) & 255;
        }
        m[0xbd9] = m[0xbda] = 0;
        m[0xbdb] = 0x20;
        m[0xbde] = 0x12;
        m[EVENT_FIELD_TMW] = m[EVENT_FIELD_TSW] = 0x17;
        publish(s, m, FIELD_SEQUENCE_COLOR, m[0x13a], m[0x13b], radius);
        m[0x13c] = (uint8_t)(service == 4 ? radius + 1 : radius);
    } else if (service == 7 || service == 8 || service == 9 || service == 10) {
        unsigned third = service >= 9;
        m[0xbd9] = (uint8_t)(third ? 0x20 : 0);
        m[0xbda] = (uint8_t)(third ? 2 : 3);
        m[0xbdb] = 0;
        m[0xbde] = 0x22;
        m[EVENT_FIELD_TMW] = 0x17;
        m[EVENT_FIELD_TSW] = 0;
        m[0x1d8d] = 0;
        m[0x1d8e] = 1;
        if (!third) {
            m[0x1d8f] = 0x1d;
            m[0x1d90] = 0xf0;
            m[0x1d91] = 0xc0;
            m[0x1d92] = 1;
        } else {
            m[0xbdf] = m[0xbe0] = 4;
            m[EVENT_FIELD_TM] = m[0xbd7] = 4;
            m[EVENT_FIELD_TS] = m[0xbd8] = 0x13;
        }
        publish(s, m, third ? FIELD_SEQUENCE_BG23 : FIELD_SEQUENCE_BG3, 0x7c, 6,
                third ? 0x27 : 0x29);
        m[0x139] = (uint8_t)(service == 7 || service == 9 ? service + 1 : 0);
    } else if (service == 1 || service == 2 || service == 3 || service == 6 || service == 14) {
        /* The next source screen owner supersedes this published circle. */
        s->kind = FIELD_SEQUENCE_NONE;
    }
}

int field_sequence_blocking(const EventVm *v)
{
    return v->system[0x139] == 0x0c;
}

int field_sequence_scroll(const FieldSequence *s, const EventVm *v, unsigned bg, unsigned axis,
                          int *position)
{
    unsigned at;
    if (s->kind != FIELD_SEQUENCE_BG3 && s->kind != FIELD_SEQUENCE_BG23) {
        return 0;
    }
    if (bg == 1 && axis) {
        at = 0x1d8d;
    } else if (bg == 2) {
        at = 0x1d8f + axis * 2;
    } else {
        return 0;
    }
    *position = (v->system[at] | (v->system[at + 1] & 3) << 8) + (axis ? 33 : 8);
    return 1;
}

const CtGbaBg *field_sequence_layers(const CtGbaBg *base, unsigned count, unsigned kind)
{
    static const CtGbaBg split[] = {
        {{5, 4}, 0, 0}, {{1, 0xff}, 1, 0}, {{0, 0xff}, 2, 0}, {{2, 0xff}, 2, 0}};
    static const CtGbaBg pulse[] = {{{1, 0xff}, 1, 0},
                                    {{0, 0xff}, 2, 0},
                                    {{2, 0xff}, 2, FIELD_SEQUENCE_BG1_COPY},
                                    {{3, 0xff}, 1, FIELD_SEQUENCE_BG1_COPY}};
    if (count != 4) {
        return base;
    }
    if (kind == FIELD_SEQUENCE_BG1 && base[0].source[0] == 1 && base[0].source[1] == 3 &&
        base[1].source[0] == 0 && base[1].source[1] == 0xff && base[2].source[0] == 2 &&
        base[2].source[1] == 0xff && base[3].source[0] == 4 && base[3].source[1] == 0xff) {
        return pulse;
    }
    if (kind != FIELD_SEQUENCE_BG3 && kind != FIELD_SEQUENCE_BG23) {
        return base;
    }
    /* BG3's two bands are disjoint within each source chip. FF9A uses
       both above the sub screen. FF99's fixed aperture has no low-band
       pixels, so the two can share a slot without moving visible art. */
    if (base[0].source[0] == 5 && base[0].source[1] == 0xff && base[1].source[0] == 1 &&
        base[1].source[1] == 0xff && base[2].source[0] == 0 && base[2].source[1] == 2 &&
        base[3].source[0] == 4 && base[3].source[1] == 0xff) {
        return split;
    }
    return base;
}

void field_sequence_build(const FieldSequence *s, uint16_t lines[FIELD_IRIS_LINES])
{
    if (s->kind == FIELD_SEQUENCE_BG1) {
        unsigned i;
        if (s->radius == 1) {
            for (i = 0; i < FIELD_IRIS_LINES; i++) {
                lines[i] = 0x0001;
            }
        }
        field_iris_build_mode(lines, s->x, s->y, s->radius, 0x80);
    } else {
        field_iris_build_mode(lines, s->x, s->y, s->radius,
                              (uint8_t)(s->kind == FIELD_SEQUENCE_COLOR));
    }
}
