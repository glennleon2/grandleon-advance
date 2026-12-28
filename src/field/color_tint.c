#include "color_tint.h"
#include "battle_script.h"
#include <string.h>

enum CtTintPath color_tint_plan(CtTint *tint, const uint8_t fix[3], unsigned cgwsel,
                                unsigned cgadsub, int sub_empty, unsigned targets)
{
    unsigned prevent = (cgwsel >> 4) & 3, fixed = !(cgwsel & 2) || sub_empty;
    tint->r = fix[0];
    tint->g = fix[1];
    tint->b = fix[2];
    tint->subtract = (uint8_t)((cgadsub >> 7) & 1);
    /* The subscreen's own backdrop adds at full strength: half needs either a
       real subscreen pixel or CGWSEL's fixed colour. */
    tint->half = (uint8_t)((cgadsub >> 6) & 1 && !(cgwsel & 2));
    if (!fixed || !(cgadsub & targets) || prevent == 3) {
        return CT_TINT_NONE;
    }
    if (!(fix[0] | fix[1] | fix[2])) {
        return CT_TINT_NONE;
    }
    /* CGWSEL bits 4-5: 0 is colour math everywhere. */
    return prevent ? CT_TINT_WINDOW : CT_TINT_PALETTE;
}

void color_tint_curve(uint8_t curve[32], unsigned amount, unsigned subtract, unsigned half)
{
    unsigned c;
    for (c = 0; c < 32; c++) {
        int v = subtract ? (int)c - (int)amount : (int)c + (int)amount;
        if (half) {
            v /= 2;
        }
        curve[c] = (uint8_t)(v < 0 ? 0 : v > 31 ? 31 : v);
    }
}

void color_tint_apply(uint16_t *colors, unsigned first, unsigned last, const CtTint *t)
{
    uint8_t r[32], g[32], b[32];
    unsigned i;
    color_tint_curve(r, t->r, t->subtract, t->half);
    color_tint_curve(g, t->g, t->subtract, t->half);
    color_tint_curve(b, t->b, t->subtract, t->half);
    for (i = first; i < last; i++) {
        unsigned c = colors[i];
        colors[i] = (uint16_t)(r[c & 31] | g[(c >> 5) & 31] << 5 | b[(c >> 10) & 31] << 10);
    }
}

uint16_t color_tint_one(uint16_t color, const CtTint *t)
{
    color_tint_apply(&color, 0, 1, t);
    return color;
}

uint16_t __attribute__((optimize("O2"))) color_tint_mix(uint16_t primary, uint16_t operand,
                                                        unsigned mode)
{
    unsigned result = 0;
    for (unsigned shift = 0; shift < 15; shift += 5) {
        unsigned a = (primary >> shift) & 31, b = (operand >> shift) & 31;
        unsigned value = mode & 0x80 ? (a >= b ? a - b : 0) : a + b;
        if (mode & 0x40) {
            value >>= 1;
        }
        result |= (value > 31 ? 31 : value) << shift;
    }
    return (uint16_t)result;
}

enum { CT_FIT_MAX_EVB = 16, CT_FIT_SOLID_WEIGHT = 16 };

/* At most 240 nontransparent palette entries, each channel at most 31. */
typedef struct TintFitChannel {
    uint16_t histogram[32];
    uint16_t total;
    uint16_t input_sum;
    uint16_t target_sum;
    uint16_t reciprocal;
} TintFitChannel;

/* The GBA's alpha result for one channel with the solid at EVA 16. */
static unsigned tint_fit_output(unsigned pixel, unsigned solid, unsigned evb)
{
    unsigned value = (pixel * evb + solid * CT_FIT_SOLID_WEIGHT) >> 4;
    return value > 31 ? 31 : value;
}

/* Squared error of one channel over its histogram, for this solid and EVB. */
static uint32_t tint_fit_error(const uint16_t histogram[32], const uint8_t curve[32],
                               unsigned solid, unsigned evb)
{
    uint32_t error = 0;
    for (unsigned pixel = 0; pixel < 32; pixel++) {
        if (!histogram[pixel]) {
            continue;
        }
        int difference = (int)tint_fit_output(pixel, solid, evb) - (int)curve[pixel];
        error += (uint32_t)histogram[pixel] * (uint32_t)(difference * difference);
    }
    return error;
}

/* The best solid value for one channel at this EVB: the mean offset, then its
   neighbours, since the GBA rounds down and saturates. */
