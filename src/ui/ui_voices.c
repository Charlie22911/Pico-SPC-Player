#include "ui_voices.h"

#include <stdio.h>

static const char *envelope_mode_name(uint8_t mode) {
    static const char *names[4] = {"RELEASE", "ATTACK", "DECAY", "SUSTAIN"};
    return mode < 4u ? names[mode] : "UNKNOWN";
}

void ui_voices_draw_summary(ui_canvas_t *canvas, const spc_snapshot_t *snapshot, bool valid) {
    for (int i = 0; i < 8; ++i) {
        const int16_t y = (int16_t)(108 + 28 * i);
        const char label[] = {(char)('1' + i), 0};
        ui_draw_text(canvas, 286, y, label, 2, UI_COLOR_SECONDARY);
        ui_draw_fill(canvas, (ui_rect_t){310, y, 276, 14}, UI_COLOR_INACTIVE);
        if (!valid)
            continue;
        const spc_voice_snapshot_t *v = &snapshot->voices[i];
        const int16_t width = (int16_t)((unsigned)v->envelope * 276u / 0x7ffu);
        const int16_t pitch = (int16_t)((unsigned)v->pitch * 273u / 0x3fffu);
        ui_draw_fill(canvas, (ui_rect_t){310, y, width, 14}, UI_COLOR_WRITE);
        ui_draw_fill(canvas, (ui_rect_t){(int16_t)(310 + pitch), y, 3, 14}, UI_COLOR_EXECUTE);
    }
}

void ui_voices_draw_all(ui_canvas_t *canvas, const spc_snapshot_t *snapshot, bool valid,
                        ui_target_t pressed_target) {
    ui_draw_text(canvas, 12, 12, "VOICES", 3, UI_COLOR_TEXT);
    ui_draw_text(canvas, 12, 46, "TAP A VOICE FOR DETAILS", 2, UI_COLOR_ACCENT);
    if (!valid) {
        ui_draw_centered(canvas, (ui_rect_t){12, 84, 576, 282}, "VOICE DATA UNAVAILABLE", 2,
                         UI_COLOR_SECONDARY);
        return;
    }
    for (unsigned i = 0; i < 8; ++i) {
        const ui_target_t t = (ui_target_t)(UI_TARGET_VOICE_CARD_1 + i);
        const ui_rect_t b = ui_target_rect(UI_SCREEN_VOICES, t);
        const spc_voice_snapshot_t *v = &snapshot->voices[i];
        char text[32];
        ui_draw_fill(canvas, b, pressed_target == t ? UI_COLOR_BORDER : UI_COLOR_PANEL);
        snprintf(text, sizeof(text), "V%u S%02X P%04X ENV %03X", i + 1u, v->source_number, v->pitch,
                 v->envelope);
        ui_draw_text(canvas, (int16_t)(b.x + 10), (int16_t)(b.y + 10), text, 2, UI_COLOR_TEXT);
        snprintf(text, sizeof(text), "L%+d R%+d OUT%+d", v->volume_left, v->volume_right, v->outx);
        ui_draw_text(canvas, (int16_t)(b.x + 10), (int16_t)(b.y + 30), text, 2, UI_COLOR_SECONDARY);
        ui_draw_fill(canvas, (ui_rect_t){(int16_t)(b.x + 10), (int16_t)(b.y + 51), 264, 8},
                     UI_COLOR_INACTIVE);
        ui_draw_fill(canvas,
                     (ui_rect_t){(int16_t)(b.x + 10), (int16_t)(b.y + 51),
                                 (int16_t)((unsigned)v->envelope * 264u / 0x7ffu), 8},
                     UI_COLOR_WRITE);
    }
}

void ui_voices_draw_detail(ui_canvas_t *canvas, const spc_snapshot_t *snapshot, bool valid,
                           uint8_t voice_number) {
    char line[48];
    snprintf(line, sizeof(line), "VOICE %u DETAIL", (unsigned)voice_number + 1u);
    ui_draw_text(canvas, 12, 12, line, 3u, UI_COLOR_TEXT);
    if (!valid || voice_number >= 8u) {
        ui_draw_centered(canvas, (ui_rect_t){12, 84, 576, 282}, "VOICE DATA UNAVAILABLE", 2u,
                         UI_COLOR_SECONDARY);
        return;
    }
    const spc_voice_snapshot_t *voice = &snapshot->voices[voice_number];
    snprintf(line, sizeof(line), "SRCN %02X    PITCH %04X", voice->source_number, voice->pitch);
    ui_draw_text(canvas, 12, 164, line, 2u, UI_COLOR_ACCENT);
    snprintf(line, sizeof(line), "VOL L %+d    VOL R %+d", (int)voice->volume_left,
             (int)voice->volume_right);
    ui_draw_text(canvas, 12, 198, line, 2u, UI_COLOR_SECONDARY);
    snprintf(line, sizeof(line), "ENV %03X    MODE %s", voice->envelope,
             envelope_mode_name(voice->envelope_mode));
    ui_draw_text(canvas, 12, 232, line, 2u, UI_COLOR_SECONDARY);
    snprintf(line, sizeof(line), "BRR $%04X    OUTX %+d", voice->brr_address, (int)voice->outx);
    ui_draw_text(canvas, 12, 266, line, 2u, UI_COLOR_SECONDARY);
    snprintf(line, sizeof(line), "ADSR %02X %02X    GAIN %02X", voice->adsr0, voice->adsr1,
             voice->gain);
    ui_draw_text(canvas, 12, 300, line, 2u, UI_COLOR_SECONDARY);
    snprintf(line, sizeof(line), "KONBIT %u  KOFFBIT %u  ENDX %u", voice->key_on, voice->key_off,
             voice->endx);
    ui_draw_text(canvas, 12, 334, line, 2u, UI_COLOR_SECONDARY);
    ui_draw_text(canvas, 12, 46, "READ-ONLY DSP STATE", 2u, UI_COLOR_ACCENT);
}
