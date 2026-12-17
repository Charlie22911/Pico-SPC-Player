#include "ui_aram.h"
#include <stdio.h>
#include "visualizer/visual_request.h"

const ui_rect_t UI_ARAM_LARGE_BORDER = {10, 82, 290, 290};
const ui_rect_t UI_ARAM_DATA_SCALE = {320, 144, 256, 16};
const ui_rect_t UI_VOICE_MAP = {14, 96, 256, 256};
const ui_rect_t UI_HISTORY_PLOT = {14, 100, HISTORY_WIDTH, HISTORY_HEIGHT};
const ui_rect_t UI_SPECTRUM_SCALE = {14, 312, HISTORY_WIDTH, 12};

#define RGB565(r, g, b)                                                                            \
    ((uint16_t)((((uint32_t)(r) & 0xf8u) << 8u) | (((uint32_t)(g) & 0xfcu) << 3u) |                \
                ((uint32_t)(b) >> 3u)))

const uint16_t ui_aram_data_palette_rgb565[16] = {
    RGB565(0, 0, 0),      RGB565(64, 128, 255), RGB565(32, 176, 255), RGB565(0, 224, 255),
    RGB565(0, 255, 224),  RGB565(32, 255, 160), RGB565(96, 255, 96),  RGB565(176, 255, 48),
    RGB565(240, 255, 32), RGB565(255, 224, 32), RGB565(255, 176, 32), RGB565(255, 128, 48),
    RGB565(255, 80, 80),  RGB565(255, 64, 144), RGB565(255, 64, 208), RGB565(224, 96, 255),
};

const char *const ui_scale_names[SCALE_COUNT] = {"MEL", "LOG", "LINEAR"};
const char *const ui_palette_names[UI_SPECTRUM_PALETTES] = {"EMBER", "OCEAN", "RAINBOW", "MONO"};
const ui_rect_t UI_PALETTE_SAMPLE = {242, 150, 160, 12};

const uint16_t *ui_secondary_palette(const ui_t *ui) {
    static const uint16_t ember[] = {0,      0x1004, 0x2009, 0x380c, 0x580e, 0x800f,
                                     0xa00e, 0xc08b, 0xe129, 0xf206, 0xfae3, 0xfc02,
                                     0xfd23, 0xfe47, 0xff4e, 0xffff};
    static const uint16_t ocean[] = {0,      0x0005, 0x000b, 0x0050, 0x00b6, 0x019b,
                                     0x027f, 0x037f, 0x047f, 0x057f, 0x065e, 0x073c,
                                     0x2ff9, 0x77fa, 0xb7fd, 0xffff};
    static const uint16_t mono[] = {0,      0x1082, 0x2104, 0x31a6, 0x4228, 0x52aa, 0x632c, 0x73ae,
                                    0x8c51, 0x9cd3, 0xad55, 0xbdd7, 0xce59, 0xdefb, 0xef7d, 0xffff};
    static const uint16_t *const palettes[] = {ember, ocean, ui_aram_data_palette_rgb565, mono};
    /* Keep the marker colors. Only unused indices and the fade change. */
    static const uint16_t dim[] = {0,      0x0843, 0x1085, 0x18c7, 0x9577, 0x2149, 0x54df, 0x870e,
                                   0xfdea, 0xfb0d, 0x2146, 0x4fff, 0xc55f, 0xafea, 0xffff, 0x52cc};
    if (ui->screen == UI_SCREEN_SPECTRUM || ui->screen == UI_SCREEN_SETTINGS)
        return palettes[ui->spectrum_palette];
    return ui->aram_data_mode ? ui_aram_data_palette_rgb565 : dim;
}

static bool history(const ui_t *ui) {
    return ui->screen == UI_SCREEN_WATERFALL || ui->screen == UI_SCREEN_SPECTRUM;
}

