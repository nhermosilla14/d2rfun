#define _POSIX_C_SOURCE 200809L

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "ps2/storage.h"

static int tests_run;
static int failures;
static const char *current_test;

static void fail_check(const char *expr, int line)
{
    printf("FAIL [%s] line %d: %s\n", current_test, line, expr);
    failures++;
}

#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            fail_check(#cond, __LINE__); \
        } \
    } while (0)

static void run_test(const char *name, void (*fn)(void))
{
    current_test = name;
    tests_run++;
    fn();
}

static const char *const SIMPLE_SM =
    "#TITLE:%s;\n"
    "#ARTIST:%s;\n"
    "#MUSIC:%s;\n"
    "#OFFSET:0;\n"
    "#BPMS:0=120;\n"
    "#STOPS:;\n"
    "#NOTES:\n"
    "     dance-single:\n"
    "     :\n"
    "     Easy:\n"
    "     1:\n"
    "     0,0,0,0,0:\n"
    "1000\n"
    "0100\n"
    "0010\n"
    "0001\n"
    ";\n";

static const char *const SIMPLE_SSC =
    "#VERSION:0.83;\n"
    "#TITLE:%s;\n"
    "#ARTIST:%s;\n"
    "#MUSIC:%s;\n"
    "#OFFSET:0;\n"
    "#BPMS:0=120;\n"
    "#STOPS:;\n"
    "#NOTEDATA:;\n"
    "#STEPSTYPE:dance-single;\n"
    "#DIFFICULTY:Easy;\n"
    "#METER:1;\n"
    "#NOTES:\n"
    "1000\n"
    ";\n";

static int make_dirs(const char *path)
{
    char buffer[512];
    size_t i;
    size_t length = strlen(path);

    if (length >= sizeof(buffer)) {
        return 0;
    }
    memcpy(buffer, path, length + 1);
    for (i = 1; i < length; i++) {
        if (buffer[i] == '/') {
            buffer[i] = '\0';
            if (mkdir(buffer, 0755) != 0) {
                struct stat st;
                if (stat(buffer, &st) != 0 || !S_ISDIR(st.st_mode)) {
                    return 0;
                }
            }
            buffer[i] = '/';
        }
    }
    if (mkdir(buffer, 0755) != 0) {
        struct stat st;
        if (stat(buffer, &st) != 0 || !S_ISDIR(st.st_mode)) {
            return 0;
        }
    }
    return 1;
}

static int write_text_file(const char *path, const char *text)
{
    FILE *file = fopen(path, "wb");

    if (!file) {
        return 0;
    }
    fwrite(text, 1, strlen(text), file);
    fclose(file);
    return 1;
}

static int write_song(const char *root, const char *pack, const char *song,
                      const char *title, const char *artist, const char *music)
{
    char dir[512];
    char sm_path[512];
    char content[512];

    snprintf(dir, sizeof(dir), "%s/D2R/SONGS/%s/%s", root, pack, song);
    if (!make_dirs(dir)) {
        return 0;
    }
    snprintf(sm_path, sizeof(sm_path), "%s/%s.sm", dir, song);
    snprintf(content, sizeof(content), SIMPLE_SM, title, artist, music);
    return write_text_file(sm_path, content);
}

static int write_song_file(const char *root, const char *pack,
                           const char *song, const char *filename,
                           const char *content)
{
    char dir[512];
    char path[512];
    int written;

    written = snprintf(dir, sizeof(dir), "%s/D2R/SONGS/%s/%s", root, pack,
                       song);
    if (written < 0 || (size_t)written >= sizeof(dir)) {
        return 0;
    }
    if (!make_dirs(dir)) {
        return 0;
    }
    written = snprintf(path, sizeof(path), "%s/%s", dir, filename);
    if (written < 0 || (size_t)written >= sizeof(path)) {
        return 0;
    }
    return write_text_file(path, content);
}

