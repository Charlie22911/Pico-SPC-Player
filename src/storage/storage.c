#include "storage.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "board/psram.h"
#include "sd_card.h"

#define STORAGE_LOAD_CHUNK_BYTES 1024u

_Static_assert(SPC_LFN_CAPACITY == FF_MAX_LFN + 1u, "catalog names must match FatFs LFN capacity");
_Static_assert(FF_USE_LFN == 3 && !FF_FS_REENTRANT && FF_VOLUMES == 1 && !FF_USE_MKFS,
               "The FatFs workspace serves one volume on Core 1");

/* FatFs requests its UTF-16 name buffer and exFAT entry block together. */
#define FATFS_NAME_WORKSPACE_BYTES ((FF_MAX_LFN + 1u) * 2u + (FF_MAX_LFN + 44u) / 15u * 32u)

typedef struct {
    FATFS filesystem;
    spc_library_catalog_t catalog;
    WCHAR name_workspace[FATFS_NAME_WORKSPACE_BYTES / sizeof(WCHAR)];
} storage_buffers_t;

typedef struct {
    storage_buffers_t buffers;
    spc_folder_entry_t folders[SPC_PSRAM_FOLDER_CAPACITY];
    spc_track_entry_t tracks[SPC_PSRAM_TRACK_CAPACITY];
    playlist_track_t playlist[PLAYLIST_TRACK_LIMIT];
} storage_psram_t;

typedef struct {
    storage_buffers_t buffers;
    spc_folder_entry_t folders[SPC_FOLDER_CAPACITY];
    playlist_track_t playlist[PLAYLIST_SRAM_TRACK_LIMIT];
    spc_track_entry_t tracks[];
} storage_sram_t;

/* Core 1 owns these buffers after startup. The SPC load mailbox stays in SRAM. */
static storage_buffers_t *storage_buffers;
static bool name_workspace_in_use;

void *ff_memalloc(UINT bytes) {
    if (storage_buffers == NULL || name_workspace_in_use ||
        bytes > sizeof(storage_buffers->name_workspace))
        return NULL;
    name_workspace_in_use = true;
    return storage_buffers->name_workspace;
}

void ff_memfree(void *block) {
    if (storage_buffers != NULL && block == storage_buffers->name_workspace)
        name_workspace_in_use = false;
}

static uint32_t bounded_file_size(FSIZE_t size) {
    return size > UINT32_MAX ? UINT32_MAX : (uint32_t)size;
}

static bool ignored_name(const char *name) {
    return name == NULL || name[0] == '\0' || name[0] == '.';
}

static bool is_playlist_directory(const char *name) {
    static const char path[] = "playlists";
    for (size_t i = 0u; i < sizeof(path); ++i) {
        const char c = name[i];
        if ((c >= 'A' && c <= 'Z' ? c + 'a' - 'A' : c) != path[i])
            return false;
    }
    return true;
}

static bool visible_job_state(storage_job_state_t state) {
    return state == STORAGE_JOB_VISIBLE_TITLE_OPEN || state == STORAGE_JOB_VISIBLE_TITLE_READ ||
           state == STORAGE_JOB_VISIBLE_TITLE_PUBLISH;
}

static void cancel_visible_job(storage_t *storage) {
    if (!visible_job_state(storage->job.state))
        return;
    storage_job_close(&storage->job);
    storage->job.state = STORAGE_JOB_IDLE;
    /* A playback load preempts metadata; resume this row afterwards. */
}

static void set_error(storage_t *storage, storage_state_t state, const char *message,
                      FRESULT result) {
    storage_job_close(&storage->job);
    if (atomic_load_explicit(&storage->mailbox.state, memory_order_acquire) ==
        STORAGE_MAILBOX_WRITING) {
        storage_mailbox_cancel_write(&storage->mailbox);
    }
    storage->job.state = STORAGE_JOB_IDLE;
    storage->job.result = result;
    storage->state = state;
    storage->error = message;
}

