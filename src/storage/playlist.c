#include "playlist.h"

#include <stdio.h>
#include <string.h>

#include "ff.h"
#include "spc/spc_metadata.h"

#define PLAYLIST_DIR "/Playlists"
#define NO_REMOVAL UINT16_MAX
#define HEADER_BYTES 80u
#define CHECKSUM_BYTES 10u

static playlist_view_t view;

static struct {
    FIL file;
    playlist_info_t pending;
    playlist_info_t copies[2];
    char file_path[32];
    char line[SPC_PATH_CAPACITY + 2u];
    uint32_t checksum;
    uint16_t row, exclude, line_length;
    DIR directory;
    FILINFO entry;
    uint64_t slots;
    unsigned total_slots, scanned;
    bool listing;
    bool file_open, try_other;
} job;

const playlist_view_t *playlist_view(void) {
    return &view;
}

void playlist_init(playlist_track_t *tracks, uint16_t capacity) {
    view = (playlist_view_t){.tracks = tracks, .capacity = capacity, .cursor = PLAYLIST_NO_TRACK};
    memset(&job, 0, sizeof(job));
}

static int lower_ascii(unsigned char c) {
    return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
}

static bool same_path(const char *a, const char *b) {
    while (*a && lower_ascii((unsigned char)*a) == lower_ascii((unsigned char)*b)) {
        ++a;
        ++b;
    }
    return *a == *b;
}

bool playlist_valid_path(const char *path) {
    if (path == NULL || path[0] != '/' || strlen(path) >= SPC_PATH_CAPACITY)
        return false;
    unsigned components = 0u;
    const char *name = path + 1;
    for (const char *p = name;; ++p) {
        if (*p == '/' || *p == '\0') {
            const size_t length = (size_t)(p - name);
            if (length == 0u || length >= SPC_LFN_CAPACITY || name[0] == '.')
                return false;
            ++components;
            if (*p == '\0') {
                return (components == 2u || (components == 3u &&
                            strncmp(path, "/Soundtracks/", sizeof("/Soundtracks/") - 1u) == 0)) &&
                       length > 4u && same_path(p - 4, ".spc");
            }
            name = p + 1;
        } else if ((unsigned char)*p < ' ' || strchr("\\:*?\"<>|", *p) != NULL) {
            return false;
        }
    }
}

static bool valid_name(const char *name) {
    const size_t length = name == NULL ? 0u : strlen(name);
    if (length == 0u || length >= PLAYLIST_NAME_BYTES)
        return false;
    bool has_text = false;
    for (; *name; ++name) {
        if (*name < ' ' || *name > '~')
            return false;
        has_text |= *name != ' ';
    }
    return has_text;
}

playlist_label_t playlist_read_label(const char *path, char title[33]) {
    FIL file;
    const FRESULT result = f_open(&file, path, FA_READ);
    if (result != FR_OK)
        return result == FR_NO_FILE || result == FR_NO_PATH ? PLAYLIST_LABEL_MISSING :
                                                             PLAYLIST_LABEL_FILENAME;
    UINT got;
    uint8_t header[256];
    const FRESULT read = f_read(&file, header, sizeof(header), &got);
    const FRESULT closed = f_close(&file);
    spc_metadata_t metadata;
    if (read == FR_OK && closed == FR_OK && got == sizeof(header) &&
        spc_metadata_parse(header, got, &metadata) && metadata.title[0] != '\0') {
        strcpy(title, metadata.title);
        return PLAYLIST_LABEL_TITLE;
    }
    return PLAYLIST_LABEL_FILENAME;
}

static void note(const char *message) {
    view.message = message;
    ++view.revision;
}

void playlist_report(const char *message) {
    note(message);
}

void playlist_set_cursor(uint8_t id, uint16_t row) {
    if (view.opened)
        view.cursor = id == view.id && row < view.saved_count ? row : PLAYLIST_NO_TRACK;
    ++view.revision;
}

static void file_path(uint8_t id, uint8_t slot) {
    (void)snprintf(job.file_path, sizeof(job.file_path), PLAYLIST_DIR "/P%02u%c.LST",
                   (unsigned)id, slot == 0u ? 'A' : 'B');
}

static uint32_t crc_add(uint32_t crc, const char *data, size_t size) {
    for (size_t i = 0; i < size; ++i) {
        crc ^= (uint8_t)data[i];
        for (unsigned bit = 0; bit < 8u; ++bit)
            crc = (crc >> 1u) ^ ((crc & 1u) ? UINT32_C(0xedb88320) : 0u);
    }
    return crc;
}

