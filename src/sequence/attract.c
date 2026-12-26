#include "attract.h"
#include "byte_access.h"
#include "attract_oam.h"
#include "attract_relative.h"
#include "attract_raster_patch.h"
#include "audio.h"
#include "platform.h"
#include "bit_count.h"
#include "render.h"
#include "storage_codec.h"
#include "sequence_stream.h"
#include "sequence_math.h"
#include <string.h>

/* Stream opcodes; see tools/snes_frame_converter.py. OP_RASTER_RELATIVE is a
   raster coded against the previous one (src/sequence/attract_relative.h). */
enum { OP_END, OP_CHUNKS, OP_PALETTE, OP_OAM, OP_RASTER, OP_AUDIO, OP_RASTER_RELATIVE };

enum {
    RASTER_FIRST_MASK = 31,
    RASTER_SPATIAL = 0x0020,
    RASTER_WIDTH_MASK = 0x3f,
    RASTER_AFFINE_FIRST = 8,
    RASTER_AFFINE_END = 12,
    RASTER_BRIGHTNESS_COLUMN = 21,
};

/* Two raster pages: DMA0 reads one while the next frame decodes the other.
   Lines1..160 hold only the words that change down the screen. */
static uint32_t row0[2][VIDEO_RASTER_WORDS] __attribute__((aligned(4)));
static uint32_t lines[2][160 * VIDEO_RASTER_WORDS] __attribute__((aligned(4)));
typedef char AttractScratchSize[sizeof(lines) == ATTRACT_SCRATCH_BYTES ? 1 : -1];

void *attract_scratch(void)
{
    return lines;
}

static const uint32_t *pending_raster;
static uint16_t palette[512] __attribute__((aligned(4)));
static uint16_t oam[512] __attribute__((aligned(4)));
static const uint8_t *cursor;
static const uint8_t *stream_pool;
static unsigned stream_frames;
static const uint8_t *packed_cursor, *packed_end;
static const CtSequenceStream *stream_tail;
static unsigned history_head, history_used;
static unsigned idle_frames;
static unsigned position, page;
static uint8_t live_field, field_brightness, field_bg1, field_bg2;
static uint32_t field_bg[2], field_scroll[3];
/* Source colours for foreground compositing. The VBlank upload uses palette[]. */
static uint16_t field_colors[240] RECORDED_DATA;
/* Debugger: cycles of the last call (net of VBlank), chunk runs, raster segments. */
volatile uint32_t g_attract_debug[4];

static void stream_begin(void)
{
    unsigned i;
    position = 0;
    page = 0;
    /* The extractor's VRAM model starts empty: blank tile slot 0, black
       palette, hidden sprites and an all-black first raster. */
    if (live_field) {
        field_brightness = 15;
        field_bg1 = render_field_plane_mask(1) & 7;
        field_bg2 = render_field_plane_mask(2) & 7;
        field_bg[0] = g_video.bgcnt[0] | (uint32_t)g_video.bgcnt[1] << 16;
        field_bg[1] = g_video.bgcnt[2];
        for (i = 0; i < 3; i++) {
            field_scroll[i] = g_video.scroll[i][0] | (uint32_t)g_video.scroll[i][1] << 16;
        }
        for (i = 0; i < 240; i++) {
            field_colors[i] = palette[i] = REG16(0x05000000 + i * 2);
        }
        memset(palette + 240, 0, sizeof palette - 240 * sizeof *palette);
    } else {
        platform_fill32(0, (volatile void *)0x06000000, 8);
        memset(palette, 0, sizeof palette);
    }
    for (i = 0; i < 128; i++) {
        oam[i * 4] = 0x0200;
        oam[i * 4 + 1] = oam[i * 4 + 2] = oam[i * 4 + 3] = 0;
    }
    platform_queue_copy(palette, (volatile void *)0x05000000, sizeof palette / 4);
    platform_queue_copy(oam, (volatile void *)0x07000000, sizeof oam / 4);
    memset(row0, 0, sizeof row0);
    row0[0][1] = 0x0008;
    row0[0][20] = 0x00e0;
    row0[0][21] = 16;
    g_video.raster = row0[0];
    g_video.raster_lines = lines[0];
    g_video.raster_first = g_video.raster_width = 0;
    pending_raster = 0;
}

