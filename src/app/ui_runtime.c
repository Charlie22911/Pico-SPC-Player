#include "app/ui_runtime.h"
#include "app/visual_consumer.h"

#include <stdio.h>
#include <string.h>

#include "pico/stdlib.h"
#include "hardware/uart.h"
#if PICO_SPC_USB_TIMING
#include "pico/stdio_usb.h"
#include "pico/stdio/driver.h"
#endif

#include "AMOLED_2in41.h"
#include "audio/i2s_output.h"
#include "audio/pcm_format.h"
#include "board/board.h"
#include "board/preferences.h"
#include "visualizer/visual_request.h"
#include "display/display.h"
#include "diagnostics/uart_performance.h"
#include "ui/ui.h"
#include "ui/ui_aram.h"
#include "visualizer/aram_view.h"

_Static_assert(UI_WIDTH == AMOLED_2IN41_HEIGHT && UI_HEIGHT == AMOLED_2IN41_WIDTH,
               "Landscape canvas must match the rotated panel");
#define UI_DIRTY_CAPACITY 8u
#define UI_TIMEBASE_US 1000000u
#define UI_TOUCH_POLL_MS 10u
#define UI_DISPLAY_RETRY_MS 1000u

typedef struct {
    ui_dirty_t entries[UI_DIRTY_CAPACITY];
    uint8_t count;
} ui_dirty_queue_t;

static uint8_t ui_framebuffer[UI_INDEXED4_STRIDE(UI_WIDTH) * UI_HEIGHT];
/* Keep the view and FFT scratch space off the Core 1 stack. */
static aram_view_t ui_aram_view;
static spectrum_analyzer_t spectrum_analyzer;

#if PICO_SPC_USB_TIMING
/* Cumulative counters survive switching away from a plot. Emit at most
 * once per second, including on static pages, and never during a DMA burst. */
static void report_health(const spectrum_tap_t *tap, const ui_t *ui) {
    if (!stdio_usb_connected())
        return;
    const i2s_output_stats_t audio = i2s_output_get_stats();
    char line[192];
    const int n = snprintf(line, sizeof line,
        "D,%u,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu\n",
        (unsigned)ui->screen, (unsigned long)audio.generation,
        (unsigned long)audio.silence_frames, (unsigned long)audio.underrun_blocks,
        (unsigned long)audio.late_dma_blocks, (unsigned long)audio.min_buffered_frames,
        (unsigned long)audio.max_render_us, (unsigned long)audio.underrun_screen,
        (unsigned long)audio.underrun_generation, (unsigned long)audio.underrun_position_ms,
        (unsigned long)atomic_load_explicit(&tap->input_full, memory_order_relaxed),
        (unsigned long)atomic_load_explicit(&tap->low_audio, memory_order_relaxed),
        (unsigned long)spectrum_analyzer.pending_full, (unsigned long)spectrum_analyzer.missing_rows,
        (unsigned long)spectrum_analyzer.dark_rows, (unsigned long)ui_aram_view.interval);
    if (n > 0 && (size_t)n < sizeof line)
        stdio_usb.out_chars(line, n);
}

/* One short CDC record per completed plot. Keep this outside the DMA loop.
 * Sequence gaps identify records lost to host backpressure. */
static void report_plot(const ui_t *ui) {
    const display_stats_t s = display_get_stats();
    static uint32_t previous;
    if (s.completed_aram_maps == previous)
        return;
    previous = s.completed_aram_maps;
    if (!stdio_usb_connected())
        return;
    /* Keep the historical mode field in the USB CSV format. */
    char line[96];
    const int n = snprintf(line, sizeof(line), "P,%lu,%u,5,%lu,%lu,%lu,%lu,%lu,%lu,%u,%u\n",
                           (unsigned long)previous, (unsigned)ui->screen,
                           (unsigned long)s.panel_period_us, (unsigned long)s.plot_phase_us,
                           (unsigned long)s.plot_tx_us, (unsigned long)s.plot_wait_us,
                           (unsigned long)s.plot_gap_us,
                           (unsigned long)i2s_output_get_stats().underrun_blocks,
                           (unsigned)s.plot_width, (unsigned)s.plot_native);
    if (n > 0 && (size_t)n < sizeof(line))
        stdio_usb.out_chars(line, n);
}
#endif


#if PICO_SPC_UART_PERFORMANCE
static uart_performance_t performance_log;
static uart_performance_sample_t performance_sample;

static bool try_uart_byte(void *context, char byte) {
    (void)context;
    uart_inst_t *uart = PICO_DEFAULT_UART_INSTANCE();
    if (!uart_is_writable(uart))
        return false;
    uart_get_hw(uart)->dr = (uint8_t)byte;
    return true;
}

static const char *screen_name(ui_screen_t screen) {
    static const char *const names[] = {
        "home",     "view-menu",    "ARAM",         "voices",          "DSP",           "track",
        "library",  "settings",     "voice-detail", "volume",          "voice-map",     "waterfall",
        "spectrum", "library-jump", "playlists",    "playlist-tracks", "playlist-name",
    };
    return (unsigned)screen < sizeof(names) / sizeof(names[0]) ? names[screen] : "unknown";
}

static const char *player_state_name(uint8_t state) {
    static const char *const names[] = {
        "idle",      "playing", "paused",  "fade-pause", "fade-restart",
        "fade-load", "loading", "fade-in", "error",
    };
    return state < sizeof(names) / sizeof(names[0]) ? names[state] : "unknown";
}

static const char *storage_state_name(storage_state_t state) {
    static const char *const names[] = {
        "booting", "scanning", "no-card", "ready", "loading", "empty", "card-error", "read-error",
    };
    return (unsigned)state < sizeof(names) / sizeof(names[0]) ? names[state] : "unknown";
}
#endif

