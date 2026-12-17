#ifndef VISUALIZER_SPECTRUM_H
#define VISUALIZER_SPECTRUM_H

#include "audio/pcm_queue.h"
#include "aram_view.h"

#define SPECTRUM_FRAMES 1024u
#define SPECTRUM_BLOCKS 16u
#define SPECTRUM_PENDING 8u

typedef struct {
    uint32_t frames[PCM_BLOCK_FRAMES];
    uint32_t generation;
    uint32_t request;
    uint64_t end;
    bool discontinuity;
} spectrum_block_t;

/* Separate SPSC queue. The real PCM queue still has exactly one consumer. */
typedef struct {
    _Atomic uint32_t head;
    _Atomic uint32_t tail;
#if PICO_SPC_USB_TIMING
    _Atomic uint32_t input_full, low_audio;
#endif
    bool discontinuity; /* Producer only, copied into the next accepted block. */
    spectrum_block_t blocks[SPECTRUM_BLOCKS];
} spectrum_tap_t;

typedef struct {
    int32_t real, imag;
} spectrum_pair_t;

typedef struct {
    uint64_t end;
    uint8_t pixels[HISTORY_FULL_WIDTH / 2u];
} spectrum_row_t;

/* Core 1 only. Keep the workspace off the 4 KiB stack. */
typedef struct {
    spectrum_pair_t bins[SPECTRUM_FRAMES];
    uint32_t overlap[SPECTRUM_FRAMES / 2u];
    uint8_t peaks[SPECTRUM_FRAMES / 2u];
    spectrum_row_t pending[SPECTRUM_PENDING];
    uint64_t last_end;
    uint32_t generation, request;
    unsigned filled, accumulated, first, count;
#if PICO_SPC_USB_TIMING
    uint32_t missing_rows, dark_rows, pending_full;
#endif
} spectrum_analyzer_t;

void spectrum_tap_init(spectrum_tap_t *tap);
void spectrum_discard_pending(spectrum_tap_t *tap);
void spectrum_offer(spectrum_tap_t *tap, uint32_t request, const uint32_t *frames,
                    const pcm_block_info_t *info, const pcm_queue_t *audio);
/* Consume at most one block per pass. Release rows at the played sample clock. */
bool spectrum_poll(spectrum_analyzer_t *analyzer, spectrum_tap_t *tap, aram_view_t *view,
                   uint32_t request, uint32_t generation, uint64_t played_frames);

#endif
