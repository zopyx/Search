// History and books: what was visited, as a small JSON-lines file under the
// user's data folder, the way Search keeps its own history in
// ~/Library/Application Support/Search/history.json.
#ifndef SEARCH_HISTORY_H
#define SEARCH_HISTORY_H

#include <glib.h>

typedef struct {
    char *url;
    char *title;
    gint64 time; // microseconds since the epoch, 0 when unknown
} HistoryEntry;

typedef struct History History;

History *history_open(const char *path);
void history_free(History *history);

// Adds a visit, or moves the newest visit of the same url to the front and
// takes the new title. Saves the file.
void history_add(History *history, const char *url, const char *title, gint64 time);

// Rows whose address or title contains `text` (case-insensitive), newest
// first. The caller frees the array with history_entries_free().
GPtrArray *history_suggest(History *history, const char *text, guint limit);
void history_entries_free(GPtrArray *entries);

guint history_count(const History *history);

// Removes every visit at or after `cutoff_usec` (0 removes all, whatever the
// time), saves the file and returns how many entries went.
guint history_remove_since(History *history, gint64 cutoff_usec);

// JSON string escaping, exposed for the tests.
char *history_json_escape(const char *text);
char *history_json_unescape(const char *text);

#endif
