#ifndef UI_ARAM_H
#define UI_ARAM_H

#include "ui.h"

extern const ui_rect_t UI_ARAM_LARGE_BORDER;
ui_rect_t ui_plot_rect(const ui_t *ui);
void ui_full_draw(const ui_t *ui, ui_canvas_t *canvas);
extern const ui_rect_t UI_ARAM_DATA_SCALE;
extern const ui_rect_t UI_VOICE_MAP;
extern const ui_rect_t UI_HISTORY_PLOT;
extern const ui_rect_t UI_SPECTRUM_SCALE;
#define UI_SPECTRUM_PALETTES 4u
extern const char *const ui_scale_names[SCALE_COUNT];
extern const char *const ui_palette_names[UI_SPECTRUM_PALETTES];
extern const ui_rect_t UI_PALETTE_SAMPLE;
const uint16_t *ui_secondary_palette(const ui_t *ui);
extern const uint16_t ui_aram_data_palette_rgb565[16];

bool ui_blit_visual(const ui_t *ui, ui_canvas_t *canvas, ui_rect_t region);
void ui_draw_aram_map(const ui_t *ui, ui_canvas_t *canvas);
void ui_aram_draw(const ui_t *ui, ui_canvas_t *canvas);
void ui_voice_map_draw(const ui_t *ui, ui_canvas_t *canvas);
void ui_history_draw(const ui_t *ui, ui_canvas_t *canvas);
bool ui_image_ready(const ui_t *ui, aram_view_kind_t kind);

#endif
