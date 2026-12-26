#ifndef CTA_STORAGE_CODEC_H
#define CTA_STORAGE_CODEC_H
#include <stdint.h>

enum { CT_STORAGE_HISTORY = 16384 };

/* LZ4 block to RAM, optionally using a bounded circular preceding dictionary.
   Sources and destination may be unaligned; matches may overlap. */
int ct_storage_decode(uint8_t *output, unsigned size, const uint8_t *source, unsigned stored,
                      const uint8_t *history, unsigned head, unsigned used);
void ct_storage_match_copy(uint8_t *output, unsigned distance, unsigned count);
int ct_storage_inflate(uint8_t *output, unsigned size, const uint8_t *source, unsigned stored);
/* Decode an aligned word packet with the recorded playback bank loaded. */
int ct_storage_word_decode(uint32_t *output, unsigned count, const uint16_t *source,
                           unsigned stored, const uint32_t *history, unsigned head, unsigned used);
#endif
