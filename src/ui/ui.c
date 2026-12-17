#include "ui.h"

#include <string.h>
#include <stdio.h>
#include "audio/pcm_format.h"

#include "ui_dsp.h"
#include "ui_aram.h"
#include "ui_library.h"
#include "ui_marquee.h"
#include "ui_pages.h"
#include "ui_player.h"
#include "ui_voices.h"
#include "visualizer/visual_request.h"

static void copy_marquee_title(ui_t *ui) {
    const char *title = ui_track_title(ui);
    strncpy(ui->marquee_title, title, sizeof(ui->marquee_title) - 1u);
    ui->marquee_title[sizeof(ui->marquee_title) - 1u] = '\0';
}

static void draw_header(const ui_t *ui, ui_canvas_t *canvas) {
    ui_draw_fill(canvas, (ui_rect_t){12, 72, 576, 2}, UI_COLOR_BORDER);
    if (ui->screen != UI_SCREEN_PLAYER) {
        ui_draw_button_scaled(canvas, UI_RECT_HEADER_BUTTON, "BACK", false,
                              ui->pressed_target == UI_TARGET_CLOSE, 2);
        return;
    }
    ui_draw_button_scaled(canvas, UI_RECT_HEADER_BUTTON, "FULL", false,
                          ui->pressed_target == UI_TARGET_FULL, 2);
    ui_draw_text_marquee(canvas, (ui_rect_t){14, 12, 282, 22}, ui_track_title(ui), 3, UI_COLOR_TEXT,
                         ui->header_offset);
    ui_draw_text_clipped(canvas, (ui_rect_t){14, 44, 282, 16}, ui_game_title(ui), 2,
                         UI_COLOR_SECONDARY);
    const char *state =
        !ui->model.player_ready
            ? (ui->model.library.error == NULL ? "SPC LOAD FAILED" : ui->model.library.error)
        : ui->model.player_mode == PLAYER_ERROR ? "AUDIO ERROR"
        : ui->command_rejected                  ? "COMMAND BUSY"
        : ui->model.player_mode == PLAYER_FADING_FOR_LOAD || ui->model.player_mode == PLAYER_LOADING
            ? "LOADING"
        : !ui->model.has_track ? "SELECT A TRACK"
        : ui->model.paused     ? (ui->model.source_embedded ? "PAUSED DEMO" : "PAUSED  SD")
                               : (ui->model.source_embedded ? "PLAYING DEMO" : "PLAYING  SD");
    const uint8_t color =
        (!ui->model.player_ready || ui->command_rejected || ui->model.player_mode == PLAYER_ERROR)
            ? UI_COLOR_ERROR
            : UI_COLOR_ACCENT;
    ui_draw_text_clipped(canvas, (ui_rect_t){304, 12, 180, 16}, state, 2, color);
    const unsigned seconds = (unsigned)(ui->model.track_frames / PCM_SAMPLE_RATE);
    char time[24];
    snprintf(time, sizeof(time), "%u:%02u / INF", seconds / 60u, seconds % 60u);
    ui_draw_text_clipped(canvas, (ui_rect_t){304, 44, 180, 16}, time, 2, UI_COLOR_TEXT);
}

static void draw_transport(const ui_t *ui, ui_canvas_t *canvas) {
    if (ui->screen == UI_SCREEN_PLAYLIST_NAME)
        return;
    char volume[12];
    snprintf(volume, sizeof(volume), "VOL %u%%", (unsigned)ui->model.volume_step * 100u / 8u);
    const ui_target_t targets[] = {UI_TARGET_VIEW, UI_TARGET_HOME_LIBRARY, UI_TARGET_VOLUME,
                                   UI_TARGET_PLAY_PAUSE, UI_TARGET_RESTART};
    const char *labels[] = {"VIEWS", "LIBRARY", volume,
                            !ui->model.has_track || ui->model.paused ? "PLAY" : "PAUSE", "RESTART"};
    for (unsigned i = 0; i < 5; ++i) {
        const ui_rect_t b = ui_target_rect(ui->screen, targets[i]);
        const bool down = ui->pressed_target == targets[i];
        const bool locked = i < 2u && (ui->playlists.adding || ui->playlists.volume_open);
        if (locked)
            ui_draw_centered(canvas, b, labels[i], 2, UI_COLOR_BORDER);
        else
            ui_draw_button_scaled(canvas, b, labels[i], false, i == 3u ? !down : down, 2);
    }
}

