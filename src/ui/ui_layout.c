#include "ui_layout.h"

#include <stdbool.h>

const ui_rect_t UI_RECT_VIEW = {338, 0, 100, 100};
const ui_rect_t UI_RECT_HEADER_BUTTON = {338, 8, 100, 84};
const ui_rect_t UI_RECT_VOLUME = {12, 488, 136, 100};
const ui_rect_t UI_RECT_PLAY_PAUSE = {157, 488, 136, 100};
const ui_rect_t UI_RECT_RESTART = {302, 488, 136, 100};
const ui_rect_t UI_RECT_PLAYER_ARAM_MAP = {14, 126, 256, 256};
const ui_rect_t UI_RECT_PLAYER_ARAM_DATA_SCALE = {14, 388, 256, 12};

static const ui_rect_t close_rect = {338, 0, 100, 100};
static const ui_rect_t menu_rects[] = {
    {12, 128, 138, 108}, {158, 128, 138, 108},
    {12, 248, 138, 108}, {158, 248, 138, 108},
    {12, 368, 138, 108}, {158, 368, 138, 108},
    {304, 128, 134, 108}, {304, 248, 134, 108}, {304, 368, 134, 108},
};
static ui_rect_t trace_rect(unsigned index) {
    return (ui_rect_t){(int16_t)(282u + (index % 2u) * 80u),
                       (int16_t)(136u + (index / 2u) * 66u), 76, 62};
}
static const ui_rect_t volume_down_rect = {12, 180, 207, 100};
static const ui_rect_t volume_up_rect = {231, 180, 207, 100};
static const ui_rect_t voice_card_rects[4] = {
    {12, 104, 207, 128},
    {231, 104, 207, 128},
    {12, 240, 207, 128},
    {231, 240, 207, 128},
};
static const ui_rect_t subpage_rects[2] = {
    {12, 380, 207, 100},
    {231, 380, 207, 100},
};
static const ui_rect_t library_row_rects[3] = {
    {12, 148, 426, 76},
    {12, 236, 426, 76},
    {12, 324, 426, 76},
};
static const ui_rect_t library_control_rects[3] = {
    {12, 412, 132, 64},
    {153, 412, 132, 64},
    {294, 412, 144, 64},
};
static const ui_rect_t visualizer_rate_rect = {12, 196, 426, 42};

static ui_rect_t library_jump_key(unsigned index) {
    return (ui_rect_t){(int16_t)(12u + (index % 6u) * 72u),
                       (int16_t)(148u + (index / 6u) * 66u), 66, 60};
}

static bool contains(ui_rect_t rect, uint16_t x, uint16_t y) {
    return x >= (uint16_t)rect.x && y >= (uint16_t)rect.y && x < (uint16_t)(rect.x + rect.width) &&
           y < (uint16_t)(rect.y + rect.height);
}

static ui_rect_t playlist_rect(ui_screen_t screen, ui_target_t target) {
    if ((screen == UI_SCREEN_LIBRARY || screen == UI_SCREEN_TRACK) &&
        target == UI_TARGET_PLAYLISTS)
        return screen == UI_SCREEN_TRACK ? (ui_rect_t){12, 412, 426, 62}
                                        : (ui_rect_t){292, 96, 146, 48};
    if (screen == UI_SCREEN_LIBRARY && target == UI_TARGET_PLAYLIST_DONE)
        return playlist_rect(screen, UI_TARGET_PLAYLISTS);
    if (screen == UI_SCREEN_PLAYLISTS || screen == UI_SCREEN_PLAYLIST_TRACKS) {
        if (target >= UI_TARGET_PLAYLIST_ROW_1 && target <= UI_TARGET_PLAYLIST_ROW_3)
            return (ui_rect_t){12, (int16_t)(148 + (target - UI_TARGET_PLAYLIST_ROW_1) * 67),
                               426, 62};
        if (target == UI_TARGET_PLAYLIST_PREV)
            return (ui_rect_t){12, 352, 136, 57};
        if (target == UI_TARGET_PLAYLIST_NEXT)
            return (ui_rect_t){302, 352, 136, 57};
        if (screen == UI_SCREEN_PLAYLISTS && target == UI_TARGET_PLAYLIST_NEW)
            return (ui_rect_t){12, 418, 426, 62};
        if (screen == UI_SCREEN_PLAYLIST_TRACKS) {
            if (target == UI_TARGET_PLAYLIST_PREVIOUS_SONG)
                return (ui_rect_t){154, 352, 68, 57};
            if (target == UI_TARGET_PLAYLIST_NEXT_SONG)
                return (ui_rect_t){228, 352, 68, 57};
            if (target == UI_TARGET_PLAYLIST_ADD)
                return (ui_rect_t){12, 418, 136, 62};
            if (target == UI_TARGET_PLAYLIST_RENAME)
                return (ui_rect_t){157, 418, 136, 62};
            if (target == UI_TARGET_PLAYLIST_REMOVE)
                return (ui_rect_t){302, 418, 136, 62};
        }
    }
    if (screen == UI_SCREEN_PLAYLIST_NAME) {
        if (target == UI_TARGET_PLAYLIST_SAVE)
            return (ui_rect_t){302, 418, 136, 62};
        if (target == UI_TARGET_PLAYLIST_NEW)
            return (ui_rect_t){12, 418, 136, 62};
        if (target == UI_TARGET_PLAYLIST_CLEAR_NAME)
            return (ui_rect_t){157, 418, 136, 62};
        if (target >= UI_TARGET_PLAYLIST_KEY_FIRST && target <= UI_TARGET_PLAYLIST_KEY_LAST) {
            const unsigned index = (unsigned)target - UI_TARGET_PLAYLIST_KEY_FIRST;
            return (ui_rect_t){(int16_t)(12u + (index % 7u) * 61u),
                               (int16_t)(174u + (index / 7u) * 60u), 60, 56};
        }
    }
    return (ui_rect_t){0};
}

