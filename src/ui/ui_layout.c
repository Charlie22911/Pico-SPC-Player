#include "ui_layout.h"

const ui_rect_t UI_RECT_VIEW = {10, 378, 112, 64};
const ui_rect_t UI_RECT_HEADER_BUTTON = {490, 6, 100, 60};
const ui_rect_t UI_RECT_VOLUME = {244, 378, 112, 64};
const ui_rect_t UI_RECT_PLAY_PAUSE = {361, 378, 112, 64};
const ui_rect_t UI_RECT_RESTART = {478, 378, 112, 64};
const ui_rect_t UI_RECT_PLAYER_ARAM_MAP = {14, 102, 256, 256};
const ui_rect_t UI_RECT_PLAYER_ARAM_DATA_SCALE = {14, 362, 256, 12};
const ui_rect_t UI_ARAM_LARGE_MAP = {12, 84, 286, 286};

void ui_landscape_touch(uint16_t *x, uint16_t *y, bool flipped) {
    const uint16_t px = *x, py = *y;
    *x = flipped ? (uint16_t)(UI_WIDTH - 1 - py) : py;
    *y = flipped ? px : (uint16_t)(UI_HEIGHT - 1 - px);
}

static ui_rect_t grid(int x, int y, int dx, int dy, int cols, int index, int w, int h) {
    return (ui_rect_t){(int16_t)(x + index % cols * dx), (int16_t)(y + index / cols * dy),
                       (int16_t)w, (int16_t)h};
}

static ui_rect_t rail(int n) {
    return grid(436, 84, 0, 72, 1, n, 152, 66);
}

ui_rect_t ui_target_rect(ui_screen_t s, ui_target_t t) {
    if (t == UI_TARGET_CLOSE && s != UI_SCREEN_PLAYER)
        return UI_RECT_HEADER_BUTTON;
    if (s == UI_SCREEN_PLAYLIST_NAME) {
        if (t >= UI_TARGET_PLAYLIST_KEY_FIRST && t <= UI_TARGET_PLAYLIST_KEY_LAST)
            return grid(12, 84, 83, 72, 7, (int)t - UI_TARGET_PLAYLIST_KEY_FIRST, 77, 66);
        if (t == UI_TARGET_PLAYLIST_NEW)
            return (ui_rect_t){12, 378, 188, 64};
        if (t == UI_TARGET_PLAYLIST_CLEAR_NAME)
            return (ui_rect_t){206, 378, 188, 64};
        if (t == UI_TARGET_PLAYLIST_SAVE)
            return (ui_rect_t){400, 378, 188, 64};
        return (ui_rect_t){0};
    }
    if (t == UI_TARGET_VIEW)
        return UI_RECT_VIEW;
    if (t == UI_TARGET_HOME_LIBRARY)
        return (ui_rect_t){127, 378, 112, 64};
    if (t == UI_TARGET_VOLUME)
        return UI_RECT_VOLUME;
    if (t == UI_TARGET_PLAY_PAUSE)
        return UI_RECT_PLAY_PAUSE;
    if (t == UI_TARGET_RESTART)
        return UI_RECT_RESTART;
    switch (s) {
    case UI_SCREEN_PLAYER:
        if (t == UI_TARGET_FULL)
            return UI_RECT_HEADER_BUTTON;
        if (t == UI_TARGET_HOME_TRACK)
            return (ui_rect_t){0, 0, 486, 72};
        if (t == UI_TARGET_HOME_VOICES)
            return (ui_rect_t){282, 76, 308, 250};
        if (t == UI_TARGET_ARAM_MAP)
            return UI_RECT_PLAYER_ARAM_MAP;
        break;
    case UI_SCREEN_VIEW_MENU:
        if (t >= UI_TARGET_ARAM && t <= UI_TARGET_SPECTRUM)
            return grid(12, 86, 194, 96, 3, (int)t - UI_TARGET_ARAM, 188, 88);
        break;
    case UI_SCREEN_ARAM:
        if (t == UI_TARGET_ARAM_MAP)
            return UI_ARAM_LARGE_MAP;
        if (t == UI_TARGET_FULL)
            return (ui_rect_t){320, 282, 268, 78};
        break;
    case UI_SCREEN_VOICE_MAP:
        if (t >= UI_TARGET_TRACE_1 && t <= UI_TARGET_TRACE_8)
            return grid(284, 88, 155, 70, 2, (int)t - UI_TARGET_TRACE_1, 148, 64);
        if (t == UI_TARGET_FULL)
            return (ui_rect_t){378, 6, 104, 60};
        break;
    case UI_SCREEN_WATERFALL:
    case UI_SCREEN_SPECTRUM:
        if (t == UI_TARGET_FULL)
            return (ui_rect_t){420, 282, 168, 78};
        break;
    case UI_SCREEN_VOICES:
        if (t >= UI_TARGET_VOICE_CARD_1 && t <= UI_TARGET_VOICE_CARD_8)
            return grid(12, 84, 292, 72, 2, (int)t - UI_TARGET_VOICE_CARD_1, 284, 66);
        break;
    case UI_SCREEN_DSP:
        if (t == UI_TARGET_DSP_MIX)
            return (ui_rect_t){216, 6, 126, 60};
        if (t == UI_TARGET_DSP_REGISTERS)
            return (ui_rect_t){348, 6, 134, 60};
        break;
    case UI_SCREEN_TRACK:
        if (t == UI_TARGET_PLAYLISTS)
            return (ui_rect_t){404, 288, 184, 72};
        break;
    case UI_SCREEN_LIBRARY:
        if (t >= UI_TARGET_LIBRARY_ROW_1 && t <= UI_TARGET_LIBRARY_ROW_4)
            return grid(12, 84, 0, 72, 1, (int)t - UI_TARGET_LIBRARY_ROW_1, 414, 66);
        if (t == UI_TARGET_LIBRARY_BACK)
            return rail(0);
        if (t == UI_TARGET_PLAYLISTS)
            return rail(1);
        if (t == UI_TARGET_LIBRARY_PREV)
            return rail(2);
        if (t == UI_TARGET_LIBRARY_NEXT)
            return rail(3);
        break;
    case UI_SCREEN_LIBRARY_JUMP:
        if (t >= UI_TARGET_LIBRARY_JUMP_FIRST && t <= UI_TARGET_LIBRARY_JUMP_LAST)
            return grid(12, 84, 83, 72, 7, (int)t - UI_TARGET_LIBRARY_JUMP_FIRST, 77, 66);
        break;
    case UI_SCREEN_SETTINGS:
        if (t == UI_TARGET_DIM)
            return (ui_rect_t){224,6,64,60};
        if (t == UI_TARGET_BRIGHTEN)
            return (ui_rect_t){412,6,64,60};
        if (t >= UI_TARGET_SCALE && t <= UI_TARGET_SPECTRUM_SPEED)
            return grid(12, 84, 210, 96, 2, (int)t - UI_TARGET_SCALE, 202, 90);
        if (t == UI_TARGET_DIAGNOSTICS)
            return rail(0);
        if (t == UI_TARGET_VISUALIZER_RATE)
            return rail(1);
        if (t == UI_TARGET_FLIP)
            return rail(2);
        break;
    case UI_SCREEN_VOLUME:
        if (t == UI_TARGET_VOLUME_DOWN)
            return (ui_rect_t){12, 216, 182, 132};
        if (t == UI_TARGET_VOLUME_UP)
            return (ui_rect_t){406, 216, 182, 132};
        break;
    case UI_SCREEN_PLAYLISTS:
    case UI_SCREEN_PLAYLIST_TRACKS:
        if (t >= UI_TARGET_PLAYLIST_ROW_1 && t <= UI_TARGET_PLAYLIST_ROW_4)
            return grid(12, 84, 0, 72, 1, (int)t - UI_TARGET_PLAYLIST_ROW_1, 414, 66);
        if (t == UI_TARGET_PLAYLIST_PREV)
            return (ui_rect_t){436, 300, 72, 66};
        if (t == UI_TARGET_PLAYLIST_NEXT)
            return (ui_rect_t){516, 300, 72, 66};
        if (s == UI_SCREEN_PLAYLISTS) {
            if (t == UI_TARGET_PLAYLIST_NEW)
                return rail(0);
        } else {
            if (t == UI_TARGET_PLAYLIST_ADD)
                return rail(0);
            if (t == UI_TARGET_PLAYLIST_RENAME)
                return rail(1);
            if (t == UI_TARGET_PLAYLIST_REMOVE)
                return rail(2);
            if (t == UI_TARGET_PLAYLIST_PREVIOUS_SONG)
                return (ui_rect_t){328, 6, 72, 60};
            if (t == UI_TARGET_PLAYLIST_NEXT_SONG)
                return (ui_rect_t){408, 6, 72, 60};
        }
        break;
    default:
        break;
    }
    return (ui_rect_t){0};
}