ui_rect_t ui_plot_rect(const ui_t *ui) {
    if (ui->full_plot)
        return history(ui) ? (ui_rect_t){0, 100, 600, 250} : (ui_rect_t){74, 0, 450, 450};
    if (history(ui))
        return UI_HISTORY_PLOT;
    if (ui->screen == UI_SCREEN_PLAYER)
        return UI_RECT_PLAYER_ARAM_MAP;
    if (ui->screen == UI_SCREEN_VOICE_MAP)
        return UI_VOICE_MAP;
    if (ui->screen == UI_SCREEN_ARAM)
        return UI_ARAM_LARGE_MAP;
    return (ui_rect_t){0};
}

bool ui_image_ready(const ui_t *ui, aram_view_kind_t kind) {
    const aram_view_t *view = ui->model.aram_view;
    return ui->model.has_track && view != NULL && view->valid && view->kind == kind &&
           view->generation == ui->model.generation && view->request == ui->aram_mode_request;
}

/* A valid plot overwrites every packed pixel. For an exact dirty region
 * the caller can skip clearing the background and laying out the page. */
bool ui_blit_visual(const ui_t *ui, ui_canvas_t *canvas, ui_rect_t region) {
    const ui_rect_t map = ui_plot_rect(ui);
    aram_view_kind_t kind;
    switch (ui->screen) {
    case UI_SCREEN_PLAYER:
    case UI_SCREEN_ARAM:
        kind = ui->aram_data_mode ? ARAM_VIEW_DATA : ARAM_VIEW_ACTIVITY;
        break;
    case UI_SCREEN_VOICE_MAP:
        kind = ARAM_VIEW_VOICES;
        break;
    case UI_SCREEN_WATERFALL:
        kind = ARAM_VIEW_WATERFALL;
        break;
    case UI_SCREEN_SPECTRUM:
        kind = ARAM_VIEW_SPECTRUM;
        break;
    default:
        return false;
    }
    if (region.x != map.x || region.y != map.y || region.width != map.width ||
        region.height != map.height || !ui_image_ready(ui, kind))
        return false;
    if (history(ui) && ui->model.aram_view->wide)
        aram_history_blit(ui->model.aram_view, canvas, map.x, map.y);
    else if (ui->full_plot || ui->screen == UI_SCREEN_ARAM)
        aram_view_blit_scaled(ui->model.aram_view, canvas, map);
    else if (history(ui))
        aram_history_blit(ui->model.aram_view, canvas, map.x, map.y);
    else
        aram_view_blit(ui->model.aram_view, canvas, map.x, map.y);
    return true;
}

void ui_draw_aram_map(const ui_t *ui, ui_canvas_t *canvas) {
    const bool compact = ui->screen == UI_SCREEN_PLAYER && !ui->full_plot;
    const ui_rect_t map = ui_plot_rect(ui);
    if (ui_blit_visual(ui, canvas, map))
        return;
    ui_draw_fill(canvas, map, UI_COLOR_INACTIVE);
    if (compact) {
        ui_rect_t line = map;
        line.height = 14;
        line.y = (int16_t)(map.y + (map.height - 38) / 2);
        ui_draw_centered(canvas, line, ui->aram_data_mode ? "DATA" : "ACTIVITY", 2u,
                         UI_COLOR_SECONDARY);
        line.y += 24;
        ui_draw_centered(canvas, line, "UNAVAILABLE", 2u, UI_COLOR_SECONDARY);
    } else {
        ui_draw_centered(canvas, map,
                         ui->aram_data_mode ? "DATA UNAVAILABLE" : "ACTIVITY UNAVAILABLE", 2u,
                         UI_COLOR_SECONDARY);
    }
}

static void key(ui_canvas_t *c, int16_t x, int16_t y, uint8_t color, const char *label) {
    ui_draw_fill(c, (ui_rect_t){x, y, 10, 14}, color);
    ui_draw_text(c, (int16_t)(x + 16), y, label, 2, UI_COLOR_SECONDARY);
}

static void full_button(const ui_t *ui, ui_canvas_t *c) {
    ui_draw_button_scaled(c, ui_target_rect(ui->screen, UI_TARGET_FULL), "FULL", false,
                          ui->pressed_target == UI_TARGET_FULL, 2);
}

