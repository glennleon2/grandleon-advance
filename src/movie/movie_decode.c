/* Native movie decoder: motion compensation, Huffman residuals, an 8x8 integer
   inverse transform and predictive sound. tools/MovieEncode.cs reconstructs
   with the same integer arithmetic, so pictures match it bit for bit. */
#include "movie_decode.h"
#include "movie_memory.h"

/* src/movie/movie_motion.s */
void movie_predict16(uint8_t *to, const uint8_t *from, int x, int y);
void movie_predict8(uint8_t *to, const uint8_t *from, int x, int y);

#define MOVIE_HOT \
    __attribute__((section(".movie_fast.text"), target("arm"), noinline, optimize("O2")))
#define INLINE static inline __attribute__((always_inline))

enum {
    COLUMNS = MOVIE_COLUMNS,
    ROWS = MOVIE_ROWS,
    CODE_BITS = 11,
    CODE_ENTRIES = 1 << CODE_BITS,
    MODE_INTER = 0,
    MODE_SPLIT = 1,
    MODE_INTRA = 2,
    MODE_PATTERN = 3,
    /* The dictionary's sets, as tools/movie_patterns.py writes them. */
    SMALL_SET_BYTES = 2048 * 16,
    LARGE_SET_BYTES = 512 * 64,
    MV_BIAS = 63,
    MV_ESCAPE = 127,
    MOVIE_REFERENCES = MOVIE_PICTURES - 1,
    /* What decode_macroblock says of a block; CLAMPED is a bit of MoviePicture.clamped. */
    CLAMPED = 1,
    REPEATED = 2,
    PICTURE_UNKNOWN = 256 /* more pictures than MoviePicture.still counts */
};

typedef struct {
    int16_t x, y;
} Mv;

/* Unread stream bits, left aligned; `count` of them are valid.
   src/movie/movie_residual.s knows this layout. */
typedef struct {
    uint32_t cache;
    int count;
    const uint16_t *next;
} Bits;

/* src/movie/movie_residual.s: read one 8x8 block's coefficients and add their inverse
   transform to the picture. */
void movie_add_residual(uint8_t *to, const uint16_t *codes, Bits *bits, const uint32_t *scales);

/* src/movie/movie_pattern.s: fill an 8x8 block from the dictionary, reading codes
   backwards from `codes`, and return where the next code ends. */
const uint16_t *movie_draw_small(uint8_t *to, const uint16_t *codes, const uint8_t *patterns);
const uint16_t *movie_draw_large(uint8_t *to, const uint16_t *codes, const uint8_t *patterns);

/* A table entry is a code's length << 12 | its 12-bit symbol. */
static uint16_t coefficient_codes[2][CODE_ENTRIES] MOVIE_FAST_DATA = {{0}};
static uint16_t mode_codes[CODE_ENTRIES] MOVIE_RAM, mv_codes[CODE_ENTRIES] MOVIE_RAM;
/* Scale << 16 | 0x100 << row | row << 3 | column of each coefficient, in stream order,
   for fine and for coarse pictures. */
static uint32_t dequant[2][64] MOVIE_FAST_DATA = {0};
/* The table of the current picture. */
static const uint32_t *scales MOVIE_FAST_DATA = dequant[0];
static Bits stream MOVIE_FAST_DATA = {0};
/* The end of the current picture's unread pattern codes. */
static const uint16_t *pattern_codes MOVIE_FAST_DATA = 0;
static const uint8_t *pattern_sets MOVIE_FAST_DATA = 0;
static Mv motion[ROWS][COLUMNS] MOVIE_FAST_DATA = {{{0}}};

static const uint8_t zigzag[64] = {0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,
                                   12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6,  7,  14, 21, 28,
                                   35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
                                   58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};

/* ---- Bits ------------------------------------------------------------- */

INLINE void refill(Bits *b)
{
    if (b->count < 16) {
        b->cache |= (uint32_t)*b->next++ << (16 - b->count);
        b->count += 16;
    }
}

