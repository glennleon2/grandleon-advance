/* Native C3/0307 arithmetic. No generated frames or interpreted CPU code. */
#include "epoch_crash.h"
#include "byte_access.h"
#include "epoch_crash_assets.h"
#include <string.h>
#pragma GCC optimize("O2")

unsigned epoch_crash_scale_begin(uint8_t *w)
{
    bank_store16(w, 0x23, 0xA00);
    bank_store16(w, 0x2D, 0x200);
    bank_store16(w, 0x2F, 0x200);
    unsigned step = bank_load16(w, 0x27);
    bank_store16(w, 0x29, step << 1);
    bank_store16(w, 0x25, 0x21);
    bank_store16(w, 0x1F, 4);
    bank_store16(w, 0x2B, 0x400);
    bank_store16(w, 0x33, 0); /* C3/0307 STZ $33 */
    return step >> 15;
}

/* C3/0309: DEC $25, ADC $27 and the row. Pixels go to `out` (the C3/0307
   row buffer) or, with `recipe`, only the row's source is recorded. */
__attribute__((section(".work_epoch.text"), target("arm"), noinline)) static int
scale_row(uint8_t *w, const CtRaceIo *io, uint32_t *out, CtEpochScaleRecipe *recipe,
          unsigned *carry)
{
    unsigned remaining = (bank_load16(w, 0x25) - 1) & 65535;
    unsigned dst = bank_load16(w, 0x2D), previous = bank_load16(w, 0x31), address = 0;
    bank_store16(w, 0x25, remaining); /* 0309 DEC $25 */
    if (remaining) {
        /* $27 is live, whereas $29 was fixed at job start. */
        unsigned acc = (bank_load16(w, 0x33) + bank_load16(w, 0x27) + *carry) & 65535;
        bank_store16(w, 0x33, acc);
        unsigned offset = (acc >> 1) & 0xFFC0, limit = bank_load16(w, 0x2B);
        *carry = offset >= limit;
        if ((offset - limit) & 0x8000) {
            address = (offset + bank_load16(w, 0x23)) & 65535;
            if (dst < 0x200 || dst >= 0xA00 || ((dst - 0x200) & 31)) {
                CtSeqFault(io, dst, CT_SEQ_FAULT_MEMORY);
                return -1;
            }
            unsigned index = (dst - 0x200) / 32;
            if (address == previous) {
                /* $7F:01E0..01FF is the setup's zero guard row. */
                if (recipe) {
                    recipe->source[index] = dst == 0x200 ? CT_EPOCH_ROW_ZERO : CT_EPOCH_ROW_REPEAT;
                } else if (dst == 0x200) {
                    memset(out, 0, 32);
                } else {
                    memcpy(out + index * 8, out + index * 8 - 8, 32); /* 0344 MVN */
                }
            } else {
                unsigned step = bank_load16(w, 0x29), groups = bank_load16(w, 0x1F) * 2;
                unsigned extent = step * 8 * groups, source = address - 0xA00;
                if (groups != 8 || extent > 65535 || source >= 0x1000 ||
                    source + (extent >> 8) + 1 >= 0x1000) {
                    CtSeqFault(io, address, CT_SEQ_FAULT_MEMORY);
                    return -1;
                }
                const uint8_t *in = ct_epoch_ship_pixels + source;
                if (recipe) {
                    recipe->source[index] = (uint16_t)source;
                    recipe->step = (uint16_t)step;
                } else {
                    CtEpochScaleRecipe one;
                    static const uint16_t first_row[1] = {0};
                    one.source[0] = (uint16_t)source;
                    one.step = (uint16_t)step;
                    one.rows = 1;
                    epoch_crash_scale_image(&one, out + index * 8, first_row, 1, 1);
                }
                unsigned x = extent - step * 7;
                for (unsigned i = 0; i < 8; i++, x += step) {
                    w[0x3B + i] = (uint8_t)(in[x >> 8] >> 4);
                }
                /* The last 16-bit source read leaves its neighbour in $43. */
                w[0x43] = in[(extent >> 8) + 1];
                bank_store16(w, 0x31, address);
                bank_store16(w, 0x35, 0);
            }
            if (recipe) {
                recipe->rows = (uint8_t)(index + 1);
            }
            dst += 32;
            bank_store16(w, 0x2D, dst);
            bank_store16(w, 0x2F, dst);
            *carry = 0; /* 051C CLC / ADC */
            return 1;
        }
    }
    unsigned old_end = bank_load16(w, 0x37), borrow = 1 - *carry;
    unsigned tail = (old_end - dst - borrow) & 65535; /* 031B SBC $2D */
    *carry = old_end >= dst + borrow;
    if (!(tail & 0x8000) && tail) {
        unsigned end = dst + tail + 2;
        if (dst < 0x200 || end > 0xA02) {
            CtSeqFault(io, dst, CT_SEQ_FAULT_MEMORY);
            return -1;
        }
        if (out && dst < 0xA00) {
            memset((uint8_t *)out + dst - 0x200, 0, (end < 0xA00 ? end : 0xA00) - dst);
        }
    }
    bank_store16(w, 0x37, dst);
    return 0;
}