/* render.c's battle cache lives in these rows while no demo runs. */
void render_battle_scratch_release(void);

const CtSequenceStream *sequence_stream_find(uint8_t selector)
{
    for (unsigned i = 0; i < ct_sequence_stream_count; i++) {
        if (ct_sequence_streams[i].selector == selector) {
            return ct_sequence_streams + i;
        }
    }
    return 0;
}

void attract_begin_sequence(const CtSequenceStream *s)
{
    platform_frame_bank(PLATFORM_BANK_RECORDED);
    render_battle_scratch_release();
    packed_cursor = s->stream;
    packed_end = s->end;
    history_head = history_used = idle_frames = 0;
    stream_tail = s->tail ? s : 0;
    stream_pool = ct_sequence_stream_pool;
    stream_frames = s->frames;
    live_field = s->live_field;
    stream_begin();
}

/* Spatial packets cover the whole row. Most changes are in the four
   contiguous affine words or the brightness word. */
static inline __attribute__((always_inline)) const uint32_t *
raster_run(const uint32_t *words, uint32_t *row, unsigned mask, unsigned width, unsigned spatial)
{
    if (!spatial) {
        for (unsigned column = 0; column < width; ++column) {
            if (mask >> column & 1) {
                row[column] = *words++;
            }
        }
        return words;
    }
    unsigned low = mask & ((1u << RASTER_AFFINE_FIRST) - 1);
    for (unsigned column = 0; low; ++column, low >>= 1) {
        if (low & 1) {
            row[column] = *words++;
        }
    }
    for (unsigned column = RASTER_AFFINE_FIRST; column < RASTER_AFFINE_END; ++column) {
        if (mask >> column & 1) {
            row[column] += *words++;
        }
    }
    unsigned high = mask >> RASTER_AFFINE_END;
    if (high == 1u << (RASTER_BRIGHTNESS_COLUMN - RASTER_AFFINE_END)) {
        row[RASTER_BRIGHTNESS_COLUMN] = *words++;
        return words;
    }
    for (unsigned column = RASTER_AFFINE_END; high; ++column, high >>= 1) {
        if (high & 1) {
            row[column] = *words++;
        }
    }
    return words;
}

/* Full rasters transfer all 22 I/O words on each line. Three ARM block
   copies leave the HBlank buffer ready without a per-word loop. */
static RECORDED_HOT void copy_full_raster_row(uint32_t *dest, const uint32_t *source)
{
    _Static_assert(VIDEO_RASTER_WORDS == 22, "Full display raster row size");
    __asm__ volatile("ldmia %[source]!, {r2-r9}\n"
                     "stmia %[dest]!, {r2-r9}\n"
                     "ldmia %[source]!, {r2-r9}\n"
                     "stmia %[dest]!, {r2-r9}\n"
                     "ldmia %[source], {r2-r7}\n"
                     "stmia %[dest], {r2-r7}\n"
                     : [source] "+&r"(source), [dest] "+&r"(dest)
                     :
                     : "r2", "r3", "r4", "r5", "r6", "r7", "r8", "r9", "memory");
}

/* Expand only the newest raster. The race and dithered-cloud scenes change
   most registers on every line, so decode in ARM from IWRAM. */
static RECORDED_HOT void decode_raster(void)
{
    const uint32_t *w = pending_raster;
    unsigned header = *w++, first = header & RASTER_FIRST_MASK,
             width = (header >> 8) & RASTER_WIDTH_MASK, segments = header >> 16, s, i;
    uint32_t *dst;
    page ^= 1;
    for (i = 0; i < VIDEO_RASTER_WORDS; i++) {
        row0[page][i] = *w++;
    }
    dst = lines[page];
    {
        uint32_t part[VIDEO_RASTER_WORDS];
        for (i = 0; i < width; i++) {
            part[i] = row0[page][first + i];
        }
        for (s = 0; s < segments; s++) {
            uint32_t head = *w++, mask = head >> 8;
            unsigned count = head & 255;
            w = raster_run(w, part, mask, width, header & RASTER_SPATIAL);
            while (count--) {
                if (width == VIDEO_RASTER_WORDS) {
                    copy_full_raster_row(dst, part);
                } else {
                    for (i = 0; i < width; i++) {
                        dst[i] = part[i];
                    }
                }
                dst += width;
            }
        }
    }
    g_video.raster = row0[page];
    g_video.raster_lines = lines[page];
    g_video.raster_first = (uint8_t)first;
    g_video.raster_width = (uint8_t)width;
    pending_raster = 0;
}

