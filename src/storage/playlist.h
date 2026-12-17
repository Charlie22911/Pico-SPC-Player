#ifndef STORAGE_PLAYLIST_H
#define STORAGE_PLAYLIST_H

#include "spc_catalog.h"

#define PLAYLIST_LIMIT 32u
#define PLAYLIST_TRACK_LIMIT 256u
#define PLAYLIST_SRAM_TRACK_LIMIT 24u
#define PLAYLIST_NAME_BYTES 25u
#define PLAYLIST_NO_TRACK UINT16_MAX

typedef struct {
    char path[SPC_PATH_CAPACITY];
} playlist_track_t;

typedef struct {
    char name[PLAYLIST_NAME_BYTES];
    uint32_t revision;
    uint16_t count;
    uint8_t slot;
    bool occupied;
} playlist_info_t;

typedef enum {
    PLAYLIST_IDLE,
    PLAYLIST_INDEXING,
    PLAYLIST_OPENING,
    PLAYLIST_SAVING,
} playlist_state_t;

typedef struct {
    playlist_info_t index[PLAYLIST_LIMIT];
    playlist_track_t *tracks;
    const char *message;
    uint32_t revision;
    uint16_t count;
    uint32_t content_revision;
    uint8_t progress;
    uint16_t saved_count;
    uint16_t capacity;
    uint16_t cursor;
    uint8_t id; /* One-based file ID. Zero means no playlist is open. */
    playlist_state_t state;
    bool indexed;
    bool opened;
} playlist_view_t;

typedef enum {
    PLAYLIST_LABEL_FILENAME,
    PLAYLIST_LABEL_TITLE,
    PLAYLIST_LABEL_MISSING,
} playlist_label_t;

/* Storage and playlist UI are both owned by Core 1. */
void playlist_init(playlist_track_t *tracks, uint16_t capacity);
const playlist_view_t *playlist_view(void);
bool playlist_index(void);
bool playlist_open(uint8_t id);
bool playlist_create(const char *name);
bool playlist_rename(const char *name);
bool playlist_save_additions(void);
bool playlist_remove(uint16_t row);
bool playlist_toggle(const char *path);
void playlist_set_cursor(uint8_t id, uint16_t row);
void playlist_report(const char *message);
void playlist_cancel_additions(void);
void playlist_poll(void);
bool playlist_valid_path(const char *path);
playlist_label_t playlist_read_label(const char *path, char title[33]);

#endif
