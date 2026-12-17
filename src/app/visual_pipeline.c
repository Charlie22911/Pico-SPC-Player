#include "app/visual_pipeline.h"
#include "visualizer/visual_request.h"

#include <limits.h>
#include <stddef.h>

void visual_pipeline_init(visual_pipeline_t *pipeline, uint8_t initial_hz) {
    if (pipeline == NULL) {
        return;
    }
    spc_snapshot_queue_init(&pipeline->snapshots);
    aram_activity_init(&pipeline->activity, 0u);
    aram_data_init(&pipeline->data);
    pipeline->rate.requested_hz = initial_hz;
    pipeline->rate.phase = 0u;
    atomic_init(&pipeline->requested_hz, initial_hz);
    atomic_init(&pipeline->requested_aram_map, 0u);
    atomic_init(&pipeline->maps_scheduled, 0u);
    atomic_init(&pipeline->maps_published, 0u);
    atomic_init(&pipeline->maps_busy, 0u);
    atomic_init(&pipeline->maps_headroom, 0u);
    pipeline->snapshot_sequence = 0u;
    pipeline->snapshot_drops = 0u;
    pipeline->snapshot_generation = 0u;
    pipeline->data_sequence = 0u;
    pipeline->published_map_request = 0u;
    pipeline->published_map_generation = UINT32_MAX;
    pipeline->processed_aram_request = 0u;
    pipeline->waterfall_interval = 0u;
    pipeline->backdrop_countdown = 0u;
    pipeline->refilling_audio = false;
}

void visual_pipeline_bind_backend(visual_pipeline_t *pipeline, software_spc_backend_t *backend) {
    if (pipeline == NULL || backend == NULL) {
        return;
    }
    const uint32_t request = pipeline->processed_aram_request;
    if ((request & 1u) != 0u || visual_mode(request) == VISUAL_SPECTRUM) {
        software_spc_set_aram_visualizer(backend, NULL, NULL, NULL);
        return;
    }
    uint8_t *read;
    uint8_t *write;
    uint8_t *execute;
    aram_activity_producer_maps(&pipeline->activity, &read, &write, &execute);
    if (visual_mode(request) == VISUAL_VOICES) {
        const uint8_t filter = visual_voice_filter(request);
        /* Multiple selections use the grouped trace. Core 1 masks the groups. */
        const bool single = filter != 0u && !(filter & (filter - 1u));
        software_spc_set_voice_trace(backend, read,
                                     single                    ? filter
                                     : (request & VISUAL_FINE) ? UINT8_MAX
                                                               : 0u);
    } else
        software_spc_set_aram_visualizer(backend, read, write, execute);
}

uint8_t visual_pipeline_requested_hz(const visual_pipeline_t *pipeline) {
    const uint32_t requested = atomic_load_explicit(&pipeline->requested_hz, memory_order_acquire);
    return requested == 60u ? 60u : 30u;
}

void visual_pipeline_set_requested_hz(visual_pipeline_t *pipeline, uint8_t requested_hz) {
    atomic_store_explicit(&pipeline->requested_hz, requested_hz == 60u ? 60u : 30u,
                          memory_order_release);
}

void visual_pipeline_set_aram_request(visual_pipeline_t *pipeline, uint32_t request) {
    atomic_store_explicit(&pipeline->requested_aram_map, request, memory_order_release);
}

visual_pipeline_stats_t visual_pipeline_get_stats(const visual_pipeline_t *pipeline) {
    return (visual_pipeline_stats_t){
        .scheduled = atomic_load_explicit(&pipeline->maps_scheduled, memory_order_relaxed),
        .published = atomic_load_explicit(&pipeline->maps_published, memory_order_relaxed),
        .busy = atomic_load_explicit(&pipeline->maps_busy, memory_order_relaxed),
        .headroom = atomic_load_explicit(&pipeline->maps_headroom, memory_order_relaxed),
    };
}