/* The compact raster starts with zero-line segments describing source
   perspective spans. Other registers still use ordinary raster deltas. */
static RECORDED_HOT __attribute__((optimize("O2"))) void decode_perspective(void)
{
    const uint32_t *w = pending_raster;
    unsigned header = *w++, first = header & RASTER_FIRST_MASK, width = (header >> 8) & 127;
    uint32_t part[VIDEO_RASTER_WORDS];
    page ^= 1;
    uint32_t *base = row0[page], *dst = lines[page];
    for (unsigned i = 0; i < VIDEO_RASTER_WORDS; i++) {
        base[i] = part[i] = *w++;
    }
    const uint32_t *span = w;
    while (!(*w & 255)) {
        w += 7;
    }
    const uint32_t *span_end = w;
    unsigned count = 0;
    for (unsigned y = 0; y <= 160; y++) {
        uint32_t *out = base + first;
        if (y) {
            if (!count) {
                uint32_t run = *w++;
                count = run & 255;
                w = raster_run(w, part + first, run >> 8, width, header & RASTER_SPATIAL);
            }
            --count;
            out = dst;
            dst += width;
            if (width == VIDEO_RASTER_WORDS) {
                copy_full_raster_row(out, part);
            } else if (width == 4) {
                out[0] = part[first];
                out[1] = part[first + 1];
                out[2] = part[first + 2];
                out[3] = part[first + 3];
            } else {
                for (unsigned i = 0; i < width; i++) {
                    out[i] = part[first + i];
                }
            }
        }
        if (span == span_end) {
            continue;
        }
        unsigned h = span[1], line = y - (h & 255), length = (h >> 8) & 255;
        if (line >= length) {
            continue;
        }
        /* Original C3/8042 patches the divider loop to DEX/DEX or INX/INX.
           Span bits31/30 retain that direction and two-line distance step. */
        unsigned divisor = (h >> 16) & 0x3FFF;
        uint32_t x = span[5], v = span[6];
        if (divisor) {
            int pa = (int32_t)span[2], pb = (int32_t)span[3];
            unsigned distance = line << ((h >> 30) & 1);
            divisor = (h & 0x80000000u) ? divisor - distance : divisor + distance;
            int a = (int)sequence_div16x8((unsigned)(pa < 0 ? -pa : pa), divisor);
            int b = (int)sequence_div16x8((unsigned)(pb < 0 ? -pb : pb), divisor);
            if (pa < 0) {
                a = -a;
            }
            if (pb < 0) {
                b = -b;
            }
            int dx = (int16_t)span[4], dy = (int16_t)(span[4] >> 16) + (int)line;
            out[8 - first] = (uint16_t)a | ((uint32_t)(uint16_t)b << 16);
            out[9 - first] = (uint16_t)-b | ((uint32_t)(uint16_t)a << 16);
            x += (uint32_t)(a * dx) + (uint32_t)(b * dy);
            v -= (uint32_t)(b * dx);
            v += (uint32_t)(a * dy);
        } else {
            x += span[3] * line;
            v += span[4] * line;
        }
        out[10 - first] = x & 0x0FFFFFFFu;
        out[11 - first] = v & 0x0FFFFFFFu;
        if (line + 1 == length) {
            span += 7;
        }
    }
    g_video.raster = base;
    g_video.raster_lines = lines[page];
    g_video.raster_first = (uint8_t)first;
    g_video.raster_width = (uint8_t)width;
    pending_raster = 0;
}

/* The only caller of the op 4 decoders. With a second direct caller, or the
   relative decoders in this file, GCC predicates decode_perspective's run
   loop, which costs the Epoch crash about 2,400 cycles a frame. */
static RECORDED_HOT void decode_absolute(void)
{
    if (*pending_raster & 0x8000) {
        decode_perspective();
    } else {
        decode_raster();
    }
}

/* Bit 0 of pending_raster (raster words are aligned) marks
   OP_RASTER_RELATIVE, so no other state is added. */