void ui_init(ui_t *ui, const ui_model_t *model) {
    *ui = (ui_t){0};
    ui->screen = UI_SCREEN_PLAYER;
    ui->brightness = 60u;
    ui->model = *model;
    ui->header_epoch_ms = model->animation_ms;
    ui->track_epoch_ms = model->animation_ms;
    copy_marquee_title(ui);
    ui->library.prepared_folder_revision = UINT32_MAX;
    ui_library_sync(&ui->library, &ui->model.library);
    ui_touch_init(&ui->touch);
}

bool ui_set_model(ui_t *ui, const ui_model_t *model) {
    const bool track_changed = ui->model.generation != model->generation;
    const bool command_completed =
        ui->model.player_ready != model->player_ready || ui->model.has_track != model->has_track ||
        ui->model.player_mode != model->player_mode || ui->model.paused != model->paused ||
        ui->model.volume_step != model->volume_step || ui->model.generation != model->generation;
    const bool changed =
        command_completed || ui->model.audio_ready != model->audio_ready ||
        ui->model.silence_frames != model->silence_frames ||
        ui->model.underrun_blocks != model->underrun_blocks ||
        ui->model.late_dma_blocks != model->late_dma_blocks ||
        ui->model.dropped_snapshots != model->dropped_snapshots ||
        ui->model.dropped_visual_snapshots != model->dropped_visual_snapshots ||
        ui->model.min_buffered_frames != model->min_buffered_frames ||
        ui->model.max_render_us != model->max_render_us ||
        ui->model.max_gui_slice_us != model->max_gui_slice_us ||
        ui->model.display_last_transfer_us != model->display_last_transfer_us ||
        ui->model.display_max_transfer_us != model->display_max_transfer_us ||
        ui->model.measured_aram_hz_x10 != model->measured_aram_hz_x10 ||
        ui->model.visualizer_hz != model->visualizer_hz ||
        ui->model.aram_sequence != model->aram_sequence ||
        ui->model.snapshot_sequence != model->snapshot_sequence ||
        ui->model.track_frames != model->track_frames || ui->model.peak_left != model->peak_left ||
        ui->model.peak_right != model->peak_right || ui->model.metadata != model->metadata ||
        ui->model.library.state != model->library.state ||
        ui->model.library.has_current_track != model->library.has_current_track;
    ui->model = *model;
    if (track_changed || strcmp(ui->marquee_title, ui_track_title(ui)) != 0) {
        copy_marquee_title(ui);
        ui->header_epoch_ms = model->animation_ms;
        ui->track_epoch_ms = model->animation_ms;
        ui->header_offset = 0;
        ui->track_offset = 0;
    }
    ui_library_sync(&ui->library, &ui->model.library);
    if (command_completed)
        ui->command_rejected = false;
    return changed;
}

