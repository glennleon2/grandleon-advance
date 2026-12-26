#include "screen_map.h"

void screen_map_copy(const uint16_t *map, unsigned row, unsigned x, volatile uint16_t *output,
                     unsigned count)
{
    const uint16_t *p = map + map[row];
    while (count) {
        unsigned token = *p++, n = token & 0x7fff, take;
        if (!n) {
            return;
        }
        if (x >= n) {
            x -= n;
            p += (token & 0x8000) ? 1 : n;
            continue;
        }
        take = n - x;
        if (take > count) {
            take = count;
        }
        count -= take;
        if (token & 0x8000) {
            uint16_t word = *p++;
            while (take--) {
                *output++ = word;
            }
        } else {
            const uint16_t *q = p + x;
            p += n;
            while (take--) {
                *output++ = *q++;
            }
        }
        x = 0;
    }
}