static void remove_tree(const char *path)
{
    struct stat st;

    if (stat(path, &st) != 0) {
        return;
    }
    if (S_ISDIR(st.st_mode)) {
        DIR *dir = opendir(path);

        if (dir) {
            struct dirent *entry;
            while ((entry = readdir(dir)) != NULL) {
                char child[512];
                if (strcmp(entry->d_name, ".") == 0 ||
                    strcmp(entry->d_name, "..") == 0) {
                    continue;
                }
                snprintf(child, sizeof(child), "%s/%s", path, entry->d_name);
                remove_tree(child);
            }
            closedir(dir);
        }
        rmdir(path);
    } else {
        unlink(path);
    }
}

static void test_default_roots(void)
{
    CHECK(STORAGE_SOURCE_COUNT == 3);
    CHECK(strcmp(storage_source_root(STORAGE_SOURCE_USB), "mass:") == 0);
    CHECK(strcmp(storage_source_root(STORAGE_SOURCE_MMCE0), "mmce0:") == 0);
    CHECK(strcmp(storage_source_root(STORAGE_SOURCE_MMCE1), "mmce1:") == 0);
    CHECK(storage_source_root(-1) == NULL);
    CHECK(storage_source_root(STORAGE_SOURCE_COUNT) == NULL);
}

static void test_combined_root_scan(void)
{
    char base[] = "/tmp/d2r-storage-XXXXXX";
    char usb[256];
    char mmce0[256];
    char mmce1[256];
    char empty[256];
    const char *roots[4];
    const SongEntry *song;

    if (!mkdtemp(base)) {
        CHECK(0);
        return;
    }
    snprintf(usb, sizeof(usb), "%s/usb", base);
    snprintf(mmce0, sizeof(mmce0), "%s/mmce0", base);
    snprintf(mmce1, sizeof(mmce1), "%s/mmce1", base);
    snprintf(empty, sizeof(empty), "%s/empty", base);
    if (!make_dirs(empty)) {
        CHECK(0);
        remove_tree(base);
        return;
    }

    CHECK(write_song(usb, "PackA", "Beta", "Beta", "USB Artist", "beta.wav"));
    CHECK(write_song(usb, "PackA", "Delta", "delta", "USB Delta", "delta.wav"));
    CHECK(write_song(mmce0, "PackB", "Alpha", "Alpha", "MMCE Artist", "alpha.wav"));

    {
        char dir[256];
        char sm_path[256];

        snprintf(dir, sizeof(dir), "%s/D2R/SONGS/PackB/Gamma", mmce0);
        CHECK(make_dirs(dir));
        snprintf(sm_path, sizeof(sm_path), "%s/Gamma.sm", dir);
        CHECK(write_text_file(sm_path, "not a simfile\n"));
    }

    roots[0] = usb;
    roots[1] = mmce0;
    roots[2] = mmce1;
    roots[3] = empty;
    storage_scan_roots(roots, 4);

    CHECK(storage_count() == 4);
    song = storage_song(0);
    CHECK(song != NULL && strcmp(song->title, "Alpha") == 0);
    CHECK(song != NULL && strcmp(song->artist, "MMCE Artist") == 0);
    CHECK(song != NULL && strcmp(song->music, "alpha.wav") == 0);
    CHECK(song != NULL && strcmp(song->sm_name, "Alpha.sm") == 0);
    CHECK(song != NULL && strstr(song->folder, "/mmce0/D2R/SONGS/PackB/Alpha") != NULL);
    song = storage_song(1);
    CHECK(song != NULL && strcmp(song->title, "Beta") == 0);
    CHECK(song != NULL && strstr(song->folder, "/usb/D2R/SONGS/PackA/Beta") != NULL);
    song = storage_song(2);
    CHECK(song != NULL && strcmp(song->title, "delta") == 0);
    CHECK(song != NULL && strstr(song->folder, "/usb/D2R/SONGS/PackA/Delta") != NULL);
    song = storage_song(3);
    CHECK(song != NULL && strcmp(song->title, "Gamma") == 0);
    CHECK(song != NULL && song->artist[0] == '\0');
    CHECK(song != NULL && strstr(song->folder, "/mmce0/D2R/SONGS/PackB/Gamma") != NULL);
    CHECK(storage_song(-1) == NULL);
    CHECK(storage_song(4) == NULL);

    CHECK(storage_total_count() == 4);
    CHECK(storage_pack_count() == 2);
    CHECK(storage_selected_pack() == -1);
    CHECK(strcmp(storage_pack_name(0), "PackA") == 0);
    CHECK(strcmp(storage_pack_name(1), "PackB") == 0);
    CHECK(storage_pack_song_count(0) == 2);
    CHECK(storage_pack_song_count(1) == 2);
    CHECK(storage_pack_name(-1) == NULL);
    CHECK(storage_pack_name(2) == NULL);
    CHECK(storage_pack_song_count(2) == 0);
    CHECK(storage_select_pack(1));
    CHECK(storage_selected_pack() == 1);
    CHECK(storage_count() == 2);
    CHECK(storage_song(0) != NULL && strcmp(storage_song(0)->title, "Alpha") == 0);
    CHECK(storage_song(1) != NULL && strcmp(storage_song(1)->title, "Gamma") == 0);
    CHECK(storage_song(2) == NULL);
    CHECK(storage_select_pack(0));
    CHECK(storage_count() == 2);
    CHECK(storage_song(0) != NULL && strcmp(storage_song(0)->title, "Beta") == 0);
    CHECK(storage_song(1) != NULL && strcmp(storage_song(1)->title, "delta") == 0);
    CHECK(!storage_select_pack(2));
    CHECK(storage_selected_pack() == 0);
    CHECK(!storage_select_pack(-2));
    CHECK(storage_select_pack(-1));
    CHECK(storage_count() == 4);

    storage_scan_roots(roots, 0);
    CHECK(storage_count() == 0);
    storage_scan_roots(NULL, 3);
    CHECK(storage_count() == 0);

    remove_tree(base);
}

