#include "ui_playlist.h"

#include <stdio.h>
#include <string.h>

#include "ui.h"
#include "ui_marquee.h"

#define ROWS UI_ROWS

static const char letters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
static const char symbols[] = "1234567890-_.!()+&'@#%=$,:;";

static void button(const ui_t *ui, ui_canvas_t *canvas, ui_target_t target, const char *label,
                   uint8_t scale, bool selected) {
    const ui_rect_t rect = ui_target_rect(ui->screen, target);
    ui_draw_button_scaled(canvas, rect, label, selected, ui->pressed_target == target, scale);
}

static uint16_t list_count(const playlist_view_t *view) {
    uint16_t count = 0u;
    for (unsigned i = 0u; i < PLAYLIST_LIMIT; ++i)
        if (view->index[i].occupied)
            ++count;
    return count;
}

static uint8_t playlist_id_at(const playlist_view_t *view, uint16_t index) {
    for (uint8_t id = 1u; id <= PLAYLIST_LIMIT; ++id) {
        if (view->index[id - 1u].occupied && index-- == 0u)
            return id;
    }
    return 0u;
}

static void message(const ui_t *ui, ui_canvas_t *canvas, const char *fallback) {
    const char *text = ui->model.playlist->message;
    if (text == NULL)
        text = fallback;
    if (text != NULL)
        ui_draw_text_clipped(canvas, (ui_rect_t){12, 46, 466, 16}, text, 2u, UI_COLOR_ACCENT);
}

static void row_button(const ui_t *ui, ui_canvas_t *canvas, unsigned row, const char *name,
                       bool selected) {
    const ui_target_t target = (ui_target_t)(UI_TARGET_PLAYLIST_ROW_1 + row);
    const ui_rect_t rect = ui_target_rect(ui->screen, target);
    const bool pressed = target == ui->pressed_target;
    ui_draw_fill(canvas, rect, pressed ? UI_COLOR_ACCENT : UI_COLOR_PANEL);
    if (selected)
        ui_draw_fill(canvas, (ui_rect_t){rect.x, rect.y, 5, rect.height}, UI_COLOR_ACCENT);
    const ui_rect_t text = {(int16_t)(rect.x + 12), (int16_t)(rect.y + 26),
                            (int16_t)(rect.width - 24), 14};
    const int16_t offset =
        ui->screen == UI_SCREEN_PLAYLIST_TRACKS ? ui->playlists.label_offset[row] : 0;
    ui_draw_text_marquee(canvas, text, name, 2u, pressed ? UI_COLOR_BACKGROUND : UI_COLOR_TEXT,
                         offset);
}

static const char *track_label(const ui_playlist_t *state, const playlist_view_t *view,
                               unsigned row, unsigned item, char *missing, size_t bytes) {
    const char *name = strrchr(view->tracks[item].path, '/') + 1;
    if (state->label_revision == view->content_revision && state->label_page == state->page &&
        row < state->label_count) {
        if (state->label_types[row] == PLAYLIST_LABEL_TITLE)
            return state->labels[row];
        if (state->label_types[row] == PLAYLIST_LABEL_MISSING) {
            (void)snprintf(missing, bytes, "MISSING %s", name);
            return missing;
        }
    }
    return name;
}

bool ui_playlist_animate(ui_t *ui, uint32_t now) {
    const playlist_view_t *view = ui->model.playlist;
    ui_playlist_t *state = &ui->playlists;
    if (ui->screen != UI_SCREEN_PLAYLIST_TRACKS || view == NULL || !view->opened ||
        view->state != PLAYLIST_IDLE)
        return false;
    bool changed = false;
    for (unsigned row = 0u; row < state->label_count; ++row) {
        const unsigned index = state->page * ROWS + row;
        if (index >= view->saved_count)
            break;
        char missing[SPC_LFN_CAPACITY + 9u];
        const char *name = track_label(state, view, row, index, missing, sizeof(missing));
        const ui_rect_t rect =
            ui_target_rect(ui->screen, (ui_target_t)(UI_TARGET_PLAYLIST_ROW_1 + row));
        const int16_t offset = ui_marquee_offset(
            ui_text_width(name, 2u), (uint16_t)(rect.width - 24), now - state->label_epoch[row]);
        changed |= offset != state->label_offset[row];
        state->label_offset[row] = offset;
    }
    return changed;
}

