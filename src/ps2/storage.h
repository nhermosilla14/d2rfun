#ifndef D2R_STORAGE_H
#define D2R_STORAGE_H

#include "core/simfile.h"

#define STORAGE_MAX_SONGS 1024
#define STORAGE_MAX_PACKS 128
#define STORAGE_PACK_NAME_LEN 96
#define STORAGE_FOLDER_LEN 256
#define STORAGE_SM_NAME_LEN 64
#define STORAGE_SOURCE_COUNT 3

enum {
    STORAGE_SOURCE_USB = 0,
    STORAGE_SOURCE_MMCE0 = 1,
    STORAGE_SOURCE_MMCE1 = 2
};

typedef struct {
    char title[SIM_TITLE_LEN];
    char artist[SIM_ARTIST_LEN];
    char pack[STORAGE_PACK_NAME_LEN];
    char folder[STORAGE_FOLDER_LEN];
    char sm_name[STORAGE_SM_NAME_LEN]; /* Selected .sm or .ssc filename. */
    char music[SIM_MUSIC_NAME_LEN];
} SongEntry;

/* Default device roots in scan order: USB mass storage, then both MMCE slots. */
const char *storage_source_root(int index);

/* Scans the default roots and fills the song table, sorted by title
 * (case-insensitive, then folder path). Missing roots yield no songs. */
void storage_scan(void);

/* Scans explicit device roots (for example "mass:", "mmce0:") looking for
 * <root>/D2R/SONGS/<pack>/<song>/, combining all results into one sorted table.
 * Empty or missing roots are ignored. */
void storage_scan_roots(const char *const *roots, int count);

/* Number of songs and entry lookup in the active pack filter (default All). */
int storage_count(void);
const SongEntry *storage_song(int index);

/* Total scanned songs across all packs, regardless of the active filter. */
int storage_total_count(void);

/* Unique packs found during the last scan, sorted case-insensitively. Packs
 * with the same name (ignoring case) from different roots are merged. */
int storage_pack_count(void);
const char *storage_pack_name(int index);
int storage_pack_song_count(int index);

/* Select the active song filter: -1 for All songs, or a pack index. Returns 0
 * for an invalid index (leaving the current filter unchanged). */
int storage_select_pack(int index);
int storage_selected_pack(void);

#endif