void visual_pipeline_service(visual_pipeline_t *pipeline, player_t *player,
                             const pcm_queue_t *pcm_queue, bool allow_scheduled) {
    if (pipeline == NULL || player == NULL || pcm_queue == NULL || !player->ready ||
        !player->has_track || player->backend == NULL) {
        return;
    }

    const uint32_t request =
        atomic_load_explicit(&pipeline->requested_aram_map, memory_order_acquire);
    const bool data_mode = (request & 1u) != 0u;
    const visual_mode_t mode = visual_mode(request);
    const bool waterfall = mode == VISUAL_WATERFALL;
    const bool request_changed = request != pipeline->processed_aram_request;
    const bool generation_changed = player->generation != pipeline->snapshot_generation;
    if (generation_changed || request_changed) {
        /* The same read bank holds different representations across requests.
         * Invalidate unread output without touching any consumer-held bank. */
        pipeline->snapshot_generation = player->generation;
        if (generation_changed || waterfall)
            pipeline->rate.phase = 0u;
        pipeline->waterfall_interval = 0u;
        pipeline->backdrop_countdown = 0u;
        pipeline->processed_aram_request = request;
        aram_activity_restart(&pipeline->activity, player->generation);
        visual_pipeline_bind_backend(pipeline, player->backend);
    }
    /* Spectrum consumes a separate PCM tap. No ARAM or register copies. */
    if (mode == VISUAL_SPECTRUM)
        return;

    const bool forced = request != pipeline->published_map_request ||
                        player->generation != pipeline->published_map_generation;
    const bool paused = player->mode == PLAYER_PAUSED || player->mode == PLAYER_FADING_FOR_PAUSE;
    if (paused) {
        pipeline->rate.phase = 0u;
    }
    visual_rate_set(&pipeline->rate, waterfall ? waterfall_hz(history_speed(request))
                                               : visual_pipeline_requested_hz(pipeline));
    const bool scheduled =
        allow_scheduled && !paused && visual_rate_advance(&pipeline->rate, PCM_BLOCK_FRAMES);
    if ((!forced || waterfall) && !scheduled) {
        return;
    }
    if (waterfall) {
        /* When the other bank is busy, keep accumulating. The consumer
         * inserts gaps before the merged row to preserve the time axis. */
        pipeline->activity.banks[pipeline->activity.producer_bank].interval =
            ++pipeline->waterfall_interval;
    }
    if (scheduled)
        atomic_fetch_add_explicit(&pipeline->maps_scheduled, 1u, memory_order_relaxed);

    /* Keep accumulating trace bits while the PCM producer catches up.
     * With 8 ms blocks, pause publication below 32 ms and resume at 48 ms.
     * An unpublished mode change remains pending for the next service pass. */
    const size_t queued_frames = PCM_QUEUE_CAPACITY - pcm_queue_space(pcm_queue);
    if (queued_frames < 4u * PCM_BLOCK_FRAMES)
        pipeline->refilling_audio = true;
    else if (queued_frames >= 6u * PCM_BLOCK_FRAMES)
        pipeline->refilling_audio = false;
    if (pipeline->refilling_audio) {
        if (scheduled)
            atomic_fetch_add_explicit(&pipeline->maps_headroom, 1u, memory_order_relaxed);
        return;
    }

    bool map_published = false;
    if (data_mode) {
        uint8_t *pixels = aram_data_begin_write(&pipeline->data);
        if (pixels != NULL) {
            if (software_spc_capture_aram_heatmap(player->backend, pixels)) {
                aram_data_publish(&pipeline->data, request, player->generation,
                                  ++pipeline->data_sequence);
                map_published = true;
            } else {
                aram_data_cancel_write(&pipeline->data);
            }
        } else if (scheduled) {
            atomic_fetch_add_explicit(&pipeline->maps_busy, 1u, memory_order_relaxed);
        }
    } else if (aram_activity_publish_request(&pipeline->activity, request)) {
        visual_pipeline_bind_backend(pipeline, player->backend);
        map_published = true;
    } else if (scheduled) {
        atomic_fetch_add_explicit(&pipeline->maps_busy, 1u, memory_order_relaxed);
    }

    /* Reuse the single data mailbox at about 4 Hz. An occupied mailbox
     * or low PCM headroom skips the copy without delaying activity. */
    if ((request & VISUAL_BACKDROP) && !data_mode && !waterfall && map_published) {
        if (pipeline->backdrop_countdown != 0u) {
            --pipeline->backdrop_countdown;
        } else if (pcm_queue_space(pcm_queue) <= PCM_QUEUE_CAPACITY - 2u * PCM_BLOCK_FRAMES) {
            uint8_t *pixels = aram_data_begin_write(&pipeline->data);
            if (pixels != NULL) {
                if (software_spc_capture_aram_heatmap(player->backend, pixels)) {
                    aram_data_publish(&pipeline->data, request, player->generation,
                                      ++pipeline->data_sequence);
                    pipeline->backdrop_countdown = visual_pipeline_requested_hz(pipeline) / 4u - 1u;
                } else {
                    aram_data_cancel_write(&pipeline->data);
                }
            }
        }
    }
    if (map_published) {
        atomic_fetch_add_explicit(&pipeline->maps_published, 1u, memory_order_relaxed);
        pipeline->published_map_request = request;
        pipeline->published_map_generation = player->generation;
    }
    if (mode != VISUAL_MAP || (data_mode && !scheduled && !map_published)) {
        return;
    }

    spc_snapshot_t snapshot;
    ++pipeline->snapshot_sequence;
    if (!software_spc_capture_snapshot(player->backend, player->generation,
                                       pipeline->snapshot_sequence, pipeline->snapshot_drops,
                                       &snapshot)) {
        return;
    }
    if (!spc_snapshot_queue_push(&pipeline->snapshots, &snapshot)) {
        ++pipeline->snapshot_drops;
    }
}