static void draw_selection(const ui_t *ui, ui_canvas_t *canvas) {
    const playlist_view_t *view = ui->model.playlist;
    char label[20];
    (void)snprintf(label, sizeof(label), "DONE %u", (unsigned)(view->count - view->saved_count));
    button(ui, canvas, UI_TARGET_PLAYLISTS, label, 2u, true);

    const spc_library_catalog_t *catalog = ui->model.library.catalog;
    if (!ui->library.tracks_visible || catalog == NULL ||
        catalog->open_folder >= catalog->folder_count ||
        ui->model.library.state == UI_LIBRARY_LOADING)
        return;
    for (uint16_t row = 0u; row < ROWS; ++row) {
        const unsigned index = ui->library.page * ROWS + row;
        if (index >= catalog->track_count)
            break;
        char path[SPC_PATH_CAPACITY];
        const int length =
            snprintf(path, sizeof(path), "%s/%s/%s", ui->model.library_root,
                     catalog->folders[catalog->open_folder].name, catalog->tracks[index].filename);
        if (length <= 0 || (size_t)length >= sizeof(path))
            continue;
        bool selected = false;
        for (uint16_t i = 0u; i < view->count && !selected; ++i)
            selected = strcmp(view->tracks[i].path, path) == 0;
        if (!selected)
            continue;
        const ui_rect_t rect =
            ui_target_rect(UI_SCREEN_LIBRARY, (ui_target_t)(UI_TARGET_LIBRARY_ROW_1 + row));
        ui_draw_fill(canvas, (ui_rect_t){rect.x, rect.y, 6, rect.height}, UI_COLOR_ACCENT);
    }
}