INLINE unsigned take(Bits *b, int count)
{
    refill(b);
    unsigned value = b->cache >> (32 - count);
    b->cache <<= count;
    b->count -= count;
    return value;
}

INLINE unsigned symbol(Bits *b, const uint16_t *codes)
{
    refill(b);
    unsigned entry = codes[b->cache >> (32 - CODE_BITS)];
    unsigned length = entry >> 12;
    b->cache <<= length;
    b->count -= length;
    return entry & 0xFFF;
}

INLINE int signed10(unsigned value)
{
    return (int32_t)(value << 22) >> 22;
}

/* Fill a lookup table from the stream's canonical code list. */
static const uint16_t *read_codes(const uint16_t *in, uint16_t *codes)
{
    unsigned count = *in++;
    unsigned at = 0;
    while (count--) {
        unsigned entry = *in++;
        unsigned copies = 1u << (CODE_BITS - (entry >> 12));
        while (copies--) {
            codes[at++] = entry;
        }
    }
    return in;
}

/* ---- Prediction ------------------------------------------------------- */

INLINE uint32_t average_up(uint32_t a, uint32_t b)
{
    return (a | b) - (((a ^ b) & 0xFEFEFEFEu) >> 1);
}

INLINE uint32_t average_down(uint32_t a, uint32_t b)
{
    return (a & b) + (((a ^ b) & 0xFEFEFEFEu) >> 1);
}

/* One row of a 4x4 chroma part, half a pixel right when `across` is set. */
INLINE uint32_t predict_word(const uint8_t *from, int across)
{
    unsigned shift = ((uintptr_t)from & 3) * 8;
    const uint32_t *in = (const uint32_t *)((uintptr_t)from & ~3u);
    uint32_t pixels = in[0];
    if (!(shift | across)) {
        return pixels;
    }
    uint32_t held = in[1];
    if (shift) {
        pixels = pixels >> shift | held << (32 - shift);
    }
    return across ? average_up(pixels, pixels >> 8 | held >> shift << 24) : pixels;
}

MOVIE_HOT static void predict4(uint8_t *to, const uint8_t *from, int x, int y)
{
    int across = x & 1;
    from += (y >> 1) * MOVIE_STRIDE + (x >> 1);
    uint32_t above = y & 1 ? predict_word(from, across) : 0;
    for (int row = 4; row; row--) {
        uint32_t pixels = 0;
        if (y & 1) {
            uint32_t below = predict_word(from + MOVIE_STRIDE, across);
            pixels = average_down(above, below);
            above = below;
        } else {
            pixels = predict_word(from, across);
        }
        *(uint32_t *)to = pixels;
        from += MOVIE_STRIDE;
        to += MOVIE_STRIDE;
    }
}

/* Fill an 8x8 block from the pixels above and to the left of it. */
MOVIE_HOT static void predict_intra(uint8_t *to, unsigned mode, int has_left, int has_top)
{
    const uint32_t grey = 0x80808080u;
    const uint32_t *above = (const uint32_t *)(to - MOVIE_STRIDE);
    uint32_t *out = (uint32_t *)to;
    uint32_t top0 = has_top ? above[0] : grey;
    uint32_t top1 = has_top ? above[1] : grey;
    if (mode >= 2 && has_left) {
        for (int y = 8; y; y--) {
            uint32_t left = ((const uint8_t *)out)[-1];
            left |= left << 8;
            left |= left << 16;
            if (mode == 2) {
                out[0] = left;
                out[1] = left;
            } else {
                out[0] = average_down(top0, left);
                out[1] = average_down(top1, left);
            }
            out += MOVIE_STRIDE / 4;
        }
        return;
    }
    if (mode >= 2) {
        top0 = mode == 2 ? grey : average_down(top0, grey);
        top1 = mode == 2 ? grey : average_down(top1, grey);
    } else if (mode == 0) {
        const uint32_t lanes = 0x00FF00FFu;
        uint32_t pairs =
            (top0 & lanes) + (top0 >> 8 & lanes) + (top1 & lanes) + (top1 >> 8 & lanes);
        unsigned top = (pairs + (pairs << 16)) >> 16;
        unsigned left = 8 * 128;
        if (has_left) {
            const uint8_t *beside = to - 1;
            left = 0;
            for (int y = 8; y; y--) {
                left += *beside;
                beside += MOVIE_STRIDE;
            }
        }
        if (has_left != has_top) {
            left = top = has_left ? left : top;
        }
        top0 = (left + top + 8) >> 4;
        top0 |= top0 << 8;
        top0 |= top0 << 16;
        top1 = top0;
    }
    for (int y = 8; y; y--) {
        out[0] = top0;
        out[1] = top1;
        out += MOVIE_STRIDE / 4;
    }
}

