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
    // Persistence boundaries of a private tab: every one of these must stay
    // FALSE, while a normal tab keeps working as before.
    EXPECT(!privacy_record_history(TRUE, "https://example.com/"), "private tab not in history");
    EXPECT(!privacy_record_history(TRUE, "http://example.com/"), "private http not in history");
    EXPECT(privacy_record_history(FALSE, "https://example.com/"), "normal tab in history");
    EXPECT(privacy_record_history(FALSE, "http://example.com/"), "normal http in history");
    EXPECT(!privacy_record_history(FALSE, "search://about"), "internal page not in history");
    EXPECT(!privacy_record_history(FALSE, NULL), "null uri not in history");

    EXPECT(!privacy_save_session_tab(TRUE, "https://example.com/"), "private tab not in session");
    EXPECT(privacy_save_session_tab(FALSE, "https://example.com/"), "normal tab in session");
    EXPECT(!privacy_save_session_tab(FALSE, ""), "empty url not in session");
    EXPECT(!privacy_save_session_tab(FALSE, NULL), "null url not in session");

    EXPECT(!privacy_push_closed_tab(TRUE, "https://example.com/"), "private tab not in closed list");
    EXPECT(privacy_push_closed_tab(FALSE, "https://example.com/"), "normal tab in closed list");
    EXPECT(!privacy_push_closed_tab(FALSE, NULL), "null url not closed");

    EXPECT(!privacy_allow_bookmark(TRUE), "private tab does not write bookmarks");
    EXPECT(privacy_allow_bookmark(FALSE), "normal tab writes bookmarks");

    EXPECT(!privacy_persist_zoom(TRUE, "example.com"), "private tab does not save zoom");
    EXPECT(privacy_persist_zoom(FALSE, "example.com"), "normal tab saves zoom");
    EXPECT(!privacy_persist_zoom(FALSE, NULL), "null host no zoom");
    EXPECT(!privacy_apply_saved_zoom(TRUE, "example.com"), "private tab ignores saved zoom");
    EXPECT(privacy_apply_saved_zoom(FALSE, "example.com"), "normal tab loads saved zoom");

    EXPECT(!privacy_persist_hide(TRUE, "example.com", "#ad"), "private tab does not save hides");
    EXPECT(privacy_persist_hide(FALSE, "example.com", "#ad"), "normal tab saves hides");
    EXPECT(!privacy_persist_hide(FALSE, "", "#ad"), "empty host not saved");
    EXPECT(!privacy_persist_hide(FALSE, "example.com", ""), "empty selector not saved");

    EXPECT(!privacy_offer_passwords(TRUE), "private tab does not offer passwords");
    EXPECT(privacy_offer_passwords(FALSE), "normal tab offers passwords");
    EXPECT(!privacy_offer_autofill(TRUE), "private tab does not offer autofill");
    EXPECT(privacy_offer_autofill(FALSE), "normal tab offers autofill");

    EXPECT(!privacy_accept_download(TRUE), "private tab discards downloads");
    EXPECT(privacy_accept_download(FALSE), "normal tab accepts downloads");

    EXPECT(!privacy_allow_pin(TRUE), "private tab cannot be pinned");
    EXPECT(privacy_allow_pin(FALSE), "normal tab can be pinned");
    EXPECT(!privacy_allow_group(TRUE), "private tab cannot join a group");
    EXPECT(privacy_allow_group(FALSE), "normal tab can join a group");

    EXPECT(strcmp(privacy_blank_title(TRUE), "Private") == 0, "blank private tab title");
    EXPECT(strcmp(privacy_blank_title(FALSE), "New Tab") == 0, "blank normal tab title");
    EXPECT(strcmp(privacy_window_title(TRUE, "Bank"), "Private Tab") == 0,
           "private window title hides the page");
    EXPECT(strcmp(privacy_window_title(FALSE, "Bank"), "Bank") == 0, "normal window title");
    EXPECT(strcmp(privacy_window_title(FALSE, NULL), "Search") == 0, "window title fallback");

    // Clear browsing data: ranges and history removal.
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