void ui_playlist_draw(const ui_t *ui, ui_canvas_t *canvas) {
    const playlist_view_t *view = ui->model.playlist;
    const ui_playlist_t *state = &ui->playlists;
    if (view == NULL)
        return;
    if (view->state != PLAYLIST_IDLE &&
        (ui->screen >= UI_SCREEN_PLAYLISTS || (ui->screen == UI_SCREEN_LIBRARY && state->adding))) {
        ui_draw_centered(canvas, (ui_rect_t){12, 128, 576, 56},
                         view->message ? view->message : "PLEASE WAIT", 3, UI_COLOR_TEXT);
        ui_draw_fill(canvas, (ui_rect_t){60, 210, 480, 16}, UI_COLOR_INACTIVE);
        ui_draw_fill(canvas, (ui_rect_t){60, 210, (int16_t)(480u * view->progress / 100u), 16},
                     UI_COLOR_ACCENT);
        return;
    }
    if (ui->screen == UI_SCREEN_LIBRARY) {
        if (state->adding) {
            draw_selection(ui, canvas);
            if (view->message != NULL && ui->model.library.error == NULL)
                ui_draw_text_clipped(canvas, (ui_rect_t){192, 46, 288, 16}, view->message, 2u,
                                     UI_COLOR_ACCENT);
        } else if (ui->model.playlists_available) {
            button(ui, canvas, UI_TARGET_PLAYLISTS, "PLAYLISTS", 2u, false);
        }
        return;
    }
    if (ui->screen == UI_SCREEN_TRACK && ui->model.playlists_available &&
        ui->model.current_sd_path != NULL) {
        button(ui, canvas, UI_TARGET_PLAYLISTS, "ADD TO LIST", 2u, false);
        return;
    }
    if (ui->screen == UI_SCREEN_PLAYLIST_NAME) {
        ui_draw_text(canvas, 12, 12, state->rename ? "RENAME PLAYLIST" : "NEW PLAYLIST", 2u,
                     UI_COLOR_TEXT);
        ui_draw_text(canvas, 12, 46, state->name, 2u, UI_COLOR_ACCENT);
        if (view->message != NULL)
            ui_draw_text_clipped(canvas, (ui_rect_t){212, 12, 266, 16}, view->message, 2,
                                 UI_COLOR_SECONDARY);
        for (unsigned key = 0u; key < 28u; ++key) {
            char label[2] = {'\0', '\0'};
            const char *text = label;
            if (key < 26u)
                label[0] = state->numbers ? symbols[key] : letters[key];
            else if (key == 26u)
                text = "SP";
            else
                text = "<";
            button(ui, canvas, (ui_target_t)(UI_TARGET_PLAYLIST_KEY_FIRST + key), text, 3u, false);
        }
        /* The lower button row holds the mode switch and the confirmation. */
        button(ui, canvas, UI_TARGET_PLAYLIST_SAVE, "SAVE", 3u, false);
        button(ui, canvas, UI_TARGET_PLAYLIST_NEW, state->numbers ? "ABC" : "123", 3u, false);
        button(ui, canvas, UI_TARGET_PLAYLIST_CLEAR_NAME, "CLEAR", 3u, false);
        return;
    }
    if (ui->screen != UI_SCREEN_PLAYLISTS && ui->screen != UI_SCREEN_PLAYLIST_TRACKS)
        return;
    const bool index = ui->screen == UI_SCREEN_PLAYLISTS;
    const bool busy = view->state != PLAYLIST_IDLE;
    const char *heading = index ? (state->choosing_for_current ? "ADD TO PLAYLIST" : "PLAYLISTS")
                                : (view->opened ? view->index[view->id - 1u].name : "PLAYLIST");
    ui_draw_text_clipped(canvas, (ui_rect_t){12, 12, 306, 20}, heading, 2u, UI_COLOR_TEXT);
    if (state->remove_mode && !busy)
        ui_draw_text(canvas, 12, 46, "TAP A SONG TO REMOVE", 2u, UI_COLOR_ACCENT);
    else
        message(ui, canvas,
                !index && view->saved_count == 0u && view->opened ? "EMPTY PLAYLIST" : NULL);
    if (busy)
        return;
    const uint16_t count = index ? list_count(view) : view->saved_count;
    const uint16_t first = (uint16_t)(state->page * ROWS);
    for (unsigned row = 0u; row < ROWS && (unsigned)first + row < count; ++row) {
        const uint16_t item = (uint16_t)(first + row);
        if (index) {
            const uint8_t id = playlist_id_at(view, item);
            row_button(ui, canvas, row, view->index[id - 1u].name, false);
        } else {
            char missing[SPC_LFN_CAPACITY + 9u];
            const char *name = track_label(state, view, row, item, missing, sizeof(missing));
            row_button(ui, canvas, row, name, item == view->cursor);
        }
    }
    if (state->page != 0u)
        button(ui, canvas, UI_TARGET_PLAYLIST_PREV, "PREV", 2u, false);
    if ((unsigned)first + ROWS < count)
        button(ui, canvas, UI_TARGET_PLAYLIST_NEXT, "NEXT", 2u, false);
    if (index && view->indexed) {
        button(ui, canvas, UI_TARGET_PLAYLIST_NEW, "NEW LIST", 2u, false);
    } else if (!index && view->opened) {
        if (count != 0u) {
            button(ui, canvas, UI_TARGET_PLAYLIST_PREVIOUS_SONG, "|<", 2u, false);
            button(ui, canvas, UI_TARGET_PLAYLIST_NEXT_SONG, ">|", 2u, false);
        }
        button(ui, canvas, UI_TARGET_PLAYLIST_ADD, "ADD SONGS", 2u, false);
        button(ui, canvas, UI_TARGET_PLAYLIST_RENAME, "RENAME", 2u, false);
        button(ui, canvas, UI_TARGET_PLAYLIST_REMOVE, state->remove_mode ? "CANCEL" : "REMOVE", 2u,
               state->remove_mode);
    }
}

static bool request(ui_playlist_t *state, ui_playlist_command_t command, uint16_t item) {
    if (state->request.command != UI_PLAYLIST_NONE)
        return false;
    state->request.command = command;
    state->request.item = item;
    return true;
}