/* ---- Pictures --------------------------------------------------------- */

INLINE int median(int a, int b, int c)
{
    int low = a < b ? a : b;
    int high = a < b ? b : a;
    return c < low ? low : c > high ? high : c;
}

INLINE int limit(int value, int low, int high)
{
    return value < low ? low : value > high ? high : value;
}

INLINE Mv predict_motion(int mx, int my)
{
    const Mv none = {0, 0};
    Mv left = mx ? motion[my][mx - 1] : none;
    Mv guess = left;
    if (my) {
        Mv top = motion[my - 1][mx];
        Mv corner = motion[my - 1][mx < COLUMNS - 1 ? mx + 1 : mx - 1];
        guess.x = median(left.x, top.x, corner.x);
        guess.y = median(left.y, top.y, corner.y);
    }
    guess.x = limit(guess.x, -32 * mx, 32 * (COLUMNS - 1 - mx));
    guess.y = limit(guess.y, -32 * my, 32 * (ROWS - 1 - my));
    return guess;
}

INLINE int motion_step(void)
{
    unsigned code = symbol(&stream, mv_codes);
    return code == MV_ESCAPE ? signed10(take(&stream, 10)) : (int)code - MV_BIAS;
}

INLINE void predict_macroblock(uint8_t *luma, uint8_t *chroma, int back, Mv mv)
{
    movie_predict16(luma, luma + back, mv.x, mv.y);
    movie_predict8(chroma, chroma + back, mv.x >> 1, mv.y >> 1);
    movie_predict8(chroma + 120, chroma + 120 + back, mv.x >> 1, mv.y >> 1);
}

/* The distance to the picture a whole block is moved from: 0 for the last one,
   10 and 11 for the two before it. */
INLINE int take_distance(const int distances[MOVIE_REFERENCES])
{
    if (!take(&stream, 1)) {
        return distances[0];
    }
    return distances[1 + take(&stream, 1)];
}

/* Decode one 16x16 block; `distances` lead from it to the earlier pictures.
   Returns REPEATED when it is the last picture's, which is not written when the
   ring already holds it there (`current`), or else whether it needs CLAMPED
   colours. */