static bool parse_hex(const char *text, unsigned digits, uint32_t *out) {
    *out = 0u;
    for (unsigned i = 0; i < digits; ++i) {
        const char c = text[i];
        if (c >= '0' && c <= '9')
            *out = (*out << 4u) | (uint32_t)(c - '0');
        else if (c >= 'A' && c <= 'F')
            *out = (*out << 4u) | (uint32_t)(c - 'A' + 10);
        else
            return false;
    }
    return true;
}

static int format_header(char *out, const playlist_info_t *info) {
    return snprintf(out, HEADER_BYTES, "PICOSPCLIST1 %08lX %04X %s\n",
                    (unsigned long)info->revision, (unsigned)info->count, info->name);
}

/* Read in bounded chunks and rewind the unused part after finding a newline.
 * FAT's shared sector cache makes consecutive records cheap. */
static bool read_line(void) {
    UINT bytes = 0u;
    if (f_read(&job.file, job.line, sizeof(job.line) - 1u, &bytes) != FR_OK || bytes == 0u)
        return false;
    char *end = memchr(job.line, '\n', bytes);
    if (end == NULL || memchr(job.line, '\0', (size_t)(end - job.line)) != NULL)
        return false;
    job.line_length = (uint16_t)(end - job.line + 1);
    if (bytes != job.line_length &&
        f_lseek(&job.file, f_tell(&job.file) - (bytes - job.line_length)) != FR_OK)
        return false;
    *end = '\0';
    return true;
}

static void checksum_line(void) {
    job.checksum = crc_add(job.checksum, job.line, job.line_length - 1u);
    job.checksum = crc_add(job.checksum, "\n", 1u);
}

static bool read_header(playlist_info_t *info, uint8_t slot) {
    if (!read_line() || job.line_length < 29u ||
        memcmp(job.line, "PICOSPCLIST1 ", 13u) != 0 ||
        job.line[21] != ' ' || job.line[26] != ' ')
        return false;
    uint32_t revision, count;
    if (!parse_hex(job.line + 13u, 8u, &revision) || revision == 0u ||
        !parse_hex(job.line + 22u, 4u, &count) || count > PLAYLIST_TRACK_LIMIT ||
        !valid_name(job.line + 27u))
        return false;
    *info = (playlist_info_t){.revision = revision, .count = (uint16_t)count,
                             .slot = slot, .occupied = true};
    strcpy(info->name, job.line + 27u);
    return true;
}

static bool read_checksum(void) {
    uint32_t expected;
    return read_line() && job.line_length == CHECKSUM_BYTES && job.line[0] == '=' &&
           parse_hex(job.line + 1, 8u, &expected) && expected == ~job.checksum &&
           f_eof(&job.file);
}

static bool write_bytes(const char *data, UINT size) {
    UINT written;
    return f_write(&job.file, data, size, &written) == FR_OK && written == size;
}

static bool write_record(const char *data, UINT size) {
    if (!write_bytes(data, size))
        return false;
    job.checksum = crc_add(job.checksum, data, size);
    return true;
}

static FRESULT index_header(uint8_t id, uint8_t slot, playlist_info_t *info) {
    file_path(id, slot);
    const FRESULT result = f_open(&job.file, job.file_path, FA_READ);
    if (result != FR_OK)
        return result;
    const bool valid = read_header(info, slot);
    (void)f_close(&job.file);
    if (!valid)
        *info = (playlist_info_t){.occupied = true, .slot = slot, .name = "RECOVER PLAYLIST"};
    return FR_OK;
}

bool playlist_index(void) {
    if (view.state != PLAYLIST_IDLE)
        return false;
    memset(view.index, 0, sizeof(view.index));
    view.indexed = false;
    job.listing = false;
    job.slots = 0;
    job.total_slots = job.scanned = 0;
    view.progress = 0;
    view.state = PLAYLIST_INDEXING;
    note("READING PLAYLISTS");
    return true;
}

bool playlist_open(uint8_t id) {
    if (id == 0u || id > PLAYLIST_LIMIT || view.state != PLAYLIST_IDLE ||
        !view.index[id - 1u].occupied)
        return false;
    view.id = id;
    view.opened = false;
    view.count = view.saved_count = 0u;
    view.cursor = PLAYLIST_NO_TRACK;
    job.pending = view.index[id - 1u];
    job.try_other = true;
    job.row = 0u;
    view.progress = 0;
    view.state = PLAYLIST_OPENING;
    note("OPENING PLAYLIST");
    return true;
}

static bool save(playlist_info_t info, uint16_t exclude) {
    job.pending = info;
    job.exclude = exclude;
    job.row = 0u;
    job.checksum = UINT32_MAX;
    view.progress = 0;
    view.state = PLAYLIST_SAVING;
    note("SAVING");
    return true;
}