static unsigned tint_fit_solid(const TintFitChannel *channel, const uint8_t curve[32], unsigned evb,
                               uint32_t *best_error)
{
    /* Sum h[p] * (16 * curve[p] - evb * p), factored without rounding.
       The histogram and curve stay fixed across all seventeen EVB trials. */
    int32_t offset_sum =
        (int32_t)channel->target_sum * CT_FIT_SOLID_WEIGHT - (int32_t)evb * channel->input_sum;
    unsigned magnitude = (unsigned)(offset_sum < 0 ? -offset_sum : offset_sum);
    unsigned divisor = channel->total * CT_FIT_SOLID_WEIGHT;
    unsigned quotient = magnitude * channel->reciprocal >> 16;
    if (divisor) {
        unsigned remainder = magnitude - quotient * divisor;
        if (remainder >= divisor) {
            ++quotient;
            remainder -= divisor;
        }
        if (remainder >= divisor) {
            ++quotient;
        }
    }
    /* |offset_sum| <= 31 * 16 * 240. A floor Q16 reciprocal is less
       than two below the exact quotient; two corrections retain signed truncation. */
    int mean = offset_sum < 0 ? -(int)quotient : (int)quotient;

    enum { CHANNEL_MAX = 31 };

    int low = mean - 1, high = mean + 1;
    unsigned first = low < 0 ? 0 : low > CHANNEL_MAX ? CHANNEL_MAX : (unsigned)low;
    unsigned last = high < 0 ? 0 : high > CHANNEL_MAX ? CHANNEL_MAX : (unsigned)high;
    unsigned best = first;
    *best_error = 0xffffffffu;
    /* Clamped neighbours can coincide; their first visit already owns the tie. */
    for (unsigned solid = first; solid <= last; solid++) {
        uint32_t error = tint_fit_error(channel->histogram, curve, solid, evb);
        if (error < *best_error) {
            *best_error = error;
            best = solid;
        }
    }
    return best;
}

/* Each channel can retain its seventeen EVB fits while another channel ramps. */
typedef struct TintFitCache {
    uint32_t error[CT_FIT_MAX_EVB + 1];
    uint16_t histogram[32];
    uint8_t solid[CT_FIT_MAX_EVB + 1];
    uint8_t amount;
    uint8_t half;
    uint8_t valid;
} TintFitCache;

static TintFitCache tint_fit_cache[3];

static void tint_fit_cached(TintFitCache *cache, const TintFitChannel *channel,
                            const uint8_t curve[32], unsigned amount, unsigned half)
{
    if (cache->valid && cache->amount == amount && cache->half == half) {
        unsigned pixel = 0;
        while (pixel < 32 && cache->histogram[pixel] == channel->histogram[pixel]) {
            ++pixel;
        }
        if (pixel == 32) {
            return;
        }
    }
    for (unsigned evb = 0; evb <= CT_FIT_MAX_EVB; evb++) {
        cache->solid[evb] = (uint8_t)tint_fit_solid(channel, curve, evb, cache->error + evb);
    }
    memcpy(cache->histogram, channel->histogram, sizeof(cache->histogram));
    cache->amount = (uint8_t)amount;
    cache->half = (uint8_t)half;
    cache->valid = 1;
}

