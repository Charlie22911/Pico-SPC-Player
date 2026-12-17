#include "spectrum.h"

#include <string.h>

#include "visual_request.h"

_Static_assert(SPECTRUM_FRAMES == 1024u && PCM_SAMPLE_RATE == 32000u && PCM_BLOCK_FRAMES == 256u &&
                   HISTORY_WIDTH == 384u,
               "Update the FFT, timebase and frequency bands together");
_Static_assert(sizeof(spectrum_tap_t) + sizeof(spectrum_analyzer_t) <= 30u * 1024u,
               "Spectrum storage exceeds its SRAM budget");

void spectrum_tap_init(spectrum_tap_t *tap) {
    atomic_init(&tap->head, 0u);
    atomic_init(&tap->tail, 0u);
#if PICO_SPC_USB_TIMING
    atomic_init(&tap->input_full, 0u);
    atomic_init(&tap->low_audio, 0u);
#endif
    tap->discontinuity = true;
}

void spectrum_discard_pending(spectrum_tap_t *tap) {
    /* Only Core 1 advances tail. An in-flight publication may still arrive
     * after this flush and will be rejected by its request tag. */
    const uint32_t head = atomic_load_explicit(&tap->head, memory_order_acquire);
    atomic_store_explicit(&tap->tail, head, memory_order_release);
}

void spectrum_offer(spectrum_tap_t *tap, uint32_t request, const uint32_t *frames,
                    const pcm_block_info_t *info, const pcm_queue_t *audio) {
    if (visual_mode(request) != VISUAL_SPECTRUM)
        return;
    if (info->intentional_silence ||
        pcm_queue_space(audio) > PCM_QUEUE_CAPACITY - 2u * PCM_BLOCK_FRAMES) {
#if PICO_SPC_USB_TIMING
        if (!info->intentional_silence)
            atomic_fetch_add_explicit(&tap->low_audio, 1u, memory_order_relaxed);
#endif
        tap->discontinuity = true;
        return;
    }
    const uint32_t head = atomic_load_explicit(&tap->head, memory_order_relaxed);
    const uint32_t tail = atomic_load_explicit(&tap->tail, memory_order_acquire);
    if (head - tail >= SPECTRUM_BLOCKS) {
#if PICO_SPC_USB_TIMING
        atomic_fetch_add_explicit(&tap->input_full, 1u, memory_order_relaxed);
#endif
        tap->discontinuity = true;
        return;
    }
    spectrum_block_t *block = &tap->blocks[head % SPECTRUM_BLOCKS];
    memcpy(block->frames, frames, sizeof(block->frames));
    block->generation = info->generation;
    block->request = request;
    block->end = info->track_frame_end;
    block->discontinuity = tap->discontinuity;
    tap->discontinuity = false;
    atomic_store_explicit(&tap->head, head + 1u, memory_order_release);
}

/* round(32767 * sin(pi * i / 512)), one quarter turn. A shared table
 * supplies both the periodic Hann window and the FFT twiddles in flash. */