void ui_render(const ui_t *ui, ui_canvas_t *canvas) {
    ui_canvas_clear(canvas, UI_COLOR_BACKGROUND);
    if (ui->full_plot) {
        ui_full_draw(ui, canvas);
        return;
    }
    draw_header(ui, canvas);
    switch (ui->screen) {
    case UI_SCREEN_PLAYER:
        ui_player_draw(ui, canvas);
        break;
    case UI_SCREEN_VIEW_MENU:
        ui_view_menu_draw(ui, canvas);
        break;
    case UI_SCREEN_ARAM:
        ui_aram_draw(ui, canvas);
        break;
    case UI_SCREEN_VOICE_MAP:
        ui_voice_map_draw(ui, canvas);
        break;
    case UI_SCREEN_WATERFALL:
    case UI_SCREEN_SPECTRUM:
        ui_history_draw(ui, canvas);
        break;
    case UI_SCREEN_VOICES: {
        const uint32_t voice_validity =
            SPC_SNAPSHOT_VALID_DSP_REGISTERS | SPC_SNAPSHOT_VALID_VOICE_INTERNALS;
        const bool valid = ui->model.spc_snapshot != NULL &&
                           ui->model.spc_snapshot->generation == ui->model.generation &&
                           (ui->model.spc_snapshot->validity & voice_validity) == voice_validity;
        ui_voices_draw_all(canvas, ui->model.spc_snapshot, valid, ui->pressed_target);
        break;
    }
    case UI_SCREEN_VOICE_DETAIL: {
        const uint32_t voice_validity =
            SPC_SNAPSHOT_VALID_DSP_REGISTERS | SPC_SNAPSHOT_VALID_VOICE_INTERNALS;
        const bool valid = ui->model.spc_snapshot != NULL &&
                           ui->model.spc_snapshot->generation == ui->model.generation &&
                           (ui->model.spc_snapshot->validity & voice_validity) == voice_validity;
        ui_voices_draw_detail(canvas, ui->model.spc_snapshot, valid, ui->voice_number);
        break;
    }
    case UI_SCREEN_DSP: {
        const bool valid =
            ui->model.spc_snapshot != NULL &&
            ui->model.spc_snapshot->generation == ui->model.generation &&
            (ui->model.spc_snapshot->validity & SPC_SNAPSHOT_VALID_DSP_REGISTERS) != 0u;
        ui_dsp_draw(canvas, ui->model.spc_snapshot, valid, ui->dsp_page, ui->pressed_target);
        break;
    }
    case UI_SCREEN_TRACK:
        ui_track_draw(ui, canvas);
        break;
    case UI_SCREEN_LIBRARY:
        if (ui->playlists.adding && ui->model.playlist &&
            ui->model.playlist->state != PLAYLIST_IDLE)
            break;
        ui_library_draw(canvas, &ui->model.library, &ui->library, ui->pressed_target);
        break;
    case UI_SCREEN_LIBRARY_JUMP:
        ui_library_draw_jump(canvas, &ui->model.library, ui->pressed_target);
        break;
    case UI_SCREEN_PLAYLISTS:
    case UI_SCREEN_PLAYLIST_TRACKS:
    case UI_SCREEN_PLAYLIST_NAME:
        break;
    case UI_SCREEN_SETTINGS:
        ui_settings_draw(ui, canvas);
        break;
    case UI_SCREEN_VOLUME:
        ui_volume_draw(ui, canvas);
        break;
    default:
        break;
    }
    ui_playlist_draw(ui, canvas);
    draw_transport(ui, canvas);
}

void ui_render_dirty(const ui_t *ui, ui_canvas_t *canvas, ui_dirty_t dirty) {
    if (!dirty.changed)
        return;
    if (dirty.full) {
        ui_canvas_reset_clip(canvas);
        ui_render(ui, canvas);
        return;
    }
    ui_canvas_set_clip(canvas, dirty.rect);
    if (!ui_blit_visual(ui, canvas, dirty.rect))
        ui_render(ui, canvas);
    ui_canvas_reset_clip(canvas);
}

static bool enqueue(ui_t *ui, player_command_queue_t *commands, player_command_t command) {
    const bool accepted = player_command_push(commands, command);
    ui->command_rejected = !accepted;
    return accepted;
}

static void request_visual(ui_t *ui, visual_mode_t mode, unsigned voice, bool data_mode) {
    ++ui->aram_mode_serial;
    if (ui->aram_mode_serial == 0u)
        ++ui->aram_mode_serial;
    ui->aram_data_mode = data_mode;
    if (mode == VISUAL_WATERFALL)
        voice = ui->waterfall_speed;
    else if (mode == VISUAL_SPECTRUM)
        voice = ui->spectrum_speed;
    ui->aram_mode_request = visual_request(ui->aram_mode_serial, mode, voice, data_mode);
    if (ui->high_res && (mode == VISUAL_WATERFALL || mode == VISUAL_VOICES))
        ui->aram_mode_request |= VISUAL_FINE;
    if (ui->show_data && !data_mode && (mode == VISUAL_MAP || mode == VISUAL_VOICES))
        ui->aram_mode_request |= VISUAL_BACKDROP;
    ui->aram_mode_request_pending = true;
}

