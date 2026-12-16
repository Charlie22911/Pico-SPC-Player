#include "spectrum.h"

#include <string.h>

#include "visual_request.h"

_Static_assert(SPECTRUM_FRAMES == 1024u && PCM_SAMPLE_RATE == 32000u &&
               PCM_BLOCK_FRAMES == 256u && HISTORY_WIDTH == 384u,
               "Update the FFT, timebase and frequency bands together");
_Static_assert(sizeof(spectrum_tap_t) + sizeof(spectrum_analyzer_t) <= 18u * 1024u,
               "Spectrum storage exceeds its SRAM budget");

void spectrum_tap_init(spectrum_tap_t *tap) {
    atomic_init(&tap->head, 0u);
    atomic_init(&tap->tail, 0u);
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
        tap->discontinuity = true;
        return;
    }
    const uint32_t head = atomic_load_explicit(&tap->head, memory_order_relaxed);
    const uint32_t tail = atomic_load_explicit(&tap->tail, memory_order_acquire);
    if (head - tail >= SPECTRUM_BLOCKS) {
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
    0, 201, 402, 603, 804, 1005, 1206, 1407, 1608, 1809, 2009, 2210,
    2410, 2611, 2811, 3012, 3212, 3412, 3612, 3811, 4011, 4210, 4410, 4609,
    4808, 5007, 5205, 5404, 5602, 5800, 5998, 6195, 6393, 6590, 6786, 6983,
    7179, 7375, 7571, 7767, 7962, 8157, 8351, 8545, 8739, 8933, 9126, 9319,
    9512, 9704, 9896, 10087, 10278, 10469, 10659, 10849, 11039, 11228, 11417, 11605,
    11793, 11980, 12167, 12353, 12539, 12725, 12910, 13094, 13279, 13462, 13645, 13828,
    14010, 14191, 14372, 14553, 14732, 14912, 15090, 15269, 15446, 15623, 15800, 15976,
    16151, 16325, 16499, 16673, 16846, 17018, 17189, 17360, 17530, 17700, 17869, 18037,
    18204, 18371, 18537, 18703, 18868, 19032, 19195, 19357, 19519, 19680, 19841, 20000,
    20159, 20317, 20475, 20631, 20787, 20942, 21096, 21250, 21403, 21554, 21705, 21856,
    22005, 22154, 22301, 22448, 22594, 22739, 22884, 23027, 23170, 23311, 23452, 23592,
    23731, 23870, 24007, 24143, 24279, 24413, 24547, 24680, 24811, 24942, 25072, 25201,
    25329, 25456, 25582, 25708, 25832, 25955, 26077, 26198, 26319, 26438, 26556, 26674,
    26790, 26905, 27019, 27133, 27245, 27356, 27466, 27575, 27683, 27790, 27896, 28001,
    28105, 28208, 28310, 28411, 28510, 28609, 28706, 28803, 28898, 28992, 29085, 29177,
    29268, 29358, 29447, 29534, 29621, 29706, 29791, 29874, 29956, 30037, 30117, 30195,
    30273, 30349, 30424, 30498, 30571, 30643, 30714, 30783, 30852, 30919, 30985, 31050,
    31113, 31176, 31237, 31297, 31356, 31414, 31470, 31526, 31580, 31633, 31685, 31736,
    31785, 31833, 31880, 31926, 31971, 32014, 32057, 32098, 32137, 32176, 32213, 32250,
    32285, 32318, 32351, 32382, 32412, 32441, 32469, 32495, 32521, 32545, 32567, 32589,
    32609, 32628, 32646, 32663, 32678, 32692, 32705, 32717, 32728, 32737, 32745, 32752,
    32757, 32761, 32765, 32766, 32767,
};

static int32_t sine(unsigned phase) {
    const unsigned i = phase & 255u;
    const int32_t value = sine_quarter[(phase & 256u) ? 256u - i : i];
    return (phase & 512u) ? -value : value;
}