static const int16_t sine_quarter[257] = {
    0,     201,   402,   603,   804,   1005,  1206,  1407,  1608,  1809,  2009,  2210,  2410,
    2611,  2811,  3012,  3212,  3412,  3612,  3811,  4011,  4210,  4410,  4609,  4808,  5007,
    5205,  5404,  5602,  5800,  5998,  6195,  6393,  6590,  6786,  6983,  7179,  7375,  7571,
    7767,  7962,  8157,  8351,  8545,  8739,  8933,  9126,  9319,  9512,  9704,  9896,  10087,
    10278, 10469, 10659, 10849, 11039, 11228, 11417, 11605, 11793, 11980, 12167, 12353, 12539,
    12725, 12910, 13094, 13279, 13462, 13645, 13828, 14010, 14191, 14372, 14553, 14732, 14912,
    15090, 15269, 15446, 15623, 15800, 15976, 16151, 16325, 16499, 16673, 16846, 17018, 17189,
    17360, 17530, 17700, 17869, 18037, 18204, 18371, 18537, 18703, 18868, 19032, 19195, 19357,
    19519, 19680, 19841, 20000, 20159, 20317, 20475, 20631, 20787, 20942, 21096, 21250, 21403,
    21554, 21705, 21856, 22005, 22154, 22301, 22448, 22594, 22739, 22884, 23027, 23170, 23311,
    23452, 23592, 23731, 23870, 24007, 24143, 24279, 24413, 24547, 24680, 24811, 24942, 25072,
    25201, 25329, 25456, 25582, 25708, 25832, 25955, 26077, 26198, 26319, 26438, 26556, 26674,
    26790, 26905, 27019, 27133, 27245, 27356, 27466, 27575, 27683, 27790, 27896, 28001, 28105,
    28208, 28310, 28411, 28510, 28609, 28706, 28803, 28898, 28992, 29085, 29177, 29268, 29358,
    29447, 29534, 29621, 29706, 29791, 29874, 29956, 30037, 30117, 30195, 30273, 30349, 30424,
    30498, 30571, 30643, 30714, 30783, 30852, 30919, 30985, 31050, 31113, 31176, 31237, 31297,
    31356, 31414, 31470, 31526, 31580, 31633, 31685, 31736, 31785, 31833, 31880, 31926, 31971,
    32014, 32057, 32098, 32137, 32176, 32213, 32250, 32285, 32318, 32351, 32382, 32412, 32441,
    32469, 32495, 32521, 32545, 32567, 32589, 32609, 32628, 32646, 32663, 32678, 32692, 32705,
    32717, 32728, 32737, 32745, 32752, 32757, 32761, 32765, 32766, 32767,
};

static int32_t sine(unsigned phase) {
    const unsigned i = phase & 255u;
    const int32_t value = sine_quarter[(phase & 256u) ? 256u - i : i];
    return (phase & 512u) ? -value : value;
}

static void load_block(spectrum_analyzer_t *a, const uint32_t *frames) {
    for (unsigned i = 0u; i < PCM_BLOCK_FRAMES; ++i) {
        const unsigned n = a->filled + i;
        const int32_t hann = (32767 - sine(n + 256u)) / 2;
        const uint32_t sample = frames[i];
        /* Place L + jR directly in bit-reversed order. */
#if defined(__ARM_ARCH_8M_MAIN__)
        unsigned reverse;
        __asm__("rbit %0, %1" : "=r"(reverse) : "r"(n));
        reverse >>= 22u;
#else
        unsigned reverse = 0u;
        for (unsigned bit = 0u; bit < 10u; ++bit)
            reverse = (reverse << 1u) | ((n >> bit) & 1u);
#endif
        a->bins[reverse] = (spectrum_pair_t){
            ((int16_t)(sample >> 16u) * hann) >> 15,
            ((int16_t)sample * hann) >> 15,
        };
    }
    a->filled += PCM_BLOCK_FRAMES;
}

static void transform(spectrum_pair_t *bins) {
    /* Unscaled radix-2 butterflies. Ten stages need at most 10 extra
     * magnitude bits. Widen only the products with Q15 coefficients. */
    for (unsigned size = 2u; size <= SPECTRUM_FRAMES; size *= 2u) {
        const unsigned half = size / 2u;
        const unsigned step = SPECTRUM_FRAMES / size;
        for (unsigned j = 0u; j < half; ++j) {
            const int32_t c = sine(j * step + 256u);
            const int32_t s = sine(j * step);
            for (unsigned k = j; k < SPECTRUM_FRAMES; k += size) {
                const spectrum_pair_t u = bins[k], v = bins[k + half];
                const int32_t re = (int32_t)(((int64_t)c * v.real + (int64_t)s * v.imag) >> 15);
                const int32_t im = (int32_t)(((int64_t)c * v.imag - (int64_t)s * v.real) >> 15);
                bins[k] = (spectrum_pair_t){u.real + re, u.imag + im};
                bins[k + half] = (spectrum_pair_t){u.real - re, u.imag - im};
            }
        }
    }
}

