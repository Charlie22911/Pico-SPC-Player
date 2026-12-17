#include "ui_player.h"
#include "ui_aram.h"
#include "ui_voices.h"

static void key(ui_canvas_t *c, int16_t x, int16_t y, uint8_t color, const char *text) {
    ui_draw_fill(c, (ui_rect_t){x, (int16_t)(y + 2), 10, 10}, color);
    ui_draw_text(c, (int16_t)(x + 15), y, text, 2, UI_COLOR_SECONDARY);
}

void ui_player_draw(const ui_t *ui, ui_canvas_t *c) {
    ui_draw_text(c, 14, 80, ui->aram_data_mode ? "ARAM DATA" : "ARAM ACTIVITY", 2, UI_COLOR_ACCENT);
    ui_draw_text(c, 286, 80, "VOICES", 2, UI_COLOR_ACCENT);
    key(c, 403, 80, UI_COLOR_WRITE, "ENV");
    key(c, 490, 80, UI_COLOR_EXECUTE, "PITCH");
    ui_draw_aram_map(ui, c);
    ui_draw_outline(c, (ui_rect_t){12, 100, 260, 260},
                    ui->pressed_target == UI_TARGET_ARAM_MAP ? UI_COLOR_ACCENT : UI_COLOR_BORDER,
                    2);
    if (ui->aram_data_mode) {
        for (int i = 0; i < 16; ++i)
            ui_draw_fill(c, (ui_rect_t){(int16_t)(14 + i * 16), 362, 16, 12}, (uint8_t)i);
    } else {
        key(c, 14, 362, UI_COLOR_READ, "READ");
        key(c, 94, 362, UI_COLOR_WRITE, "WRITE");
        key(c, 187, 362, UI_COLOR_EXECUTE, "EXEC");
    }
    const uint32_t mask = SPC_SNAPSHOT_VALID_DSP_REGISTERS | SPC_SNAPSHOT_VALID_VOICE_INTERNALS;
    const spc_snapshot_t *s = ui->model.spc_snapshot;
    ui_voices_draw_summary(
        c, s, s && s->generation == ui->model.generation && (s->validity & mask) == mask);
    for (int i = 0; i < 2; ++i) {
        const int16_t x = (int16_t)(286 + i * 154);
        const unsigned peak = i ? ui->model.peak_right : ui->model.peak_left;
        ui_draw_text(c, x, 342, i ? "R" : "L", 2, UI_COLOR_TEXT);
        ui_draw_fill(c, (ui_rect_t){(int16_t)(x + 20), 342, 126, 14}, UI_COLOR_INACTIVE);
        ui_draw_fill(c, (ui_rect_t){(int16_t)(x + 20), 342, (int16_t)(peak * 126u / 32768u), 14},
                     UI_COLOR_WRITE);
    }
}
