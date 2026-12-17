#include "downloads.h"

#include <glib/gstdio.h>
#include <stdio.h>
#include <string.h>

static int failures = 0;
#define EXPECT(cond, what)                                                       \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FAIL %s\n", what);                                  \
            failures++;                                                          \
        }                                                                        \
    } while (0)

int main(void) {
    // Speed formatting.
    EXPECT(downloads_format_speed(0) == NULL, "no speed at zero");
    char *speed = downloads_format_speed(512);
    EXPECT(speed && strcmp(speed, "512 B/s") == 0, "bytes per second");
    g_free(speed);
    speed = downloads_format_speed(1024 * 12.3);
    EXPECT(speed && strcmp(speed, "12.3 KB/s") == 0, "kilobytes per second");
    g_free(speed);
    speed = downloads_format_speed(1024 * 1024 * 1.2);
    EXPECT(speed && strcmp(speed, "1.2 MB/s") == 0, "megabytes per second");
    g_free(speed);

    // Speed from two samples; quick calls only update the sample.
    DownloadInfo *info = download_info_new("https://example.com/file.bin", "file.bin", "/tmp/file.bin");
    download_update_speed(info, 1000, 1000000);
    EXPECT(info->speed_bps == 0, "first sample sets no speed");
    download_update_speed(info, 2000, 1100000); // 100 ms, too quick
    EXPECT(info->speed_bps == 0, "quick sample ignored");
    download_update_speed(info, 3000, 2000000); // 1 s, 2000 bytes more
    EXPECT(info->speed_bps == 2000.0, "speed computed");
    info->done = TRUE;
    download_update_speed(info, 9000, 4000000);
    EXPECT(info->speed_bps == 2000.0, "finished keeps last speed");

    // Duplicate detection: active beats finished, failed/cancelled do not count.
    GPtrArray *list = g_ptr_array_new_with_free_func(download_info_free);
    DownloadInfo *done = download_info_new("https://example.com/a", "a.bin", "/tmp/a.bin");
    done->done = TRUE;
    DownloadInfo *active = download_info_new("https://example.com/b", "b.bin", "/tmp/b.bin");
    DownloadInfo *failed = download_info_new("https://example.com/c", "c.bin", "/tmp/c.bin");
    failed->failed = TRUE;
    g_ptr_array_add(list, done);
    g_ptr_array_add(list, active);
    g_ptr_array_add(list, failed);

    gboolean is_active = FALSE;
    EXPECT(downloads_find_duplicate(list, "https://example.com/a", &is_active) == done && !is_active,
           "finished duplicate found");
    EXPECT(downloads_find_duplicate(list, "https://example.com/b", &is_active) == active && is_active,
           "active duplicate flagged");
    EXPECT(downloads_find_duplicate(list, "https://example.com/c", &is_active) == NULL,
           "failed row is not a duplicate");
    EXPECT(downloads_find_duplicate(list, "https://example.com/other", &is_active) == NULL,
           "unknown url is not a duplicate");
    EXPECT(download_info_active(active), "active state");
    EXPECT(!download_info_active(done), "done is not active");
    download_info_free(info);

    // Unique paths beside existing files.
    char *dir = g_dir_make_tmp("search-downloads-XXXXXX", NULL);
    char *first = g_build_filename(dir, "report.pdf", NULL);
    g_file_set_contents(first, "x", -1, NULL);
    char *unique = downloads_unique_path(dir, "report.pdf");
    char *expected = g_build_filename(dir, "report (1).pdf", NULL);
    EXPECT(strcmp(unique, expected) == 0, "numbered beside existing file");
    g_file_set_contents(unique, "x", -1, NULL);
    g_free(unique);
    unique = downloads_unique_path(dir, "report.pdf");
    g_free(expected);
    expected = g_build_filename(dir, "report (2).pdf", NULL);
    EXPECT(strcmp(unique, expected) == 0, "second number");
    g_free(unique);
    g_free(expected);
    unique = downloads_unique_path(dir, "plain");
    expected = g_build_filename(dir, "plain", NULL);
    EXPECT(strcmp(unique, expected) == 0, "free name unchanged");
    g_free(unique);
    g_free(expected);
    // A page-supplied name cannot climb out of the folder.
    unique = downloads_unique_path(dir, "../evil.txt");
    expected = g_build_filename(dir, "evil.txt", NULL);
    EXPECT(strcmp(unique, expected) == 0, "path part stripped from name");
    g_free(unique);
    g_free(expected);

    // Removing one row and clearing the list.
    EXPECT(list->len == 3, "three rows");
    downloads_remove_index(list, 1);
    EXPECT(list->len == 2 && g_ptr_array_index(list, 0) == done && g_ptr_array_index(list, 1) == failed,
           "remove index frees and shifts");
    downloads_clear(list);
    EXPECT(list->len == 0, "clear empties");
    g_ptr_array_unref(list);

    g_remove(first);
    g_rmdir(dir);
    g_free(first);
    g_free(dir);

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("downloads: all passed\n");
    return 0;
}
