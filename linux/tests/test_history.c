#include "history.h"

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
    char *dir = g_dir_make_tmp("search-history-XXXXXX", NULL);
    char *path = g_build_filename(dir, "history.jsonl", NULL);

    // Escaping survives quotes, backslashes and control characters.
    const char *raw = "he said \"hi\" \\ line\nnext\ttab";
    char *escaped = history_json_escape(raw);
    char *back = history_json_unescape(escaped);
    EXPECT(strcmp(back, raw) == 0, "json escape round trip");
    g_free(escaped);
    g_free(back);

    History *history = history_open(path);
    EXPECT(history_count(history) == 0, "new history is empty");

    history_add(history, "https://example.com", "Example", 100);
    history_add(history, "https://example.org/a?b=1", "A \"quoted\" title", 200);
    history_add(history, "https://example.com", "Example Again", 300);
    EXPECT(history_count(history) == 2, "same url is one entry");

    // The newer visit came first and took the new title.
    GPtrArray *all = history_suggest(history, "", 10);
    EXPECT(all->len == 2, "two rows");
    HistoryEntry *first = g_ptr_array_index(all, 0);
    EXPECT(strcmp(first->url, "https://example.com") == 0, "newest first");
    EXPECT(strcmp(first->title, "Example Again") == 0, "title updated");
    history_entries_free(all);

    GPtrArray *found = history_suggest(history, "QUOTED", 10);
    EXPECT(found->len == 1, "matches title case-insensitively");
    if (found->len == 1) {
        EXPECT(strcmp(((HistoryEntry *)g_ptr_array_index(found, 0))->url, "https://example.org/a?b=1") == 0,
               "matched url");
    }
    history_entries_free(found);

    EXPECT(history_suggest(history, "nothing-here", 10)->len == 0, "no match");
    GPtrArray *limited = history_suggest(history, "example", 1);
    EXPECT(limited->len == 1, "limit is respected");
    history_entries_free(limited);
    history_free(history);

    // Reopening reads the file back, quotes and all.
    History *again = history_open(path);
    EXPECT(history_count(again) == 2, "persisted");
    GPtrArray *rows = history_suggest(again, "quoted", 10);
    EXPECT(rows->len == 1, "quoted title persisted");
    if (rows->len == 1) {
        EXPECT(strcmp(((HistoryEntry *)g_ptr_array_index(rows, 0))->title, "A \"quoted\" title") == 0,
               "quotes unescaped");
    }
    history_entries_free(rows);
    history_free(again);

    g_remove(path);
    g_rmdir(dir);
    g_free(path);
    g_free(dir);

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("history: all passed\n");
    return 0;
}