static ui_rect_t rect_union(ui_rect_t a, ui_rect_t b) {
    const int32_t x0 = a.x < b.x ? a.x : b.x;
    const int32_t y0 = a.y < b.y ? a.y : b.y;
    const int32_t ax1 = (int32_t)a.x + a.width;
    const int32_t ay1 = (int32_t)a.y + a.height;
    const int32_t bx1 = (int32_t)b.x + b.width;
    const int32_t by1 = (int32_t)b.y + b.height;
    const int32_t x1 = ax1 > bx1 ? ax1 : bx1;
    const int32_t y1 = ay1 > by1 ? ay1 : by1;
    return (ui_rect_t){(int16_t)x0, (int16_t)y0, (int16_t)(x1 - x0), (int16_t)(y1 - y0)};
}

static bool rects_touch(ui_rect_t a, ui_rect_t b) {
    return a.x <= (int32_t)b.x + b.width && b.x <= (int32_t)a.x + a.width &&
           a.y <= (int32_t)b.y + b.height && b.y <= (int32_t)a.y + a.height;
}

static void queue_dirty(ui_dirty_queue_t *queue, ui_dirty_t dirty) {
    if (!dirty.changed || dirty.rect.width <= 0 || dirty.rect.height <= 0) {
        return;
    }
    dirty.rect = ui_align_blit_rect(dirty.rect, UI_WIDTH, UI_HEIGHT);
    if (dirty.rect.width <= 0 || dirty.rect.height <= 0) {
        return;
    }
    if (dirty.full) {
        queue->entries[0] = (ui_dirty_t){true, true, {0, 0, UI_WIDTH, UI_HEIGHT}};
        queue->count = 1u;
        return;
    }
    for (uint8_t i = 0u; i < queue->count; ++i) {
        if (queue->entries[i].full) {
            return;
        }
        if (rects_touch(queue->entries[i].rect, dirty.rect)) {
            queue->entries[i].rect = rect_union(queue->entries[i].rect, dirty.rect);
            queue->entries[i].rect =
                ui_align_blit_rect(queue->entries[i].rect, UI_WIDTH, UI_HEIGHT);
            return;
        }
    }
    if (queue->count < UI_DIRTY_CAPACITY) {
        queue->entries[queue->count++] = dirty;
        return;
    }
    ui_rect_t combined = dirty.rect;
    for (uint8_t i = 0u; i < queue->count; ++i) {
        combined = rect_union(combined, queue->entries[i].rect);
    }
    queue->entries[0] =
        (ui_dirty_t){true, false, ui_align_blit_rect(combined, UI_WIDTH, UI_HEIGHT)};
    queue->count = 1u;
}

static bool pop_dirty(ui_dirty_queue_t *queue, ui_dirty_t *dirty) {
    if (queue->count == 0u) {
        return false;
    }
    *dirty = queue->entries[0];
    --queue->count;
    for (uint8_t i = 0u; i < queue->count; ++i) {
        queue->entries[i] = queue->entries[i + 1u];
    }
    return true;
}

static ui_library_state_t library_state(const storage_t *storage) {
    switch (storage->state) {
    case STORAGE_STATE_NO_CARD:
        return UI_LIBRARY_NO_CARD;
    case STORAGE_STATE_READY:
        return UI_LIBRARY_READY;
    case STORAGE_STATE_SCANNING:
    case STORAGE_STATE_LOADING:
        return UI_LIBRARY_LOADING;
    case STORAGE_STATE_EMPTY:
        return UI_LIBRARY_EMPTY;
    default:
        return UI_LIBRARY_ERROR;
    }
}

static ui_model_t read_ui_model(const ui_runtime_config_t *config, const board_status_t *board,
                                uint32_t max_gui_slice_us, const spc_snapshot_t *snapshot,
                                const aram_view_t *aram_view) {
    storage_t *storage = config->storage;
    const player_status_t status = player_status_read(config->player_status);
    const i2s_output_stats_t audio = i2s_output_get_stats();
    storage_observe_played_generation(storage, audio.generation);
    const bool embedded = config->embedded_size != 0u && status.has_track &&
                          storage_should_show_embedded(storage->card_detected_at_boot);
    const uint32_t animation_ms = to_ms_since_boot(get_absolute_time());
    const display_stats_t display_stats = display_get_stats();
    return (ui_model_t){
        .player_ready = status.ready,
        .has_track = status.has_track,
        .player_mode = (uint8_t)status.mode,
        .audio_ready = atomic_load_explicit(config->audio_ready, memory_order_acquire),
        .paused = audio.generation != 0u ? audio.paused : status.paused,
        .touch_ready = board->touch_ready,
        .volume_step = audio.generation != 0u ? audio.volume_step : status.volume_step,
        .sys_clock_hz = board->sys_clock_hz,
        .generation = audio.generation,
        .silence_frames = audio.silence_frames,
        .underrun_blocks = audio.underrun_blocks,
        .late_dma_blocks = audio.late_dma_blocks,
        .dropped_snapshots = audio.dropped_snapshots,
        .dropped_visual_snapshots = snapshot == NULL ? 0u : snapshot->dropped_publications,
        .min_buffered_frames = audio.min_buffered_frames,
        .max_render_us = audio.max_render_us,
        .max_gui_slice_us = max_gui_slice_us,
        .panel_period_us = display_stats.panel_period_us,
        .plot_tx_us = display_stats.plot_tx_us,
        .plot_wait_us = display_stats.plot_wait_us,
        .map_min_us = display_stats.map_min_us,
        .map_max_us = display_stats.map_max_us,
        .display_last_transfer_us = display_stats.last_transfer_us,
        .display_max_transfer_us = display_stats.max_transfer_us,
        .track_frames = audio.track_frames,
        .peak_left = audio.peak_left,
        .peak_right = audio.peak_right,
        .metadata = embedded                     ? config->embedded_metadata
                    : storage->has_current_track ? &storage->active_metadata
                                                 : NULL,
        .spc_snapshot = snapshot,
        .snapshot_sequence = snapshot == NULL ? 0u : snapshot->sequence,
        .aram_view = aram_view,
        .aram_sequence = aram_view == NULL ? 0u : aram_view->sequence,
        .source_file = embedded                     ? config->embedded_basename
                       : storage->has_current_track ? storage->current_filename
                                                    : NULL,
        .source_game = embedded                     ? NULL
                       : storage->has_current_track ? storage->current_folder
                                                    : NULL,
        .source_embedded = embedded,
        .animation_ms = animation_ms,
        .measured_aram_hz_x10 = display_stats.measured_aram_hz_x10,
        .visualizer_hz = visual_pipeline_requested_hz(config->visuals),
        .playlist = playlist_view(),
        .current_sd_path = storage->has_current_track && !embedded ? storage->current_path : NULL,
        .library_root = storage->library_root,
        .playlists_available = storage->mounted && playlist_view()->capacity != 0u,
        .library =
            {
                .catalog = storage->catalog,
                .error = storage->error,
                .current_folder = storage->current_folder,
                .current_filename = storage->current_filename,
                .state = library_state(storage),
                .has_current_track = embedded || storage->has_current_track,
                .show_embedded = config->embedded_size != 0u &&
                                 storage_should_show_embedded(storage->card_detected_at_boot),
                .animation_ms = animation_ms,
            },
    };
}