bool playlist_create(const char *name) {
    if (view.state != PLAYLIST_IDLE || !view.indexed)
        return false;
    if (!valid_name(name)) {
        note("ENTER A NAME");
        return false;
    }
    for (uint8_t i = 0u; i < PLAYLIST_LIMIT; ++i) {
        if (!view.index[i].occupied) {
            playlist_info_t info = {.revision = 1u, .occupied = true};
            strcpy(info.name, name);
            view.id = (uint8_t)(i + 1u);
            view.opened = false;
            view.count = view.saved_count = 0u;
            view.cursor = PLAYLIST_NO_TRACK;
            return save(info, NO_REMOVAL);
        }
    }
    note("PLAYLIST LIMIT REACHED");
    return false;
}

static playlist_info_t next_version(void) {
    playlist_info_t info = view.index[view.id - 1u];
    if (++info.revision == 0u)
        info.revision = 1u;
    info.slot ^= 1u;
    return info;
}

bool playlist_rename(const char *name) {
    if (!view.opened || view.state != PLAYLIST_IDLE || !valid_name(name)) {
        note("ENTER A NAME");
        return false;
    }
    playlist_info_t info = next_version();
    strcpy(info.name, name);
    return save(info, NO_REMOVAL);
}

bool playlist_save_additions(void) {
    if (!view.opened || view.state != PLAYLIST_IDLE)
        return false;
    if (view.count == view.saved_count) {
        note("NO NEW SONGS");
        return false;
    }
    playlist_info_t info = next_version();
    info.count = view.count;
    return save(info, NO_REMOVAL);
}

bool playlist_remove(uint16_t row) {
    if (!view.opened || view.state != PLAYLIST_IDLE || row >= view.saved_count)
        return false;
    playlist_info_t info = next_version();
    --info.count;
    return save(info, row);
}

bool playlist_toggle(const char *path) {
    if (!view.opened || view.state != PLAYLIST_IDLE || !playlist_valid_path(path))
        return false;
    for (uint16_t i = 0u; i < view.count; ++i) {
        if (!same_path(view.tracks[i].path, path))
            continue;
        if (i < view.saved_count) {
            note("ALREADY ADDED");
            return false;
        }
        --view.count;
        memmove(view.tracks + i, view.tracks + i + 1u,
                (size_t)(view.count - i) * sizeof(view.tracks[0]));
        note(NULL);
        return true;
    }
    if (view.count >= view.capacity) {
        note("PLAYLIST FULL");
        return false;
    }
    strcpy(view.tracks[view.count++].path, path);
    note(NULL);
    return true;
}

void playlist_cancel_additions(void) {
    if (view.state == PLAYLIST_IDLE) {
        view.count = view.saved_count;
        note(NULL);
    }
}

static void close_file(void) {
    if (job.file_open) {
        (void)f_close(&job.file);
        job.file_open = false;
    }
}

static void open_failed(const char *message) {
    close_file();
    if (job.try_other) {
        memset(&job.pending, 0, sizeof(job.pending));
        job.pending.slot = (uint8_t)(view.index[view.id - 1u].slot ^ 1u);
        job.try_other = false;
        job.row = 0u;
    } else {
        view.state = PLAYLIST_IDLE;
        note(message);
    }
}

static void poll_open(void) {
    if (!job.file_open) {
        const uint8_t slot = job.pending.slot;
        file_path(view.id, slot);
        job.file_open = f_open(&job.file, job.file_path, FA_READ) == FR_OK;
        if (!job.file_open || !read_header(&job.pending, slot)) {
            open_failed("PLAYLIST UNREADABLE");
            return;
        }
        if (job.pending.count > view.capacity) {
            close_file();
            view.state = PLAYLIST_IDLE;
            note("PLAYLIST NEEDS PSRAM");
            return;
        }
        job.checksum = UINT32_MAX;
        checksum_line();
        job.row = 0u;
    } else if (job.row < job.pending.count) {
        if (!read_line() || !playlist_valid_path(job.line)) {
            open_failed("PLAYLIST UNREADABLE");
            return;
        }
        checksum_line();
        strcpy(view.tracks[job.row++].path, job.line);
    } else if (read_checksum()) {
        close_file();
        view.index[view.id - 1u] = job.pending;
        ++view.content_revision;
        view.count = view.saved_count = job.pending.count;
        view.opened = true;
        view.state = PLAYLIST_IDLE;
        note(job.try_other ? NULL : "PREVIOUS SAVE RESTORED");
    } else {
        open_failed("PLAYLIST UNREADABLE");
    }
}

static void save_failed(void) {
    close_file();
    view.state = PLAYLIST_IDLE;
    note("SAVE FAILED - TRY AGAIN");
}