static bool make_path(char *path, const char *root, const char *folder, const char *filename) {
    const size_t root_length = strlen(root);
    const size_t folder_length = strlen(folder);
    const size_t filename_length = filename == NULL ? 0u : strlen(filename);
    const size_t length =
        root_length + 1u + folder_length + (filename == NULL ? 0u : 1u + filename_length);
    if (length + 1u > SPC_PATH_CAPACITY)
        return false;
    memcpy(path, root, root_length);
    path[root_length] = '/';
    memcpy(path + root_length + 1u, folder, folder_length);
    if (filename != NULL) {
        path[root_length + 1u + folder_length] = '/';
        memcpy(path + root_length + 2u + folder_length, filename, filename_length);
    }
    path[length] = '\0';
    return true;
}

static void finish_root_scan(storage_t *storage) {
    storage_job_close(&storage->job);
    spc_library_sort_folders(storage->catalog);
    storage->job.state = STORAGE_JOB_IDLE;
    printf("STORAGE games=%u limit=%u%s\n", (unsigned)storage->catalog->folder_count,
           (unsigned)storage->catalog->folder_capacity,
           storage->catalog->folder_overflow ? " (full)" : "");
    storage->state =
        storage->catalog->folder_count == 0u ? STORAGE_STATE_EMPTY : STORAGE_STATE_READY;
    storage->error = storage->catalog->folder_overflow      ? "FOLDER LIMIT REACHED"
                     : storage->catalog->folder_count == 0u ? "NO GAME FOLDERS"
                                                            : NULL;
}

static void finish_folder_scan(storage_t *storage) {
    storage_job_close(&storage->job);
    spc_library_sort_tracks(storage->catalog);
    storage->job.state = STORAGE_JOB_IDLE;
    storage->state =
        storage->catalog->track_count == 0u ? STORAGE_STATE_EMPTY : STORAGE_STATE_READY;
    storage->error = storage->catalog->track_overflow      ? "TRACK LIMIT REACHED"
                     : storage->catalog->track_count == 0u ? "NO SPC FILES"
                                                           : NULL;
}

void storage_init(storage_t *storage, size_t psram_capacity) {
    if (storage == NULL)
        return;
    memset(storage, 0, sizeof(*storage));
    storage_mailbox_init(&storage->mailbox);
    storage_job_init(&storage->job);
    storage->state = STORAGE_STATE_BOOTING;

    const bool use_psram = psram_capacity >= sizeof(storage_psram_t);
    uint16_t track_capacity = SPC_TRACK_CAPACITY;
    size_t bytes = use_psram ? sizeof(storage_psram_t)
                            : sizeof(storage_sram_t) + track_capacity * sizeof(spc_track_entry_t);
    /* Reserve the start of validated PSRAM for the filesystem and catalog. */
    void *memory = use_psram ? BOARD_PSRAM_BASE : malloc(bytes);
    if (!use_psram && memory == NULL) {
        /* Allow the catalog to fit when more SRAM is occupied by hot code. */
        track_capacity = SPC_TRACK_CAPACITY / 2u;
        bytes = sizeof(storage_sram_t) + track_capacity * sizeof(spc_track_entry_t);
        memory = malloc(bytes);
    }
    if (memory == NULL) {
        playlist_init(NULL, 0u);
        printf("STORAGE workspace allocation failed (%u bytes)\n", (unsigned)bytes);
        return;
    }
    printf("STORAGE workspace=%s size=%u bytes\n", use_psram ? "PSRAM" : "SRAM", (unsigned)bytes);
    if (use_psram) {
        storage_psram_t *workspace = memory;
        storage->visual_workspace = (uint8_t *)memory + bytes;
        storage->visual_capacity = psram_capacity - bytes;
        storage_buffers = &workspace->buffers;
        spc_library_init(&storage_buffers->catalog, workspace->folders, SPC_PSRAM_FOLDER_CAPACITY,
                         workspace->tracks, SPC_PSRAM_TRACK_CAPACITY);
        playlist_init(workspace->playlist, PLAYLIST_TRACK_LIMIT);
    } else {
        storage_sram_t *workspace = memory;
        storage_buffers = &workspace->buffers;
        spc_library_init(&storage_buffers->catalog, workspace->folders, SPC_FOLDER_CAPACITY,
                         workspace->tracks, track_capacity);
        playlist_init(workspace->playlist, PLAYLIST_SRAM_TRACK_LIMIT);
    }
    memset(&storage_buffers->filesystem, 0, sizeof(storage_buffers->filesystem));
    name_workspace_in_use = false;
    storage->filesystem = &storage_buffers->filesystem;
    storage->catalog = &storage_buffers->catalog;
    storage->library_root = "";
}

