#include "history.h"
#include "migration.h"
#include "atrest.h"

#include <glib/gstdio.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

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

    // At-rest encryption: sealed history does not reveal URLs, reloads with the
    // key, stays 0600 and can be migrated back to plain text and sealed again.
    dir = g_dir_make_tmp("search-history-atrest-XXXXXX", NULL);
    path = g_build_filename(dir, "history.jsonl", NULL);
    guint8 key[ATREST_KEY_SIZE];
    for (guint i = 0; i < ATREST_KEY_SIZE; i++) key[i] = (guint8)(i + 11);
    History *secure = history_open_ex(path, key, TRUE);
    history_add(secure, "https://secret.example.test/page", "Secret Page", 7000000);
    EXPECT(history_count(secure) == 1, "encrypted history has entry");
    history_free(secure);

    GStatBuf st;
    EXPECT(g_stat(path, &st) == 0 && (st.st_mode & 0777) == 0600, "encrypted history mode 0600");
    char *sealed_raw = NULL;
    gsize sealed_raw_len = 0;
    EXPECT(g_file_get_contents(path, &sealed_raw, &sealed_raw_len, NULL), "read sealed history raw");
    EXPECT(atrest_is_encrypted((const guint8 *)sealed_raw, sealed_raw_len), "history file is sealed");
    EXPECT(strstr(sealed_raw, "secret.example.test") == NULL, "history file hides url and title");
    g_free(sealed_raw);

    History *reopened = history_open_ex(path, key, TRUE);
    EXPECT(history_count(reopened) == 1, "encrypted history reloads");
    GPtrArray *secret_rows = history_suggest(reopened, "secret", 10);
    EXPECT(secret_rows->len == 1, "encrypted history searchable");
    history_entries_free(secret_rows);

    // Turning encryption off rewrites the file as plain text with 0600.
    history_set_encryption(reopened, NULL, FALSE);
    sealed_raw = NULL;
    sealed_raw_len = 0;
    EXPECT(g_file_get_contents(path, &sealed_raw, &sealed_raw_len, NULL), "read plain history raw");
    EXPECT(!atrest_is_encrypted((const guint8 *)sealed_raw, sealed_raw_len), "history plain after migration");
    EXPECT(strstr(sealed_raw, "secret.example.test") != NULL, "plain history shows url again");
    g_free(sealed_raw);
    EXPECT(g_stat(path, &st) == 0 && (st.st_mode & 0777) == 0600, "plain migrated history mode 0600");

    // Plain legacy file opened with encryption on still reads and seals on save.
    history_free(reopened);
    History *legacy = history_open_ex(path, key, TRUE);
    EXPECT(history_count(legacy) == 1, "legacy plain history loads with encryption on");
    history_add(legacy, "https://second.example.test/", "Second", 8000000);
    history_free(legacy);
    sealed_raw = NULL;
    EXPECT(g_file_get_contents(path, &sealed_raw, &sealed_raw_len, NULL), "read migrated sealed history");
    EXPECT(atrest_is_encrypted((const guint8 *)sealed_raw, sealed_raw_len), "legacy history sealed on save");
    g_free(sealed_raw);

    g_remove(path);
    g_rmdir(dir);
    g_free(path);
    g_free(dir);

    // ── History cap: memory and reload keep HISTORY_MOST (5000) rows ─────
    // Linux uses a fixed newest-first cap (Mac HistoryCapTests checks its
    // memory cap/slack; there is no frequency ranking here).
    dir = g_dir_make_tmp("search-history-cap-XXXXXX", NULL);
    path = g_build_filename(dir, "history.jsonl", NULL);
    History *capped = history_open(path);
    const guint total = 5200;
    const char **cap_urls = g_new0(const char *, total);
    const char **cap_titles = g_new0(const char *, total);
    gint64 *cap_times = g_new0(gint64, total);
    char **cap_url_storage = g_new0(char *, total);
    char **cap_title_storage = g_new0(char *, total);
    for (guint i = 0; i < total; i++) {
        cap_url_storage[i] = g_strdup_printf("https://site%u.example/", i);
        cap_title_storage[i] = g_strdup_printf("Site %u", i);
        cap_urls[i] = cap_url_storage[i];
        cap_titles[i] = cap_title_storage[i];
        cap_times[i] = (gint64)(i + 1);
    }
    EXPECT(history_add_many(capped, cap_urls, cap_titles, cap_times, total) == total,
           "cap batch adds every valid visit");
    EXPECT(history_count(capped) == 5000, "history cap holds at 5000");
    GPtrArray *cap_rows = history_suggest(capped, "", 6000);
    EXPECT(cap_rows->len == 5000, "cap rows returned");
    if (cap_rows->len == 5000) {
        HistoryEntry *newest = g_ptr_array_index(cap_rows, 0);
        HistoryEntry *oldest = g_ptr_array_index(cap_rows, 4999);
        EXPECT(strcmp(newest->url, "https://site5199.example/") == 0, "newest visit survives at the front");
        EXPECT(strcmp(oldest->url, "https://site200.example/") == 0, "oldest visits beyond the cap were dropped");
        EXPECT(strcmp(oldest->title, "Site 200") == 0, "titles follow surviving entries");
    }
    history_entries_free(cap_rows);

    // Revisiting an existing url moves it to the front and keeps the cap.
    history_add(capped, "https://site2500.example/", "Updated site", 999999999);
    EXPECT(history_count(capped) == 5000, "revising a url keeps the cap");
    cap_rows = history_suggest(capped, "", 6000);
    EXPECT(cap_rows->len == 5000 && strcmp(((HistoryEntry *)g_ptr_array_index(cap_rows, 0))->url,
                                           "https://site2500.example/") == 0,
           "revised url moves to the front");
    EXPECT(cap_rows->len == 5000 &&
               strcmp(((HistoryEntry *)g_ptr_array_index(cap_rows, 0))->title, "Updated site") == 0,
           "revised url takes the new title");
    EXPECT(cap_rows->len == 5000 &&
               strcmp(((HistoryEntry *)g_ptr_array_index(cap_rows, 4999))->url,
                      "https://site200.example/") == 0,
           "revision did not drop an extra entry");
    history_entries_free(cap_rows);

    // A brand-new visit past the cap drops the oldest entry.
    history_add(capped, "https://site5200.example/", "Newest", 1000000000);
    EXPECT(history_count(capped) == 5000, "new visit keeps the cap");
    cap_rows = history_suggest(capped, "", 6000);
    gboolean has_200 = FALSE, has_201 = FALSE;
    for (guint i = 0; i < cap_rows->len; i++) {
        const char *u = ((HistoryEntry *)g_ptr_array_index(cap_rows, i))->url;
        if (strcmp(u, "https://site200.example/") == 0) has_200 = TRUE;
        if (strcmp(u, "https://site201.example/") == 0) has_201 = TRUE;
    }
    EXPECT(strcmp(((HistoryEntry *)g_ptr_array_index(cap_rows, 0))->url,
                  "https://site5200.example/") == 0,
           "new visit heads the list");
    EXPECT(!has_200, "oldest entry left when the cap overflowed");
    EXPECT(has_201, "next oldest entry remains");
    history_entries_free(cap_rows);
    history_free(capped);

    // The cap is applied again when the file is reloaded.
    History *capped_again = history_open(path);
    EXPECT(history_count(capped_again) == 5000, "cap persisted and reloaded");
    cap_rows = history_suggest(capped_again, "", 6000);
    EXPECT(cap_rows->len == 5000 &&
               strcmp(((HistoryEntry *)g_ptr_array_index(cap_rows, 0))->url,
                      "https://site5200.example/") == 0,
           "reloaded cap keeps the newest row first");
    history_entries_free(cap_rows);
    history_free(capped_again);

    for (guint i = 0; i < total; i++) {
        g_free(cap_url_storage[i]);
        g_free(cap_title_storage[i]);
    }
    g_free(cap_url_storage);
    g_free(cap_title_storage);
    g_free(cap_urls);
    g_free(cap_titles);
    g_free(cap_times);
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