static void queue_aram_map(ui_dirty_queue_t *queue, const ui_t *ui) {
    queue_dirty(queue, (ui_dirty_t){true, false, ui_plot_rect(ui)});
}

static void queue_model_changes(ui_dirty_queue_t *queue, const ui_t *ui,
                                const ui_model_t *old_model, const ui_model_t *new_model) {
    const bool storage_changed =
        old_model->library.state != new_model->library.state ||
        old_model->library.error != new_model->library.error ||
        old_model->library.has_current_track != new_model->library.has_current_track ||
        old_model->metadata != new_model->metadata ||
        old_model->generation != new_model->generation;
    if (storage_changed) {
        queue_dirty(queue, (ui_dirty_t){true, true, {0, 0, UI_WIDTH, UI_HEIGHT}});
        return;
    }
    if (ui->full_plot)
        return;
    const bool second_changed =
        old_model->track_frames / PCM_SAMPLE_RATE != new_model->track_frames / PCM_SAMPLE_RATE;
    if (ui->screen == UI_SCREEN_PLAYER) {
        if (old_model->player_ready != new_model->player_ready ||
            old_model->has_track != new_model->has_track ||
            old_model->player_mode != new_model->player_mode ||
            old_model->paused != new_model->paused || second_changed)
            queue_dirty(queue, (ui_dirty_t){true, false, {304, 12, 180, 48}});
        if (old_model->peak_left != new_model->peak_left ||
            old_model->peak_right != new_model->peak_right)
            queue_dirty(queue, (ui_dirty_t){true, false, {306, 342, 280, 14}});
    } else if (ui->screen == UI_SCREEN_TRACK && second_changed) {
        queue_dirty(queue, (ui_dirty_t){true, false, {12, 226, 576, 16}});
    }
    if (old_model->aram_sequence != new_model->aram_sequence)
        queue_aram_map(queue, ui);
    if (old_model->paused != new_model->paused || old_model->has_track != new_model->has_track) {
        queue_dirty(queue, (ui_dirty_t){true, false, UI_RECT_PLAY_PAUSE});
        if (ui->screen == UI_SCREEN_WATERFALL || ui->screen == UI_SCREEN_SPECTRUM)
            queue_dirty(queue, (ui_dirty_t){true, false, {424, 246, 164, 14}});
    }
    if (old_model->volume_step != new_model->volume_step) {
        queue_dirty(queue, (ui_dirty_t){true, false, UI_RECT_VOLUME});
        if (ui->screen == UI_SCREEN_VOLUME)
            queue_dirty(queue, (ui_dirty_t){true, false, {12, 116, 576, 232}});
    }
    const bool diagnostics_changed =
        (old_model->panel_period_us == 0u) != (new_model->panel_period_us == 0u) ||
        old_model->audio_ready != new_model->audio_ready ||
        old_model->silence_frames != new_model->silence_frames ||
        old_model->underrun_blocks != new_model->underrun_blocks ||
        old_model->late_dma_blocks != new_model->late_dma_blocks ||
        old_model->dropped_snapshots != new_model->dropped_snapshots ||
        old_model->dropped_visual_snapshots != new_model->dropped_visual_snapshots ||
        old_model->min_buffered_frames != new_model->min_buffered_frames ||
        old_model->max_render_us != new_model->max_render_us ||
        old_model->max_gui_slice_us != new_model->max_gui_slice_us ||
        old_model->measured_aram_hz_x10 != new_model->measured_aram_hz_x10;
    if (ui->screen == UI_SCREEN_SETTINGS &&
        ((ui->diagnostics && diagnostics_changed) ||
         old_model->measured_aram_hz_x10 != new_model->measured_aram_hz_x10)) {
        queue_dirty(queue, (ui_dirty_t){true, false, {12, 84, 576, 282}});
    }
    if (old_model->visualizer_hz != new_model->visualizer_hz && ui->screen == UI_SCREEN_SETTINGS) {
        queue_dirty(queue,
                    (ui_dirty_t){true, false,
                                 ui_target_rect(UI_SCREEN_SETTINGS, UI_TARGET_VISUALIZER_RATE)});
    }
    if (old_model->snapshot_sequence != new_model->snapshot_sequence) {
        /* The snapshot queue delivers the newest sample. Skipped sequences
         * must not starve detail pages by missing every third sequence. */
        const bool detail_due =
            old_model->snapshot_sequence == 0u ||
            old_model->snapshot_sequence / 3u != new_model->snapshot_sequence / 3u ||
            new_model->paused;
        if (ui->screen == UI_SCREEN_PLAYER) {
            queue_dirty(queue, (ui_dirty_t){true, false, {310, 108, 276, 210}});
        } else if (detail_due && (ui->screen == UI_SCREEN_VOICES || ui->screen == UI_SCREEN_DSP ||
                                  ui->screen == UI_SCREEN_VOICE_DETAIL)) {
            queue_dirty(queue, (ui_dirty_t){true, false, {12, 84, 576, 282}});
        }
    }
}