static void frequency_axis(const ui_t *ui, ui_canvas_t *c, int16_t y) {
    /* Fractions of the same inverse frequency ranges used in spectrum.c. */
    static const int ticks[][2] = {{280, 600}, {333, 667}, {250, 500}};
    const ui_rect_t plot = ui_plot_rect(ui);
    const int *pos = ticks[ui->scale];
    const char *labels[] = {ui->scale == SCALE_LINEAR ? "4K"
                            : ui->scale == SCALE_LOG  ? "250"
                                                      : "1K",
                            ui->scale == SCALE_LINEAR ? "8K"
                            : ui->scale == SCALE_LOG  ? "2K"
                                                      : "4K"};
    ui_draw_text(c, (int16_t)(plot.x + 4), y, ui->scale == SCALE_LOG ? "31" : "0", 2,
                 UI_COLOR_TEXT);
    for (int i = 0; i < 2; ++i)
        ui_draw_centered(
            c, (ui_rect_t){(int16_t)(plot.x + plot.width * pos[i] / 1000 - 24), y, 48, 14},
            labels[i], 2, UI_COLOR_TEXT);
    ui_draw_text(c, (int16_t)(plot.x + plot.width - 72), y, "16 KHZ", 2, UI_COLOR_TEXT);
}

static unsigned history_time(const ui_t *ui, char *duration, size_t size) {
    const unsigned ms = ui->screen == UI_SCREEN_SPECTRUM ? spectrum_row_ms(ui->spectrum_speed)
                                                        : 1000u / waterfall_hz(ui->waterfall_speed);
    const unsigned span = ms * (ui->full_plot && ui->high_res ? HISTORY_FULL_HEIGHT : HISTORY_HEIGHT);
    snprintf(duration, size, "%u.%02u S", span / 1000u, span % 1000u / 10u);
    return ms;
}

void ui_full_draw(const ui_t *ui, ui_canvas_t *c) {
    if (ui->screen == UI_SCREEN_ARAM || ui->screen == UI_SCREEN_PLAYER)
        ui_draw_aram_map(ui, c);
    else if (!ui_blit_visual(ui, c, ui_plot_rect(ui)))
        ui_draw_centered(c, ui_plot_rect(ui), "WAITING FOR AUDIO", 2, UI_COLOR_SECONDARY);
    if (history(ui)) {
        const bool spec = ui->screen == UI_SCREEN_SPECTRUM;
        ui_draw_text(c, 12, 18, spec ? "SPECTRUM" : "WATERFALL", 3, UI_COLOR_TEXT);
        char duration[12], info[48];
        const unsigned ms = history_time(ui, duration, sizeof duration);
        snprintf(info, sizeof info, "%s / %u MS PER ROW / NEWEST AT TOP", duration, ms);
        ui_draw_text(c, 12, 56, info, 2, UI_COLOR_ACCENT);
        if (spec) {
            frequency_axis(ui, c, 368);
            ui_draw_text(c, 252, 20, ui_scale_names[ui->scale], 2, UI_COLOR_ACCENT);
            ui_draw_text(c, 12, 408, "-90 DBFS", 2, UI_COLOR_SECONDARY);
            ui_draw_text(c, 510, 408, "0 DBFS", 2, UI_COLOR_SECONDARY);
            for (int i = 0; i < 16; ++i)
                ui_draw_fill(c, (ui_rect_t){(int16_t)(108 + 24 * i), 408, 24, 12}, (uint8_t)i);
        } else {
            ui_draw_text(c, 8, 368, "0000", 2, UI_COLOR_TEXT);
            ui_draw_text(c, 540, 368, "FFFF", 2, UI_COLOR_TEXT);
            ui_draw_text(c, 276, 368, "8000", 2, UI_COLOR_TEXT);
            key(c, 20, 408, UI_COLOR_READ, "READ");
            key(c, 160, 408, UI_COLOR_WRITE, "WRITE");
            key(c, 300, 408, UI_COLOR_EXECUTE, "EXEC");
            key(c, 440, 408, 14, "MIXED");
        }
        ui_draw_button_scaled(c, UI_RECT_HEADER_BUTTON, "BACK", false, false, 2);
    } else {
        ui_draw_button_scaled(c, (ui_rect_t){528, 8, 68, 68}, "BACK", false, false, 2);
        if (ui->screen == UI_SCREEN_ARAM || ui->screen == UI_SCREEN_PLAYER) {
            ui_draw_text(c, 8, 22, "ARAM", 2, UI_COLOR_ACCENT);
            ui_draw_text(c, 8, 50, ui->aram_data_mode ? "DATA" : "ACT", 2, UI_COLOR_TEXT);
            if (ui->aram_data_mode) {
                ui_draw_text(c, 16, 92, "00", 2, UI_COLOR_TEXT);
                for (int i = 0; i < 16; ++i)
                    ui_draw_fill(c, (ui_rect_t){16, (int16_t)(116 + i * 14), 36, 14}, (uint8_t)i);
                ui_draw_text(c, 16, 350, "FF", 2, UI_COLOR_TEXT);
            } else {
                key(c, 6, 130, UI_COLOR_READ, "READ");
                key(c, 6, 180, UI_COLOR_WRITE, "WRT");
                key(c, 6, 230, UI_COLOR_EXECUTE, "EXEC");
            }
            ui_draw_text(c, 8, 388, "TAP", 2, UI_COLOR_SECONDARY);
            ui_draw_text(c, 8, 412, "MAP", 2, UI_COLOR_SECONDARY);
        } else {
            const uint8_t filter = visual_voice_filter(ui->aram_mode_request);
            for (int i = 0; i < 8; ++i) {
                const char label[] = {(char)('1' + i), 0};
                if (!filter || (filter & (1u << i)) != 0u)
                    key(c, 14, (int16_t)(34 + 50 * i), aram_voice_color((uint8_t)(1u << i)), label);
            }
        }
    }
}

