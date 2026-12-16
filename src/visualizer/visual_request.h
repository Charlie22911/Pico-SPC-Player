#ifndef VISUAL_REQUEST_H
#define VISUAL_REQUEST_H

#include <stdbool.h>
#include <stdint.h>

/* The low bit preserves the Activity/Data convention. Bits 1..27 identify
 * a visit, so a late publication cannot be reused after leaving a screen.
 * The upper nibble selects a dedicated analysis, including voice 0 (all). */
typedef enum {
    VISUAL_MAP = 0,
    VISUAL_WATERFALL = 1,
    VISUAL_SPECTRUM = 2,
    VISUAL_VOICES = 3,
} visual_mode_t;

static inline uint32_t visual_request(uint32_t serial, visual_mode_t mode, unsigned voice,
                                      bool data) {
    return ((serial & 0x07ffffffu) << 1u) | (((uint32_t)mode + voice) << 28u) |
           (data ? 1u : 0u);
}

static inline visual_mode_t visual_mode(uint32_t request) {
    const uint32_t code = request >> 28u;
    return code >= VISUAL_VOICES ? VISUAL_VOICES : (visual_mode_t)code;
}

/* A zero filter records all voices at 16-byte resolution. */
static inline uint8_t visual_voice_filter(uint32_t request) {
    const uint32_t code = request >> 28u;
    if (code <= VISUAL_VOICES || code > VISUAL_VOICES + 8u)
        return 0u;
    return (uint8_t)(1u << (code - VISUAL_VOICES - 1u));
}

#endif