static void start_next_ui_transfer(ui_dirty_queue_t *queue, const ui_t *ui, ui_canvas_t *canvas,
                                   uint32_t *max_gui_slice_us) {
    if (display_transfer_active()) {
        return;
    }
    ui_dirty_t dirty;
    if (!pop_dirty(queue, &dirty)) {
        return;
    }

    const uint32_t started_us = time_us_32();
    const aram_view_t *view = ui->model.aram_view;
    const ui_rect_t map = ui_plot_rect(ui);
    const bool plot = ui->model.has_track && view && view->valid &&
                      view->generation == ui->model.generation &&
                      view->request == ui->aram_mode_request && map.width > 0 &&
                      dirty.rect.x == map.x && dirty.rect.y == map.y &&
                      dirty.rect.width == map.width && dirty.rect.height == map.height;
    /* Freeze the unscaled image inside the plot itself. The mailbox can
     * advance during sync waits without changing the pending DMA source. */
    const bool native_map = plot && ui->full_plot && display_native_map_enabled() &&
        map.width == 450 && map.height == 450 &&
        ((ui->screen == UI_SCREEN_VOICE_MAP && view->kind == ARAM_VIEW_VOICES) ||
         ((ui->screen == UI_SCREEN_ARAM || ui->screen == UI_SCREEN_PLAYER) &&
          view->kind == (ui->aram_data_mode ? ARAM_VIEW_DATA : ARAM_VIEW_ACTIVITY)));
    static history_scan_t history;
    const bool history_plot = plot &&
        ((ui->screen == UI_SCREEN_WATERFALL && view->kind == ARAM_VIEW_WATERFALL) ||
         (ui->screen == UI_SCREEN_SPECTRUM && view->kind == ARAM_VIEW_SPECTRUM));
    if (history_plot) {
        aram_history_prepare(&history, view, canvas, map);
    } else {
        /* A page redraw uses ordinary linear coordinates in the same storage. */
        history.valid = false;
        if (native_map)
            aram_view_blit(view, canvas, map.x, map.y);
        else
            ui_render_dirty(ui, canvas, dirty);
    }
    const uint8_t *source =
        canvas->pixels + (size_t)dirty.rect.y * canvas->stride_bytes + (uint16_t)dirty.rect.x / 2u;
    display_palette_region_t secondary_regions[DISPLAY_PALETTE_REGION_CAPACITY];
    uint8_t secondary_region_count = 0u;
    /* Change the lookup only between DMA transfers. */
    static const uint16_t *active_palette;
    const uint16_t *palette = ui_secondary_palette(ui);
    if (active_palette != palette) {
        display_set_secondary_palette(palette);
        active_palette = palette;
    }
    if (ui->screen == UI_SCREEN_SETTINGS && !ui->diagnostics) {
        secondary_regions[secondary_region_count++] = (display_palette_region_t){
            (uint16_t)UI_PALETTE_SAMPLE.x, (uint16_t)UI_PALETTE_SAMPLE.y,
            (uint16_t)UI_PALETTE_SAMPLE.width, (uint16_t)UI_PALETTE_SAMPLE.height};
    } else if (ui->show_data && !ui->aram_data_mode &&
               (ui->screen == UI_SCREEN_PLAYER || ui->screen == UI_SCREEN_ARAM ||
                ui->screen == UI_SCREEN_VOICE_MAP) &&
               ui_image_ready(ui, ui->screen == UI_SCREEN_VOICE_MAP ? ARAM_VIEW_VOICES
                                                                    : ARAM_VIEW_ACTIVITY)) {
        secondary_regions[secondary_region_count++] = (display_palette_region_t){
            (uint16_t)map.x, (uint16_t)map.y, (uint16_t)map.width, (uint16_t)map.height};
    } else if (ui->screen == UI_SCREEN_SPECTRUM) {
        const ui_rect_t regions[] = {
            ui_plot_rect(ui), ui->full_plot ? (ui_rect_t){108, 408, 384, 12} : UI_SPECTRUM_SCALE};
        for (unsigned i = 0u; i < 2u; ++i) {
            if (i == 0u && !ui_image_ready(ui, ARAM_VIEW_SPECTRUM))
                continue;
            const ui_rect_t r = regions[i];
            secondary_regions[secondary_region_count++] = (display_palette_region_t){
                (uint16_t)r.x, (uint16_t)r.y, (uint16_t)r.width, (uint16_t)r.height};
        }
    } else if (ui->aram_data_mode &&
               (ui->screen == UI_SCREEN_PLAYER || ui->screen == UI_SCREEN_ARAM)) {
        const ui_rect_t data_scale =
            ui->screen == UI_SCREEN_PLAYER ? UI_RECT_PLAYER_ARAM_DATA_SCALE : UI_ARAM_DATA_SCALE;
        const ui_rect_t data_map = ui_plot_rect(ui);
        secondary_regions[secondary_region_count++] =
            ui->full_plot
                ? (display_palette_region_t){16, 116, 36, 224}
                : (display_palette_region_t){(uint16_t)data_scale.x, (uint16_t)data_scale.y,
                                             (uint16_t)data_scale.width,
                                             (uint16_t)data_scale.height};
        if (ui_image_ready(ui, ARAM_VIEW_DATA)) {
            secondary_regions[secondary_region_count++] =
                (display_palette_region_t){(uint16_t)data_map.x, (uint16_t)data_map.y,
                                           (uint16_t)data_map.width, (uint16_t)data_map.height};
        }
    }
    const bool started = display_begin_indexed4(
        (uint16_t)dirty.rect.x, (uint16_t)dirty.rect.y, (uint16_t)dirty.rect.width,
        (uint16_t)dirty.rect.height, source, canvas->stride_bytes, secondary_regions,
        secondary_region_count, ui->flipped, plot, native_map,
        history_plot ? history.rows : NULL);
    const uint32_t elapsed_us = time_us_32() - started_us;
    if (elapsed_us > *max_gui_slice_us)
        *max_gui_slice_us = elapsed_us;
    if (!started) {
        queue_dirty(queue, dirty);
        return;
    }

}

