#include "screenshots.h"

#include <glib/gstdio.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <utime.h>

static int failures = 0;
#define EXPECT(cond, what)                                                       \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FAIL %s\n", what);                                  \
            failures++;                                                          \
        }                                                                        \
    } while (0)

static void set_mtime(const char *path, time_t when) {
    struct utimbuf times = {when, when};
    utime(path, &times);
}

static void touch(const char *dir, const char *name, const char *content) {
    char *path = g_build_filename(dir, name, NULL);
    g_file_set_contents(path, content, -1, NULL);
    g_free(path);
}

static char *last_uri = NULL;
static int launcher_calls = 0;
static gboolean launch_fails = FALSE;

static gboolean test_launcher(const char *uri, GError **error) {
    launcher_calls++;
    g_free(last_uri);
    last_uri = g_strdup(uri);
    if (launch_fails) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "no handler");
        return FALSE;
    }
    return TRUE;
}

int main(void) {
    // Naming rules: Mac and desktop screenshot names pass, other images and
    // recordings do not.
    const char *valid[] = {
        "Screenshot 2026-11-25 at 22.33.22.png",
        "Screen Shot 2019-01-02 at 10.00.00.png",
        "Capture d’écran 2026-11-25 à 22.33.22.png",
        "Capture d'écran 2026-11-25 à 22.33.22.png",
        "Bildschirmfoto 2026-11-25 um 22.33.22.png",
        "Bildschirmfoto vom 2026-11-25 um 22-33-22.png",
        "Screenshot from 2024-01-01 12-00-00.png",
        "Screenshot_20240101_120000.png",
        "screenshot-20261219-043000.png",
        "截屏2026-11-25 22.33.22.png",
        NULL,
    };
    for (int i = 0; valid[i] != NULL; i++) {
        EXPECT(screenshots_name_matches(valid[i]), valid[i]);
        EXPECT(screenshots_is_screenshot(valid[i]), valid[i]);
    }
    const char *invalid[] = {
        "Screenshot.png", "Screenshots of the app.png", "holiday.png",
        "Screenshot tips 2026.png", "Screenshot", "screenshot-.png", NULL,
    };
    for (int i = 0; invalid[i] != NULL; i++) {
        EXPECT(!screenshots_name_matches(invalid[i]), invalid[i]);
        EXPECT(!screenshots_is_screenshot(invalid[i]), invalid[i]);
    }
    EXPECT(!screenshots_is_screenshot("Screenshot 2026-11-25 at 22.40.00.mov"), "movie is not a screenshot");
    EXPECT(!screenshots_is_screenshot("notes.txt"), "text file is not a screenshot");
    EXPECT(!screenshots_is_screenshot(NULL), "NULL name is not a screenshot");
    EXPECT(screenshots_is_image_kind("Shot.PNG"), "upper-case kind");
    EXPECT(!screenshots_is_image_kind("archive.zip"), "zip is not an image");

    // Listing: newest first, hidden/non-regular/non-screenshot skipped,
    // duplicate folders and missing folders handled.
    char *dir_a = g_dir_make_tmp("search-shots-a-XXXXXX", NULL);
    char *dir_b = g_dir_make_tmp("search-shots-b-XXXXXX", NULL);
    touch(dir_a, "Screenshot 2026-11-25 at 10.00.00.png", "1");
    touch(dir_a, "screenshot-20261219-043000.png", "2");
    touch(dir_a, "Screenshot 2026-11-25 at 12.00.00.png", "3");
    touch(dir_a, "Screenshot 2026-11-25 at 11.00.00.mov", "4");
    touch(dir_a, ".Screenshot 2026-11-25 at 09.00.00.png", "5");
    touch(dir_a, "holiday.png", "6");
    touch(dir_a, "notes.txt", "7");
    char *folder_named_shot = g_build_filename(dir_a, "Screenshot 2026-11-25 at 13.00.00.png", NULL);
    g_mkdir(folder_named_shot, 0700);
    g_free(folder_named_shot);
    touch(dir_b, "Bildschirmfoto vom 2026-11-25 um 22-33-22.png", "8");

    char *p1 = g_build_filename(dir_a, "Screenshot 2026-11-25 at 10.00.00.png", NULL);
    char *p2 = g_build_filename(dir_a, "screenshot-20261219-043000.png", NULL);
    char *p3 = g_build_filename(dir_a, "Screenshot 2026-11-25 at 12.00.00.png", NULL);
    char *p4 = g_build_filename(dir_b, "Bildschirmfoto vom 2026-11-25 um 22-33-22.png", NULL);
    set_mtime(p1, 1000);
    set_mtime(p2, 2000);
    set_mtime(p3, 3000);
    set_mtime(p4, 2500);

    const char *dirs[] = {dir_a, dir_b, dir_a, "/no/such/search-shots-dir", NULL};
    GPtrArray *list = screenshots_list_dirs(dirs, 5);
    EXPECT(list != NULL, "list returns an array");
    EXPECT(list->len == 4, "four screenshots listed");
    if (list->len == 4) {
        ScreenshotEntry *e0 = g_ptr_array_index(list, 0);
        ScreenshotEntry *e1 = g_ptr_array_index(list, 1);
        ScreenshotEntry *e2 = g_ptr_array_index(list, 2);
        ScreenshotEntry *e3 = g_ptr_array_index(list, 3);
        EXPECT(strcmp(e0->name, "Screenshot 2026-11-25 at 12.00.00.png") == 0, "newest first");
        EXPECT(strcmp(e1->name, "Bildschirmfoto vom 2026-11-25 um 22-33-22.png") == 0, "second newest");
        EXPECT(strcmp(e2->name, "screenshot-20261219-043000.png") == 0, "own capture listed");
        EXPECT(strcmp(e3->name, "Screenshot 2026-11-25 at 10.00.00.png") == 0, "oldest last");
        EXPECT(strcmp(e0->path, p3) == 0 && e0->mtime_us >= (gint64)3000 * G_USEC_PER_SEC, "entry keeps path and time");
    }
    g_ptr_array_unref(list);

    GPtrArray *empty = screenshots_list_dirs(NULL, 0);
    EXPECT(empty != NULL && empty->len == 0, "empty dirs list");
    g_ptr_array_unref(empty);
    char *empty_dir = g_dir_make_tmp("search-shots-empty-XXXXXX", NULL);
    const char *only_empty[] = {empty_dir};
    empty = screenshots_list_dirs(only_empty, 1);
    EXPECT(empty->len == 0, "empty folder lists nothing");
    g_ptr_array_unref(empty);
    g_rmdir(empty_dir);
    g_free(empty_dir);

    // Desktop folder selection: override wins, then Pictures/Screenshots,
    // then Pictures, then Desktop, then ~/Desktop.
    char *pick_home = g_dir_make_tmp("search-shots-home-XXXXXX", NULL);
    char *pick_pics = g_build_filename(pick_home, "Pictures", NULL);
    char *pick_shots = g_build_filename(pick_pics, "Screenshots", NULL);
    char *pick_desk = g_build_filename(pick_home, "Desktop", NULL);
    g_mkdir(pick_pics, 0700);
    g_mkdir(pick_desk, 0700);
    g_mkdir(pick_shots, 0700);
    char *picked = screenshots_desktop_dir_from("/explicit/override", pick_pics, pick_desk, pick_home);
    EXPECT(g_strcmp0(picked, "/explicit/override") == 0, "desktop folder override wins");
    g_free(picked);
    picked = screenshots_desktop_dir_from(NULL, pick_pics, pick_desk, pick_home);
    EXPECT(g_strcmp0(picked, pick_shots) == 0, "Pictures/Screenshots preferred");
    g_free(picked);
    g_rmdir(pick_shots);
    picked = screenshots_desktop_dir_from("", pick_pics, pick_desk, pick_home);
    EXPECT(g_strcmp0(picked, pick_pics) == 0, "Pictures folder when Screenshots is missing");
    g_free(picked);
    g_rmdir(pick_pics);
    picked = screenshots_desktop_dir_from(NULL, pick_pics, pick_desk, pick_home);
    EXPECT(g_strcmp0(picked, pick_desk) == 0, "Desktop folder when Pictures is missing");
    g_free(picked);
    g_rmdir(pick_desk);
    char *pick_fallback = g_build_filename(pick_home, "Desktop", NULL);
    picked = screenshots_desktop_dir_from(NULL, pick_pics, pick_desk, pick_home);
    EXPECT(g_strcmp0(picked, pick_fallback) == 0, "home Desktop fallback");
    g_free(picked);
    g_free(pick_fallback);
    g_free(pick_shots);
    g_free(pick_pics);
    g_free(pick_desk);
    g_rmdir(pick_home);
    g_free(pick_home);

    // Desktop folder: the override wins.
    g_setenv("SEARCH_SCREENSHOT_DIR", dir_a, TRUE);
    char *desktop = screenshots_desktop_dir();
    EXPECT(g_strcmp0(desktop, dir_a) == 0, "SEARCH_SCREENSHOT_DIR selects the folder");
    g_free(desktop);
    g_unsetenv("SEARCH_SCREENSHOT_DIR");
    char *downloads = screenshots_download_dir();
    EXPECT(downloads != NULL && downloads[0] != '\0', "downloads folder resolved");
    g_free(downloads);

    // Actions: open and reveal hand the right URI to the launcher; a missing
    // file reports an error without launching anything.
    screenshots_set_launcher(test_launcher);
    GError *error = NULL;
    char *missing = g_build_filename(dir_a, "Screenshot 2026-11-25 at 23.59.59.png", NULL);
    launcher_calls = 0;
    EXPECT(!screenshots_open(missing, &error), "open missing fails");
    EXPECT(error != NULL, "open missing sets an error");
    if (error != NULL) g_clear_error(&error);
    EXPECT(launcher_calls == 0, "open missing does not launch");
    EXPECT(!screenshots_reveal("/no/such/search-shots-file.png", &error), "reveal missing folder fails");
    EXPECT(error != NULL, "reveal missing sets an error");
    if (error != NULL) g_clear_error(&error);
    g_free(missing);

    EXPECT(screenshots_open(p1, &error), "open existing screenshot");
    EXPECT(error == NULL, "open produces no error");
    EXPECT(launcher_calls == 1 && last_uri != NULL && strstr(last_uri, "Screenshot%202026-11-25") != NULL,
           "open passes the file URI");
    EXPECT(screenshots_reveal(p1, &error), "reveal existing screenshot");
    EXPECT(error == NULL, "reveal produces no error");
    char *dir_uri = g_filename_to_uri(dir_a, NULL, NULL);
    EXPECT(last_uri != NULL && strcmp(last_uri, dir_uri) == 0, "reveal opens the containing folder");
    g_free(dir_uri);
    launch_fails = TRUE;
    EXPECT(!screenshots_open(p1, &error), "launcher failure propagates");
    EXPECT(error != NULL, "launcher failure sets an error");
    if (error != NULL) g_clear_error(&error);
    launch_fails = FALSE;
    screenshots_set_launcher(NULL);

    // Remove deletes the file; a second call reports the missing file.
    char *victim = g_build_filename(dir_a, "screenshot-20261219-050000.png", NULL);
    g_file_set_contents(victim, "x", -1, NULL);
    EXPECT(screenshots_remove(victim, &error), "remove existing screenshot");
    EXPECT(error == NULL, "remove produces no error");
    EXPECT(!g_file_test(victim, G_FILE_TEST_EXISTS), "removed file is gone");
    EXPECT(!screenshots_remove(victim, &error), "remove missing screenshot fails");
    EXPECT(error != NULL, "remove missing sets an error");
    if (error != NULL) g_clear_error(&error);
    EXPECT(!screenshots_remove("", &error) && error != NULL, "remove empty path fails");
    if (error != NULL) g_clear_error(&error);
    EXPECT(!screenshots_remove(NULL, &error) && error != NULL, "remove NULL path fails");
    if (error != NULL) g_clear_error(&error);
    g_free(victim);

    // Clean up.
    g_remove(p1);
    g_remove(p2);
    g_remove(p3);
    g_remove(p4);
    char *hidden = g_build_filename(dir_a, ".Screenshot 2026-11-25 at 09.00.00.png", NULL);
    g_remove(hidden);
    g_free(hidden);
    char *movie = g_build_filename(dir_a, "Screenshot 2026-11-25 at 11.00.00.mov", NULL);
    g_remove(movie);
    g_free(movie);
    char *holiday = g_build_filename(dir_a, "holiday.png", NULL);
    g_remove(holiday);
    g_free(holiday);
    char *notes = g_build_filename(dir_a, "notes.txt", NULL);
    g_remove(notes);
    g_free(notes);
    folder_named_shot = g_build_filename(dir_a, "Screenshot 2026-11-25 at 13.00.00.png", NULL);
    g_rmdir(folder_named_shot);
    g_free(folder_named_shot);
    g_rmdir(dir_a);
    g_rmdir(dir_b);
    g_free(p1);
    g_free(p2);
    g_free(p3);
    g_free(p4);
    g_free(dir_a);
    g_free(dir_b);
    g_free(last_uri);

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("screenshots: all passed\n");
    return 0;
}