static RECORDED_HOT void decode_relative(void)
{
    const uint32_t *w = (const uint32_t *)((uintptr_t)pending_raster & ~(uintptr_t)1),
                   *previous = lines[page];
    unsigned window;
    page ^= 1;
    window = (*w & 0x8000) ? attract_relative_perspective(w, previous, row0[page], lines[page])
                           : attract_relative_raster(w, previous, row0[page], lines[page]);
    g_video.raster = row0[page];
    g_video.raster_lines = lines[page];
    g_video.raster_first = (uint8_t)window;
    g_video.raster_width = (uint8_t)(window >> 8);
    pending_raster = 0;
}

/* Expand the raster the frame left pending. */
static RECORDED_HOT void decode_pending(void)
{
    if ((uintptr_t)pending_raster & 1) {
        decode_relative();
    } else {
        decode_absolute();
    }
}

/* OP_RASTER_RELATIVE, out of apply_frame's loop. It adds to the lines of
   the raster before it, so that one is expanded now even if a later frame
   replaces it; the packer keeps op 4 where playback catches up
   (tools/stream_relative_raster.py), so this stays rare. Returns the
   command's end. */
static RECORDED_HOT const uint8_t *relative_raster_command(const uint8_t *at)
{
    const uint32_t *w = (const uint32_t *)(((uintptr_t)at + 3) & ~(uintptr_t)3);
    unsigned segments = *w >> 16;
    if (pending_raster) {
        decode_pending();
    }
    pending_raster = (const uint32_t *)((uintptr_t)w | 1);
    w += 1 + VIDEO_RASTER_WORDS;
    while (segments--) {
        w += 1 + popcount32(*w >> 8);
    }
    return (const uint8_t *)w;
}

/* One stream frame. Chunk copies go to the VBlank queue (DMA3 straight from
   ROM); OAM, palette and raster are double-buffered shadows. */
static RECORDED_HOT void apply_frame(int *palette_changed, int *oam_changed)
{
    for (;;) {
        unsigned op = *cursor++;
        if (op == OP_END) {
            break;
        }
        if (op == OP_CHUNKS) {
            unsigned runs = load16(cursor), i;
            cursor += 2;
            for (i = 0; i < runs; i++, cursor += 8) {
                unsigned chunk = load16(cursor), count = load16(cursor + 6);
                const uint8_t *source =
                    (const uint8_t *)((uintptr_t)stream_pool + load32(cursor + 2) * 32u);
                platform_queue_copy(source, (volatile void *)(0x06000000u + chunk * 32u),
                                    count * 8u);
            }
        } else if (op == OP_PALETTE) {
            unsigned start = load16(cursor), count = load16(cursor + 2), i;
            cursor += 4;
            for (i = 0; i < count; i++, cursor += 2) {
                palette[(start + i) & 511] = (uint16_t)load16(cursor);
            }
            *palette_changed = 1;
        } else if (op == OP_OAM) {
            unsigned count = *cursor++, i;
            for (i = 0; i < count; i++, cursor += 7) {
                uint16_t *entry = oam + (cursor[0] & 127) * 4;
                entry[0] = (uint16_t)load16(cursor + 1);
                entry[1] = (uint16_t)load16(cursor + 3);
                entry[2] = (uint16_t)load16(cursor + 5);
            }
            *oam_changed = 1;
        } else if (op == OP_RASTER) {
            const uint32_t *w = (const uint32_t *)(((uintptr_t)cursor + 3) & ~(uintptr_t)3);
            unsigned segments = *w >> 16;
            pending_raster = w;
            w += 1 + VIDEO_RASTER_WORDS;
            while (segments--) {
                w += 1 + popcount32(*w >> 8);
            }
            cursor = (const uint8_t *)w;
        } else if (op == OP_AUDIO) {
            audio_command(cursor[0], cursor[1], cursor[2], cursor[3]);
            cursor += 4;
        } else if (op == OP_RASTER_RELATIVE) {
            cursor = relative_raster_command(cursor);
        } else if (op - (OP_OAM_FIELDS + OAM_PARTIAL_FIRST) <=
                   OAM_PARTIAL_LAST - OAM_PARTIAL_FIRST) {
            cursor = attract_apply_oam_fields(oam, cursor, op - OP_OAM_FIELDS);
            *oam_changed = 1;
        } else if (op - (OP_OAM_XOR + OAM_PARTIAL_FIRST) <= OAM_FULL_MASK - OAM_PARTIAL_FIRST) {
            cursor = attract_apply_oam_xor(oam, cursor, op - OP_OAM_XOR);
            *oam_changed = 1;
        } else if (op == OP_OAM_MOTION) {
            cursor = attract_apply_oam_motion(oam, cursor);
            *oam_changed = 1;
        } else if (op == OP_RASTER_PATCH) {
            cursor = attract_raster_patch(cursor, &pending_raster);
        } else {
            position = stream_frames; /* corrupt stream: stop rather than misread */
            return;
        }
    }
    ++position;
}

