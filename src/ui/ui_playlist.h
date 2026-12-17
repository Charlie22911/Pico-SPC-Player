#ifndef UI_PLAYLIST_H
#define UI_PLAYLIST_H

#include "storage/playlist.h"
#include "ui_draw.h"

typedef enum {
    UI_PLAYLIST_NONE,
    UI_PLAYLIST_INDEX,
    UI_PLAYLIST_OPEN,
    UI_PLAYLIST_CREATE,
    UI_PLAYLIST_RENAME,
    UI_PLAYLIST_SAVE,
    UI_PLAYLIST_REMOVE,
    UI_PLAYLIST_PLAY,
    UI_PLAYLIST_TOGGLE,
    UI_PLAYLIST_CANCEL,
} ui_playlist_command_t;

typedef struct {
    ui_playlist_command_t command;
    uint16_t item;
    spc_track_ref_t track;
    char name[PLAYLIST_NAME_BYTES];
} ui_playlist_request_t;

typedef struct {
    ui_playlist_request_t request;
    char name[PLAYLIST_NAME_BYTES];
    uint32_t revision;
    uint16_t page;
    bool numbers;
    bool rename;
    bool adding;
    bool choosing_for_current;
    bool remove_mode;
    bool awaiting_save;
    bool awaiting_open;
    bool saving_current;
    bool volume_open;
    ui_screen_t return_from_volume;
    bool queue_current_song;
    uint8_t label_count;
    uint32_t label_revision;
    uint16_t label_page;
    playlist_label_t label_types[UI_ROWS];
    char labels[UI_ROWS][33];
    uint32_t label_epoch[UI_ROWS];
    int16_t label_offset[UI_ROWS];
    char current_path[SPC_PATH_CAPACITY];
} ui_playlist_t;

struct ui;
void ui_playlist_draw(const struct ui *ui, ui_canvas_t *canvas);
bool ui_playlist_activate(struct ui *ui, ui_target_t target);
bool ui_playlist_refresh(struct ui *ui);
bool ui_playlist_animate(struct ui *ui, uint32_t now);

#endif