ui_rect_t ui_target_rect(ui_screen_t screen, ui_target_t target) {
    if (target >= UI_TARGET_PLAYLISTS)
        return playlist_rect(screen, target);
    if (target == UI_TARGET_VIEW && screen == UI_SCREEN_PLAYER) {
        return UI_RECT_HEADER_BUTTON;
    }
    if (target == UI_TARGET_CLOSE && screen != UI_SCREEN_PLAYER) {
        return UI_RECT_HEADER_BUTTON;
    }
    if (target == UI_TARGET_VOLUME)
        return UI_RECT_VOLUME;
    if (target == UI_TARGET_PLAY_PAUSE)
        return UI_RECT_PLAY_PAUSE;
    if (target == UI_TARGET_RESTART)
        return UI_RECT_RESTART;
    if (screen == UI_SCREEN_VOLUME && target == UI_TARGET_VOLUME_DOWN) {
        return volume_down_rect;
    }
    if (screen == UI_SCREEN_VOLUME && target == UI_TARGET_VOLUME_UP) {
        return volume_up_rect;
    }
    if (screen == UI_SCREEN_VOICE_MAP && target >= UI_TARGET_TRACE_1 && target <= UI_TARGET_TRACE_8)
        return trace_rect((unsigned)target - UI_TARGET_TRACE_1);
    if (screen == UI_SCREEN_VIEW_MENU && target >= UI_TARGET_ARAM && target <= UI_TARGET_SPECTRUM) {
        return menu_rects[target - UI_TARGET_ARAM];
    }
    if (screen == UI_SCREEN_VOICES && target >= UI_TARGET_VOICE_CARD_1 &&
        target <= UI_TARGET_VOICE_CARD_4) {
        return voice_card_rects[target - UI_TARGET_VOICE_CARD_1];
    }
    if (screen == UI_SCREEN_VOICES && target >= UI_TARGET_VOICE_BANK_1_4 &&
        target <= UI_TARGET_VOICE_BANK_5_8) {
        return subpage_rects[target - UI_TARGET_VOICE_BANK_1_4];
    }
    if (screen == UI_SCREEN_DSP && target >= UI_TARGET_DSP_MIX &&
        target <= UI_TARGET_DSP_REGISTERS) {
        return subpage_rects[target - UI_TARGET_DSP_MIX];
    }
    if (screen == UI_SCREEN_LIBRARY && target >= UI_TARGET_LIBRARY_ROW_1 &&
        target <= UI_TARGET_LIBRARY_ROW_3) {
        return library_row_rects[target - UI_TARGET_LIBRARY_ROW_1];
    }
    if (screen == UI_SCREEN_LIBRARY && target >= UI_TARGET_LIBRARY_BACK &&
        target <= UI_TARGET_LIBRARY_NEXT) {
        return library_control_rects[target - UI_TARGET_LIBRARY_BACK];
    }
    if (screen == UI_SCREEN_LIBRARY_JUMP && target >= UI_TARGET_LIBRARY_JUMP_FIRST &&
        target <= UI_TARGET_LIBRARY_JUMP_LAST)
        return library_jump_key((unsigned)target - UI_TARGET_LIBRARY_JUMP_FIRST);
    if (screen == UI_SCREEN_SETTINGS && target == UI_TARGET_VISUALIZER_RATE)
        return visualizer_rate_rect;
    if (screen == UI_SCREEN_PLAYER && target == UI_TARGET_ARAM_MAP)
        return UI_RECT_PLAYER_ARAM_MAP;
    if (screen == UI_SCREEN_ARAM && target == UI_TARGET_ARAM_MAP)
        return (ui_rect_t){14, 126, 422, 310};
    return (ui_rect_t){0, 0, 0, 0};
}