static void service_visible_titles(storage_t *storage, ui_t *ui, ui_dirty_queue_t *dirty_queue) {
    visible_title_t result;
    if (storage_take_visible_title(storage, &result)) {
        queue_dirty(dirty_queue, ui_accept_visible_title(ui, &result));
    }
    uint32_t page_revision = 0u;
    spc_track_ref_t tracks[UI_ROWS];
    uint8_t count = 0u;
    if (ui_take_visible_title_request(ui, &page_revision, tracks, &count)) {
        (void)storage_request_visible_titles(storage, page_revision, tracks, count);
    }
}

static void service_playlist_request(storage_t *storage, ui_t *ui) {
    ui_playlist_request_t *request = &ui->playlists.request;
    const ui_playlist_command_t command = request->command;
    request->command = UI_PLAYLIST_NONE;
    if (command == UI_PLAYLIST_NONE)
        return;

    /* Marking and unmarking entries requires no card I/O. */
    if (command == UI_PLAYLIST_TOGGLE) {
        char path[SPC_PATH_CAPACITY];
        if (storage_track_path(storage, request->track, path))
            (void)playlist_toggle(path);
        else
            playlist_report("TRACK LIST CHANGED");
        return;
    }
    if (command == UI_PLAYLIST_CANCEL) {
        playlist_cancel_additions();
        return;
    }
    if (command == UI_PLAYLIST_PLAY) {
        if (!storage_request_playlist_track(storage, request->item))
            playlist_report("CARD BUSY - TRY AGAIN");
        return;
    }
    if (!storage_can_access_playlists(storage)) {
        if (storage->mounted && storage->state != STORAGE_STATE_CARD_ERROR &&
            storage->state != STORAGE_STATE_READ_ERROR &&
            (storage->job.state != STORAGE_JOB_IDLE || storage->activation_pending ||
             storage->request_pending)) {
            /* A title read or track transition may still be in flight. */
            request->command = command;
            return;
        }
        ui->playlists.awaiting_open = false;
        ui->playlists.awaiting_save = false;
        playlist_report("CARD UNAVAILABLE");
        return;
    }
    switch (command) {
    case UI_PLAYLIST_INDEX:
        (void)playlist_index();
        break;
    case UI_PLAYLIST_OPEN:
        (void)playlist_open((uint8_t)request->item);
        break;
    case UI_PLAYLIST_CREATE:
        (void)playlist_create(request->name);
        break;
    case UI_PLAYLIST_RENAME:
        (void)playlist_rename(request->name);
        break;
    case UI_PLAYLIST_SAVE:
        (void)playlist_save_additions();
        break;
    case UI_PLAYLIST_REMOVE:
        (void)playlist_remove(request->item);
        break;
    default:
        break;
    }
}

static void service_playlist(storage_t *storage, ui_t *ui, ui_dirty_queue_t *dirty_queue) {
    /* Present the busy page before the first card access. Leave DMA
     * stripes uninterrupted, including while reading visible ID666 tags. */
    if (display_transfer_active() || dirty_queue->count)
        return;
    if (playlist_view()->state != PLAYLIST_IDLE &&
        ui->playlists.revision == playlist_view()->revision) {
        const unsigned previous = playlist_view()->progress;
        playlist_poll();
        if (playlist_view()->state != PLAYLIST_IDLE &&
            previous / 5u != playlist_view()->progress / 5u &&
            (ui->screen >= UI_SCREEN_PLAYLISTS || ui->playlists.adding))
            queue_dirty(dirty_queue, (ui_dirty_t){true, false, {60, 210, 480, 16}});
    }
    if (ui_playlist_refresh(ui) &&
        (ui->screen == UI_SCREEN_TRACK || ui->screen == UI_SCREEN_LIBRARY ||
         ui->screen >= UI_SCREEN_PLAYLISTS))
        queue_dirty(dirty_queue, (ui_dirty_t){true, true, {0, 0, UI_WIDTH, UI_HEIGHT}});
    const playlist_view_t *list = playlist_view();
    ui_playlist_t *screen = &ui->playlists;
    if (ui->screen == UI_SCREEN_PLAYLIST_TRACKS && list->opened && list->state == PLAYLIST_IDLE &&
        storage_can_access_playlists(storage)) {
        if (screen->label_revision != list->content_revision ||
            screen->label_page != screen->page) {
            screen->label_revision = list->content_revision;
            screen->label_page = screen->page;
            screen->label_count = 0u;
            memset(screen->label_offset, 0, sizeof(screen->label_offset));
        }
        const unsigned row = screen->label_count;
        const unsigned index = screen->page * UI_ROWS + row;
        if (row < UI_ROWS && index < list->saved_count) {
            screen->label_types[row] =
                playlist_read_label(list->tracks[index].path, screen->labels[row]);
            screen->label_epoch[row] = ui->model.animation_ms;
            ++screen->label_count;
            queue_dirty(
                dirty_queue,
                (ui_dirty_t){
                    true, false,
                    ui_target_rect(ui->screen, (ui_target_t)(UI_TARGET_PLAYLIST_ROW_1 + row))});
        }
    }
    if (!screen->queue_current_song)
        return;
    screen->queue_current_song = false;
    screen->choosing_for_current = false;
    if (!storage_can_access_playlists(storage)) {
        playlist_report("CARD BUSY - TRY AGAIN");
        return;
    }
    if (playlist_toggle(ui->playlists.current_path)) {
        screen->saving_current = true;
        (void)playlist_save_additions();
    }
}