static void leave_visual(ui_t *ui) {
    if (ui->aram_data_mode || ui->screen == UI_SCREEN_ARAM ||
        visual_mode(ui->aram_mode_request) != VISUAL_MAP)
        request_visual(ui, VISUAL_MAP, 0u, false);
}

static bool activate(ui_t *ui, ui_target_t target, player_command_queue_t *commands) {
    /* A queued save owns its selection until storage finishes. A Library
     * tap must not replace that request or change its folder mid-write. */
    if (ui->playlists.adding && ui->model.playlist != NULL &&
        (ui->playlists.request.command != UI_PLAYLIST_NONE ||
         ui->model.playlist->state != PLAYLIST_IDLE) &&
        target != UI_TARGET_PLAY_PAUSE && target != UI_TARGET_RESTART)
        return false;
    if (target == UI_TARGET_CLOSE && ui->screen == UI_SCREEN_VOLUME && ui->playlists.volume_open) {
        ui->screen = ui->playlists.return_from_volume;
        ui->playlists.volume_open = false;
        return true;
    }
    if (target >= UI_TARGET_PLAYLISTS ||
        (target == UI_TARGET_CLOSE && (ui->screen >= UI_SCREEN_PLAYLISTS ||
                                       (ui->screen == UI_SCREEN_LIBRARY && ui->playlists.adding))))
        return ui_playlist_activate(ui, target);
    if (target >= UI_TARGET_LIBRARY_JUMP_FIRST && target <= UI_TARGET_LIBRARY_JUMP_LAST) {
        if (!ui_library_jump(&ui->library, &ui->model.library, target))
            return false;
        ui->screen = UI_SCREEN_LIBRARY;
        return true;
    }
    if (target >= UI_TARGET_TRACE_1 && target <= UI_TARGET_TRACE_8) {
        const unsigned bit = 1u << (target - UI_TARGET_TRACE_1);
        const unsigned mask = visual_voice_filter(ui->aram_mode_request) ^ bit;
        request_visual(ui, VISUAL_VOICES, mask, false);
        return true;
    }
    switch (target) {
    case UI_TARGET_FULL:
        ui->full_plot = true;
        if (ui->high_res && (ui->screen == UI_SCREEN_SPECTRUM || ui->screen == UI_SCREEN_WATERFALL))
            request_visual(ui, visual_mode(ui->aram_mode_request), 0u, false);
        return true;
    case UI_TARGET_DIAGNOSTICS:
        ui->diagnostics = !ui->diagnostics;
        return true;
    case UI_TARGET_WATERFALL_SPEED:
        ui->waterfall_speed = (uint8_t)((ui->waterfall_speed + 1u) & 3u);
        return false;
    case UI_TARGET_SPECTRUM_SPEED:
        ui->spectrum_speed = (uint8_t)((ui->spectrum_speed + 1u) & 3u);
        return false;
    case UI_TARGET_SCALE:
        ui->scale = (spectrum_scale_t)((ui->scale + 1u) % SCALE_COUNT);
        return true;
    case UI_TARGET_PALETTE:
        ui->spectrum_palette = (uint8_t)((ui->spectrum_palette + 1u) % UI_SPECTRUM_PALETTES);
        return true;
    case UI_TARGET_HIGH_RES:
    case UI_TARGET_BACKDROP:
        if (!ui->model.aram_view || !ui->model.aram_view->workspace)
            return false;
        if (target == UI_TARGET_HIGH_RES)
            ui->high_res = !ui->high_res;
        else {
            ui->show_data = !ui->show_data;
            request_visual(ui, VISUAL_MAP, 0u, false);
        }
        return true;
    case UI_TARGET_DIM:
    case UI_TARGET_BRIGHTEN:
        if (target == UI_TARGET_DIM && ui->brightness > 10u)
            ui->brightness = (uint8_t)(ui->brightness - 10u);
        if (target == UI_TARGET_BRIGHTEN && ui->brightness < 100u)
            ui->brightness += 10u;
        return true;
    case UI_TARGET_FLIP:
        ui->flipped = !ui->flipped;
        return true;
    case UI_TARGET_HOME_TRACK:
        ui->screen = ui->model.has_track ? UI_SCREEN_TRACK : UI_SCREEN_LIBRARY;
        leave_visual(ui);
        return true;
    case UI_TARGET_HOME_VOICES:
        leave_visual(ui);
        ui->screen = UI_SCREEN_VOICES;
        return true;
    case UI_TARGET_HOME_LIBRARY:
    case UI_TARGET_VIEW:
        if (ui->playlists.adding || ui->playlists.volume_open ||
            ui->playlists.request.command != UI_PLAYLIST_NONE ||
            (ui->model.playlist && ui->model.playlist->state != PLAYLIST_IDLE))
            return false;
        ui->playlists.choosing_for_current = false;
        ui->playlists.remove_mode = false;
        leave_visual(ui);
        if (target == UI_TARGET_HOME_LIBRARY) {
            ui->screen = UI_SCREEN_LIBRARY;
            return true;
        }
        ui->screen = UI_SCREEN_VIEW_MENU;
        return true;
    case UI_TARGET_CLOSE:
        leave_visual(ui);
        if (ui->screen == UI_SCREEN_LIBRARY_JUMP)
            ui->screen = UI_SCREEN_LIBRARY;
        else
            ui->screen = ui->screen == UI_SCREEN_VOICE_DETAIL ? UI_SCREEN_VOICES : UI_SCREEN_PLAYER;
        return true;
    case UI_TARGET_VOLUME:
        if (ui->screen == UI_SCREEN_VOLUME)
            return false;
        if (ui->playlists.adding || ui->screen >= UI_SCREEN_PLAYLISTS) {
            if (ui->model.playlist == NULL || ui->model.playlist->state != PLAYLIST_IDLE ||
                ui->playlists.request.command != UI_PLAYLIST_NONE)
                return false;
            ui->playlists.return_from_volume = ui->screen;
            ui->playlists.volume_open = true;
        }
        leave_visual(ui);
        ui->screen = UI_SCREEN_VOLUME;
        return true;
    case UI_TARGET_ARAM:
        request_visual(ui, VISUAL_MAP, 0u, false);
        ui->screen = UI_SCREEN_ARAM;
        return true;
    case UI_TARGET_ARAM_MAP:
        request_visual(ui, VISUAL_MAP, 0u, !ui->aram_data_mode);
        return true;
    case UI_TARGET_VOICE_MAP:
        request_visual(ui, VISUAL_VOICES, 0u, false);
        ui->screen = UI_SCREEN_VOICE_MAP;
        return true;
    case UI_TARGET_WATERFALL:
        request_visual(ui, VISUAL_WATERFALL, 0u, false);
        ui->screen = UI_SCREEN_WATERFALL;
        return true;
    case UI_TARGET_SPECTRUM:
        request_visual(ui, VISUAL_SPECTRUM, 0u, false);
        ui->screen = UI_SCREEN_SPECTRUM;
        return true;
    case UI_TARGET_VOICES:
        ui->screen = UI_SCREEN_VOICES;
        return true;
    case UI_TARGET_DSP:
        ui->screen = UI_SCREEN_DSP;
        return true;
    case UI_TARGET_TRACK:
        ui->screen = UI_SCREEN_TRACK;
        return true;
    case UI_TARGET_LIBRARY:
        ui->screen = UI_SCREEN_LIBRARY;
        return true;
    case UI_TARGET_SETTINGS:
        ui->screen = UI_SCREEN_SETTINGS;
        return true;
    case UI_TARGET_VISUALIZER_RATE:
        ui->model.visualizer_hz = ui->model.visualizer_hz == 60u ? 30u : 60u;
        ui->requested_visual_rate = ui->model.visualizer_hz;
        ui->visual_rate_request_pending = true;
        return false;
    case UI_TARGET_VOICE_CARD_1:
    case UI_TARGET_VOICE_CARD_2:
    case UI_TARGET_VOICE_CARD_3:
    case UI_TARGET_VOICE_CARD_4:
    case UI_TARGET_VOICE_CARD_5:
    case UI_TARGET_VOICE_CARD_6:
    case UI_TARGET_VOICE_CARD_7:
    case UI_TARGET_VOICE_CARD_8:
        ui->voice_number = (uint8_t)(target - UI_TARGET_VOICE_CARD_1);
        ui->screen = UI_SCREEN_VOICE_DETAIL;
        return true;
    case UI_TARGET_DSP_MIX:
        ui->dsp_page = 0u;
        return true;
    case UI_TARGET_DSP_REGISTERS:
        ui->dsp_page = 1u;
        return true;
    case UI_TARGET_LIBRARY_ROW_1:
    case UI_TARGET_LIBRARY_ROW_2:
    case UI_TARGET_LIBRARY_ROW_3:
    case UI_TARGET_LIBRARY_ROW_4:
    case UI_TARGET_LIBRARY_BACK:
    case UI_TARGET_LIBRARY_PREV:
    case UI_TARGET_LIBRARY_NEXT: {
        if (target == UI_TARGET_LIBRARY_BACK && !ui->library.tracks_visible &&
            !ui->model.library.show_embedded && ui->model.library.state != UI_LIBRARY_LOADING &&
            ui->model.library.catalog != NULL && ui->model.library.catalog->folder_count != 0u) {
            ui->screen = UI_SCREEN_LIBRARY_JUMP;
            return true;
        }
        const ui_library_action_t action =
            ui_library_activate(&ui->library, &ui->model.library, target);
        if (action.track_selected) {
            if (ui->playlists.adding) {
                ui->playlists.request.command = UI_PLAYLIST_TOGGLE;
                ui->playlists.request.track = action.track;
                return true;
            }
            ui->requested_track = action.track;
            ui->track_request_pending = true;
        }
        if (action.folder_selected) {
            ui->requested_folder = action.folder_index;
            ui->folder_request_pending = true;
        }
        if (action.embedded_selected) {
            (void)enqueue(ui, commands, (player_command_t){PLAYER_COMMAND_LOAD_EMBEDDED, 0u});
        }
        return action.changed;
    }
    case UI_TARGET_PLAY_PAUSE:
        if (!ui->model.has_track) {
            if (ui->model.library.show_embedded) {
                (void)enqueue(ui, commands, (player_command_t){PLAYER_COMMAND_LOAD_EMBEDDED, 0u});
            } else {
                /* Do not abandon a name edit or pending song selection. */
                if (ui->screen >= UI_SCREEN_PLAYLISTS || ui->playlists.adding ||
                    ui->playlists.volume_open)
                    return false;
                leave_visual(ui);
                ui->screen = UI_SCREEN_LIBRARY;
                return true;
            }
        } else {
            (void)enqueue(
                ui, commands,
                (player_command_t){PLAYER_COMMAND_SET_PAUSED, (uint8_t)!ui->model.paused});
        }
        return false;
    case UI_TARGET_RESTART:
        if (ui->model.source_embedded) {
            (void)enqueue(ui, commands, (player_command_t){PLAYER_COMMAND_RESTART, 0u});
        } else if (ui->model.library.has_current_track) {
            ui->restart_request_pending = true;
        }
        return false;
    case UI_TARGET_VOLUME_DOWN:
        if (ui->model.volume_step != 0u) {
            (void)enqueue(ui, commands,
                          (player_command_t){PLAYER_COMMAND_SET_VOLUME,
                                             (uint8_t)(ui->model.volume_step - 1u)});
        }
        return false;
    case UI_TARGET_VOLUME_UP:
        if (ui->model.volume_step < 8u) {
            (void)enqueue(ui, commands,
                          (player_command_t){PLAYER_COMMAND_SET_VOLUME,
                                             (uint8_t)(ui->model.volume_step + 1u)});
        }
        return false;
    default:
        return false;
    }
}

