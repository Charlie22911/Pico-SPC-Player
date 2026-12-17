#ifndef VISUAL_REQUEST_H
#define VISUAL_REQUEST_H

#include <stdbool.h>
#include <stdint.h>

/* The low bit preserves the Activity/Data convention. Bits 1..17 identify
 * a visit, so a late publication cannot be reused after leaving a screen.
 * Bits 18..25 hold the audition mask or history speed. The upper nibble selects the analysis. */
#define VISUAL_BACKDROP (1u << 27u)
#define VISUAL_FINE (1u << 26u)

typedef enum {
    VISUAL_MAP = 0,
    VISUAL_WATERFALL = 1,
    VISUAL_SPECTRUM = 2,
    VISUAL_VOICES = 3,
} visual_mode_t;

static inline uint32_t visual_request(uint32_t serial, visual_mode_t mode, unsigned voice,
                                      bool data) {
    return ((serial & 0x0001ffffu) << 1u) | ((uint32_t)mode << 28u) | ((voice & 255u) << 18u) |
           (data ? 1u : 0u);
}

static inline visual_mode_t visual_mode(uint32_t request) {
    const uint32_t code = request >> 28u;
    return code >= VISUAL_VOICES ? VISUAL_VOICES : (visual_mode_t)code;
}

/* A zero filter selects the overview. VISUAL_FINE halves its address group. */
static inline uint8_t visual_voice_filter(uint32_t request) {
    return visual_mode(request) == VISUAL_VOICES ? (uint8_t)(request >> 18u) : 0u;
}

/* Speed zero preserves the original cadence and older saved settings.
 * The history modes reuse the voice field so data and timing change together. */
static inline unsigned history_speed(uint32_t request) {
    return (request >> 18u) & 3u;
}

static inline uint8_t waterfall_hz(unsigned speed) {
    static const uint8_t hz[] = {20, 40, 5, 10};
    return hz[speed & 3u];
}

static inline unsigned spectrum_row_ms(unsigned speed) {
    static const uint8_t ms[] = {32, 16, 128, 64};
    return ms[speed & 3u];
}

#endif