/* The menu's scratch supplies 16 KiB of history and two 8 KiB frame pages.
   Preserve the page holding a deferred raster while applying later frames. */
enum {
    STREAM_WORDS = CT_STORAGE_HISTORY / sizeof(uint32_t),
    STREAM_WORD_MASK = STREAM_WORDS - 1,
    STREAM_IDLE_MODE = 3,
};

static int prepare_idle_frame(uint8_t *history)
{
    static const uint8_t end_frame = OP_END;

    --idle_frames;
    ((uint32_t *)history)[history_head] = 0;
    history_head = (history_head + 1) & STREAM_WORD_MASK;
    if (history_used < STREAM_WORDS) {
        ++history_used;
    }
    cursor = &end_frame;
    return 1;
}

static int prepare_frame(void)
{
    uint8_t *scratch = render_storage_scratch(), *output = scratch + CT_STORAGE_HISTORY;
    const uint8_t *source, *next;
    unsigned header, size, stored, mode, offset, first, words;
    if (idle_frames) {
        return prepare_idle_frame(scratch);
    }
    if (packed_cursor == packed_end && stream_tail) {
        packed_cursor = stream_tail->tail;
        packed_end = stream_tail->tail_end;
        stream_tail = 0;
    }
    if (packed_cursor + 4 > packed_end) {
        return 0;
    }
    header = load32(packed_cursor);
    size = header & 8191;
    stored = (header >> 13) & 8191;
    offset = (header >> 26) & 3;
    mode = (header >> 28) & 3;
    if (mode == STREAM_IDLE_MODE) {
        if (!size || stored || offset) {
            return 0;
        }
        idle_frames = size;
        packed_cursor += sizeof(uint32_t);
        return prepare_idle_frame(scratch);
    }
    if (!size || size > STREAM_FRAME_PAGE - 4 || !stored) {
        return 0;
    }
    words = (size + offset + 3) / 4;
    source = packed_cursor + 4 + (mode == 1 ? 0 : offset);
    next = (const uint8_t *)(((uintptr_t)source + stored + 3) & ~(uintptr_t)3);
    if (next > packed_end) {
        return 0;
    }
    packed_cursor = next;
    if (mode != 1) {
        if (stored != size) {
            return 0;
        }
        cursor = source;
    } else {
        uintptr_t raster = (uintptr_t)pending_raster;
        if (raster >= (uintptr_t)output && raster < (uintptr_t)output + STREAM_FRAME_PAGE) {
            output += STREAM_FRAME_PAGE;
        }
        if ((stored & 1) ||
            !ct_storage_word_decode(
                (uint32_t *)(void *)output, words, (const uint16_t *)(const void *)source,
                stored / 2, (const uint32_t *)(const void *)scratch, history_head, history_used)) {
            return 0;
        }
        cursor = output + offset;
    }
    if (mode == 2) {
        history_head = history_used = 0;
        return 1;
    }
    first = 4096 - history_head;
    if (first > words) {
        first = words;
    }
    memcpy(scratch + history_head * 4, cursor - offset, first * 4);
    if (words > first) {
        memcpy(scratch, cursor - offset + first * 4, (words - first) * 4);
    }
    history_head = (history_head + words) & 4095;
    history_used += words;
    if (history_used > 4096) {
        history_used = 4096;
    }
    return 1;
}

static unsigned field_window(unsigned source)
{
    unsigned mask = source & 0x30;
    if (source & 1) {
        mask |= field_bg1;
    }
    if (source & 2) {
        mask |= field_bg2;
    }
    if (source & 4) {
        mask |= 8;
    }
    return mask;
}