void color_tint_layer(CtTintLayer *layer, const CtTint *tint, const uint16_t palette[256],
                      unsigned rows)
{
    const uint8_t amount[3] = {tint->r, tint->g, tint->b};
    TintFitChannel channel_fit[3];
    uint8_t curve[3][32];

    if (!tint->subtract) {
        layer->solid = (uint16_t)(tint->r | tint->g << 5 | tint->b << 10);
        layer->bldalpha = tint->half ? 0x0808 : 0x1010;
        return;
    }
    memset(channel_fit, 0, sizeof(channel_fit));
    for (unsigned row = 0; row < 16; row++) {
        if (!(rows & (1u << row))) {
            continue;
        }
        for (unsigned i = row * 16 + 1; i < row * 16 + 16; i++) {
            for (unsigned channel = 0; channel < 3; channel++) {
                ++channel_fit[channel].histogram[(palette[i] >> (channel * 5)) & 31];
            }
        }
    }
    for (unsigned channel = 0; channel < 3; channel++) {
        TintFitChannel *fit = channel_fit + channel;
        color_tint_curve(curve[channel], amount[channel], 1, tint->half);
        for (unsigned pixel = 0; pixel < 32; pixel++) {
            unsigned count = fit->histogram[pixel];
            fit->total = (uint16_t)(fit->total + count);
            fit->input_sum = (uint16_t)(fit->input_sum + count * pixel);
            fit->target_sum = (uint16_t)(fit->target_sum + count * curve[channel][pixel]);
        }
        fit->reciprocal = fit->total ? (uint16_t)(4096u / fit->total) : 0;
        tint_fit_cached(tint_fit_cache + channel, fit, curve[channel], amount[channel], tint->half);
    }
    uint32_t best_error = 0xffffffffu;
    layer->solid = 0;
    layer->bldalpha = 0x1000;
    for (unsigned evb = 0; evb <= CT_FIT_MAX_EVB; evb++) {
        uint32_t error = 0;
        unsigned solid = 0;
        for (unsigned channel = 0; channel < 3; channel++) {
            const TintFitCache *cache = tint_fit_cache + channel;
            solid |= (unsigned)cache->solid[evb] << (channel * 5);
            error += cache->error[evb];
        }
        if (error < best_error) {
            best_error = error;
            layer->solid = (uint16_t)solid;
            layer->bldalpha = (uint16_t)(CT_FIT_SOLID_WEIGHT | evb << 8);
        }
    }
}

void color_tint_obj_indices(uint32_t row[2], uint32_t pixels, unsigned tinted, unsigned source,
                            unsigned destination)
{
    unsigned half, column;
    source <<= 4;
    destination <<= 4;
    for (half = 0; half < 2; half++) {
        uint32_t word = 0;
        for (column = 0; column < 4; column++) {
            unsigned index = pixels & 15;
            if (index) {
                word |= (index | ((tinted & 1) ? destination : source)) << (column * 8);
            }
            pixels >>= 4;
            tinted >>= 1;
        }
        row[half] = word;
    }
}

/* The base page's OBJ palette 4: blue rises by 4 a colour to colour 9, then falls. */
static void flash_ramp(uint16_t out[16], unsigned level)
{
    enum { PEAK = 9, STEP = 4, CHANNEL = 31, BLUE_SHIFT = 10 };

    out[0] = 0;
    for (unsigned i = 1; i < 16; i++) {
        unsigned blue = (i <= PEAK ? i - 1 : 2 * PEAK - 1 - i) * STEP;
        blue = blue > CHANNEL ? CHANNEL : blue;
        out[i] = (uint16_t)(blue * level / CT_TINT_FLASH_RAMP_FULL << BLUE_SHIFT);
    }
}

static uint16_t flash_colour(unsigned id, unsigned index)
{
    enum { FLASH_ROWS = 0x4D90, FLASH_ROW_BYTES = 24 };
    unsigned at = FLASH_ROWS + (id ? id - 1 : 0) * FLASH_ROW_BYTES + index * 2;

    return (uint16_t)((ct_battle_bank_d1[at & 0xFFFF] | ct_battle_bank_d1[(at + 1) & 0xFFFF] << 8) &
                      0x7FFF);
}

void color_tint_body_flash(uint16_t *out, unsigned first, unsigned id, unsigned turn)
{
    enum { ROW = 16 };

    unsigned start = first; /* the first colour of the turning run */

    while (start < CT_TINT_BODY_END) {
        unsigned length = ROW - start % ROW;

        for (unsigned i = 0; i < length; i++) {
            out[start - first + (i + turn) % length] =
                flash_colour(id, (start - first + i) % CT_TINT_FLASH_COLOURS);
        }
        start += length;
        if (start < CT_TINT_BODY_END) {
            out[start - first] = flash_colour(id, (start - first) % CT_TINT_FLASH_COLOURS);
            start++;
        }
    }
}

void color_tint_flash(uint16_t out[16], unsigned id, unsigned turn)
{
    if (turn >= CT_TINT_FLASH_RAMP) {
        flash_ramp(out, turn - CT_TINT_FLASH_RAMP);
        return;
    }
    unsigned i;
    out[0] = 0;
    for (i = 0; i < CT_TINT_FLASH_COLOURS; i++) {
        out[1 + (i + turn) % CT_TINT_FLASH_COLOURS] = flash_colour(id, i);
    }
    for (i = 13; i < 16; i++) {
        out[i] = 0x7FFF;
    }
}
