#ifndef CTA_FIELD_SEQUENCE_H
#define CTA_FIELD_SEQUENCE_H
#include <stdint.h>
#include "event_vm.h"
#include "field_iris.h"
#include "opening_assets.h"

enum {
    FIELD_SEQUENCE_NONE,
    FIELD_SEQUENCE_COLOR,
    FIELD_SEQUENCE_BG3,
    FIELD_SEQUENCE_BG23,
    FIELD_SEQUENCE_BG1
};

enum { FIELD_SEQUENCE_BG1_COPY = 1 }; /* Alternate layout's BG2 reads BG1 art. */

enum { FIELD_SEQUENCE_PULSE_RESTORE = 6 };

/* A circle persists after its source service finishes, until superseded or
   explicitly closed. These four host bytes describe the published raster. */
typedef struct FieldSequence {
    uint8_t kind, x, y, radius, stage, remaining;
} FieldSequence;

void field_sequence_reset(FieldSequence *sequence);
/* Original FF97–9A. parameters holds97's three extra operands, or NULL for
   operand-less forms. Returns zero without mutation for other selectors. */
int field_sequence_command(FieldSequence *sequence, EventVm *vm, unsigned selector,
                           const uint8_t *parameters);
/* C0/232A,238A,2514,2589: one original field-main-loop service visit. */
void field_sequence_tick(FieldSequence *sequence, EventVm *vm);
/* FF9E's inner106-VBlank loop owns the field; scripts/player pause while
   this is true. Audio and rendering still tick normally. */
int field_sequence_blocking(const EventVm *vm);
/* C0/2514 and 2589 replace these plane counters after the camera visit. */
int field_sequence_scroll(const FieldSequence *sequence, const EventVm *vm, unsigned bg,
                          unsigned axis, int *position);
/* Give a field effect independently masked and scrolling planes. */
const CtGbaBg *field_sequence_layers(const CtGbaBg *base, unsigned count, unsigned kind);
void field_sequence_build(const FieldSequence *sequence, uint16_t lines[FIELD_IRIS_LINES]);
/* FD:C5E2 updates 16 horizontal offsets that repeat down the source screen. */
void field_bg3_wave(uint8_t phase, uint16_t source_x, int8_t offsets[16]);
#endif