void storage_begin(storage_t *storage) {
    if (storage == NULL)
        return;
    if (storage->filesystem == NULL) {
        (void)sd_card_init();
        storage->card_detected_at_boot = sd_card_present();
        storage->state =
            storage->card_detected_at_boot ? STORAGE_STATE_CARD_ERROR : STORAGE_STATE_NO_CARD;
        storage->error = storage->card_detected_at_boot ? "CARD MEMORY UNAVAILABLE" : NULL;
        return;
    }
    const FRESULT result = f_mount(storage->filesystem, "", 1u);
    storage->card_detected_at_boot = sd_card_present();
    if (result != FR_OK) {
        storage->state =
            storage->card_detected_at_boot ? STORAGE_STATE_CARD_ERROR : STORAGE_STATE_NO_CARD;
        storage->error = storage->card_detected_at_boot ? "CARD MOUNT FAILED" : NULL;
        return;
    }
    storage->mounted = true;
    storage->library_root = "";
    storage->catalog->folder_count = 0u;
    storage->catalog->folder_overflow = false;
    printf("STORAGE volume=%s\n", storage->filesystem->fs_type == FS_EXFAT ? "exFAT" : "FAT");
    storage->state = STORAGE_STATE_SCANNING;
    storage->job.state = STORAGE_JOB_SCAN_ROOT_OPEN;
}

bool storage_open_folder(storage_t *storage, uint16_t folder_index) {
    if (storage == NULL || !storage->mounted ||
        (storage->job.state != STORAGE_JOB_IDLE && !visible_job_state(storage->job.state)) ||
        storage->activation_pending || storage->request_pending ||
        folder_index >= storage->catalog->folder_count)
        return false;
    cancel_visible_job(storage);
    storage->visible_request_pending = false;
    storage->visible_request_count = 0u;
    storage->visible_result_ready = false;
    spc_library_begin_folder(storage->catalog, folder_index);
    storage->job.state = STORAGE_JOB_SCAN_FOLDER_OPEN;
    storage->state = STORAGE_STATE_SCANNING;
    storage->error = NULL;
    return true;
}

bool storage_request_track(storage_t *storage, spc_track_ref_t track) {
    if (storage == NULL || !storage->mounted ||
        !spc_library_track_ref_valid(storage->catalog, track) || storage->request_pending ||
        storage->activation_pending ||
        (storage->job.state != STORAGE_JOB_IDLE && !visible_job_state(storage->job.state)))
        return false;
    cancel_visible_job(storage);
    storage->requested_track = track;
    storage->request_is_restart = false;
    storage->request_is_playlist = false;
    storage->request_pending = true;
    return true;
}

bool storage_track_path(const storage_t *storage, spc_track_ref_t track, char *path) {
    if (storage == NULL || path == NULL || !spc_library_track_ref_valid(storage->catalog, track))
        return false;
    const spc_library_catalog_t *catalog = storage->catalog;
    return make_path(path, storage->library_root, catalog->folders[catalog->open_folder].name,
                     catalog->tracks[track.track_index].filename);
}

bool storage_can_access_playlists(const storage_t *storage) {
    return storage->mounted && sd_card_ready() && storage->job.state == STORAGE_JOB_IDLE &&
           !storage->request_pending && !storage->activation_pending;
}

bool storage_request_playlist_track(storage_t *storage, uint16_t row) {
    const playlist_view_t *list = playlist_view();
    if (!storage->mounted || !list->opened || list->state != PLAYLIST_IDLE ||
        row >= list->saved_count || storage->request_pending || storage->activation_pending ||
        (storage->job.state != STORAGE_JOB_IDLE && !visible_job_state(storage->job.state)))
        return false;
    cancel_visible_job(storage);
    storage->pending_playlist_id = list->id;
    storage->pending_playlist_row = row;
    storage->request_is_playlist = true;
    storage->request_is_restart = false;
    storage->request_pending = true;
    return true;
}