static void test_ssc_scan_and_preference(void)
{
    char base[] = "/tmp/d2r-storage-XXXXXX";
    char usb[256];
    const char *roots[1];
    char content[512];
    const SongEntry *song;

    if (!mkdtemp(base)) {
        CHECK(0);
        return;
    }
    snprintf(usb, sizeof(usb), "%s/usb", base);

    snprintf(content, sizeof(content), SIMPLE_SSC, "Ssc Title",
             "Artist Only", "only.wav");
    CHECK(write_song_file(usb, "Pack", "SscOnly", "SscOnly.ssc", content));

    snprintf(content, sizeof(content), SIMPLE_SSC, "Ssc Title",
             "Artist Both", "both.wav");
    CHECK(write_song_file(usb, "Pack", "Both", "Both.ssc", content));
    snprintf(content, sizeof(content), SIMPLE_SM, "Sm Title", "Sm Artist",
             "sm.wav");
    CHECK(write_song_file(usb, "Pack", "Both", "Both.sm", content));

    snprintf(content, sizeof(content), SIMPLE_SSC, "Upper Ssc", "Upper Artist",
             "upper.wav");
    CHECK(write_song_file(usb, "Pack", "Upper", "UPPER.SSC", content));

    CHECK(write_song_file(usb, "Pack", "Invalid", "Invalid.ssc",
                          "not a simfile\n"));
    snprintf(content, sizeof(content), SIMPLE_SM, "Sm Fallback", "Sm Artist",
             "sm.wav");
    CHECK(write_song_file(usb, "Pack", "Invalid", "Invalid.sm", content));

    snprintf(content, sizeof(content), SIMPLE_SSC, "Lower", "Ssc Lower",
             "lower.wav");
    CHECK(write_song_file(usb, "Pack", "MultiSsc", "a.ssc", content));
    snprintf(content, sizeof(content), SIMPLE_SSC, "A", "Ssc A", "a.wav");
    CHECK(write_song_file(usb, "Pack", "MultiSsc", "A.ssc", content));
    snprintf(content, sizeof(content), SIMPLE_SSC, "B", "Ssc B", "b.wav");
    CHECK(write_song_file(usb, "Pack", "MultiSsc", "b.ssc", content));

    snprintf(content, sizeof(content), SIMPLE_SM, "Z", "Sm Z", "z.wav");
    CHECK(write_song_file(usb, "Pack", "MultiSm", "z.sm", content));
    snprintf(content, sizeof(content), SIMPLE_SM, "B", "Sm B", "b.wav");
    CHECK(write_song_file(usb, "Pack", "MultiSm", "B.sm", content));

    roots[0] = usb;
    storage_scan_roots(roots, 1);
    CHECK(storage_count() == 6);

    song = storage_song(0);
    CHECK(song != NULL && strcmp(song->title, "A") == 0);
    CHECK(song != NULL && strcmp(song->sm_name, "A.ssc") == 0);
    CHECK(song != NULL && strcmp(song->artist, "Ssc A") == 0);
    CHECK(song != NULL && strcmp(song->music, "a.wav") == 0);

    song = storage_song(1);
    CHECK(song != NULL && strcmp(song->title, "B") == 0);
    CHECK(song != NULL && strcmp(song->sm_name, "B.sm") == 0);
    CHECK(song != NULL && strcmp(song->artist, "Sm B") == 0);
    CHECK(song != NULL && strcmp(song->music, "b.wav") == 0);

    song = storage_song(2);
    CHECK(song != NULL && strcmp(song->title, "Invalid") == 0);
    CHECK(song != NULL && strcmp(song->sm_name, "Invalid.ssc") == 0);
    CHECK(song != NULL && song->artist[0] == '\0');
    CHECK(song != NULL && song->music[0] == '\0');

    song = storage_song(3);
    CHECK(song != NULL && strcmp(song->title, "Ssc Title") == 0);
    CHECK(song != NULL && strcmp(song->artist, "Artist Both") == 0);
    CHECK(song != NULL && strcmp(song->music, "both.wav") == 0);
    CHECK(song != NULL && strcmp(song->sm_name, "Both.ssc") == 0);

    song = storage_song(4);
    CHECK(song != NULL && strcmp(song->title, "Ssc Title") == 0);
    CHECK(song != NULL && strcmp(song->artist, "Artist Only") == 0);
    CHECK(song != NULL && strcmp(song->music, "only.wav") == 0);
    CHECK(song != NULL && strcmp(song->sm_name, "SscOnly.ssc") == 0);

    song = storage_song(5);
    CHECK(song != NULL && strcmp(song->title, "Upper Ssc") == 0);
    CHECK(song != NULL && strcmp(song->sm_name, "UPPER.SSC") == 0);

    remove_tree(base);
}

