#include "privacy.h"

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
    EXPECT(strcmp(privacy_range_label(PRIVACY_RANGE_HOUR), "Last hour") == 0, "hour label");
    EXPECT(strcmp(privacy_range_label(PRIVACY_RANGE_ALL), "All time") == 0, "all label");
    EXPECT(privacy_range_span_usec(PRIVACY_RANGE_HOUR) == (gint64)G_USEC_PER_SEC * 3600, "hour span");
    EXPECT(privacy_range_span_usec(PRIVACY_RANGE_DAY) == (gint64)G_USEC_PER_SEC * 86400, "day span");
    EXPECT(privacy_range_span_usec(PRIVACY_RANGE_ALL) == 0, "all span");
    EXPECT(privacy_range_cutoff_usec(PRIVACY_RANGE_ALL, 1000) == 0, "all cutoff");
    EXPECT(privacy_range_cutoff_usec(PRIVACY_RANGE_HOUR, (gint64)10 * G_USEC_PER_SEC * 3600) ==
               (gint64)9 * G_USEC_PER_SEC * 3600,
           "hour cutoff");

    char *dir = g_dir_make_tmp("search-privacy-XXXXXX", NULL);
    char *path = g_build_filename(dir, "history.jsonl", NULL);
    History *history = history_open(path);
    gint64 now = (gint64)100 * G_USEC_PER_SEC * 86400; // day 100
    history_add(history, "https://old.test/", "Old", now - (gint64)10 * G_USEC_PER_SEC * 86400);
    history_add(history, "https://week.test/", "Week", now - (gint64)3 * G_USEC_PER_SEC * 86400);
    history_add(history, "https://day.test/", "Day", now - (gint64)2 * G_USEC_PER_SEC * 3600);
    history_add(history, "https://hour.test/", "Hour", now - 60 * G_USEC_PER_SEC);
    EXPECT(history_count(history) == 4, "four visits");

    // Last hour clears only the newest.
    EXPECT(privacy_history_clear(history, PRIVACY_RANGE_HOUR, now) == 1, "hour clears one");
    EXPECT(history_count(history) == 3, "three left");
    EXPECT(privacy_history_clear(history, PRIVACY_RANGE_WEEK, now) == 2, "week clears two more");
    EXPECT(history_count(history) == 1, "one left");
    EXPECT(privacy_history_clear(history, PRIVACY_RANGE_ALL, now) == 1, "all clears rest");
    EXPECT(history_count(history) == 0, "history empty");

    // The clear is written to disk, so it survives a restart.
    history_add(history, "https://keep.test/", "Keep", now);
    history_add(history, "https://gone.test/", "Gone", now);
    EXPECT(privacy_history_clear(history, PRIVACY_RANGE_DAY, now + 1) == 2, "day clears both");
    history_free(history);
    History *reopened = history_open(path);
    EXPECT(history_count(reopened) == 0, "clear persisted");

    history_add(reopened, "https://one.test/", "One", now);
    EXPECT(privacy_history_clear_all(reopened) == 1, "clear all");
    EXPECT(history_count(reopened) == 0, "empty after clear all");
    history_free(reopened);

    g_remove(path);
    g_rmdir(dir);
    g_free(path);
    g_free(dir);

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("privacy: all passed\n");
    return 0;
}