_Noreturn void ui_runtime_run(const ui_runtime_config_t *config) {
    storage_t *storage = config->storage;
    visual_pipeline_t *visuals = config->visuals;
    storage_begin(storage);

    const board_result_t ui_result = board_ui_init();
    const board_status_t board = board_get_status();
    printf("UI display=%u touch=%u PSRAM(optional)=%u init=%d\n", board.display_ready,
           board.touch_ready, board.psram_ready, ui_result);
    if (!board.display_ready) {
        while (true) {
            sleep_ms(UI_DISPLAY_RETRY_MS);
        }
    }

    ui_canvas_t canvas = {
        .pixels = ui_framebuffer,
        .width = UI_WIDTH,
        .height = UI_HEIGHT,
        .stride_bytes = UI_INDEXED4_STRIDE(UI_WIDTH),
    };
    uint32_t max_gui_slice_us = 0u;
    aram_view_init(&ui_aram_view);
    if (storage->visual_capacity >= HISTORY_FULL_BYTES)
        ui_aram_view.workspace = storage->visual_workspace;
    visual_consumer_t map_consumer;
    visual_consumer_init(&map_consumer);
    (void)visual_consumer_poll(&map_consumer, &visuals->activity, &visuals->data, &ui_aram_view,
                               player_status_read(config->player_status).generation, 0u, true);
    spc_snapshot_t visual_snapshot = {0};
    const spc_snapshot_t *visual_snapshot_ptr =
        spc_snapshot_queue_pop_latest(&visuals->snapshots, &visual_snapshot) ? &visual_snapshot
                                                                             : NULL;
    ui_model_t model =
        read_ui_model(config, &board, max_gui_slice_us, visual_snapshot_ptr, &ui_aram_view);
    /* Keep the four-row Library and playlist caches off the 4 KiB Core 1 stack. */
    static ui_t ui;
    ui_init(&ui, &model);
    preferences_restore(&ui);
    model.visualizer_hz = ui.model.visualizer_hz;
    visual_pipeline_set_requested_hz(visuals, model.visualizer_hz);
    if (ui.show_data) {
        ui.aram_mode_request = VISUAL_BACKDROP;
        visual_pipeline_set_aram_request(visuals, ui.aram_mode_request);
    }
#if PICO_SPC_USB_TIMING
    uint64_t next_health_us = 0u;
    i2s_output_set_screen(ui.screen);
#endif
    uint8_t brightness = ui.brightness;
    AMOLED_2IN41_SetBrightness(brightness);
    ui_dirty_queue_t dirty_queue = {0};
    queue_dirty(&dirty_queue, (ui_dirty_t){true, true, {0, 0, UI_WIDTH, UI_HEIGHT}});
    display_init_scan_clock();
    display_set_palette(ui_palette_rgb565);
    start_next_ui_transfer(&dirty_queue, &ui, &canvas, &max_gui_slice_us);

    uint8_t model_hz = visual_pipeline_requested_hz(visuals);
    uint64_t next_model_update_us = time_us_64() + UI_TIMEBASE_US / model_hz;
    uint32_t model_deadline_remainder = 0u;
    absolute_time_t next_touch_poll = get_absolute_time();
#if PICO_SPC_UART_PERFORMANCE
    performance_sample.uptime_ms = time_us_64() / 1000u;
    performance_sample.audio = i2s_output_get_stats();
    const display_stats_t initial_display = display_get_stats();
    performance_sample.display_transfers = initial_display.completed_transfers;
    performance_sample.map_transfers = initial_display.completed_aram_maps;
    uart_performance_init(&performance_log, &performance_sample);
    uint64_t next_performance_us = time_us_64() + 5000000u;
    uint32_t gui_window_max_us = 0u;
    uint32_t display_errors = 0u;
    uint32_t log_format_max_us = 0u;
    ui_screen_t previous_screen = ui.screen;
    uint32_t previous_request = ui.aram_mode_request;
    uint8_t previous_hz = model_hz;
    uint32_t previous_generation = model.generation;
    bool mixed_view_window = false;
    printf("UART PERF every 5s: totals(+interval delta); render_max/buf_min since audio start; "
           "map_tx counts completed map and history plots. TX is nonblocking.\n");
    printf("MAP due=scheduled opportunities; pub includes forced refreshes; busy/headroom count "
           "scheduled skips; consume=accepted copied maps; activity/scale maxima reset each "
           "report.\n");
#endif
    while (true) {
        const uint32_t slice_started_us = time_us_32();
        const display_transfer_status_t tx = display_poll();
        /* Once the burst starts, a slow touch or snapshot pass can starve
         * the next stripe. Service the UI during the early part of the wait. */
        if (tx == DISPLAY_TRANSFER_ACTIVE && display_plot_needs_service())
            continue;
#if PICO_SPC_USB_TIMING
        if (tx == DISPLAY_TRANSFER_COMPLETE)
            report_plot(&ui);
#endif
        if (tx == DISPLAY_TRANSFER_ERROR) {
#if PICO_SPC_UART_PERFORMANCE
            ++display_errors;
#endif
            queue_dirty(&dirty_queue, (ui_dirty_t){true, true, {0, 0, UI_WIDTH, UI_HEIGHT}});
        }
        if (playlist_view()->state == PLAYLIST_IDLE && !display_transfer_active()) {
            storage_poll(storage);
            service_playlist_request(storage, &ui);
            if (playlist_view()->state == PLAYLIST_IDLE &&
                ui.playlists.request.command == UI_PLAYLIST_NONE)
                service_visible_titles(storage, &ui, &dirty_queue);
        }
        service_playlist(storage, &ui, &dirty_queue);

        const uint64_t now_us = time_us_64();
        const uint32_t producer_generation = player_status_read(config->player_status).generation;
        bool new_map = false;
        /* Spectrum publishes PCM only. Leave stale map banks for the next
         * non-spectrum request, which checks both request and generation. */
        if (ui.screen != UI_SCREEN_SPECTRUM)
            new_map = visual_consumer_poll(
                &map_consumer, &visuals->activity, &visuals->data, &ui_aram_view, producer_generation,
                ui.aram_mode_request, ui.screen == UI_SCREEN_PLAYER || ui.screen == UI_SCREEN_ARAM);
        if (ui.screen == UI_SCREEN_SPECTRUM) {
            const i2s_output_stats_t played = i2s_output_get_stats();
            if (spectrum_poll(&spectrum_analyzer, config->spectrum, &ui_aram_view,
                              ui.aram_mode_request, producer_generation,
                              producer_generation == played.generation ? played.track_frames : 0u)) {
                ui_aram_view.sequence = ++map_consumer.revision;
                new_map = true;
            }
        }
        if (new_map) {
            model.aram_sequence = ui_aram_view.sequence;
            ui.model.aram_sequence = model.aram_sequence;
            /* The copied view can change while DMA reads the framebuffer.
             * Rendering still waits for the transfer to finish. A new track
             * gets its full redraw when the audio generation reaches the model. */
            if (ui_aram_view.generation == model.generation)
                queue_aram_map(&dirty_queue, &ui);
        }
        if (now_us >= next_model_update_us) {
            if (spc_snapshot_queue_pop_latest(&visuals->snapshots, &visual_snapshot)) {
                visual_snapshot_ptr = &visual_snapshot;
            }
            const ui_model_t next_model =
                read_ui_model(config, &board, max_gui_slice_us, visual_snapshot_ptr, &ui_aram_view);
            queue_model_changes(&dirty_queue, &ui, &model, &next_model);
            const bool rejected_before = ui.command_rejected;
            model = next_model;
            (void)ui_set_model(&ui, &model);
            queue_dirty(&dirty_queue, ui_update_animation(&ui, model.animation_ms));
            service_visible_titles(storage, &ui, &dirty_queue);
            if (rejected_before != ui.command_rejected) {
                queue_dirty(&dirty_queue, (ui_dirty_t){true, false, {304, 12, 180, 16}});
            }
            do {
                next_model_update_us += UI_TIMEBASE_US / model_hz;
                model_deadline_remainder += UI_TIMEBASE_US % model_hz;
                if (model_deadline_remainder >= model_hz) {
                    ++next_model_update_us;
                    model_deadline_remainder -= model_hz;
                }
            } while (next_model_update_us <= now_us);
        }

        if (time_reached(next_touch_poll)) {
            uint16_t x = 0u;
            uint16_t y = 0u;
            bool pressed = false;
            if (board_touch_read(&x, &y, &pressed)) {
                ui_landscape_touch(&x, &y, ui.flipped);
                const bool rejected_before = ui.command_rejected;
                const uint16_t previous_folder = ui.library.selected_folder;
                const uint16_t previous_page = ui.library.page;
                const bool previous_tracks_visible = ui.library.tracks_visible;
                queue_dirty(&dirty_queue,
                            ui_handle_touch(&ui, x, y, pressed, config->player_commands));
#if PICO_SPC_USB_TIMING
                i2s_output_set_screen(ui.screen);
#endif
                service_playlist_request(storage, &ui);

                uint16_t requested_folder = 0u;
                if (ui_take_folder_request(&ui, &requested_folder)) {
                    ui.command_rejected = !storage_open_folder(storage, requested_folder);
                    if (ui.command_rejected) {
                        /* Keep the visible folder label paired with its existing catalog. */
                        ui.library.selected_folder = previous_folder;
                        ui.library.page = previous_page;
                        ui.library.tracks_visible = previous_tracks_visible;
                    }
                    queue_dirty(&dirty_queue,
                                (ui_dirty_t){true, true, {0, 0, UI_WIDTH, UI_HEIGHT}});
                }
                spc_track_ref_t requested_track = {0};
                if (ui_take_track_request(&ui, &requested_track)) {
                    ui.command_rejected = !storage_request_track(storage, requested_track);
                    queue_dirty(&dirty_queue,
                                (ui_dirty_t){true, true, {0, 0, UI_WIDTH, UI_HEIGHT}});
                }
                if (ui_take_restart_request(&ui)) {
                    ui.command_rejected = !storage_request_restart(storage);
                }
                uint8_t requested_hz = 0u;
                if (ui_take_visual_rate_request(&ui, &requested_hz)) {
                    visual_pipeline_set_requested_hz(visuals, requested_hz);
                    model_hz = visual_pipeline_requested_hz(visuals);
                    model_deadline_remainder = 0u;
                    next_model_update_us = time_us_64() + UI_TIMEBASE_US / model_hz;
                }
                uint32_t aram_request = 0u;
                if (ui_take_aram_mode_request(&ui, &aram_request)) {
                    aram_view_invalidate(&ui_aram_view);
                    ui_aram_view.scale = ui.scale;
                    ui_aram_view.wide =
                        ui.high_res && ui.full_plot && ui_aram_view.workspace &&
                        (ui.screen == UI_SCREEN_WATERFALL || ui.screen == UI_SCREEN_SPECTRUM);
                    i2s_output_fast_status(ui.screen == UI_SCREEN_SPECTRUM &&
                                           spectrum_row_ms(ui.spectrum_speed) == 16u);
                    spectrum_discard_pending(config->spectrum);
                    visual_pipeline_set_aram_request(visuals, aram_request);
                }
                if (rejected_before != ui.command_rejected) {
                    queue_dirty(&dirty_queue, (ui_dirty_t){true, false, {304, 12, 180, 16}});
                }
                service_visible_titles(storage, &ui, &dirty_queue);
            }
            next_touch_poll = make_timeout_time_ms(UI_TOUCH_POLL_MS);
        }

        if (!display_transfer_active()) {
#if PICO_SPC_USB_TIMING
            if (now_us >= next_health_us) {
                report_health(config->spectrum, &ui);
                next_health_us = now_us + UI_TIMEBASE_US;
            }
#endif
            if (brightness != ui.brightness) {
                brightness = ui.brightness;
                AMOLED_2IN41_SetBrightness(brightness);
            }
            const bool error = ui.settings_error;
            preferences_poll(&ui);
            if (error != ui.settings_error && ui.screen == UI_SCREEN_SETTINGS)
                queue_dirty(&dirty_queue, (ui_dirty_t){true, false, {12, 44, 200, 20}});
        }
        start_next_ui_transfer(&dirty_queue, &ui, &canvas, &max_gui_slice_us);
        const uint32_t slice_us = time_us_32() - slice_started_us;
        if (slice_us > max_gui_slice_us) {
            max_gui_slice_us = slice_us;
        }
#if PICO_SPC_UART_PERFORMANCE
        if (slice_us > gui_window_max_us)
            gui_window_max_us = slice_us;
        if (ui.screen != previous_screen || ui.aram_mode_request != previous_request ||
            model_hz != previous_hz || model.generation != previous_generation) {
            mixed_view_window = true;
            previous_screen = ui.screen;
            previous_request = ui.aram_mode_request;
            previous_hz = model_hz;
            previous_generation = model.generation;
        }
        const uint64_t performance_now_us = time_us_64();
        if (performance_now_us >= next_performance_us) {
            const display_stats_t transfers = display_get_stats();
            performance_sample = (uart_performance_sample_t){
                .uptime_ms = performance_now_us / 1000u,
                .audio = i2s_output_get_stats(),
                .visual_drops =
                    visual_snapshot_ptr == NULL ? 0u : visual_snapshot_ptr->dropped_publications,
                .display_transfers = transfers.completed_transfers,
                .map_transfers = transfers.completed_aram_maps,
                .display_errors = display_errors,
                .gui_max_us = max_gui_slice_us,
                .gui_window_max_us = gui_window_max_us,
                .display_last_us = transfers.last_transfer_us,
                .display_max_us = transfers.max_transfer_us,
                .log_format_max_us = log_format_max_us,
                .maps = visual_pipeline_get_stats(visuals),
                .maps_consumed = map_consumer.consumed,
                .maps_discarded = map_consumer.discarded,
                .activity_window_max_us = map_consumer.activity_max_us,
                .scale_window_max_us = aram_view_scale_max_us(),
                .requested_hz = ui.screen == UI_SCREEN_WATERFALL ? waterfall_hz(ui.waterfall_speed) : model_hz,
                .analysis = ui.screen == UI_SCREEN_VOICE_MAP   ? "BRR"
                            : ui.screen == UI_SCREEN_WATERFALL ? "Waterfall"
                            : ui.screen == UI_SCREEN_SPECTRUM  ? "Spectrum"
                                                               : NULL,
                .audio_ready = atomic_load_explicit(config->audio_ready, memory_order_acquire),
                .data_mode = ui.aram_data_mode,
                .mixed_view_window = mixed_view_window,
                .screen = screen_name(ui.screen),
                .player_state = player_state_name(model.player_mode),
                .storage_state = storage_state_name(storage->state),
                .source = model.source_file,
                .storage_error = storage->error,
                .snapshot = ui.screen == UI_SCREEN_VOICE_MAP || ui.screen == UI_SCREEN_WATERFALL ||
                                    ui.screen == UI_SCREEN_SPECTRUM
                                ? NULL
                                : visual_snapshot_ptr,
            };
            const uint32_t format_started_us = time_us_32();
            if (uart_performance_report(&performance_log, &performance_sample)) {
                gui_window_max_us = 0u;
                mixed_view_window = false;
                map_consumer.activity_max_us = 0u;
                aram_view_reset_scale_max();
            }
            const uint32_t format_us = time_us_32() - format_started_us;
            if (format_us > log_format_max_us)
                log_format_max_us = format_us;
            next_performance_us = performance_now_us + 5000000u;
        }
        (void)uart_performance_poll(&performance_log, try_uart_byte, NULL, 8u);
#endif
        /* A scan can take thousands of entries. Keep advancing it between
         * touch and display polls without adding a millisecond per entry. */
        if (ui.screen == UI_SCREEN_SPECTRUM && display_transfer_active()) {
            display_idle_until_poll();
        } else if (!display_transfer_active() && dirty_queue.count == 0u &&
            storage->state != STORAGE_STATE_SCANNING && playlist_view()->state == PLAYLIST_IDLE) {
            sleep_ms(1u);
        } else {
            tight_loop_contents();
        }
    }
}
