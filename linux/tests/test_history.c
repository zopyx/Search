#include "history.h"
#include "migration.h"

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

    // One typo in a word still finds the history row.
    GPtrArray *typo = history_suggest(history, "exmple", 10);
    EXPECT(typo->len >= 1, "fuzzy typo finds history");
    history_entries_free(typo);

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

    // Deleting entries, hosts and everything, each persisted.
    dir = g_dir_make_tmp("search-history-panel-XXXXXX", NULL);
    path = g_build_filename(dir, "history.jsonl", NULL);
    History *h = history_open(path);
    history_add(h, "https://example.com/a", "A", 1000000);
    history_add(h, "https://example.com/b", "B", 2000000);
    history_add(h, "https://news.example.org/x", "X", 3000000);
    history_add(h, "https://sub.example.org/y", "Y", 4000000);
    EXPECT(history_count(h) == 4, "four entries before cleanup");
    EXPECT(history_remove(h, "https://example.com/a"), "remove one entry");
    EXPECT(history_count(h) == 3, "one entry gone");
    EXPECT(!history_remove(h, "https://example.com/a"), "removing a missing url reports false");

    char *host = history_host("https://news.example.org/x?q=1");
    EXPECT(host != NULL && strcmp(host, "news.example.org") == 0, "host parsed");
    g_free(host);
    EXPECT(history_remove_host(h, "example.com") == 1, "removes the host's remaining entry");
    EXPECT(history_count(h) == 2, "other hosts kept");
    EXPECT(history_remove_host(h, "NEWS.Example.org") == 1, "host match is case-insensitive");
    EXPECT(history_remove_host(h, "sub.example.org") == 1, "removes the last host's entry");
    EXPECT(history_count(h) == 0, "all removed by host");

    history_add(h, "https://example.com/c", "C", 5000000);
    history_add(h, "https://example.com/d", "D <tag> & \"quote\"", 6000000);
    char *json = history_export_json(h);
    EXPECT(strstr(json, "\"data_type\": \"history\"") != NULL, "json has data_type");
    EXPECT(strstr(json, "\"version\": 1") != NULL, "json has version");
    EXPECT(strstr(json, "https://example.com/d") != NULL, "json has url");
    EXPECT(strstr(json, "D <tag> & \\\"quote\\\"") != NULL, "json escapes quotes");
    // Round trip: the exported JSON imports back through the migration reader.
    GError *jerr = NULL;
    GPtrArray *round = migration_history_json(json, &jerr);
    EXPECT(jerr == NULL, "history export JSON imports without error");
    EXPECT(round != NULL && round->len == 2, "history export JSON round trips two entries");
    if (round != NULL && round->len == 2) {
        ImportedPlace *p = g_ptr_array_index(round, 0);
        EXPECT(strstr(p->url, "https://example.com/") != NULL, "round-trip url");
        EXPECT(p->time == 5000000 || p->time == 6000000, "round-trip time");
    }
    migration_places_free(round);
    char *html = history_export_html(h);
    EXPECT(strstr(html, "<!DOCTYPE html>") != NULL, "html export is a document");
    EXPECT(strstr(html, "https://example.com/c") != NULL, "html has url");
    EXPECT(strstr(html, "&lt;tag&gt; &amp; &quot;quote&quot;") != NULL, "html escapes markup");
    g_free(json);
    g_free(html);

    // Bulk import saves once and dedupes against existing visits.
    const char *bulk_urls[] = { "https://bulk.example/1", "https://bulk.example/2",
                                "https://example.com/c" };
    const char *bulk_titles[] = { "Bulk 1", "Bulk 2", "C again" };
    const gint64 bulk_times[] = { 7000000, 8000000, 9000000 };
    EXPECT(history_add_many(h, bulk_urls, bulk_titles, bulk_times, 3) == 3,
           "history_add_many adds three");
    EXPECT(history_count(h) == 4, "bulk import dedupes existing URL");
    EXPECT(history_remove(h, "https://bulk.example/2"), "bulk entry removable");
    EXPECT(history_remove(h, "https://bulk.example/1"), "bulk entry 1 removable");
    EXPECT(history_remove(h, "https://example.com/c"), "bulk replacement removable");
    EXPECT(history_count(h) == 1, "one entry left after bulk cleanup");
    EXPECT(history_clear(h) == 1, "clear all reports removed");
    EXPECT(history_count(h) == 0, "clear all empties");
    history_free(h);
    History *empty = history_open(path);
    EXPECT(history_count(empty) == 0, "clear all persisted");
    history_free(empty);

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