void ui_voice_map_draw(const ui_t *ui, ui_canvas_t *c) {
    const uint8_t filter = visual_voice_filter(ui->aram_mode_request);
    ui_draw_text(c, 12, 12, "BRR VOICE MAP", 3, UI_COLOR_TEXT);
    ui_draw_text(c, 12, 46,
                 filter         ? "TAP TO ADD OR REMOVE VOICES"
                 : ui->high_res ? "8 BYTES / WHITE = MIXED"
                                : "16 BYTES / WHITE = MIXED",
                 2, UI_COLOR_ACCENT);
    ui_draw_outline(c, (ui_rect_t){12, 94, 260, 260}, UI_COLOR_BORDER, 2);
    if (!ui_blit_visual(ui, c, UI_VOICE_MAP))
        ui_draw_centered(c, UI_VOICE_MAP, "NO BRR READS", 2, UI_COLOR_SECONDARY);
    for (unsigned i = 0; i < 8; ++i) {
        const ui_target_t t = (ui_target_t)(UI_TARGET_TRACE_1 + i);
        const ui_rect_t b = ui_target_rect(ui->screen, t);
        const char label[] = {'V', 'O', 'I', 'C', 'E', ' ', (char)('1' + i), 0};
        ui_draw_button_scaled(c, b, label, (filter & (1u << i)) != 0u, ui->pressed_target == t, 2);
        ui_draw_fill(c, (ui_rect_t){b.x, b.y, 6, b.height}, aram_voice_color((uint8_t)(1u << i)));
        if ((filter & (1u << i)) != 0u)
            ui_draw_outline(c, b, UI_COLOR_ACCENT, 3);
    }
    full_button(ui, c);
}