bool storage_request_restart(storage_t *storage) {
    if (storage == NULL || !storage->mounted || !storage->has_current_track ||
        (storage->job.state != STORAGE_JOB_IDLE && !visible_job_state(storage->job.state)) ||
        storage->activation_pending || storage->request_pending)
        return false;
    cancel_visible_job(storage);
    storage->request_is_restart = true;
    storage->request_is_playlist = false;
    storage->request_pending = true;
    return true;
}

bool storage_request_visible_titles(storage_t *storage, uint32_t page_revision,
                                    const spc_track_ref_t *tracks, uint8_t count) {
    if (storage == NULL || tracks == NULL || count == 0u ||
        count > sizeof(storage->visible_requests) / sizeof(storage->visible_requests[0]) ||
        !storage->mounted)
        return false;
    for (uint8_t i = 0u; i < count; ++i) {
        if (!spc_library_track_ref_valid(storage->catalog, tracks[i]))
            return false;
    }
    cancel_visible_job(storage);
    memcpy(storage->visible_requests, tracks, (size_t)count * sizeof(tracks[0]));
    storage->visible_page_revision = page_revision;
    storage->visible_request_count = count;
    storage->visible_request_index = 0u;
    storage->visible_request_pending = true;
    storage->visible_result_ready = false;
    return true;
}

bool storage_take_visible_title(storage_t *storage, visible_title_t *result) {
    if (storage == NULL || result == NULL || !storage->visible_result_ready)
        return false;
    *result = storage->visible_result;
    storage->visible_result_ready = false;
    return true;
}

void storage_observe_played_generation(storage_t *storage, uint32_t generation) {
    if (storage == NULL || !storage->activation_pending ||
        generation != storage->pending_generation)
        return;
    storage->active_metadata = storage->pending_metadata;
    strcpy(storage->current_path, storage->pending_path);
    if (storage->request_is_playlist)
        playlist_set_cursor(storage->pending_playlist_id, storage->pending_playlist_row);
    else if (!storage->request_is_restart)
        playlist_set_cursor(0u, PLAYLIST_NO_TRACK);
    (void)strcpy(storage->current_folder, storage->pending_folder);
    (void)strcpy(storage->current_filename, storage->pending_filename);
    storage->has_current_track = true;
    storage->current_file_size = storage->pending_file_size;
    storage->activation_pending = false;
    storage->state = STORAGE_STATE_READY;
    storage->error = NULL;
}

