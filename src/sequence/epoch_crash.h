#ifndef CTA_EPOCH_CRASH_H
#define CTA_EPOCH_CRASH_H
#include "sequence_core.h"

enum {
    CT_EPOCH_SETUP_A = 0x200,
    CT_EPOCH_SETUP_B,
    CT_EPOCH_MATRIX,
    CT_EPOCH_THREAD,
    CT_EPOCH_OAM_LIST,
    CT_EPOCH_HOOK,
    CT_EPOCH_WINDOW
};

int epoch_crash_open(uint8_t *low, const CtRaceIo *io);
int epoch_crash_frame(uint8_t *low, uint16_t joy, const CtRaceIo *io);
/* Native picture leaves; presentation owns hardware shadows and GPU assets. */
unsigned epoch_crash_picture_task(uint8_t *low, unsigned slot, unsigned task, const CtRaceIo *io);
void epoch_crash_matrix(uint8_t *low, const CtRaceIo *io);
void epoch_crash_oam_list(uint8_t *low, unsigned list);
unsigned epoch_crash_scale_begin(uint8_t *low);
/* One original scaler row. 1 = row, 0 = finished, -1 = invalid request.
 * Read $27 on each call: an intervening NMI can change vertical sampling. */
int epoch_crash_scale_row(uint8_t *low, const CtRaceIo *io, uint32_t *rows, unsigned *carry);

typedef struct CtEpochScaleJob {
    uint32_t wait;
    uint8_t phase, carry;
    uint16_t reserved;
} CtEpochScaleJob;

/* Advance by original main-thread work clocks. No frame-indexed schedule.
 * Clear the job after hook $824A uploads its completed image. */
int epoch_crash_scale_advance(CtEpochScaleJob *job, uint8_t *low, const CtRaceIo *io,
                              uint32_t *rows, unsigned source_clocks);
void epoch_crash_thread(uint8_t *low, const CtRaceIo *io, uint32_t *rows);

/* Where each 32-byte row of a scaled image comes from: a source offset in
 * ct_epoch_ship_pixels, the row above again (0344 MVN), or the zero guard
 * row. Rows from `rows` on are zero. */
enum { CT_EPOCH_SCALE_ROWS = 64, CT_EPOCH_ROW_REPEAT = 0xFFFF, CT_EPOCH_ROW_ZERO = 0xFFFE };

typedef struct CtEpochScaleRecipe {
    uint16_t source[CT_EPOCH_SCALE_ROWS];
    uint16_t step; /* $29, fixed for the job */
    uint8_t rows, reserved;
} CtEpochScaleRecipe;

/* One row's control arithmetic only (as epoch_crash_scale_row), recording
 * the row's source instead of its pixels. */
int epoch_crash_scale_row_source(uint8_t *low, const CtRaceIo *io, CtEpochScaleRecipe *recipe,
                                 unsigned *carry);
/* The first `count` rows of a recorded image. Row r, group g goes to
 * out[offset[r] + g * stride]: the C3/0307 row buffer (offset r * 8, stride
 * 1) or OBJ tiles. */
void epoch_crash_scale_image(const CtEpochScaleRecipe *recipe, uint32_t *out,
                             const uint16_t *offset, unsigned stride, unsigned count);

typedef struct CtEpochScalePass {
    uint8_t active, finished, carry, reserved;
    CtEpochScaleRecipe recipe; /* the image being scaled */
} CtEpochScalePass;

/* One main-thread pass to the original's recovered progress (bits 0-6 calls,
 * bit 7 $21). 1 = an image waits for hook $824A (pass->recipe), 0 = in
 * progress, -1 fault. */
int epoch_crash_scale_pass(CtEpochScalePass *pass, uint8_t *low, const CtRaceIo *io,
                           unsigned progress);
#endif