static void begin_name(ui_t *ui, bool rename) {
    ui_playlist_t *state = &ui->playlists;
    const playlist_view_t *view = ui->model.playlist;
    state->numbers = false;
    state->rename = rename;
    if (rename) {
        strcpy(state->name, view->index[view->id - 1u].name);
    } else {
        unsigned number = 1u;
        while (number <= PLAYLIST_LIMIT && view->index[number - 1u].occupied)
            ++number;
        (void)snprintf(state->name, sizeof(state->name), "PLAYLIST %u", number);
    }
    ui->screen = UI_SCREEN_PLAYLIST_NAME;
}

bool ui_playlist_activate(ui_t *ui, ui_target_t target) {
    ui_playlist_t *state = &ui->playlists;
    const playlist_view_t *view = ui->model.playlist;
    if (view == NULL || view->state != PLAYLIST_IDLE || state->request.command != UI_PLAYLIST_NONE)
        return false;
    if (target == UI_TARGET_CLOSE) {
        if (ui->screen == UI_SCREEN_PLAYLIST_NAME)
            ui->screen = state->rename ? UI_SCREEN_PLAYLIST_TRACKS : UI_SCREEN_PLAYLISTS;
        else if (state->adding) {
            (void)request(state, UI_PLAYLIST_CANCEL, 0u);
            state->adding = false;
            ui->screen = UI_SCREEN_PLAYLIST_TRACKS;
        } else if (ui->screen == UI_SCREEN_PLAYLIST_TRACKS) {
            ui->screen = UI_SCREEN_PLAYLISTS;
            state->page = 0u;
        } else {
            ui->screen = state->choosing_for_current ? UI_SCREEN_TRACK : UI_SCREEN_LIBRARY;
            state->choosing_for_current = false;
        }
        state->remove_mode = false;
        return true;
    }
    if (ui->screen == UI_SCREEN_PLAYLIST_NAME) {
        if (target == UI_TARGET_PLAYLIST_CLEAR_NAME) {
            state->name[0] = '\0';
            return true;
        }
        if (target == UI_TARGET_PLAYLIST_NEW) {
            state->numbers = !state->numbers;
            return true;
        }
        if (target == UI_TARGET_PLAYLIST_SAVE) {
            strcpy(state->request.name, state->name);
            state->awaiting_save = true;
            return request(state, state->rename ? UI_PLAYLIST_RENAME : UI_PLAYLIST_CREATE, 0u);
        }
        if (target < UI_TARGET_PLAYLIST_KEY_FIRST || target > UI_TARGET_PLAYLIST_KEY_LAST)
            return false;
        const unsigned key = (unsigned)target - UI_TARGET_PLAYLIST_KEY_FIRST;
        size_t length = strlen(state->name);
        if (key == 27u) {
            if (length != 0u)
                state->name[length - 1u] = '\0';
        } else if (length + 1u < sizeof(state->name)) {
            state->name[length] = key == 26u ? ' ' : state->numbers ? symbols[key] : letters[key];
            state->name[length + 1u] = '\0';
        }
        return true;
    }
    if (target == UI_TARGET_PLAYLISTS) {
        if (state->adding && ui->screen == UI_SCREEN_LIBRARY) {
            if (view->count == view->saved_count) {
                state->adding = false;
                ui->screen = UI_SCREEN_PLAYLIST_TRACKS;
                return true;
            }
            state->awaiting_save = true;
            return request(state, UI_PLAYLIST_SAVE, 0u);
        }
        if (!ui->model.playlists_available ||
            (ui->screen == UI_SCREEN_TRACK && ui->model.current_sd_path == NULL))
            return false;
        state->choosing_for_current = ui->screen == UI_SCREEN_TRACK;
        if (state->choosing_for_current)
            strcpy(state->current_path, ui->model.current_sd_path);
        state->page = 0u;
        state->remove_mode = false;
        ui->screen = UI_SCREEN_PLAYLISTS;
        return request(state, UI_PLAYLIST_INDEX, 0u);
    }
    const bool index = ui->screen == UI_SCREEN_PLAYLISTS;
    const uint16_t count = index ? list_count(view) : view->saved_count;
    if (index && !view->indexed)
        return false;
    if (target == UI_TARGET_PLAYLIST_NEW && index) {
        begin_name(ui, false);
        return true;
    }
    if (target == UI_TARGET_PLAYLIST_PREV || target == UI_TARGET_PLAYLIST_NEXT) {
        if (target == UI_TARGET_PLAYLIST_PREV && state->page != 0u)
            --state->page;
        else if (target == UI_TARGET_PLAYLIST_NEXT && (state->page + 1u) * ROWS < count)
            ++state->page;
        else
            return false;
        return true;
    }
    if (target >= UI_TARGET_PLAYLIST_ROW_1 && target <= UI_TARGET_PLAYLIST_ROW_4) {
        const uint16_t row = (uint16_t)(state->page * ROWS + target - UI_TARGET_PLAYLIST_ROW_1);
        if (row >= count)
            return false;
        if (index) {
            state->awaiting_open = true;
            return request(state, UI_PLAYLIST_OPEN, playlist_id_at(view, row));
        }
        return request(state, state->remove_mode ? UI_PLAYLIST_REMOVE : UI_PLAYLIST_PLAY, row);
    }
    if (index || !view->opened)
        return false;
    switch (target) {
    case UI_TARGET_PLAYLIST_ADD:
        state->adding = true;
        state->remove_mode = false;
        ui->screen = UI_SCREEN_LIBRARY;
        return true;
    case UI_TARGET_PLAYLIST_RENAME:
        begin_name(ui, true);
        return true;
    case UI_TARGET_PLAYLIST_REMOVE:
        state->remove_mode = !state->remove_mode;
        return true;
    case UI_TARGET_PLAYLIST_PREVIOUS_SONG:
        if (view->cursor == PLAYLIST_NO_TRACK || view->cursor == 0u)
            return false;
        return request(state, UI_PLAYLIST_PLAY, (uint16_t)(view->cursor - 1u));
    case UI_TARGET_PLAYLIST_NEXT_SONG: {
        const uint16_t row = view->cursor == PLAYLIST_NO_TRACK ? 0u : (uint16_t)(view->cursor + 1u);
        return row < count && request(state, UI_PLAYLIST_PLAY, row);
    }
    default:
        return false;
    }
}