static void begin_requested_load(storage_t *storage) {
    storage->request_pending = false;
    if (storage->request_is_restart) {
        strcpy(storage->job.path, storage->current_path);
        strcpy(storage->pending_path, storage->current_path);
        storage->job.target = (spc_track_ref_t){0};
        storage->job.load_size = storage->current_file_size < SPC_CORE_LOAD_BYTES
                                     ? storage->current_file_size
                                     : SPC_CORE_LOAD_BYTES;
        storage->job.offset = 0u;
        (void)strcpy(storage->pending_folder, storage->current_folder);
        (void)strcpy(storage->pending_filename, storage->current_filename);
        storage->pending_file_size = storage->current_file_size;
        storage->job.state = STORAGE_JOB_LOAD_OPEN;
        storage->state = STORAGE_STATE_LOADING;
        storage->error = NULL;
        return;
    }
    if (storage->request_is_playlist) {
        const playlist_view_t *list = playlist_view();
        const char *path = list->tracks[storage->pending_playlist_row].path;
        const char *filename = strrchr(path, '/') + 1;
        const char *folder = filename - 1;
        while (*(folder - 1) != '/')
            --folder;
        const size_t length = (size_t)((filename - 1) - folder);
        memcpy(storage->pending_folder, folder, length);
        storage->pending_folder[length] = '\0';
        strcpy(storage->pending_filename, filename);
        strcpy(storage->pending_path, path);
        strcpy(storage->job.path, path);
        storage->job.target = (spc_track_ref_t){0};
        storage->job.offset = 0u;
        storage->job.state = STORAGE_JOB_LOAD_OPEN;
        storage->state = STORAGE_STATE_LOADING;
        storage->error = NULL;
        return;
    }
    const spc_track_ref_t track = storage->requested_track;
    if (!spc_library_track_ref_valid(storage->catalog, track)) {
        set_error(storage, STORAGE_STATE_READ_ERROR, "TRACK LIST CHANGED", FR_INVALID_OBJECT);
        return;
    }
    const uint16_t folder = storage->catalog->open_folder;
    const spc_track_entry_t *entry = &storage->catalog->tracks[track.track_index];
    if (!storage_track_path(storage, track, storage->pending_path)) {
        set_error(storage, STORAGE_STATE_READ_ERROR, "TRACK PATH TOO LONG", FR_INVALID_NAME);
        return;
    }
    /* Opening a game sets the FatFs current directory. Rows in that game
     * can open by name without walking the entire game list again. */
    (void)strcpy(storage->job.path, entry->filename);
    storage->job.target = track;
    storage->job.load_size =
        entry->file_size < SPC_CORE_LOAD_BYTES ? entry->file_size : SPC_CORE_LOAD_BYTES;
    storage->job.offset = 0u;
    (void)strcpy(storage->pending_folder, storage->catalog->folders[folder].name);
    (void)strcpy(storage->pending_filename, entry->filename);
    storage->pending_file_size = entry->file_size;
    storage->job.state = STORAGE_JOB_LOAD_OPEN;
    storage->state = STORAGE_STATE_LOADING;
    storage->error = NULL;
}

static void begin_visible_title(storage_t *storage) {
    if (storage->visible_request_index >= storage->visible_request_count) {
        storage->visible_request_pending = false;
        return;
    }
    const uint8_t row = storage->visible_request_index;
    const spc_track_ref_t track = storage->visible_requests[row];
    storage->job.target = track;
    storage->job.page_revision = storage->visible_page_revision;
    storage->job.row = row;
    storage->job.title_state = VISIBLE_TITLE_INVALID;
    storage->job.metadata = (spc_metadata_t){0};
    if (!spc_library_track_ref_valid(storage->catalog, track)) {
        storage->job.state = STORAGE_JOB_VISIBLE_TITLE_PUBLISH;
        return;
    }
    (void)strcpy(storage->job.path, storage->catalog->tracks[track.track_index].filename);
    storage->job.state = STORAGE_JOB_VISIBLE_TITLE_OPEN;
}