int epoch_crash_scale_row(uint8_t *w, const CtRaceIo *io, uint32_t *out, unsigned *carry)
{
    return scale_row(w, io, out, 0, carry);
}

int epoch_crash_scale_row_source(uint8_t *w, const CtRaceIo *io, CtEpochScaleRecipe *recipe,
                                 unsigned *carry)
{
    return scale_row(w, io, 0, recipe, carry);
}

/* 0320..0340: eight groups of eight 4-bit pixels, each the source byte at
   x + step * k (8.8 fixed point). Once per shown image, from the record. */
__attribute__((section(".fast_epoch"), target("arm"), noinline)) void
epoch_crash_scale_image(const CtEpochScaleRecipe *recipe, uint32_t *out, const uint16_t *offset,
                        unsigned stride, unsigned count)
{
    uint16_t column[64];
    for (unsigned k = 0, x = recipe->step; k < 64; k++, x += recipe->step) {
        column[k] = (uint16_t)(x >> 8);
    }
    for (unsigned r = 0; r < count; r++) {
        uint32_t *row = out + offset[r];
        unsigned source = r < recipe->rows ? recipe->source[r] : CT_EPOCH_ROW_ZERO;
        if (source == CT_EPOCH_ROW_REPEAT && r) {
            const uint32_t *above = out + offset[r - 1];
            for (unsigned g = 0; g < 8; g++) {
                row[g * stride] = above[g * stride];
            }
            continue;
        }
        if (source >= CT_EPOCH_ROW_ZERO) {
            for (unsigned g = 0; g < 8; g++) {
                row[g * stride] = 0;
            }
            continue;
        }
        const uint8_t *in = ct_epoch_ship_pixels + source;
        const uint16_t *at = column;
        for (unsigned g = 0; g < 8; g++, at += 8) {
            row[g * stride] = (uint32_t)(in[at[0]] & 15) | (uint32_t)(in[at[1]] & 15) << 4 |
                              (uint32_t)(in[at[2]] & 15) << 8 | (uint32_t)(in[at[3]] & 15) << 12 |
                              (uint32_t)(in[at[4]] & 15) << 16 | (uint32_t)(in[at[5]] & 15) << 20 |
                              (uint32_t)(in[at[6]] & 15) << 24 | (uint32_t)(in[at[7]] & 15) << 28;
        }
    }
}