/* Called after storage work. Busy states leave the current screen in place
 * until the write or load has actually finished. */
bool ui_playlist_refresh(ui_t *ui) {
    ui_playlist_t *state = &ui->playlists;
    const playlist_view_t *view = ui->model.playlist;
    if (view == NULL || state->revision == view->revision)
        return false;
    state->revision = view->revision;
    /* Playback can update the cursor while a request waits for the card.
     * Only a dispatched request can have completed. */
    if (view->state != PLAYLIST_IDLE || state->request.command != UI_PLAYLIST_NONE)
        return true;
    if (state->awaiting_open) {
        state->awaiting_open = false;
        if (view->opened) {
            state->page = 0u;
            ui->screen = UI_SCREEN_PLAYLIST_TRACKS;
            if (state->choosing_for_current)
                state->queue_current_song = true;
        }
    }
    if (state->awaiting_save) {
        state->awaiting_save = false;
        if (view->opened &&
            (state->adding ? view->count == view->saved_count
                           : view->message != NULL && strcmp(view->message, "SAVED") == 0)) {
            state->adding = false;
            state->page = 0u;
            ui->screen = UI_SCREEN_PLAYLIST_TRACKS;
            if (state->choosing_for_current)
                state->queue_current_song = true;
        }
    }
    if (state->remove_mode && view->message != NULL) {
        const bool saved = strcmp(view->message, "SAVED") == 0;
        state->remove_mode = false;
        if (saved && state->page != 0u && state->page * ROWS >= view->saved_count)
            --state->page;
    }
    if (state->saving_current) {
        state->saving_current = false;
        if (view->count == view->saved_count) {
            state->choosing_for_current = false;
            ui->screen = UI_SCREEN_TRACK;
        } else {
            /* Keep the selected track pending. The same save action can retry. */
            state->adding = true;
            ui->screen = UI_SCREEN_LIBRARY;
        }
    }
    return true;
}
