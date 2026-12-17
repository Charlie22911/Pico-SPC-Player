#include "ui_pages.h"

#include <stdio.h>

#include "audio/pcm_format.h"
#include "ui_marquee.h"
#include "ui_aram.h"
#include "visualizer/visual_request.h"

static const char *metadata_field(const char *field, const char *fallback) {
    return field != NULL && field[0] != '\0' ? field : fallback;
}

const char *ui_track_title(const ui_t *ui) {
    const char *fallback = ui->model.source_embedded       ? "EMBEDDED TRACK"
                           : ui->model.source_file == NULL ? "NO TRACK"
                                                           : ui->model.source_file;
    return ui->model.metadata == NULL ? fallback
                                      : metadata_field(ui->model.metadata->title, fallback);
}

const char *ui_game_title(const ui_t *ui) {
    const char *fallback = ui->model.source_embedded       ? "UNKNOWN GAME"
                           : ui->model.source_game == NULL ? "SD CARD"
                                                           : ui->model.source_game;
    return ui->model.metadata == NULL ? fallback
                                      : metadata_field(ui->model.metadata->game, fallback);
}

void ui_view_menu_draw(const ui_t *ui, ui_canvas_t *canvas) {
    static const char *labels[] = {"ARAM",     "VOICES",    "DSP",       "TRACK",   "LIBRARY",
                                   "SETTINGS", "VOICE MAP", "WATERFALL", "SPECTRUM"};
    ui_draw_text(canvas, 12, 12, "VIEWS", 3, UI_COLOR_TEXT);
    ui_draw_text(canvas, 12, 46, "SELECT A VIEW", 2, UI_COLOR_ACCENT);
    for (unsigned i = 0; i < sizeof(labels) / sizeof(labels[0]); ++i) {
        const ui_target_t t = (ui_target_t)(UI_TARGET_ARAM + i);
        const ui_rect_t b = ui_target_rect(ui->screen, t);
        ui_draw_button_scaled(canvas, b, labels[i], false, ui->pressed_target == t, 2);
        ui_draw_fill(canvas, (ui_rect_t){b.x, b.y, 5, b.height},
                     i == 0 || i >= 6 ? UI_COLOR_READ
                     : i < 3          ? 12
                                      : UI_COLOR_ACCENT);
    }
}

void ui_track_draw(const ui_t *ui, ui_canvas_t *c) {
    const spc_metadata_t *m = ui->model.metadata;
    const unsigned sec = (unsigned)(ui->model.track_frames / PCM_SAMPLE_RATE);
    char line[64];
    ui_draw_text_marquee(c, (ui_rect_t){12, 12, 466, 22}, ui_track_title(ui), 3, UI_COLOR_TEXT,
                         ui->track_offset);
    ui_draw_text_clipped(c, (ui_rect_t){12, 46, 466, 16}, ui_game_title(ui), 2, UI_COLOR_ACCENT);
    const char *labels[] = {"ARTIST", "DUMPER", "FILE", "SOURCE", "COMMENTS"};
    const char *values[] = {m ? m->artist : NULL, m ? m->dumper : NULL, ui->model.source_file,
                            ui->model.source_embedded ? "EMBEDDED" : "SD", m ? m->comments : NULL};
    for (int i = 0; i < 5; ++i) {
        const int16_t y = (int16_t)(i == 4 ? 260 : 90 + 34 * i);
        ui_draw_text(c, 12, y, labels[i], 2, UI_COLOR_SECONDARY);
        ui_draw_text_clipped(c, (ui_rect_t){126, y, 462, 16},
                             metadata_field(values[i], i == 4 ? "-" : "UNKNOWN"), 2, UI_COLOR_TEXT);
    }
    snprintf(line, sizeof(line), "TIME     %u:%02u / INF", sec / 60u, sec % 60u);
    ui_draw_text(c, 12, 226, line, 2, UI_COLOR_TEXT);
    ui_draw_text(c, 12, 314, "PLAYBACK MODE  MANUAL", 2, UI_COLOR_ACCENT);
}

