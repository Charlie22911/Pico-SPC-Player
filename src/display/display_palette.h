#ifndef DISPLAY_PALETTE_H
#define DISPLAY_PALETTE_H

#include "display.h"

typedef enum {
    DISPLAY_PALETTE_PRIMARY,
    DISPLAY_PALETTE_SECONDARY,
    DISPLAY_PALETTE_MIXED,
} display_palette_mode_t;

/* Regions and transfers are pair-aligned by display_begin_indexed4(). A union
 * of partial regions may conservatively use the mixed path. */
static inline display_palette_mode_t
display_palette_classify(uint16_t x, uint16_t y, uint16_t width, uint16_t height,
                         const display_palette_region_t *regions, uint8_t count) {
    const uint32_t right = (uint32_t)x + width;
    const uint32_t bottom = (uint32_t)y + height;
    bool intersects = false;
    for (uint8_t i = 0u; i < count; ++i) {
        const display_palette_region_t *region = &regions[i];
        const uint32_t region_right = (uint32_t)region->x + region->width;
        const uint32_t region_bottom = (uint32_t)region->y + region->height;
        if (x >= region->x && y >= region->y && right <= region_right && bottom <= region_bottom)
            return DISPLAY_PALETTE_SECONDARY;
        if (x < region_right && region->x < right && y < region_bottom && region->y < bottom)
            intersects = true;
    }
    return intersects ? DISPLAY_PALETTE_MIXED : DISPLAY_PALETTE_PRIMARY;
}

/* Transpose two packed landscape rows into a pair of panel scanlines.
 * The caller orders the rows for the selected display orientation. */
static inline void display_palette_pair(uint32_t *even, uint32_t *odd, const uint32_t lut[256],
                                        unsigned left, unsigned right) {
    *even = lut[(left & 0xf0u) | (right >> 4u)];
    *odd = lut[((left & 15u) << 4u) | (right & 15u)];
}

#endif