static void load_block(spectrum_analyzer_t *a, const spectrum_block_t *block) {
    for (unsigned i = 0u; i < PCM_BLOCK_FRAMES; ++i) {
        const unsigned n = a->filled + i;
        const int32_t hann = (32767 - sine(n + 256u)) / 2;
        const uint32_t sample = block->frames[i];
        /* Place L + jR directly in bit-reversed order. */
        unsigned reverse = 0u;
        for (unsigned bit = 0u; bit < 10u; ++bit)
            reverse = (reverse << 1u) | ((n >> bit) & 1u);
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
    unsigned index = 1u;
    uint64_t threshold = UINT64_C(1) << 20u;
    while (index < 15u && p >= threshold) {
        ++index;
        threshold <<= 2u;
    }
    return (uint8_t)index;
}

/* Give each of 0..1, 1..4 and 4..16 kHz a third of the plot. */
static unsigned band_edge(unsigned x) {
    if (x < 128u)
        return x / 4u;
    if (x < 256u)
        return 32u + (x - 128u) * 3u / 4u;
    return 128u + (x - 256u) * 3u;
}

static void finish_row(spectrum_analyzer_t *a) {
    transform(a->bins);
    if (a->count == SPECTRUM_PENDING) {
        a->first = (a->first + 1u) % SPECTRUM_PENDING;
        --a->count;
    }
    spectrum_row_t *row = &a->pending[(a->first + a->count) % SPECTRUM_PENDING];
    row->end = a->last_end;
    ++a->count;
    for (unsigned x = 0u; x < HISTORY_WIDTH; ++x) {
        const unsigned start = band_edge(x);
        const unsigned next = band_edge(x + 1u);
        const unsigned end = next > start ? next : start + 1u;
        uint8_t peak = 0u;
        /* Omit DC. Repeated low bins enlarge the lowest frequencies. */
        for (unsigned k = start; k < end; ++k) {
            if (k == 0u)
                continue;
            const uint8_t amplitude = level(a->bins, k);
            if (amplitude > peak)
                peak = amplitude;
        }
        if ((x & 1u) == 0u)
            row->pixels[x / 2u] = (uint8_t)(peak << 4u);
        else
            row->pixels[x / 2u] |= peak;
    }
    a->filled = 0u;
}

bool spectrum_poll(spectrum_analyzer_t *a, spectrum_tap_t *tap, aram_view_t *view,
                   uint32_t request, uint32_t generation, uint64_t played_frames) {
    if (a->request != request || a->generation != generation) {
        a->request = request;
        a->generation = generation;
        a->filled = a->first = a->count = 0u;
        a->last_end = 0u;
    }
    const uint32_t tail = atomic_load_explicit(&tap->tail, memory_order_relaxed);
    const uint32_t head = atomic_load_explicit(&tap->head, memory_order_acquire);
    if (tail != head) {
        const spectrum_block_t *block = &tap->blocks[tail % SPECTRUM_BLOCKS];
        if (block->request == request && block->generation == generation) {
            if (block->discontinuity || block->end != a->last_end + PCM_BLOCK_FRAMES)
                a->filled = 0u;
            a->last_end = block->end;
            load_block(a, block);
        }
        atomic_store_explicit(&tap->tail, tail + 1u, memory_order_release);
        if (a->filled == SPECTRUM_FRAMES)
            finish_row(a);
    }
    bool changed = false;
    while (a->count != 0u && a->pending[a->first].end <= played_frames) {
        const spectrum_row_t *row = &a->pending[a->first];
        uint8_t *pixels = aram_history_push(view, ARAM_VIEW_SPECTRUM, request, generation,
                                            (uint32_t)(row->end / SPECTRUM_FRAMES));
        memcpy(pixels, row->pixels, HISTORY_STRIDE);
        a->first = (a->first + 1u) % SPECTRUM_PENDING;
        --a->count;
        changed = true;
    }
    return changed;
}