void ui_settings_draw(const ui_t *ui, ui_canvas_t *c) {
    const ui_model_t *m = &ui->model;
    char line[64];
    ui_draw_text(c, 12, 12, "SETTINGS", 3, UI_COLOR_TEXT);
    snprintf(line, sizeof(line), "%lu MHZ", (unsigned long)(m->sys_clock_hz / 1000000u));
    ui_draw_text(c, 12, 46, ui->settings_error ? "SAVE FAILED" : line, 2,
                 ui->settings_error ? UI_COLOR_ERROR : UI_COLOR_ACCENT);
    ui_draw_button_scaled(c, ui_target_rect(ui->screen, UI_TARGET_DIM), "-", false,
                          ui->pressed_target == UI_TARGET_DIM, 3);
    ui_draw_button_scaled(c, ui_target_rect(ui->screen, UI_TARGET_BRIGHTEN), "+", false,
                          ui->pressed_target == UI_TARGET_BRIGHTEN, 3);
    ui_draw_centered(c, (ui_rect_t){288, 8, 124, 22}, "BRIGHTNESS", 2, UI_COLOR_SECONDARY);
    snprintf(line, sizeof(line), "%u%%", (unsigned)ui->brightness);
    ui_draw_centered(c, (ui_rect_t){288, 32, 124, 32}, line, 3, UI_COLOR_ACCENT);
    if (!ui->diagnostics) {
        const bool available = m->aram_view && m->aram_view->workspace;
        static const char *const speeds[] = {"1X", "2X", "1/4X", "1/2X"};
        const char *labels[] = {"SPECTRUM AXIS", "PALETTE", "HIGH-RES", "ARAM BACKDROP",
                                "WATERFALL", "SPECTRUM"};
        const char *values[] = {ui_scale_names[ui->scale], ui_palette_names[ui->spectrum_palette],
                                !available ? "NO RAM" : ui->high_res ? "ON" : "OFF",
                                !available ? "NO RAM" : ui->show_data ? "ON" : "OFF",
                                speeds[ui->waterfall_speed], speeds[ui->spectrum_speed]};
        char waterfall[16], spectrum[16];
        snprintf(waterfall, sizeof waterfall, "%u MS / ROW", 1000u / waterfall_hz(ui->waterfall_speed));
        snprintf(spectrum, sizeof spectrum, "%u MS / ROW", spectrum_row_ms(ui->spectrum_speed));
        const char *detail[] = {"", "", "VOICE / HISTORY", "DIM BYTE DATA", waterfall, spectrum};
        for (int i = 0; i < 6; ++i) {
            const ui_target_t t = (ui_target_t)(UI_TARGET_SCALE + i);
            const ui_rect_t b = ui_target_rect(ui->screen, t);
            const bool pressed = ui->pressed_target == t;
            ui_draw_button_scaled(c, b, "", false, pressed, 2);
            const uint8_t ink = pressed ? UI_COLOR_BACKGROUND : UI_COLOR_TEXT;
            ui_draw_centered(c, (ui_rect_t){b.x, (int16_t)(b.y + 9), b.width, 16}, labels[i], 2,
                             pressed ? ink : UI_COLOR_SECONDARY);
            ui_draw_centered(c, (ui_rect_t){b.x, (int16_t)(b.y + 30), b.width, 26}, values[i], 3,
                             ink);
            if (i >= 2)
                ui_draw_centered(c, (ui_rect_t){b.x, (int16_t)(b.y + 64), b.width, 16},
                                 detail[i], 2, pressed ? ink : UI_COLOR_ACCENT);
        }
        for (int i = 0; i < 16; ++i)
            ui_draw_fill(
                c,
                (ui_rect_t){(int16_t)(UI_PALETTE_SAMPLE.x + 10 * i), UI_PALETTE_SAMPLE.y, 10, 12},
                (uint8_t)i);
    } else {
        const char *labels[] = {"SILENCE FRAMES", "UNDERRUN BLOCKS", "DMA LATE",      "AUDIO DROPS",
                                "VISUAL DROPS",   "MIN BUFFER",      "RENDER MAX US", "GUI MAX US"};
        const uint32_t values[] = {
            m->silence_frames,    m->underrun_blocks,          m->late_dma_blocks,
            m->dropped_snapshots, m->dropped_visual_snapshots, m->min_buffered_frames,
            m->max_render_us,     m->max_gui_slice_us};
        ui_draw_text(c, 12, 90, m->audio_ready ? "AUDIO RUNNING" : "AUDIO FAILED", 2,
                     m->audio_ready ? UI_COLOR_ACCENT : UI_COLOR_ERROR);
        if (m->map_max_us) {
            snprintf(line, sizeof(line), "GAP %lu-%lu MS",
                     (unsigned long)((m->map_min_us + 500u) / 1000u),
                     (unsigned long)((m->map_max_us + 500u) / 1000u));
            ui_draw_text(c, 204, 90, line, 2, UI_COLOR_SECONDARY);
        }
        for (unsigned i = 0; i < 8; ++i) {
            snprintf(line, sizeof(line), "%-16s %lu", labels[i], (unsigned long)values[i]);
            ui_draw_text(c, 12, (int16_t)(116 + i * 25), line, 2,
                         i < 3 && values[i] ? UI_COLOR_ERROR : UI_COLOR_TEXT);
        }
        snprintf(line, sizeof(line), "MAP %u.%u HZ  TE %lu US",
                 m->measured_aram_hz_x10 / 10u, m->measured_aram_hz_x10 % 10u,
                 (unsigned long)m->panel_period_us);
        ui_draw_text(c, 12, 316, line, 2, UI_COLOR_ACCENT);
        snprintf(line, sizeof(line), "TX %lu US  WAIT %lu US",
                 (unsigned long)m->plot_tx_us, (unsigned long)m->plot_wait_us);
        ui_draw_text(c, 12, 341, line, 2, UI_COLOR_SECONDARY);
    }
    ui_draw_button_scaled(c, ui_target_rect(ui->screen, UI_TARGET_DIAGNOSTICS),
                          ui->diagnostics ? "VISUALS" : "DIAGNOSTICS", false,
                          ui->pressed_target == UI_TARGET_DIAGNOSTICS, 2);
    snprintf(line, sizeof(line), "%u HZ", m->visualizer_hz);
    ui_draw_button_scaled(c, ui_target_rect(ui->screen, UI_TARGET_VISUALIZER_RATE), line, true,
                          ui->pressed_target == UI_TARGET_VISUALIZER_RATE, 2);
    ui_draw_button_scaled(c, ui_target_rect(ui->screen, UI_TARGET_FLIP), "FLIP 180", ui->flipped,
                          ui->pressed_target == UI_TARGET_FLIP, 2);
}

void ui_volume_draw(const ui_t *ui, ui_canvas_t *c) {
    ui_draw_text(c, 12, 12, "VOLUME", 3, UI_COLOR_TEXT);
    ui_draw_text(c, 12, 46, "8 STEPS PLUS MUTE", 2, UI_COLOR_ACCENT);
    for (int i = 0; i < 8; ++i)
        ui_draw_fill(c, (ui_rect_t){(int16_t)(14 + i * 72), 116, 66, 64},
                     i < ui->model.volume_step ? UI_COLOR_ACCENT : UI_COLOR_INACTIVE);
    char label[12];
    snprintf(label, sizeof(label), "%u%%", (unsigned)ui->model.volume_step * 100u / 8u);
    ui_draw_centered(c, (ui_rect_t){206, 216, 188, 132}, label, 4, UI_COLOR_ACCENT);
    ui_draw_button(c, ui_target_rect(ui->screen, UI_TARGET_VOLUME_DOWN), "-", false,
                   ui->pressed_target == UI_TARGET_VOLUME_DOWN);
    ui_draw_button(c, ui_target_rect(ui->screen, UI_TARGET_VOLUME_UP), "+", false,
                   ui->pressed_target == UI_TARGET_VOLUME_UP);
}
