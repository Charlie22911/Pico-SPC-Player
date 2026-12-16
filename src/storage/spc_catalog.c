#include "spc_catalog.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

static char ascii_lower(char value) {
    return value >= 'A' && value <= 'Z' ? (char)(value + ('a' - 'A')) : value;
}

static unsigned folder_initial(const char *name) {
    const unsigned key = (unsigned char)ascii_lower(name[0]);
    return key >= 'a' && key <= 'z' ? key : 0u;
}

static int ascii_case_compare(const char *left, const char *right) {
    for (;;) {
        const unsigned char a = (unsigned char)ascii_lower(*left++);
        const unsigned char b = (unsigned char)ascii_lower(*right++);
        if (a != b)
            return a < b ? -1 : 1;
        if (a == 0u)
            return 0;
    }
}

static bool valid_component(const char *name) {
    const size_t length = name == NULL ? 0u : strlen(name);
    return length != 0u && length < SPC_LFN_CAPACITY && strchr(name, '/') == NULL &&
           strchr(name, '\\') == NULL && strchr(name, '?') == NULL;
}

static bool has_spc_extension(const char *name) {
    const size_t length = name == NULL ? 0u : strlen(name);
    return length >= 4u && name[length - 4u] == '.' && ascii_lower(name[length - 3u]) == 's' &&
           ascii_lower(name[length - 2u]) == 'p' && ascii_lower(name[length - 1u]) == 'c';
}

void spc_library_init(spc_library_catalog_t *catalog, spc_folder_entry_t *folders,
                      uint16_t folder_capacity, spc_track_entry_t *tracks,
                      uint16_t track_capacity) {
    if (catalog == NULL)
        return;
    *catalog = (spc_library_catalog_t){
        .folders = folders,
        .tracks = tracks,
        .folder_capacity = folder_capacity,
        .track_capacity = track_capacity,
        .open_folder = UINT16_MAX,
    };
}

spc_catalog_result_t spc_library_add_folder(spc_library_catalog_t *catalog, const char *name,
                                            bool hidden_or_system) {
    if (catalog == NULL || !valid_component(name))
        return SPC_CATALOG_INVALID;
    if (hidden_or_system || name[0] == '.')
        return SPC_CATALOG_IGNORED;
    /* A mounted FAT directory already enforces unique names. */
    if (catalog->folder_count >= catalog->folder_capacity) {
        catalog->folder_overflow = true;
        return SPC_CATALOG_FULL;
    }
    (void)strcpy(catalog->folders[catalog->folder_count++].name, name);
    return SPC_CATALOG_ACCEPTED;
}

void spc_library_begin_folder(spc_library_catalog_t *catalog, uint16_t folder_index) {
    if (catalog == NULL)
        return;
    catalog->track_count = 0u;
    catalog->track_overflow = false;
    catalog->open_folder = folder_index < catalog->folder_count ? folder_index : UINT16_MAX;
    ++catalog->folder_revision;
    if (catalog->folder_revision == 0u)
        ++catalog->folder_revision;
}

spc_catalog_result_t spc_library_add_track(spc_library_catalog_t *catalog, const char *filename,
                                           uint32_t file_size, bool hidden_or_system,
                                           bool is_directory) {
    if (catalog == NULL || !valid_component(filename))
        return SPC_CATALOG_INVALID;
    if (hidden_or_system || is_directory || filename[0] == '.' || !has_spc_extension(filename))
        return SPC_CATALOG_IGNORED;
    if (file_size < SPC_CORE_MIN_BYTES)
        return SPC_CATALOG_INVALID;
    if (catalog->track_count >= catalog->track_capacity) {
        catalog->track_overflow = true;
        return SPC_CATALOG_FULL;
    }
    spc_track_entry_t *entry = &catalog->tracks[catalog->track_count++];
    (void)strcpy(entry->filename, filename);
    entry->file_size = file_size;
    return SPC_CATALOG_ACCEPTED;
}

static int compare_folders(const void *a, const void *b) {
    const char *left = ((const spc_folder_entry_t *)a)->name;
    const char *right = ((const spc_folder_entry_t *)b)->name;
    const int order = (int)folder_initial(left) - (int)folder_initial(right);
    return order != 0 ? order : ascii_case_compare(left, right);
}

static int compare_tracks(const void *a, const void *b) {
    return ascii_case_compare(((const spc_track_entry_t *)a)->filename,
                              ((const spc_track_entry_t *)b)->filename);
}

void spc_library_sort_folders(spc_library_catalog_t *catalog) {
    if (catalog != NULL && catalog->folder_count > 1u)
        qsort(catalog->folders, catalog->folder_count, sizeof(catalog->folders[0]), compare_folders);
}

void spc_library_sort_tracks(spc_library_catalog_t *catalog) {
    if (catalog != NULL && catalog->track_count > 1u)
        qsort(catalog->tracks, catalog->track_count, sizeof(catalog->tracks[0]), compare_tracks);
}

uint16_t spc_library_find_initial(const spc_library_catalog_t *catalog, char initial) {
    if (catalog == NULL)
        return 0u;
    const unsigned first = initial == '#' ? 0u : (unsigned char)ascii_lower(initial);
    uint16_t lo = 0u, hi = catalog->folder_count;
    while (lo < hi) {
        const uint16_t mid = (uint16_t)(lo + (hi - lo) / 2u);
        const unsigned key = folder_initial(catalog->folders[mid].name);
        if (key < first)
            lo = (uint16_t)(mid + 1u);
        else
            hi = mid;
    }
    if (lo == catalog->folder_count)
        return lo;
    return folder_initial(catalog->folders[lo].name) == first ? lo : catalog->folder_count;
}

bool spc_library_track_ref_valid(const spc_library_catalog_t *catalog, spc_track_ref_t track) {
    return catalog != NULL && catalog->open_folder < catalog->folder_count &&
           track.folder_revision == catalog->folder_revision &&
           track.track_index < catalog->track_count;
}

bool visible_title_matches(const visible_title_t *title, uint32_t page_revision,
                           spc_track_ref_t track, uint8_t row) {
    return title != NULL && title->page_revision == page_revision && title->row == row &&
           title->track.folder_revision == track.folder_revision &&
           title->track.track_index == track.track_index;
}

bool storage_should_show_embedded(bool card_detected_at_boot) {
    return !card_detected_at_boot;
}