static uint64_t power(spectrum_pair_t z) {
    return (uint64_t)((int64_t)z.real * z.real + (int64_t)z.imag * z.imag);
}

static uint8_t level(const spectrum_pair_t *bins, unsigned k) {
    /* |Z[k]|^2 + |Z[-k]|^2 = 2 (|L[k]|^2 + |R[k]|^2). This keeps
     * opposite-phase signals visible. A full-scale bin-centered sine in
     * both channels gives 4 * (32768 * 1024 / 4)^2 = 2^48 after Hann.
     * Each palette step spans about 6 dB, black below -90 dBFS. */
    const uint64_t p = power(bins[k]) + power(bins[SPECTRUM_FRAMES - k]);
    if (p < (UINT64_C(1) << 18u))
        return 0u;
    /* Each threshold is four times the previous one. */
    const unsigned index = 1u + (63u - (unsigned)__builtin_clzll(p) - 18u) / 2u;
    return (uint8_t)(index > 15u ? 15u : index);
}

/* Inverse Mel is 700 * (exp(t * log(1 + 16000/700)) - 1).
 * Log begins at the first non-DC bin. Step the shifted bin coordinate
 * geometrically in Q20, using Q24 ratios for 384 and 600 columns.
 * No per-frame libm calls or large edge tables. */
static void finish_row(spectrum_analyzer_t *a, const aram_view_t *view) {
    static const uint32_t ratios[] = {16916380u, 17051999u, 16866149u, 16952562u};
    const unsigned width = view->wide ? HISTORY_FULL_WIDTH : HISTORY_WIDTH;
    const unsigned ratio = ratios[(view->wide ? 2u : 0u) + (view->scale == SCALE_LOG ? 1u : 0u)];
    const uint32_t offset = view->scale == SCALE_MEL ? (112u << 20u) / 5u : 0u;
    uint32_t pos = offset ? offset : (1u << 20u);
    unsigned start = 1u;
    transform(a->bins);
    a->filled = 0u;
    /* Retain brief transients at slow speeds. Compute a level just once
     * per bin even when several Mel or log columns share it. */
    for (unsigned k = 1u; k < SPECTRUM_FRAMES / 2u; ++k) {
        const uint8_t value = level(a->bins, k);
        if (!a->accumulated || value > a->peaks[k])
            a->peaks[k] = value;
    }
    if (++a->accumulated * 32u < spectrum_row_ms(history_speed(a->request)))
        return;
    a->accumulated = 0u;
    if (a->count == SPECTRUM_PENDING) {
#if PICO_SPC_USB_TIMING
        ++a->pending_full;
#endif
        a->first = (a->first + 1u) % SPECTRUM_PENDING;
        --a->count;
    }
    spectrum_row_t *row = &a->pending[(a->first + a->count) % SPECTRUM_PENDING];
    row->end = a->last_end;
    ++a->count;
    for (unsigned x = 0u; x < width; ++x) {
        unsigned next;
        if (view->scale == SCALE_LINEAR) {
            next = (x + 1u) * 512u / width;
        } else {
            pos = (uint32_t)(((uint64_t)pos * ratio + (1u << 23u)) >> 24u);
            next = (pos - offset) >> 20u;
        }
        if (next < 1u)
            next = 1u;
        if (next > 511u || x + 1u == width)
            next = 512u;
        const unsigned end = next > start ? next : start + 1u;
        uint8_t peak = 0u;
        /* Omit DC. Repeated low bins enlarge the lowest frequencies. */
        for (unsigned k = start; k < end; ++k) {
            const uint8_t amplitude = a->peaks[k];
            if (amplitude > peak)
                peak = amplitude;
        }
        start = next;
        if ((x & 1u) == 0u)
            row->pixels[x / 2u] = (uint8_t)(peak << 4u);
        else
            row->pixels[x / 2u] |= peak;
    }
}