static void poll_save(void) {
    if (!job.file_open) {
        const FRESULT dir = f_mkdir(PLAYLIST_DIR);
        if (dir != FR_OK && dir != FR_EXIST) {
            save_failed();
            return;
        }
        file_path(view.id, job.pending.slot);
        job.file_open = f_open(&job.file, job.file_path, FA_WRITE | FA_CREATE_ALWAYS) == FR_OK;
        const int size = format_header(job.line, &job.pending);
        if (!job.file_open || size <= 0 || size >= (int)HEADER_BYTES ||
            !write_record(job.line, (UINT)size))
            save_failed();
    } else if (job.row < job.pending.count) {
        const uint16_t source = (uint16_t)(job.row + (job.row >= job.exclude ? 1u : 0u));
        const char *path = view.tracks[source].path;
        if (!write_record(path, (UINT)strlen(path)) || !write_record("\n", 1u))
            save_failed();
        else
            ++job.row;
    } else {
        const int n = snprintf(job.line, sizeof(job.line), "=%08lX\n", (unsigned long)~job.checksum);
        if (n != (int)CHECKSUM_BYTES || !write_bytes(job.line, CHECKSUM_BYTES) ||
            f_sync(&job.file) != FR_OK || f_close(&job.file) != FR_OK) {
            save_failed();
            return;
        }
        job.file_open = false;
        if (job.exclude < view.saved_count) {
            memmove(view.tracks + job.exclude, view.tracks + job.exclude + 1u,
                    (size_t)(view.saved_count - job.exclude - 1u) * sizeof(view.tracks[0]));
            if (view.cursor == job.exclude)
                view.cursor = PLAYLIST_NO_TRACK;
            else if (view.cursor != PLAYLIST_NO_TRACK && view.cursor > job.exclude)
                --view.cursor;
        }
        view.index[view.id - 1u] = job.pending;
        ++view.content_revision;
        view.count = view.saved_count = job.pending.count;
        view.opened = true;
        view.state = PLAYLIST_IDLE;
        note("SAVED");
    }
}

/* Enumerate once. Probing every absent slot performs a fresh path lookup
 * through a potentially very large game directory for each missing file. */
static void poll_index(void) {
    if (!job.listing && job.total_slots == 0u) {
        const FRESULT result = f_opendir(&job.directory, PLAYLIST_DIR);
        if (result == FR_OK) {
            job.listing = true;
            return;
        }
        view.state = PLAYLIST_IDLE;
        view.indexed = result == FR_NO_PATH || result == FR_NO_FILE;
        note(view.indexed ? NULL : "COULD NOT READ PLAYLISTS");
        return;
    }
    if (job.listing) {
        const FRESULT result = f_readdir(&job.directory, &job.entry);
        const char *name = job.entry.fname;
        if (result == FR_OK && name[0]) {
            if (strlen(name) == 8u && lower_ascii(name[0]) == 'p' &&
                name[1] >= '0' && name[1] <= '9' && name[2] >= '0' && name[2] <= '9' &&
                same_path(name + 4, ".lst")) {
                const unsigned id = (unsigned)(name[1]-'0') * 10u + (unsigned)(name[2]-'0');
                const int letter = lower_ascii(name[3]);
                if (id && id <= PLAYLIST_LIMIT && (letter == 'a' || letter == 'b')) {
                    const unsigned bit = (id-1u)*2u + (unsigned)(letter == 'b');
                    job.slots |= UINT64_C(1) << bit;
                }
            }
            return;
        }
        (void)f_closedir(&job.directory);
        job.listing = false;
        if (result != FR_OK) {
            view.state = PLAYLIST_IDLE;
            note("COULD NOT READ PLAYLISTS");
            return;
        }
        job.total_slots = (unsigned)__builtin_popcountll(job.slots);
    }
    if (job.slots) {
        const unsigned bit = (unsigned)__builtin_ctzll(job.slots);
        job.slots &= job.slots - 1u;
        playlist_info_t info = {0};
        playlist_info_t *best = &view.index[bit/2u];
        if (index_header((uint8_t)(bit/2u+1u), (uint8_t)(bit&1u), &info) != FR_OK) {
            view.state = PLAYLIST_IDLE;
            note("COULD NOT READ PLAYLISTS");
            return;
        }
        if (!best->occupied || (info.revision != 0u &&
            (best->revision == 0u || (int32_t)(info.revision - best->revision) > 0)))
            *best = info;
        view.progress = (uint8_t)(++job.scanned * 100u / job.total_slots);
        return;
    }
    view.indexed = true;
    view.state = PLAYLIST_IDLE;
    note(NULL);
}

void playlist_poll(void) {
    switch (view.state) {
    case PLAYLIST_INDEXING:
        poll_index();
        break;
    case PLAYLIST_OPENING:
        poll_open();
        view.progress = (uint8_t)(100u * job.row / (job.pending.count + 1u));
        break;
    case PLAYLIST_SAVING:
        poll_save();
        view.progress = (uint8_t)(100u * job.row / (job.pending.count + 1u));
        break;
    default:
        break;
    }
}