void storage_poll(storage_t *storage) {
    if (storage == NULL)
        return;
    if (storage->job.state == STORAGE_JOB_WAIT_LOAD_ACK) {
        bool accepted = false;
        uint32_t generation = 0u;
        if (!storage_mailbox_reclaim(&storage->mailbox, &accepted, &generation))
            return;
        storage->job.state = STORAGE_JOB_IDLE;
        if (!accepted) {
            storage->state = STORAGE_STATE_READ_ERROR;
            storage->error = "SPC LOAD FAILED";
        } else {
            storage->pending_metadata = storage->job.metadata;
            storage->pending_generation = generation;
            storage->activation_pending = true;
        }
        return;
    }
    if (storage->job.state == STORAGE_JOB_IDLE && storage->request_pending) {
        begin_requested_load(storage);
        return;
    }
    if (storage->job.state == STORAGE_JOB_IDLE && storage->visible_request_pending &&
        !storage->visible_result_ready) {
        begin_visible_title(storage);
        return;
    }

    FILINFO info;
    switch (storage->job.state) {
    case STORAGE_JOB_SCAN_ROOT_OPEN: {
        FRESULT result = f_opendir(&storage->job.directory, "/Soundtracks");
        if (result == FR_OK) {
            storage->library_root = "/Soundtracks";
        } else if (result == FR_NO_PATH || result == FR_NO_FILE) {
            result = f_opendir(&storage->job.directory, "/");
        }
        if (result != FR_OK) {
            set_error(storage, STORAGE_STATE_CARD_ERROR, "CARD SCAN OPEN ERROR", result);
            return;
        }
        storage->job.directory_open = true;
        storage->job.state = STORAGE_JOB_SCAN_ROOT_ENTRY;
        break;
    }
    case STORAGE_JOB_SCAN_ROOT_ENTRY: {
        const FRESULT result = f_readdir(&storage->job.directory, &info);
        if (result != FR_OK) {
            set_error(storage, STORAGE_STATE_CARD_ERROR, "CARD SCAN READ ERROR", result);
        } else if (info.fname[0] == '\0') {
            finish_root_scan(storage);
        } else if ((info.fattrib & AM_DIR) != 0u && !ignored_name(info.fname) &&
                   (storage->library_root[0] != '\0' || !is_playlist_directory(info.fname))) {
            (void)spc_library_add_folder(storage->catalog, info.fname,
                                         (info.fattrib & (AM_HID | AM_SYS)) != 0u);
        }
        break;
    }
    case STORAGE_JOB_SCAN_FOLDER_OPEN: {
        const uint16_t folder = storage->catalog->open_folder;
        if (folder >= storage->catalog->folder_count ||
            !make_path(storage->job.path, storage->library_root,
                       storage->catalog->folders[folder].name, NULL)) {
            set_error(storage, STORAGE_STATE_READ_ERROR, "FOLDER PATH ERROR", FR_INVALID_NAME);
            break;
        }
        FRESULT result = f_chdir(storage->job.path);
        if (result == FR_OK)
            result = f_opendir(&storage->job.directory, "");
        if (result != FR_OK) {
            set_error(storage, STORAGE_STATE_READ_ERROR, "FOLDER OPEN ERROR", result);
            break;
        }
        storage->job.directory_open = true;
        storage->job.state = STORAGE_JOB_SCAN_FOLDER_ENTRY;
        break;
    }
    case STORAGE_JOB_SCAN_FOLDER_ENTRY: {
        const FRESULT result = f_readdir(&storage->job.directory, &info);
        if (result != FR_OK) {
            set_error(storage, STORAGE_STATE_READ_ERROR, "FOLDER READ ERROR", result);
        } else if (info.fname[0] == '\0') {
            finish_folder_scan(storage);
        } else if (!ignored_name(info.fname)) {
            (void)spc_library_add_track(storage->catalog, info.fname, bounded_file_size(info.fsize),
                                        (info.fattrib & (AM_HID | AM_SYS)) != 0u,
                                        (info.fattrib & AM_DIR) != 0u);
        }
        break;
    }
    case STORAGE_JOB_LOAD_OPEN: {
        if (storage_mailbox_begin_write(&storage->mailbox) == NULL)
            break;
        const FRESULT result = f_open(&storage->job.file, storage->job.path, FA_READ);
        if (result != FR_OK) {
            set_error(storage, STORAGE_STATE_READ_ERROR,
                      sd_card_ready() ? "SPC OPEN ERROR" : "CARD UNAVAILABLE", result);
            if (storage->request_is_playlist)
                playlist_report(result == FR_NO_FILE || result == FR_NO_PATH
                                    ? "MISSING TRACK"
                                    : "COULD NOT OPEN TRACK");
            break;
        }
        storage->job.file_open = true;
        /* The card file may have changed since enumeration or restart. */
        const FSIZE_t file_size = f_size(&storage->job.file);
        if (file_size < SPC_CORE_MIN_BYTES) {
            set_error(storage, STORAGE_STATE_READ_ERROR, "INVALID SPC FILE", FR_INVALID_OBJECT);
            break;
        }
        storage->pending_file_size = bounded_file_size(file_size);
        storage->job.load_size =
            file_size < SPC_CORE_LOAD_BYTES ? (size_t)file_size : SPC_CORE_LOAD_BYTES;
        storage->job.offset = 0u;
        storage->job.state = STORAGE_JOB_LOAD_CHUNK;
        break;
    }
    case STORAGE_JOB_LOAD_CHUNK: {
        const size_t remaining = storage->job.load_size - storage->job.offset;
        const UINT requested =
            (UINT)(remaining < STORAGE_LOAD_CHUNK_BYTES ? remaining : STORAGE_LOAD_CHUNK_BYTES);
        UINT received = 0u;
        const FRESULT result = f_read(
            &storage->job.file, storage->mailbox.image + storage->job.offset, requested, &received);
        storage->job.offset += received;
        if (result != FR_OK || (received == 0u && remaining != 0u)) {
            set_error(storage, STORAGE_STATE_READ_ERROR,
                      sd_card_ready() ? "CARD READ ERROR" : "CARD UNAVAILABLE", result);
        } else if (storage->job.offset >= storage->job.load_size) {
            const FRESULT close_result = f_close(&storage->job.file);
            storage->job.file_open = false;
            if (close_result != FR_OK) {
                set_error(storage, STORAGE_STATE_READ_ERROR, "CARD CLOSE ERROR", close_result);
            } else {
                storage->job.state = STORAGE_JOB_LOAD_VALIDATE;
            }
        }
        break;
    }
    case STORAGE_JOB_LOAD_VALIDATE:
        if (storage->job.load_size < SPC_CORE_MIN_BYTES ||
            !spc_metadata_parse(storage->mailbox.image, storage->job.load_size,
                                &storage->job.metadata)) {
            set_error(storage, STORAGE_STATE_READ_ERROR, "INVALID SPC FILE", FR_INVALID_OBJECT);
        } else {
            storage->job.state = STORAGE_JOB_LOAD_PUBLISH;
        }
        break;
    case STORAGE_JOB_LOAD_PUBLISH:
        storage_mailbox_publish(&storage->mailbox, storage->job.load_size, storage->job.target);
        storage->job.state = STORAGE_JOB_WAIT_LOAD_ACK;
        break;
    case STORAGE_JOB_VISIBLE_TITLE_OPEN: {
        const FRESULT result = f_open(&storage->job.file, storage->job.path, FA_READ);
        if (result != FR_OK) {
            storage->job.result = result;
            storage->job.title_state = VISIBLE_TITLE_INVALID;
            storage->job.state = STORAGE_JOB_VISIBLE_TITLE_PUBLISH;
        } else {
            storage->job.file_open = true;
            storage->job.state = STORAGE_JOB_VISIBLE_TITLE_READ;
        }
        break;
    }
    case STORAGE_JOB_VISIBLE_TITLE_READ: {
        UINT received = 0u;
        const FRESULT result = f_read(&storage->job.file, storage->job.metadata_header,
                                      (UINT)sizeof(storage->job.metadata_header), &received);
        const FRESULT close_result = f_close(&storage->job.file);
        storage->job.file_open = false;
        storage->job.result = result != FR_OK ? result : close_result;
        if (result == FR_OK && close_result == FR_OK &&
            received == sizeof(storage->job.metadata_header) &&
            spc_metadata_parse(storage->job.metadata_header, received, &storage->job.metadata)) {
            storage->job.title_state = storage->job.metadata.title[0] == '\0'
                                           ? VISIBLE_TITLE_FILENAME
                                           : VISIBLE_TITLE_ID666;
        } else {
            storage->job.title_state = VISIBLE_TITLE_INVALID;
        }
        storage->job.state = STORAGE_JOB_VISIBLE_TITLE_PUBLISH;
        break;
    }
    case STORAGE_JOB_VISIBLE_TITLE_PUBLISH:
        if (storage->visible_result_ready)
            break;
        storage->visible_result = (visible_title_t){
            .track = storage->job.target,
            .page_revision = storage->job.page_revision,
            .row = storage->job.row,
            .state = storage->job.title_state,
        };
        if (storage->job.title_state == VISIBLE_TITLE_ID666) {
            (void)strcpy(storage->visible_result.title, storage->job.metadata.title);
        }
        storage->visible_result_ready = true;
        ++storage->visible_request_index;
        if (storage->visible_request_index >= storage->visible_request_count) {
            storage->visible_request_pending = false;
        }
        storage->job.state = STORAGE_JOB_IDLE;
        break;
    case STORAGE_JOB_IDLE:
    case STORAGE_JOB_WAIT_LOAD_ACK:
    default:
        break;
    }
}