static int compose_field_row(uint32_t *row)
{
    if (!(row[0] & 0x0800)) {
        return 0; /* Original forced blank. */
    }
    row[0] |= (field_bg1 | field_bg2) << 8;
    unsigned mosaic = row[19] ? field_bg1 : 0;
    row[2] = field_bg[0] | ((mosaic & 1) ? 0x40u : 0) | ((mosaic & 2) ? 0x400000u : 0);
    row[3] |= field_bg[1] | ((mosaic & 4) ? 0x40u : 0);
    for (unsigned i = 0; i < 3; i++) {
        row[4 + i] = field_scroll[i];
    }
    uint32_t masks = row[18];
    row[18] = field_window(masks) | field_window(masks >> 8) << 8 | field_window(masks >> 16) << 16;
    /* The native composite already includes both source planes. Blend
       separately drawn BG2 over BG1 using the original half-add. */
    unsigned blend = row[20], top = field_window(blend & 3), sub = field_window((blend >> 8) & 3);
    row[20] = (row[20] & 0xffff0000) | 0x40 | (top & ~sub) | ((sub & ~top) << 8);
    unsigned brightness = 15 - row[21];
    if (brightness == field_brightness) {
        return 0;
    }
    field_brightness = brightness;
    for (unsigned i = 0; i < 240; i++) {
        unsigned c = field_colors[i];
        palette[i] = (uint16_t)(((c & 31) * brightness + 7) / 15 |
                                (((c >> 5 & 31) * brightness + 7) / 15) << 5 |
                                (((c >> 10 & 31) * brightness + 7) / 15) << 10);
    }
    return 1;
}

int attract_frame(unsigned frames)
{
    int palette_changed = 0, oam_changed = 0;
    uint32_t start = platform_cycles() - g_vblank_cycles;
    g_attract_debug[1] = g_attract_debug[2] = 0;
    pending_raster = 0;
    while (frames-- && position < stream_frames) {
        if (!prepare_frame()) {
            position = stream_frames;
            break;
        }
        apply_frame(&palette_changed, &oam_changed);
    }
    if (pending_raster) {
        decode_pending();
        if (live_field) {
            palette_changed |= compose_field_row(row0[page]);
        }
    }
    g_attract_debug[0] = platform_cycles() - g_vblank_cycles - start;
    if (palette_changed) {
        platform_queue_copy(palette, (volatile void *)0x05000000, sizeof palette / 4);
    }
    if (oam_changed) {
        platform_queue_copy(oam, (volatile void *)0x07000000, sizeof oam / 4);
    }
    return position < stream_frames;
}

void attract_end(void)
{
    g_video.raster = 0;
    g_video.raster_width = 0;
    platform_frame_bank(PLATFORM_BANK_FIELD);
}

enum { CARD_SCREEN_WORDS = 240 * 160 / 2, CARD_WORD_SHIFT = 16 };

#define CARD_RUNS_TAG (1u << 31)

/* One fill followed by the occupied row spans. The recorded bank keeps the
   loop between the short DMA transfers out of cartridge code. */
static RECORDED_HOT __attribute__((optimize("O2"))) void show_card_spans(const uint32_t *card,
                                                                         volatile uint32_t *vram)
{
    unsigned runs = *card++ & ~CARD_RUNS_TAG;
    platform_fill32(0, vram, CARD_SCREEN_WORDS);
    for (unsigned run = 0; run < runs; ++run) {
        uint32_t header = *card++;
        unsigned offset = (uint16_t)header;
        unsigned count = header >> CARD_WORD_SHIFT;
        platform_copy32(card, vram + offset, count);
        card += count;
    }
}

void attract_show_card(const uint32_t *card)
{
    volatile uint32_t *const vram = (volatile uint32_t *)0x06000000u;

    /* Stop HBlank before taking VRAM and copy the one original still. */
    g_video.raster = 0;
    g_video.raster_width = 0;
    REG32(0x040000B8) = 0;
    REG_DISPCNT = 0x0080;
    if (*card & CARD_RUNS_TAG) {
        show_card_spans(card, vram);
    } else {
        platform_copy32(card, vram, CARD_SCREEN_WORDS);
    }
    g_video.dispcnt = 0x0403;
    g_video.bldcnt = g_video.bldalpha = g_video.bldy = 0;
}

unsigned attract_position(void)
{
    return position;
}
