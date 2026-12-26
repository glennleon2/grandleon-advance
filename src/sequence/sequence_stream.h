#ifndef CTA_SEQUENCE_STREAM_H
#define CTA_SEQUENCE_STREAM_H
#include <stdint.h>

/* Scripted C3 sequences captured from the original ROM by
   tools/extract_sequence_streams.py; the attract player runs them. */
typedef struct CtSequenceStream {
    const uint8_t *stream, *end;
    const uint8_t *tail, *tail_end;   /* Optional second span after a shared prefix. */
    const uint32_t *terminal_picture; /* Optional raw or packed 240x160 BGR555 card. */
    uint32_t frames, reset_at;
    uint8_t selector;
    uint8_t hold;       /* Source stays on its last picture until a soft reset. */
    uint8_t stride;     /* Source video frames per stored frame. */
    uint8_t live_field; /* Retain the first two source field planes. */
} CtSequenceStream;

extern const CtSequenceStream ct_sequence_streams[];
extern const unsigned ct_sequence_stream_count;
extern const uint8_t *const ct_sequence_stream_pool;
const CtSequenceStream *sequence_stream_find(uint8_t selector);
#endif
