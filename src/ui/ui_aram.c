#include "ui_aram.h"
#include "visualizer/visual_request.h"

const ui_rect_t UI_ARAM_LARGE_BORDER = {12, 124, 426, 314};
const ui_rect_t UI_ARAM_LARGE_MAP = {14, 126, 422, 310};
const ui_rect_t UI_ARAM_LARGE_LEGEND = {12, 444, 426, 32};
const ui_rect_t UI_ARAM_DATA_SCALE = {16, 444, 416, 12};
const ui_rect_t UI_VOICE_MAP = {14, 136, 256, 256};
const ui_rect_t UI_HISTORY_PLOT = {32, 174, HISTORY_WIDTH, HISTORY_HEIGHT};
const ui_rect_t UI_SPECTRUM_SCALE = {32, 390, HISTORY_WIDTH, 12};

#define RGB565(r, g, b)                                                                            \
    ((uint16_t)((((uint32_t)(r) & 0xf8u) << 8u) | (((uint32_t)(g) & 0xfcu) << 3u) |                \
                ((uint32_t)(b) >> 3u)))

const uint16_t ui_aram_data_palette_rgb565[16] = {
    RGB565(0, 0, 0),      RGB565(64, 128, 255), RGB565(32, 176, 255), RGB565(0, 224, 255),
    RGB565(0, 255, 224),  RGB565(32, 255, 160), RGB565(96, 255, 96),  RGB565(176, 255, 48),
    RGB565(240, 255, 32), RGB565(255, 224, 32), RGB565(255, 176, 32), RGB565(255, 128, 48),
    RGB565(255, 80, 80),  RGB565(255, 64, 144), RGB565(255, 64, 208), RGB565(224, 96, 255),
};

static void legend_item(ui_canvas_t *canvas, int16_t x, uint8_t color, const char *text) {
    ui_draw_fill(canvas, (ui_rect_t){x, 452, 10, 10}, color);
    ui_draw_text(canvas, (int16_t)(x + 14), 449, text, 2u, UI_COLOR_SECONDARY);
}

bool ui_aram_data_ready(const ui_t *ui) {
    return ui != NULL && ui->model.has_track && ui->aram_data_mode && ui->model.aram_view != NULL &&
           ui->model.aram_view->valid && ui->model.aram_view->kind == ARAM_VIEW_DATA &&
           ui->model.aram_view->request == ui->aram_mode_request &&
           ui->model.aram_view->generation == ui->model.generation;
}

static void draw_data_scale(ui_canvas_t *canvas) {
    ui_draw_outline(canvas, (ui_rect_t){14, 442, 420, 16}, UI_COLOR_BORDER, 2u);
    for (uint8_t index = 0u; index < 16u; ++index) {
        ui_draw_fill(canvas, (ui_rect_t){(int16_t)(16 + index * 26u), 444, 26, 12}, index);
    }
    ui_draw_text(canvas, 16, 462, "00", 1u, UI_COLOR_SECONDARY);
    ui_draw_text(canvas, 120, 462, "40", 1u, UI_COLOR_SECONDARY);
    ui_draw_text(canvas, 224, 462, "80", 1u, UI_COLOR_SECONDARY);
    ui_draw_text(canvas, 328, 462, "C0", 1u, UI_COLOR_SECONDARY);
    ui_draw_text(canvas, 420, 462, "FF", 1u, UI_COLOR_SECONDARY);
}

static bool current_image(const ui_t *ui, aram_view_kind_t kind) {
    const aram_view_t *view = ui->model.aram_view;
    return ui->model.has_track && view != NULL && view->valid && view->kind == kind &&
           view->generation == ui->model.generation && view->request == ui->aram_mode_request;
}

void ui_voice_map_draw(const ui_t *ui, ui_canvas_t *canvas) {
    const uint8_t filter = visual_voice_filter(ui->aram_mode_request);
    ui_draw_text(canvas, 12, 104, "BRR VOICE MAP", 2u, UI_COLOR_TEXT);
    ui_draw_text(canvas, 282, 104, filter ? "BYTE VIEW" : "16 BYTE GROUP", 2u,
                 UI_COLOR_ACCENT);
    ui_draw_outline(canvas, (ui_rect_t){12, 134, 260, 260}, UI_COLOR_BORDER, 2u);
    if (current_image(ui, ARAM_VIEW_VOICES))
        aram_view_blit(ui->model.aram_view, canvas, UI_VOICE_MAP.x, UI_VOICE_MAP.y);
    else
        ui_draw_text(canvas, 58, 254, "NO BRR READS", 2u, UI_COLOR_SECONDARY);
    for (unsigned i = 0u; i < 8u; ++i) {
        const ui_target_t target = (ui_target_t)(UI_TARGET_TRACE_1 + i);
        const ui_rect_t rect = ui_target_rect(ui->screen, target);
        const uint8_t mask = (uint8_t)(1u << i);
        const char label[] = {(char)('1' + i), '\0'};
        ui_draw_button(canvas, rect, label, filter == mask, ui->pressed_target == target);
        ui_draw_fill(canvas, (ui_rect_t){(int16_t)(rect.x + 10), (int16_t)(rect.y + 46), 56, 8},
                     aram_voice_color(mask));
    }
    ui_draw_text(canvas, 12, 414, filter ? "TAP SAME VOICE FOR ALL" : "TAP A VOICE TO ISOLATE",
                 2u, UI_COLOR_TEXT);
    ui_draw_text(canvas, 12, 446, filter ? "ONE PIXEL PER ARAM BYTE" : "WHITE = MULTIPLE VOICES",
                 2u, UI_COLOR_SECONDARY);
}

