#include "storage_packet.h"
#include "storage_codec.h"
#include "platform.h"

static uint32_t read_word(const uint8_t *bytes)
{
    return bytes[0] | ((uint32_t)bytes[1] << 8) | ((uint32_t)bytes[2] << 16) |
           ((uint32_t)bytes[3] << 24);
}

/* EWRAM is slow to reach and slower still from Thumb code in the cartridge,
   so the copy loops run as ARM code from IWRAM and move whole words. A
   match one word back is a fill, which needs no reads at all. */
__attribute__((section(".work_storage"), target("arm"), noinline, optimize("O2"))) void
ct_storage_expand_words(uint32_t *output, const uint8_t *payload, const uint8_t *end)
{
    for (;;) {
        unsigned token = *payload++;
        unsigned count = token >> 4;
        unsigned part;
        const uint32_t *from;

        if (count == 15) {
            do {
                part = *payload++;
                count += part;
            } while (part == 255);
        }
        /* Literal words; the payload itself is not word-aligned. */
        for (; count; count -= 4) {
            *output++ = read_word(payload);
            payload += 4;
        }
        if (payload >= end) {
            return;
        }
        from = (const uint32_t *)(const void *)((const uint8_t *)output -
                                                (payload[0] | (payload[1] << 8)));
        payload += 2;
        count = token & 15;
        if (count == 15) {
            do {
                part = *payload++;
                count += part;
            } while (part == 255);
        }
        count += 4;
        if (from + 1 == output) {
            uint32_t fill = *from;
            for (; count >= 16; count -= 16) {
                output[0] = fill;
                output[1] = fill;
                output[2] = fill;
                output[3] = fill;
                output += 4;
            }
            for (; count; count -= 4) {
                *output++ = fill;
            }
        } else {
            /* A match at least four words back cannot overlap a block of four. */
            if (from + 4 <= output) {
                for (; count >= 16; count -= 16) {
                    uint32_t a = from[0], b = from[1], c = from[2], d = from[3];
                    output[0] = a;
                    output[1] = b;
                    output[2] = c;
                    output[3] = d;
                    from += 4;
                    output += 4;
                }
            }
            for (; count; count -= 4) {
                *output++ = *from++;
            }
        }
    }
}

int ct_storage_unpack(void *output, unsigned size, const void *packet)
{
    const uint8_t *bytes = packet;
    uint32_t length, tag;

    if (!output || !bytes) {
        return 0;
    }
    length = read_word(bytes);
    tag = read_word(bytes + 4);
    if (length < 4 || (tag >> 8) != size) {
        return 0;
    }
    bytes += CT_PACKET_HEADER_BYTES;
    length -= 4;
    if ((tag & 0xff) == CT_PACKET_LZ4_WORDS &&
        platform_frame_bank_loaded() == PLATFORM_BANK_FIELD && !((uintptr_t)output & 3)) {
        platform_work_bank(PLATFORM_WORK_STORAGE);
        ct_storage_expand_words(output, bytes, bytes + length);
        return 1;
    }
    switch (tag & 0xff) {
    /* With another bank in the window, word packets take the checked decoder. */
    case CT_PACKET_LZ4_WORDS:
    case CT_PACKET_LZ4:
        return ct_storage_decode(output, size, bytes, length, 0, 0, 0);
    case CT_PACKET_DEFLATE:
        return ct_storage_inflate(output, size, bytes, length);
    default:
        return 0;
    }
}
