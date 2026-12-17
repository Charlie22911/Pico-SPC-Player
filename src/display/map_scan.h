#ifndef DISPLAY_MAP_SCAN_H
#define DISPLAY_MAP_SCAN_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

/* Scan 256x256 packed pixels as 450 native panel rows. The two axes use
 * the same nearest-neighbour positions, with one reversed before rounding. */
enum { MAP_SOURCE = 256, MAP_SIDE = 450, MAP_PAIRS = MAP_SIDE / 2 };

typedef struct {
    uint8_t sample[MAP_SIDE];
    uint8_t column[MAP_SOURCE];
    const uint32_t *previous_line;
    unsigned previous_x;
} map_scan_t;

static inline void map_scan_init(map_scan_t *scan) {
    for (unsigned i = 0; i < MAP_SIDE; ++i)
        scan->sample[i] = (uint8_t)(i * MAP_SOURCE / MAP_SIDE);
}

/* The previous line is either earlier in this stripe or in the other
 * DMA buffer. DMA only reads that buffer. Row zero always starts fresh. */
static inline void map_scan_rows(map_scan_t *scan, const uint8_t *pixels, unsigned stride,
                                 const uint32_t *lut, bool flipped, unsigned first, unsigned rows,
                                 uint32_t *dst) {
    for (unsigned row = first; row < first + rows; ++row, dst += MAP_PAIRS) {
        const unsigned x = scan->sample[flipped ? MAP_SIDE - 1u - row : row];
        if (row && x == scan->previous_x) {
            memcpy(dst, scan->previous_line, MAP_PAIRS * sizeof(*dst));
        } else {
            const uint8_t *src = pixels + x / 2u;
            const unsigned shift = (x & 1u) ? 0u : 4u;
            /* Reversing sample order preserves the landscape rounding. */
            for (unsigned y = 0; y < MAP_SOURCE; ++y)
                scan->column[y] = (src[y * stride] >> shift) & 15u;
            const uint8_t *sample = scan->sample;
            for (unsigned pair = 0; pair < MAP_PAIRS; ++pair) {
                const unsigned left = flipped ? pair * 2u : MAP_SIDE - 1u - pair * 2u;
                const unsigned hi = scan->column[sample[left]];
                const unsigned lo = scan->column[sample[left ^ 1u]];
                dst[pair] = lut[(hi << 4u) | lo];
            }
            scan->previous_x = x;
        }
        scan->previous_line = dst;
    }
}

#endif