static void history_key(ui_canvas_t *canvas, int16_t x, uint8_t color, const char *label) {
    ui_draw_fill(canvas, (ui_rect_t){x, 392, 12, 12}, color);
    ui_draw_text(canvas, (int16_t)(x + 18), 391, label, 2u, UI_COLOR_TEXT);
}

void ui_history_draw(const ui_t *ui, ui_canvas_t *canvas) {
    const bool spectrum = ui->screen == UI_SCREEN_SPECTRUM;
    ui_draw_text(canvas, 12, 104, spectrum ? "SPECTROGRAM" : "ARAM WATERFALL", 3u, UI_COLOR_TEXT);
    ui_draw_text(canvas, 32, 146, "NEWEST", 2u, UI_COLOR_ACCENT);
    ui_draw_text(canvas, 272, 146, spectrum ? "32 MS / ROW" : "50 MS / ROW", 2u,
                 UI_COLOR_SECONDARY);
    const ui_rect_t plot = UI_HISTORY_PLOT;
    ui_draw_outline(canvas, (ui_rect_t){(int16_t)(plot.x - 2), (int16_t)(plot.y - 2),
                                        (int16_t)(plot.width + 4), (int16_t)(plot.height + 4)},
                    UI_COLOR_BORDER, 2u);
    if (current_image(ui, spectrum ? ARAM_VIEW_SPECTRUM : ARAM_VIEW_WATERFALL))
        aram_history_blit(ui->model.aram_view, canvas, plot.x, plot.y);
    if (spectrum) {
        ui_draw_text(canvas, 32, 346, "0", 2u, UI_COLOR_TEXT);
        ui_draw_text(canvas, 148, 346, "1K", 2u, UI_COLOR_TEXT);
        ui_draw_text(canvas, 276, 346, "4K", 2u, UI_COLOR_TEXT);
        ui_draw_text(canvas, 346, 346, "16 KHZ", 2u, UI_COLOR_TEXT);
        for (uint8_t i = 0u; i < 16u; ++i)
            ui_draw_fill(canvas, (ui_rect_t){(int16_t)(UI_SPECTRUM_SCALE.x + 24 * i),
                         UI_SPECTRUM_SCALE.y, 24, UI_SPECTRUM_SCALE.height}, i);
        ui_draw_text(canvas, 32, 414, "-90 DBFS", 2u, UI_COLOR_SECONDARY);
        ui_draw_text(canvas, 346, 414, "0 DBFS", 2u, UI_COLOR_SECONDARY);
    } else {
        ui_draw_text(canvas, 32, 346, "0000", 2u, UI_COLOR_TEXT);
        ui_draw_text(canvas, 200, 346, "8000", 2u, UI_COLOR_TEXT);
        ui_draw_text(canvas, 370, 346, "FFFF", 2u, UI_COLOR_TEXT);
        history_key(canvas, 32, UI_COLOR_READ, "READ");
        history_key(canvas, 124, UI_COLOR_WRITE, "WRITE");
        history_key(canvas, 222, UI_COLOR_EXECUTE, "EXEC");
        history_key(canvas, 312, 14u, "MIXED");
        ui_draw_text(canvas, 32, 418, "256 BYTES PER PAGE", 2u, UI_COLOR_SECONDARY);
    }
    const char *status = !ui->model.has_track ? "SELECT A TRACK" :
                         ui->model.paused ? "PAUSED" :
                         spectrum ? "5.12 S   STEREO OUTPUT" : "8 S   LOW TO HIGH ADDRESS";
    ui_draw_text(canvas, 32, 452, status, 2u, UI_COLOR_ACCENT);
}

void ui_aram_draw(const ui_t *ui, ui_canvas_t *canvas) {
    ui_draw_text(canvas, 12, 102, ui->aram_data_mode ? "ARAM DATA" : "ARAM ACTIVITY", 2u,
                 UI_COLOR_TEXT);
    ui_draw_text(canvas, ui->aram_data_mode ? 270 : 330, 104,
                 ui->aram_data_mode ? "TAP: ACTIVITY" : "TAP: DATA", 1u, UI_COLOR_SECONDARY);
    ui_draw_fill(canvas, UI_ARAM_LARGE_MAP, UI_COLOR_INACTIVE);
    const bool activity_valid = ui->model.has_track && !ui->aram_data_mode &&
                                ui->model.aram_view != NULL && ui->model.aram_view->valid &&
                                ui->model.aram_view->kind == ARAM_VIEW_ACTIVITY &&
                                ui->model.aram_view->generation == ui->model.generation;
    const bool valid = activity_valid || ui_aram_data_ready(ui);
    if (valid) {
        aram_view_blit_scaled(ui->model.aram_view, canvas, UI_ARAM_LARGE_MAP);
    } else {
        ui_draw_text(canvas, ui->aram_data_mode ? 144 : 126, 270,
                     ui->aram_data_mode ? "DATA UNAVAILABLE" : "ACTIVITY UNAVAILABLE", 2u,
                     UI_COLOR_SECONDARY);
    }
    ui_draw_outline(canvas, UI_ARAM_LARGE_BORDER,
                    ui->pressed_target == UI_TARGET_ARAM_MAP ? UI_COLOR_ACCENT : UI_COLOR_BORDER,
                    2u);
    if (ui->aram_data_mode) {
        draw_data_scale(canvas);
    } else {
        legend_item(canvas, 12, UI_COLOR_READ, "READ");
        legend_item(canvas, 104, UI_COLOR_WRITE, "WRITE");
        legend_item(canvas, 214, UI_COLOR_EXECUTE, "EXEC");
        legend_item(canvas, 304, 14u, "OVERLAP");
    }
}