/* One geometry table drives both drawing and hit testing. */
ui_target_t ui_hit_test(ui_screen_t screen, uint16_t x, uint16_t y) {
    for (unsigned i = UI_TARGET_VIEW; i <= UI_TARGET_PLAYLIST_KEY_LAST; ++i) {
        const ui_rect_t b = ui_target_rect(screen, (ui_target_t)i);
        if (x >= b.x && y >= b.y && x < b.x + b.width && y < b.y + b.height)
            return (ui_target_t)i;
    }
    return UI_TARGET_NONE;
}

ui_rect_t ui_align_blit_rect(ui_rect_t rect, uint16_t canvas_width, uint16_t canvas_height) {
    if (rect.width <= 0 || rect.height <= 0)
        return (ui_rect_t){0, 0, 0, 0};

    int32_t x0 = rect.x;
    int32_t y0 = rect.y;
    int32_t x1 = x0 + rect.width;
    int32_t y1 = y0 + rect.height;
    if (x0 < 0)
        x0 = 0;
    if (y0 < 0)
        y0 = 0;
    if (x1 > canvas_width)
        x1 = canvas_width;
    if (y1 > canvas_height)
        y1 = canvas_height;
    if (x1 <= x0 || y1 <= y0)
        return (ui_rect_t){0, 0, 0, 0};

    y0 &= ~1;
    y1 = (y1 + 1) & ~1;
    if (y1 > canvas_height)
        y1 = canvas_height;
    x0 &= ~1;
    x1 = (x1 + 1) & ~1;
    if (x1 > canvas_width)
        x1 = canvas_width;
    return (ui_rect_t){
        (int16_t)x0,
        (int16_t)y0,
        (int16_t)(x1 - x0),
        (int16_t)(y1 - y0),
    };
}