int epoch_crash_scale_advance(CtEpochScaleJob *job, uint8_t *w, const CtRaceIo *io, uint32_t *rows,
                              unsigned clocks)
{
    enum { IDLE, BOOT, SAMPLE_WIDTH, ROW_PREFIX, ROW_BODY, FINISH, READY };

    if (job->phase == READY) {
        return 1;
    }
    if (job->phase == IDLE) {
        if (bank_load16(w, 0x21)) {
            return 1;
        }
        job->phase = BOOT;
        job->wait = 260; /* $8278 to LDA $27 at $828C */
    }
    for (;;) {
        if (job->wait > clocks) {
            job->wait -= clocks;
            return 0;
        }
        clocks -= job->wait;
        job->wait = 0;
        /* At an exact instruction boundary, the next NMI can run before
           LDA/ADC samples a live request. A completed STA $21 is different:
           its result is already visible at this boundary. */
        if (!clocks && job->phase != FINISH) {
            return 0;
        }
        switch (job->phase) {
        case BOOT:
            job->carry = (uint8_t)epoch_crash_scale_begin(w);
            job->phase = SAMPLE_WIDTH;
            job->wait = 336;
            break; /* to C3/0309 */
        case SAMPLE_WIDTH:
        case ROW_BODY:
            job->phase = ROW_PREFIX;
            /* Stop before ADC $27, or before the final tail clear. */
            job->wait = bank_load16(w, 0x25) == 1 ? 68 : 90;
            break;
        case ROW_PREFIX: {
            unsigned remaining = bank_load16(w, 0x25), dst = bank_load16(w, 0x2D),
                     old_end = bank_load16(w, 0x37);
            unsigned acc = (bank_load16(w, 0x33) + bank_load16(w, 0x27) + job->carry) & 65535;
            unsigned offset = (acc >> 1) & 0xFFC0;
            unsigned repeat = ((offset + bank_load16(w, 0x23)) & 65535) == bank_load16(w, 0x31);
            unsigned tail_carry = remaining == 1 ? job->carry : offset >= bank_load16(w, 0x2B);
            unsigned carry = job->carry;
            int result = epoch_crash_scale_row(w, io, rows, &carry);
            job->carry = (uint8_t)carry;
            if (result < 0) {
                return -1;
            }
            if (result) {
                job->phase = ROW_BODY;
                job->wait = (repeat ? 2024 : 26114) - 90;
            } else {
                unsigned tail = (old_end - dst - (1 - tail_carry)) & 65535;
                unsigned clear = tail & 0x8000 ? 130 : !tail ? 142 : 228 + (tail + 1) * 46;
                /* RTL, PHD/JSR, $B574's full 64-tile conversion, PLD/PLB,
                   and STA $21. Native pixels require no planar conversion,
                   but they must not become uploadable before this work ends. */
                job->phase = FINISH;
                job->wait = (remaining == 1 ? 0 : 126) + clear + 74312;
            }
            break;
        }
        case FINISH:
            bank_store16(w, 0x21, 1);
            job->phase = READY;
            return 1;
        default:
            CtSeqFault(io, job->phase, CT_SEQ_FAULT_MEMORY);
            return -1;
        }
    }
}

/* One pass of the main thread $8278 between two NMIs. `progress` is how far
 * the original had come at the next NMI (ct_epoch_scale_progress): bits 0-6
 * the calls of this image whose ADC $27 had run (0x7F: none begun), bit 7 its
 * completed image ($21). Each row reads the live $27, so running exactly the
 * original's calls before each NMI reproduces each image. A row whose ADC had
 * run is finished here at once; its pixels do not depend on the NMI.
 * Returns 1 while an image waits for hook $824A, 0 while one is being made. */
int epoch_crash_scale_pass(CtEpochScalePass *pass, uint8_t *w, const CtRaceIo *io,
                           unsigned progress)
{
    enum {
        SCALER_CALLS = 0x21,
        PROGRESS_CALLS = 0x7F,
        PROGRESS_IDLE = 0x7F,
        PROGRESS_READY = 0x80
    };

    unsigned target = progress & PROGRESS_CALLS;
    if (bank_load16(w, 0x21)) {
        return 1; /* 8278 LDA $21 / BNE -> RTS */
    }
    if (!pass->active) {
        if (progress == PROGRESS_IDLE) {
            return 0;
        }
        pass->carry = (uint8_t)epoch_crash_scale_begin(w);
        pass->active = 1;
        pass->finished = 0;
        pass->recipe.rows = 0;
    }
    while (!pass->finished && SCALER_CALLS - bank_load16(w, 0x25) < target) {
        unsigned carry = pass->carry;
        int result = epoch_crash_scale_row_source(w, io, &pass->recipe, &carry);
        pass->carry = (uint8_t)carry;
        if (result < 0) {
            return -1;
        }
        if (!result) {
            pass->finished = 1;
        }
    }
    if (SCALER_CALLS - bank_load16(w, 0x25) != target ||
        ((progress & PROGRESS_READY) && !pass->finished)) {
        CtSeqFault(io, 0x8278, CT_SEQ_FAULT_BUDGET);
        return -1;
    }
    if (!(progress & PROGRESS_READY)) {
        return 0;
    }
    bank_store16(w, 0x21, 1); /* after $B574's conversion */
    pass->active = 0;
    return 1;
}

/* Synchronous leaf harness. The game backend must schedule scale_row and the
 * completed tile upload separately; this convenience function has no cadence. */
void epoch_crash_thread(uint8_t *w, const CtRaceIo *io, uint32_t *rows)
{
    if (bank_load16(w, 0x21)) {
        return;
    }
    unsigned carry = epoch_crash_scale_begin(w);
    for (unsigned row = 0; row < 33; row++) {
        int result = epoch_crash_scale_row(w, io, rows, &carry);
        if (result < 0) {
            return;
        }
        if (!result) {
            bank_store16(w, 0x21, 1);
            return;
        }
    }
    CtSeqFault(io, 0x25, CT_SEQ_FAULT_MEMORY);
}
