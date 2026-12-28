#ifndef CTA_BYTE_ACCESS_H
#define CTA_BYTE_ACCESS_H
#include <stdint.h>

/* Little-endian values at any alignment, as the source data and SNES RAM hold
   them. The ARM7 rotates misaligned loads, so bytes are combined by hand. */

static inline unsigned load16(const uint8_t *bytes)
{
    return bytes[0] | (unsigned)bytes[1] << 8;
}

static inline uint32_t load32(const uint8_t *bytes)
{
    return bytes[0] | (uint32_t)bytes[1] << 8 | (uint32_t)bytes[2] << 16 | (uint32_t)bytes[3] << 24;
}

static inline void store16(uint8_t *bytes, unsigned value)
{
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8);
}

/* A 64 KiB SNES bank: both bytes wrap at its end, as 16-bit indexing does. */
static inline unsigned bank_load16(const uint8_t *bank, unsigned at)
{
    return bank[at & 0xFFFF] | (unsigned)bank[(at + 1) & 0xFFFF] << 8;
}

static inline void bank_store16(uint8_t *bank, unsigned at, unsigned value)
{
    bank[at & 0xFFFF] = (uint8_t)value;
    bank[(at + 1) & 0xFFFF] = (uint8_t)(value >> 8);
}

static inline int bytes_equal(const uint8_t *a, const uint8_t *b, unsigned count)
{
    while (count && *a == *b) {
        a++;
        b++;
        count--;
    }
    return !count;
}

#endif
