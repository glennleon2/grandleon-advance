#include "attract_raster_patch.h"
#include "byte_access.h"
#include "bit_count.h"
#include "platform.h"

enum {
    PATCH_WHOLE = 0xFF,
    PATCH_RECORD_WORDS = 64,
    PATCH_INDEX_MASK = PATCH_RECORD_WORDS - 1,
    PATCH_FORM_SHIFT = 6,
    PATCH_HALVES = 0,
    PATCH_SHORT = 1,
    PATCH_ROW_WORDS = 22,
    PATCH_SEGMENT_SHIFT = 16,
    PATCH_MASK_SHIFT = 8,
};

/* The record the last OP_RASTER_PATCH gave; it lives in the recorded-scene
   bank, which keeps it from one stream frame to the next. */
static uint32_t kept_record[PATCH_RECORD_WORDS] RECORDED_DATA;

/* A whole record: the header, the 22-word base row and each segment's
   head and masked words, as op 4 stores them. */
static const uint8_t *keep_whole(const uint8_t *command)
{
    const uint32_t *source = (const uint32_t *)(((uintptr_t)command + 3) & ~(uintptr_t)3);
    unsigned segments = source[0] >> PATCH_SEGMENT_SHIFT;
    unsigned words = 1 + PATCH_ROW_WORDS;
    unsigned i;

    while (segments--) {
        words += 1 + popcount32(source[words] >> PATCH_MASK_SHIFT);
    }
    for (i = 0; i < words; i++) {
        kept_record[i] = source[i];
    }
    return (const uint8_t *)(source + words);
}

/* Cartridge code: a patch is about ten entries a frame, and the overlay
   window has room for the record but not for this routine as well. */
const uint8_t *attract_raster_patch(const uint8_t *command, const uint32_t **record)
{
    unsigned count = *command++;

    *record = kept_record;
    if (count == PATCH_WHOLE) {
        return keep_whole(command);
    }
    while (count--) {
        unsigned entry = *command++;
        uint32_t *word = kept_record + (entry & PATCH_INDEX_MASK);
        unsigned form = entry >> PATCH_FORM_SHIFT;

        if (form == PATCH_HALVES) {
            uint32_t value = *word;
            unsigned high = ((value >> 16) + (unsigned)(int8_t)command[0]) & 0xFFFF;
            unsigned low = ((value & 0xFFFF) + (unsigned)(int8_t)command[1]) & 0xFFFF;
            *word = high << 16 | low;
            command += 2;
        } else if (form == PATCH_SHORT) {
            *word += (uint32_t)(int32_t)(int16_t)load16(command);
            command += 2;
        } else {
            *word = load16(command) | (uint32_t)load16(command + 2) << 16;
            command += 4;
        }
    }
    return command;
}
