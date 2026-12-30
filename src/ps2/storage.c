#define NEWLIB_PORT_AWARE
#include <dirent.h>
#include <stdio.h>
#include <string.h>

#include "core/simfile.h"
#include "ps2/storage.h"

static const char *const g_sources[STORAGE_SOURCE_COUNT] = {
    "mass:", "mmce0:", "mmce1:"
};

typedef struct {
    char name[STORAGE_PACK_NAME_LEN];
    int song_count;
} StoragePack;

static StoragePack g_packs[STORAGE_MAX_PACKS];
static int g_pack_count;
static int g_selected_pack = -1;
static uint16_t g_filtered[STORAGE_MAX_SONGS];
static int g_filtered_count;

static SongEntry g_songs[STORAGE_MAX_SONGS];
static int g_count;
/* Large buffers stay off the EE stack during scans. */
static char g_text[SIM_MAX_TEXT_SIZE];
static Chart g_chart;

static void copy_text(char *dst, size_t size, const char *src)
{
    size_t i = 0;

    if (size == 0) {
        return;
    }
    while (i + 1 < size && src[i] != '\0') {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

static char lower_char(char ch)
{
    if (ch >= 'A' && ch <= 'Z') {
        return (char)(ch - 'A' + 'a');
    }
    return ch;
}

enum {
    SIMFILE_NONE = 0,
    SIMFILE_SM,
    SIMFILE_SSC
};

static int classify_simfile(const char *name)
{
    size_t length = strlen(name);

    if (length > 4 && name[length - 4] == '.' &&
        lower_char(name[length - 3]) == 's' &&
        lower_char(name[length - 2]) == 's' &&
        lower_char(name[length - 1]) == 'c') {
        return SIMFILE_SSC;
    }
    if (length > 3 && name[length - 3] == '.' &&
        lower_char(name[length - 2]) == 's' &&
        lower_char(name[length - 1]) == 'm') {
        return SIMFILE_SM;
    }
    return SIMFILE_NONE;
}

static int build_song_path(char *out, size_t size, const char *root,
                           const char *pack, const char *song)
{
    int written;

    if (song == NULL) {
        written = snprintf(out, size, "%s/D2R/SONGS/%s", root, pack);
    } else {
        written = snprintf(out, size, "%s/D2R/SONGS/%s/%s", root, pack, song);
    }
    return written >= 0 && (size_t)written < size;
}

static int read_file(const char *path, char *buffer, size_t capacity,
                     size_t *out_length)
{
    FILE *file = fopen(path, "rb");
    size_t length;

    if (!file) {
        return 0;
    }
    length = fread(buffer, 1, capacity, file);
    fclose(file);
    *out_length = length;
    return 1;
}

static int compare_ci(const char *a, const char *b)
{
    while (*a != '\0' && *b != '\0') {
        char ca = lower_char(*a);
        char cb = lower_char(*b);
        if (ca != cb) {
            return (unsigned char)ca - (unsigned char)cb;
        }
        a++;
        b++;
    }
    return (unsigned char)lower_char(*a) - (unsigned char)lower_char(*b);
}

static int compare_filename(const char *a, const char *b)
{
    int diff = compare_ci(a, b);

    if (diff != 0) {
        return diff;
    }
    return strcmp(a, b);
}

static int find_pack_ci(const char *name)
{
    int i;

    for (i = 0; i < g_pack_count; i++) {
        if (compare_ci(g_packs[i].name, name) == 0) {
            return i;
        }
    }
    return -1;
}

static int register_pack(const char *name)
{
    int index = find_pack_ci(name);

    if (index >= 0) {
        return index;
    }
    if (g_pack_count >= STORAGE_MAX_PACKS) {
        return -1;
    }
    index = g_pack_count++;
    copy_text(g_packs[index].name, sizeof(g_packs[index].name), name);
    g_packs[index].song_count = 0;
    return index;
}

static void sort_packs(void)
{
    int i;

    for (i = 1; i < g_pack_count; i++) {
        StoragePack current = g_packs[i];
        int j = i - 1;

        while (j >= 0 && (compare_ci(g_packs[j].name, current.name) > 0 ||
                          (compare_ci(g_packs[j].name, current.name) == 0 &&
                           strcmp(g_packs[j].name, current.name) > 0))) {
            g_packs[j + 1] = g_packs[j];
            j--;
        }
        g_packs[j + 1] = current;
    }
}

static void rebuild_filtered(void)
{
    int i;

    g_filtered_count = 0;
    if (g_selected_pack >= g_pack_count) {
        g_selected_pack = -1;
    }
    for (i = 0; i < g_count && g_filtered_count < STORAGE_MAX_SONGS; i++) {
        if (g_selected_pack < 0 ||
            compare_ci(g_songs[i].pack, g_packs[g_selected_pack].name) == 0) {
            g_filtered[g_filtered_count++] = (uint16_t)i;
        }
    }
}

static int compare_songs(const SongEntry *a, const SongEntry *b)
{
    int diff = compare_ci(a->title, b->title);
    if (diff != 0) {
        return diff;
    }
    return strcmp(a->folder, b->folder);
}

static void sort_songs(void)
{
    int i;

    for (i = 1; i < g_count; i++) {
        SongEntry current = g_songs[i];
        int j = i - 1;

        while (j >= 0 && compare_songs(&g_songs[j], &current) > 0) {
            g_songs[j + 1] = g_songs[j];
            j--;
        }
        g_songs[j + 1] = current;
    }
}

static void add_song(const char *pack, const char *song, const char *sm_name,
                     const char *folder, size_t text_length)
{
    SongEntry *entry;
    SimError error;
    int pack_index;

    if (g_count >= STORAGE_MAX_SONGS) {
        return;
    }
    entry = &g_songs[g_count];
    memset(entry, 0, sizeof(*entry));
    copy_text(entry->pack, sizeof(entry->pack), pack);
    copy_text(entry->folder, sizeof(entry->folder), folder);
    copy_text(entry->sm_name, sizeof(entry->sm_name), sm_name);

    error = sim_parse(g_text, text_length, &g_chart);
    if (error == SIM_OK) {
        copy_text(entry->artist, sizeof(entry->artist), g_chart.artist);
        copy_text(entry->music, sizeof(entry->music), g_chart.music);
        if (g_chart.title[0] != '\0') {
            copy_text(entry->title, sizeof(entry->title), g_chart.title);
        } else {
            copy_text(entry->title, sizeof(entry->title), song);
        }
    } else {
        copy_text(entry->title, sizeof(entry->title), song);
    }
    g_count++;
    pack_index = register_pack(pack);
    if (pack_index >= 0) {
        g_packs[pack_index].song_count++;
    }
}

static void scan_song(const char *root, const char *pack, const char *song)
{
    char song_path[STORAGE_FOLDER_LEN];
    char selected_path[STORAGE_FOLDER_LEN];
    char best_ssc[STORAGE_SM_NAME_LEN];
    char best_sm[STORAGE_SM_NAME_LEN];
    char selected_name[STORAGE_SM_NAME_LEN];
    DIR *dir;
    struct dirent *entry;
    size_t text_length = 0;
    int have_ssc = 0;
    int have_sm = 0;
    int written;

    if (!build_song_path(song_path, sizeof(song_path), root, pack, song)) {
        return;
    }
    dir = opendir(song_path);
    if (!dir) {
        return;
    }
    best_ssc[0] = '\0';
    best_sm[0] = '\0';
    while ((entry = readdir(dir)) != NULL) {
        int kind;

        if (entry->d_name[0] == '.') {
            continue;
        }
        kind = classify_simfile(entry->d_name);
        if (kind == SIMFILE_NONE) {
            continue;
        }
        if (strlen(entry->d_name) >= sizeof(selected_name)) {
            continue;
        }
        if (kind == SIMFILE_SSC) {
            if (!have_ssc || compare_filename(entry->d_name, best_ssc) < 0) {
                copy_text(best_ssc, sizeof(best_ssc), entry->d_name);
                have_ssc = 1;
            }
        } else if (!have_sm || compare_filename(entry->d_name, best_sm) < 0) {
            copy_text(best_sm, sizeof(best_sm), entry->d_name);
            have_sm = 1;
        }
    }
    closedir(dir);
    if (!have_ssc && !have_sm) {
        return;
    }
    if (have_ssc) {
        copy_text(selected_name, sizeof(selected_name), best_ssc);
    } else {
        copy_text(selected_name, sizeof(selected_name), best_sm);
    }
    written = snprintf(selected_path, sizeof(selected_path), "%s/%s",
                       song_path, selected_name);
    if (written < 0 || (size_t)written >= sizeof(selected_path)) {
        return;
    }
    if (!read_file(selected_path, g_text, sizeof(g_text), &text_length)) {
        return;
    }
    add_song(pack, song, selected_name, song_path, text_length);
}

static void scan_pack(const char *root, const char *pack)
{
    char pack_path[STORAGE_FOLDER_LEN];
    DIR *dir;
    struct dirent *entry;

    if (!build_song_path(pack_path, sizeof(pack_path), root, pack, NULL)) {
        return;
    }
    dir = opendir(pack_path);
    if (!dir) {
        return;
    }
    while ((entry = readdir(dir)) != NULL && g_count < STORAGE_MAX_SONGS) {
        if (entry->d_name[0] == '.') {
            continue;
        }
        scan_song(root, pack, entry->d_name);
    }
    closedir(dir);
}

static void scan_root(const char *root)
{
    char songs_path[STORAGE_FOLDER_LEN];
    DIR *dir;
    struct dirent *entry;
    int written;

    if (!root || root[0] == '\0') {
        return;
    }
    written = snprintf(songs_path, sizeof(songs_path), "%s/D2R/SONGS", root);
    if (written < 0 || (size_t)written >= sizeof(songs_path)) {
        return;
    }
    dir = opendir(songs_path);
    if (!dir) {
        return;
    }
    while ((entry = readdir(dir)) != NULL && g_count < STORAGE_MAX_SONGS) {
        if (entry->d_name[0] == '.') {
            continue;
        }
        scan_pack(root, entry->d_name);
    }
    closedir(dir);
}

const char *storage_source_root(int index)
{
    if (index < 0 || index >= STORAGE_SOURCE_COUNT) {
        return NULL;
    }
    return g_sources[index];
}

void storage_scan_roots(const char *const *roots, int count)
{
    int index;

    g_count = 0;
    g_pack_count = 0;
    g_selected_pack = -1;
    g_filtered_count = 0;
    if (!roots || count <= 0) {
        return;
    }
    for (index = 0; index < count && g_count < STORAGE_MAX_SONGS; index++) {
        scan_root(roots[index]);
    }
    sort_songs();
    sort_packs();
    rebuild_filtered();
}

int storage_total_count(void)
{
    return g_count;
}

int storage_pack_count(void)
{
    return g_pack_count;
}

const char *storage_pack_name(int index)
{
    if (index < 0 || index >= g_pack_count) {
        return NULL;
    }
    return g_packs[index].name;
}

int storage_pack_song_count(int index)
{
    if (index < 0 || index >= g_pack_count) {
        return 0;
    }
    return g_packs[index].song_count;
}

int storage_select_pack(int index)
{
    if (index < -1 || index >= g_pack_count) {
        return 0;
    }
    g_selected_pack = index;
    rebuild_filtered();
    return 1;
}

int storage_selected_pack(void)
{
    return g_selected_pack;
}

void storage_scan(void)
{
    storage_scan_roots(g_sources, STORAGE_SOURCE_COUNT);
}

int storage_count(void)
{
    return g_filtered_count;
}

const SongEntry *storage_song(int index)
{
    if (index < 0 || index >= g_filtered_count) {
        return NULL;
    }
    return &g_songs[g_filtered[index]];
}