/* A delayed display poll may have several complete rows due. Release them
 * before ingesting another FFT so a full queue cannot evict an audible row. */
static bool release_rows(spectrum_analyzer_t *a, aram_view_t *view, unsigned hop,
                         uint64_t played_frames) {
    bool changed = false;
    const unsigned stride = view->wide ? HISTORY_FULL_WIDTH / 2u : HISTORY_STRIDE;
    while (a->count && a->pending[a->first].end <= played_frames) {
        const spectrum_row_t *row = &a->pending[a->first];
        const uint32_t interval = (uint32_t)(row->end / hop);
        const bool same = view->valid && view->kind == ARAM_VIEW_SPECTRUM &&
                          view->generation == a->generation && view->request == a->request;
        const uint32_t advance = same ? interval - view->interval : 1u;
#if PICO_SPC_USB_TIMING
        if (advance > 1u)
            a->missing_rows += advance - 1u;
        unsigned ink = 0u;
        for (unsigned i = 0; i < stride; ++i)
            ink |= row->pixels[i];
        if (!ink)
            ++a->dark_rows;
#endif
        /* Hold at most 32 ms of missing analysis while the FFT refills.
         * Never replace a measured quiet row or extend across a track change. */
        if (advance > 1u && advance <= 1u + SPECTRUM_FRAMES / hop) {
            const uint8_t *base = view->wide ? view->workspace : view->pixels;
            const uint8_t *last = base + view->newest_row * stride;
            for (unsigned i = 1u; i < advance; ++i) {
                uint8_t *gap = aram_history_push(view, ARAM_VIEW_SPECTRUM, a->request,
                                                 a->generation, view->interval + 1u);
                memcpy(gap, last, stride);
            }
        }
        uint8_t *pixels = aram_history_push(view, ARAM_VIEW_SPECTRUM, a->request, a->generation,
                                            interval);
        memcpy(pixels, row->pixels, stride);
        a->first = (a->first + 1u) % SPECTRUM_PENDING;
        --a->count;
        changed = true;
    }
    return changed;
}

bool spectrum_poll(spectrum_analyzer_t *a, spectrum_tap_t *tap, aram_view_t *view, uint32_t request,
                   uint32_t generation, uint64_t played_frames) {
    const unsigned hop = spectrum_row_ms(history_speed(request)) * (PCM_SAMPLE_RATE / 1000u);
    if (a->request != request || a->generation != generation) {
        a->request = request;
        a->generation = generation;
        a->accumulated = a->filled = a->first = a->count = 0u;
        a->last_end = 0u;
    }
    const bool released = release_rows(a, view, hop, played_frames);
    const uint32_t tail = atomic_load_explicit(&tap->tail, memory_order_relaxed);
    const uint32_t head = atomic_load_explicit(&tap->head, memory_order_acquire);
    if (tail != head) {
        const spectrum_block_t *block = &tap->blocks[tail % SPECTRUM_BLOCKS];
        if (block->request == request && block->generation == generation) {
            if (block->discontinuity || block->end != a->last_end + PCM_BLOCK_FRAMES)
                a->filled = a->accumulated = 0u;
            a->last_end = block->end;
            if (hop < SPECTRUM_FRAMES && a->filled >= hop)
                memcpy(a->overlap + (a->filled - hop), block->frames, sizeof block->frames);
            load_block(a, block->frames);
        }
        atomic_store_explicit(&tap->tail, tail + 1u, memory_order_release);
        if (a->filled == SPECTRUM_FRAMES) {
            finish_row(a, view);
            /* At 2X the second half is reused with new Hann coefficients. */
            if (hop < SPECTRUM_FRAMES) {
                load_block(a, a->overlap);
                load_block(a, a->overlap + PCM_BLOCK_FRAMES);
            }
        }
    }
    return release_rows(a, view, hop, played_frames) || released;
}
