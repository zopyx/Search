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
// Opens the history, decrypting a sealed history.jsonl with key when encrypt
// is TRUE (legacy plain files still load) and writing future saves sealed.
History *history_open_ex(const char *path, const guint8 key[32], gboolean encrypt);
// Switches sealing on/off and rewrites the file immediately (migration).
void history_set_encryption(History *history, const guint8 key[32], gboolean encrypt);
void history_free(History *history);

// Adds a visit, or moves the newest visit of the same url to the front and
// takes the new title. Saves the file.
void history_add(History *history, const char *url, const char *title, gint64 time);
// Adds several visits with one save at the end (used by history import).
// Returns how many valid entries were added.
guint history_add_many(History *history, const char *const *urls, const char *const *titles,
                       const gint64 *times, guint count);

// Rows whose address or title contains `text` (case-insensitive), newest
// first. The caller frees the array with history_entries_free().
GPtrArray *history_suggest(History *history, const char *text, guint limit);
void history_entries_free(GPtrArray *entries);

guint history_count(const History *history);

// Deleting: one address, every entry of one host, or everything. Each saves
// the file and returns how many entries went away.
gboolean history_remove(History *history, const char *url);
guint history_remove_host(History *history, const char *host);
guint history_clear(History *history);

// Removes every visit at or after `cutoff_usec` (0 removes all, whatever the
// time), saves the file and returns how many entries went.
guint history_remove_since(History *history, gint64 cutoff_usec);

// The host part of an address (case preserved), NULL when there is none.
char *history_host(const char *url);

// Exports as text: JSON in the shape Search's history file uses (metadata
// data_type "history", version 1, history[url,title,visits_count,time_usec])
// and a standalone HTML page. Newest first, caller frees.
char *history_export_json(const History *history);
char *history_export_html(const History *history);

// JSON string escaping, exposed for the tests.
char *history_json_escape(const char *text);
char *history_json_unescape(const char *text);

#endif