bool ui_take_folder_request(ui_t *ui, uint16_t *folder_index) {
    if (ui == NULL || folder_index == NULL || !ui->folder_request_pending) {
        return false;
    }
    *folder_index = ui->requested_folder;
    ui->folder_request_pending = false;
    return true;
}

bool ui_take_track_request(ui_t *ui, spc_track_ref_t *track) {
    if (ui == NULL || track == NULL || !ui->track_request_pending) {
        return false;
    }
    *track = ui->requested_track;
    ui->track_request_pending = false;
    return true;
}

bool ui_take_restart_request(ui_t *ui) {
    if (ui == NULL || !ui->restart_request_pending)
        return false;
    ui->restart_request_pending = false;
    return true;
}

bool ui_take_visible_title_request(ui_t *ui, uint32_t *page_revision, spc_track_ref_t *tracks,
                                   uint8_t *count) {
    if (ui == NULL || ui->screen != UI_SCREEN_LIBRARY)
        return false;
    return ui_library_take_title_request(&ui->library, page_revision, tracks, count);
}

ui_dirty_t ui_accept_visible_title(ui_t *ui, const visible_title_t *title) {
    if (ui == NULL || !ui_library_accept_title(&ui->library, title, ui->model.animation_ms)) {
        return (ui_dirty_t){0};
    }
    if (ui->screen != UI_SCREEN_LIBRARY)
        return (ui_dirty_t){0};
    return (ui_dirty_t){
        true, false,
        ui_target_rect(UI_SCREEN_LIBRARY, (ui_target_t)(UI_TARGET_LIBRARY_ROW_1 + title->row))};
}