void ui_history_draw(const ui_t *ui, ui_canvas_t *c) {
    const bool spec = ui->screen == UI_SCREEN_SPECTRUM;
    ui_draw_text(c, 12, 12, spec ? "SPECTROGRAM" : "ARAM WATERFALL", 3, UI_COLOR_TEXT);
    char duration[12], info[48];
    const unsigned ms = history_time(ui, duration, sizeof duration);
    snprintf(info, sizeof info, "NEWEST AT TOP   /   %u MS PER ROW", ms);
    ui_draw_text(c, 12, 46, info, 2, UI_COLOR_ACCENT);
    ui_draw_outline(c, (ui_rect_t){12, 98, 388, 164}, UI_COLOR_BORDER, 2);
    (void)ui_blit_visual(ui, c, UI_HISTORY_PLOT);
    if (spec) {
        frequency_axis(ui, c, 274);
        for (int i = 0; i < 16; ++i)
            ui_draw_fill(c, (ui_rect_t){(int16_t)(14 + 24 * i), 312, 24, 12}, (uint8_t)i);
        ui_draw_text(c, 14, 336, "-90 DBFS", 2, UI_COLOR_SECONDARY);
        ui_draw_text(c, 328, 336, "0 DBFS", 2, UI_COLOR_SECONDARY);
    } else {
        ui_draw_text(c, 14, 274, "0000", 2, UI_COLOR_TEXT);
        ui_draw_text(c, 182, 274, "8000", 2, UI_COLOR_TEXT);
        ui_draw_text(c, 352, 274, "FFFF", 2, UI_COLOR_TEXT);
        key(c, 14, 320, UI_COLOR_READ, "READ");
        key(c, 110, 320, UI_COLOR_WRITE, "WRITE");
        key(c, 206, 320, UI_COLOR_EXECUTE, "EXEC");
        key(c, 302, 320, 14, "MIXED");
    }
    ui_draw_text(c, 424, 100, "HISTORY", 2, UI_COLOR_SECONDARY);
    ui_draw_text(c, 424, 132, duration, 3, UI_COLOR_TEXT);
    ui_draw_text(c, 424, 182,
                 spec           ? ui_scale_names[ui->scale]
                 : ui->high_res ? "170-171 BYTES"
                                : "256 BYTES",
                 2, UI_COLOR_ACCENT);
    ui_draw_text(c, 424, 206,
                 spec           ? ui_palette_names[ui->spectrum_palette]
                 : ui->high_res ? "PER COLUMN"
                                : "PER PAGE",
                 2, UI_COLOR_ACCENT);
    ui_draw_text(c, 424, 246,
                 !ui->model.has_track ? "NO TRACK"
                 : ui->model.paused   ? "PAUSED"
                                      : "LIVE",
                 2, UI_COLOR_SECONDARY);
    full_button(ui, c);
}

void ui_aram_draw(const ui_t *ui, ui_canvas_t *c) {
    ui_draw_text(c, 12, 12, ui->aram_data_mode ? "ARAM DATA" : "ARAM ACTIVITY", 3, UI_COLOR_TEXT);
    ui_draw_text(c, 12, 46, ui->aram_data_mode ? "TAP MAP FOR ACTIVITY" : "TAP MAP FOR DATA", 2,
                 UI_COLOR_ACCENT);
    ui_draw_aram_map(ui, c);
    ui_draw_outline(c, UI_ARAM_LARGE_BORDER,
                    ui->pressed_target == UI_TARGET_ARAM_MAP ? UI_COLOR_ACCENT : UI_COLOR_BORDER,
                    2);
    if (ui->aram_data_mode) {
        for (int i = 0; i < 16; ++i)
            ui_draw_fill(c, (ui_rect_t){(int16_t)(320 + 16 * i), 144, 16, 16}, (uint8_t)i);
        ui_draw_text(c, 320, 174, "00       80        FF", 2, UI_COLOR_TEXT);
        ui_draw_text(c, 320, 218, "BLACK = ZERO", 2, UI_COLOR_SECONDARY);
    } else {
        key(c, 320, 108, UI_COLOR_READ, "READ");
        key(c, 320, 148, UI_COLOR_WRITE, "WRITE");
        key(c, 320, 188, UI_COLOR_EXECUTE, "EXECUTE");
        key(c, 320, 228, 14, "OVERLAP");
    }
    full_button(ui, c);
}
