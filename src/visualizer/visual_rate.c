#include "visual_rate.h"

#include <stddef.h>

#define VISUAL_SAMPLE_RATE 32000u

static bool valid_rate(uint8_t hz) {
    return hz == 5u || hz == 10u || hz == 20u || hz == 30u || hz == 40u || hz == 60u;
}

void visual_rate_set(visual_rate_t *rate, uint8_t requested_hz) {
    if (rate == NULL || !valid_rate(requested_hz))
        return;
    if (rate->requested_hz != requested_hz) {
        rate->requested_hz = requested_hz;
        rate->phase = 0u;
    }
}

bool visual_rate_advance(visual_rate_t *rate, uint32_t audio_frames) {
    if (rate == NULL || !valid_rate(rate->requested_hz))
        return false;
    rate->phase += audio_frames * rate->requested_hz;
    if (rate->phase < VISUAL_SAMPLE_RATE)
        return false;
    rate->phase -= VISUAL_SAMPLE_RATE;
    return true;
}