static void include_dirty(ui_dirty_t *dirty, ui_rect_t rect) {
    if (!dirty->changed) {
        *dirty = (ui_dirty_t){true, false, rect};
        return;
    }
    const int16_t x0 = dirty->rect.x < rect.x ? dirty->rect.x : rect.x;
    const int16_t y0 = dirty->rect.y < rect.y ? dirty->rect.y : rect.y;
    const int32_t old_x1 = (int32_t)dirty->rect.x + dirty->rect.width;
    const int32_t old_y1 = (int32_t)dirty->rect.y + dirty->rect.height;
    const int32_t new_x1 = (int32_t)rect.x + rect.width;
    const int32_t new_y1 = (int32_t)rect.y + rect.height;
    dirty->rect = (ui_rect_t){x0, y0, (int16_t)((old_x1 > new_x1 ? old_x1 : new_x1) - x0),
                              (int16_t)((old_y1 > new_y1 ? old_y1 : new_y1) - y0)};
}

ui_dirty_t ui_update_animation(ui_t *ui, uint32_t animation_ms) {
    ui_dirty_t dirty = {0};
    if (ui == NULL)
        return dirty;
    ui->model.animation_ms = animation_ms;
    ui->model.library.animation_ms = animation_ms;
    if (ui->full_plot)
        return dirty;
    const int16_t header = ui_marquee_offset(ui_text_width(ui_track_title(ui), 3u), 282u,
                                             animation_ms - ui->header_epoch_ms);
    if (ui->screen == UI_SCREEN_PLAYER && header != ui->header_offset) {
        ui->header_offset = header;
        include_dirty(&dirty, (ui_rect_t){14, 12, 282, 22});
    }
    if (ui->screen == UI_SCREEN_TRACK) {
        const int16_t track = ui_marquee_offset(ui_text_width(ui_track_title(ui), 3u), 466u,
                                                animation_ms - ui->track_epoch_ms);
        if (track != ui->track_offset) {
            ui->track_offset = track;
            include_dirty(&dirty, (ui_rect_t){12, 12, 466, 22});
        }
    }
    if (ui->screen == UI_SCREEN_LIBRARY &&
        ui_library_update_offsets(&ui->library, &ui->model.library)) {
        include_dirty(&dirty, (ui_rect_t){12, 84, 414, 282});
    }
    if (ui_playlist_animate(ui, animation_ms))
        include_dirty(&dirty, (ui_rect_t){12, 84, 414, 282});
    return dirty;
}