ui_target_t ui_hit_test(ui_screen_t screen, uint16_t x, uint16_t y) {
    if (screen == UI_SCREEN_PLAYER && contains(UI_RECT_VIEW, x, y)) {
        return UI_TARGET_VIEW;
    }
    if (screen != UI_SCREEN_PLAYER && contains(close_rect, x, y)) {
        return UI_TARGET_CLOSE;
    }
    if (contains(UI_RECT_VOLUME, x, y))
        return UI_TARGET_VOLUME;
    if (contains(UI_RECT_PLAY_PAUSE, x, y))
        return UI_TARGET_PLAY_PAUSE;
    if (contains(UI_RECT_RESTART, x, y))
        return UI_TARGET_RESTART;

    if ((screen == UI_SCREEN_LIBRARY || screen == UI_SCREEN_TRACK) &&
        contains(playlist_rect(screen, UI_TARGET_PLAYLISTS), x, y))
        return UI_TARGET_PLAYLISTS;
    if (screen >= UI_SCREEN_PLAYLISTS && screen <= UI_SCREEN_PLAYLIST_NAME) {
        for (unsigned target = UI_TARGET_PLAYLIST_ROW_1; target <= UI_TARGET_PLAYLIST_KEY_LAST;
             ++target) {
            if (contains(playlist_rect(screen, (ui_target_t)target), x, y))
                return (ui_target_t)target;
        }
    }
    if (screen == UI_SCREEN_VOLUME) {
        if (contains(volume_down_rect, x, y))
            return UI_TARGET_VOLUME_DOWN;
        if (contains(volume_up_rect, x, y))
            return UI_TARGET_VOLUME_UP;
    }
    if (screen == UI_SCREEN_VIEW_MENU) {
        for (uint32_t i = 0; i < sizeof(menu_rects) / sizeof(menu_rects[0]); ++i) {
            if (contains(menu_rects[i], x, y)) {
                return (ui_target_t)(UI_TARGET_ARAM + i);
            }
        }
    }
    if (screen == UI_SCREEN_VOICE_MAP) {
        for (unsigned i = 0u; i < 8u; ++i)
            if (contains(trace_rect(i), x, y))
                return (ui_target_t)(UI_TARGET_TRACE_1 + i);
    }
    if (screen == UI_SCREEN_VOICES) {
        for (uint32_t i = 0u; i < 4u; ++i) {
            if (contains(voice_card_rects[i], x, y)) {
                return (ui_target_t)(UI_TARGET_VOICE_CARD_1 + i);
            }
        }
        if (contains(subpage_rects[0], x, y))
            return UI_TARGET_VOICE_BANK_1_4;
        if (contains(subpage_rects[1], x, y))
            return UI_TARGET_VOICE_BANK_5_8;
    }
    if (screen == UI_SCREEN_DSP) {
        if (contains(subpage_rects[0], x, y))
            return UI_TARGET_DSP_MIX;
        if (contains(subpage_rects[1], x, y))
            return UI_TARGET_DSP_REGISTERS;
    }
    if (screen == UI_SCREEN_LIBRARY) {
        for (uint32_t i = 0u; i < 3u; ++i) {
            if (contains(library_row_rects[i], x, y)) {
                return (ui_target_t)(UI_TARGET_LIBRARY_ROW_1 + i);
            }
        }
        for (uint32_t i = 0u; i < 3u; ++i) {
            if (contains(library_control_rects[i], x, y)) {
                return (ui_target_t)(UI_TARGET_LIBRARY_BACK + i);
            }
        }
    }
    if (screen == UI_SCREEN_LIBRARY_JUMP) {
        for (unsigned i = 0; i <= 26u; ++i) {
            if (contains(library_jump_key(i), x, y))
                return (ui_target_t)(UI_TARGET_LIBRARY_JUMP_FIRST + i);
        }
    }
    if (screen == UI_SCREEN_SETTINGS && contains(visualizer_rate_rect, x, y))
        return UI_TARGET_VISUALIZER_RATE;
    if (screen == UI_SCREEN_PLAYER && contains(UI_RECT_PLAYER_ARAM_MAP, x, y))
        return UI_TARGET_ARAM_MAP;
    if (screen == UI_SCREEN_ARAM && contains((ui_rect_t){14, 126, 422, 310}, x, y))
        return UI_TARGET_ARAM_MAP;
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
