#ifndef D2R_STORAGE_H
#define D2R_STORAGE_H

#include "core/simfile.h"

#define STORAGE_MAX_SONGS 64
#define STORAGE_FOLDER_LEN 256
#define STORAGE_SM_NAME_LEN 64

typedef struct {
    char title[SIM_TITLE_LEN];
    char artist[SIM_ARTIST_LEN];
    char folder[STORAGE_FOLDER_LEN];
    char sm_name[STORAGE_SM_NAME_LEN];
    char music[SIM_MUSIC_NAME_LEN];
} SongEntry;

/* Scans mass:/D2R/SONGS/<pack>/<song>/ and fills the song table, sorted by
 * title (case-insensitive, then folder). Missing directories yield no songs. */
void storage_scan(void);

int storage_count(void);
const SongEntry *storage_song(int index);

#endif