bool ui_take_visual_rate_request(ui_t *ui, uint8_t *requested_hz) {
    if (ui == NULL || requested_hz == NULL || !ui->visual_rate_request_pending)
        return false;
    *requested_hz = ui->requested_visual_rate;
    ui->visual_rate_request_pending = false;
    return true;
}

bool ui_take_aram_mode_request(ui_t *ui, uint32_t *request) {
    if (ui == NULL || request == NULL || !ui->aram_mode_request_pending)
        return false;
    *request = ui->aram_mode_request;
    ui->aram_mode_request_pending = false;
    return true;
}

ui_dirty_t ui_handle_touch(ui_t *ui, uint16_t x, uint16_t y, bool pressed,
                           player_command_queue_t *commands) {
    if (ui->full_plot) {
        /* Full mode owns the entire glass, including hidden transport keys. */
        ui_touch_t *touch = &ui->touch;
        if (pressed && !touch->pressed) {
            touch->start_x = x;
            touch->start_y = y;
            touch->pressed = true;
            touch->cancelled = false;
        }
        if (!touch->pressed)
            return (ui_dirty_t){0};
        const int dx = (int)x - touch->start_x, dy = (int)y - touch->start_y;
        if (dx < -16 || dx > 16 || dy < -16 || dy > 16)
            touch->cancelled = true;
        if (pressed)
            return (ui_dirty_t){0};
        touch->pressed = false;
        if (touch->cancelled)
            return (ui_dirty_t){0};
        if ((ui->screen == UI_SCREEN_ARAM || ui->screen == UI_SCREEN_PLAYER) && x >= 74 && x < 524)
            request_visual(ui, VISUAL_MAP, 0u, !ui->aram_data_mode);
        else {
            ui->full_plot = false;
            if (ui->high_res &&
                (ui->screen == UI_SCREEN_SPECTRUM || ui->screen == UI_SCREEN_WATERFALL))
                request_visual(ui, visual_mode(ui->aram_mode_request), 0u, false);
        }
        return (ui_dirty_t){true, true, {0, 0, UI_WIDTH, UI_HEIGHT}};
    }
    const ui_touch_event_t event = ui_touch_update(&ui->touch, ui->screen, x, y, pressed);
    if (event.type == UI_TOUCH_NO_EVENT)
        return (ui_dirty_t){0};

    if (ui->screen == UI_SCREEN_SETTINGS && ui->diagnostics && event.target >= UI_TARGET_SCALE &&
        event.target <= UI_TARGET_SPECTRUM_SPEED)
        return (ui_dirty_t){0};
    ui_rect_t old_rect = ui_target_rect(ui->screen, event.target);
    if (event.target == UI_TARGET_ARAM_MAP) {
        /* Routine map updates exclude the border; touch feedback owns it. */
        old_rect.x = (int16_t)(old_rect.x - 2);
        old_rect.y = (int16_t)(old_rect.y - 2);
        old_rect.width = (int16_t)(old_rect.width + 4);
        old_rect.height = (int16_t)(old_rect.height + 4);
    }
    if (event.type == UI_TOUCH_PRESS_CHANGED) {
        ui->pressed_target = pressed ? event.target : UI_TARGET_NONE;
        return (ui_dirty_t){true, false, old_rect};
    }
    if (event.type == UI_TOUCH_CANCELLED) {
        ui->pressed_target = UI_TARGET_NONE;
        return (ui_dirty_t){true, false, old_rect};
    }

    ui->pressed_target = UI_TARGET_NONE;
    const bool screen_changed = activate(ui, event.target, commands);
    if (event.target == UI_TARGET_ARAM_MAP) {
        return (ui_dirty_t){true, false,
                            ui->screen == UI_SCREEN_PLAYER ? (ui_rect_t){10, 76, 264, 300}
                                                           : (ui_rect_t){0, 0, 600, 374}};
    }
    return (ui_dirty_t){true, screen_changed,
                        screen_changed ? (ui_rect_t){0, 0, UI_WIDTH, UI_HEIGHT} : old_rect};
}