MOVIE_HOT static int decode_macroblock(uint8_t *luma, uint8_t *chroma,
                                       const int distances[MOVIE_REFERENCES], int mx, int my,
                                       int current)
{
    int back = distances[0];
    Mv mv = predict_motion(mx, my);
    unsigned code = symbol(&stream, mode_codes);
    int clamped = code & 1 ? CLAMPED : 0;
    code >>= 1;
    if (!code) {
        int still = !(mv.x | mv.y);
        motion[my][mx] = mv;
        if (!still || !current) {
            predict_macroblock(luma, chroma, back, mv);
        }
        return still ? REPEATED : clamped;
    }
    unsigned mode = (code - 1) >> 6;
    unsigned coded = (code - 1) & 63;
    uint8_t *at[6] = {luma,   luma + 8,    luma + 8 * MOVIE_STRIDE, luma + 8 * MOVIE_STRIDE + 8,
                      chroma, chroma + 120};
    if (mode == MODE_PATTERN) {
        const Mv none = {0, 0};
        const uint8_t *small = pattern_sets;
        const uint8_t *large = small + 2 * SMALL_SET_BYTES;
        motion[my][mx] = none;
        for (int i = 0; i < 6; i++) {
            if (i == 4) {
                small += SMALL_SET_BYTES;
                large += LARGE_SET_BYTES;
            }
            if (coded >> i & 1) {
                pattern_codes = movie_draw_small(at[i], pattern_codes, small);
            } else {
                pattern_codes = movie_draw_large(at[i], pattern_codes, large);
            }
        }
        return clamped;
    }
    if (mode == MODE_INTRA) {
        unsigned modes = take(&stream, 10);
        const Mv none = {0, 0};
        motion[my][mx] = none;
        for (int i = 0; i < 6; i++) {
            unsigned how = modes >> (i < 4 ? 8 - 2 * i : 0) & 3;
            int inner = i < 4;
            predict_intra(at[i], how, mx || (inner && i & 1), my || (inner && i & 2));
            if (coded >> i & 1) {
                movie_add_residual(at[i], coefficient_codes[0], &stream, scales);
            }
        }
        return clamped;
    }
    if (mode == MODE_INTER) {
        back = take_distance(distances);
        mv.x += motion_step();
        mv.y += motion_step();
        predict_macroblock(luma, chroma, back, mv);
    } else {
        for (int i = 0; i < 4; i++) {
            uint8_t *part = chroma + (i & 1) * 4 + (i >> 1) * 4 * MOVIE_STRIDE;
            mv.x += motion_step();
            mv.y += motion_step();
            movie_predict8(at[i], at[i] + back, mv.x, mv.y);
            predict4(part, part + back, mv.x >> 1, mv.y >> 1);
            predict4(part + 120, part + 120 + back, mv.x >> 1, mv.y >> 1);
        }
    }
    motion[my][mx] = mv;
    for (int i = 0; coded; i++, coded >>= 1) {
        if (coded & 1) {
            movie_add_residual(at[i], coefficient_codes[1], &stream, scales);
        }
    }
    return clamped;
}

MOVIE_HOT void movie_decode_picture(MoviePicture *ring, unsigned number)
{
    MoviePicture *out = &ring[number % MOVIE_PICTURES];
    const MoviePicture *last = &ring[(number + MOVIE_PICTURES - 1) % MOVIE_PICTURES];
    /* `out` still holds the picture this many places back. */
    unsigned age = number < MOVIE_PICTURES ? PICTURE_UNKNOWN : MOVIE_PICTURES;
    int distances[MOVIE_REFERENCES];
    for (unsigned back = 0; back < MOVIE_REFERENCES; back++) {
        const MoviePicture *earlier = &ring[(number + MOVIE_PICTURES - 1 - back) % MOVIE_PICTURES];
        distances[back] = earlier->pixels - out->pixels;
    }
    unsigned words = *stream.next++;
    const uint16_t *end = stream.next + (words & 0x7FFF);
    scales = dequant[words >> 15];
    pattern_codes = end;
    stream.cache = 0;
    stream.count = 0;
    for (int my = 0; my < ROWS; my++) {
        uint8_t *luma = out->pixels + my * 16 * MOVIE_STRIDE;
        uint8_t *chroma = out->pixels + (MOVIE_CODED_ROWS + my * 8) * MOVIE_STRIDE;
        unsigned clamped = 0;
        for (int mx = 0; mx < COLUMNS; mx++) {
            unsigned run = last->still[my][mx] + 1u;
            int block =
                decode_macroblock(luma + mx * 16, chroma + mx * 8, distances, mx, my, run >= age);
            if (block == REPEATED) {
                block = last->clamped[my] >> (COLUMNS - 1 - mx) & CLAMPED;
            } else {
                run = 0;
            }
            clamped = clamped << 1 | (unsigned)block;
            out->still[my][mx] = run > 255 ? 255 : run;
        }
        out->clamped[my] = clamped;
    }
    stream.next = end;
}