static void test_large_combined_library(void)
{
    char base[] = "/tmp/d2r-storage-XXXXXX";
    char usb[256];
    const char *roots[1];
    int i;

    if (!mkdtemp(base)) {
        CHECK(0);
        return;
    }
    snprintf(usb, sizeof(usb), "%s/usb", base);
    for (i = 0; i < 80; i++) {
        char song[32];
        char title[32];

        snprintf(song, sizeof(song), "Song%02d", i);
        snprintf(title, sizeof(title), "Track %02d", i);
        CHECK(write_song(usb, "Many", song, title, "Artist", "audio.wav"));
    }
    roots[0] = usb;
    storage_scan_roots(roots, 1);
    CHECK(storage_count() == 80);
    CHECK(storage_song(0) != NULL &&
          strcmp(storage_song(0)->title, "Track 00") == 0);
    CHECK(storage_song(79) != NULL &&
          strcmp(storage_song(79)->title, "Track 79") == 0);
    CHECK(storage_song(79) != NULL &&
          strstr(storage_song(79)->folder, "/usb/D2R/SONGS/Many/Song79") != NULL);
    CHECK(storage_song(80) == NULL);
    remove_tree(base);
}

int main(void)
{
    run_test("default_roots", test_default_roots);
    run_test("combined_root_scan", test_combined_root_scan);
    run_test("ssc_scan_and_preference", test_ssc_scan_and_preference);
    run_test("large_combined_library", test_large_combined_library);

    printf("%d tests run, %d failures\n", tests_run, failures);
    return failures ? 1 : 0;
}
