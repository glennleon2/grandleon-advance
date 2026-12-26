#ifndef CTA_SEQUENCE_MATH_H
#define CTA_SEQUENCE_MATH_H
#include <stdint.h>

extern const uint32_t ct_sequence_reciprocal[256];

/* Exact SNES $4204/$4206 quotient. For a 16-bit numerator the rounded-down
   reciprocal is at most one short. Division by zero returns $FFFF. */
static inline unsigned sequence_div16x8(unsigned numerator, unsigned divisor)
{
    divisor &= 255;
    if (!divisor) {
        return 65535;
    }
    numerator &= 65535;
    unsigned quotient = (numerator * ct_sequence_reciprocal[divisor]) >> 16;
    return quotient + (numerator - quotient * divisor >= divisor);
}

#endif