/* Integer square root of a transform basis norm product, as the encoder rounds it:
   round(step * 64 / (norm[v] * norm[u])). */
static unsigned scale_for(unsigned step, unsigned v, unsigned u)
{
    /* Squared basis norms times 128: rows 0 and 4, odd rows, rows 2 and 6. */
    static const uint16_t squared[8] = {1024, 1156, 640, 1156, 1024, 1156, 640, 1156};
    /* value = step * 64 * 128 / sqrt(product); find the nearest integer. */
    uint64_t product = (uint64_t)squared[v] * squared[u];
    uint64_t target = (uint64_t)step * 8192;
    unsigned value = 0;
    target *= target;
    for (unsigned bit = 1u << 14; bit; bit >>= 1) {
        uint64_t twice = 2 * (value + bit) - 1;
        if (twice * twice * product <= 4 * target) {
            value += bit;
        }
    }
    return value ? value : 1;
}

int movie_decode_begin(const MovieHeader *movie, const uint8_t *patterns)
{
    pattern_sets = patterns;
    if (movie->magic != MOVIE_MAGIC) {
        return 0;
    }
    const uint16_t *in = (const uint16_t *)(movie + 1);
    in = read_codes(in, coefficient_codes[0]);
    in = read_codes(in, coefficient_codes[1]);
    in = read_codes(in, mode_codes);
    in = read_codes(in, mv_codes);
    for (unsigned i = 0; i < 64; i++) {
        unsigned position = zigzag[i];
        for (int coarse = 0; coarse < 2; coarse++) {
            dequant[coarse][i] = scale_for(movie->steps[coarse], position >> 3, position & 7)
                                     << 16 |
                                 0x100u << (position >> 3) | position;
        }
    }
    stream.next = in;
    return 1;
}

/* ---- Sound ------------------------------------------------------------ */

/* src/movie/movie_sound.s knows this layout. */
typedef struct {
    int32_t history[4]; /* the last samples, the newest last */
    int32_t weights[4]; /* what each counts in predicting the next, times 1 << 13 */
} SoundState;

/* src/movie/movie_sound.s: decode `slices` slices from `in`. */
void movie_decode_slices(int8_t *out, const uint32_t *in, unsigned slices,
                         const int32_t levels[][MOVIE_SOUND_LEVELS], SoundState *state);

static const uint32_t *sound_next MOVIE_RAM;
static SoundState sound_state MOVIE_RAM;
/* What each code of a scale adds to the prediction. */
static int32_t sound_levels[MOVIE_SOUND_SCALES][MOVIE_SOUND_LEVELS] MOVIE_FAST_DATA = {{0}};

void movie_sound_begin(const MovieHeader *movie)
{
    static const uint16_t scale_factors[MOVIE_SOUND_SCALES] = {
        1, 7, 21, 45, 84, 138, 211, 304, 421, 562, 731, 928, 1157, 1419, 1715, 2048};
    static const uint8_t level_quarters[MOVIE_SOUND_LEVELS / 2] = {3, 10, 18, 28};
    sound_next = (const uint32_t *)((const uint8_t *)movie + movie->sound_offset);
    for (unsigned i = 0; i < 4; i++) {
        sound_state.history[i] = 0;
        sound_state.weights[i] = 0;
    }
    sound_state.weights[2] = -(1 << 13);
    sound_state.weights[3] = 1 << 14;
    for (unsigned scale = 0; scale < MOVIE_SOUND_SCALES; scale++) {
        for (unsigned size = 0; size < MOVIE_SOUND_LEVELS / 2; size++) {
            int32_t level = (scale_factors[scale] * level_quarters[size] + 2) >> 2;
            sound_levels[scale][2 * size] = level;
            sound_levels[scale][2 * size + 1] = -level;
        }
    }
}

void movie_sound_decode(int8_t *out, unsigned slices)
{
    movie_decode_slices(out, sound_next, slices, sound_levels, &sound_state);
    sound_next += slices * MOVIE_SLICE_WORDS;
}
