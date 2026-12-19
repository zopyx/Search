// Import from other browsers and the bundled What's New notes. Reads
// Netscape HTML, Chrome/Chromium/Edge/Brave bookmark JSON, Firefox bookmark
// JSON, Safari plist bookmarks (XML or binary bplist00), Chrome/Firefox/Safari
// history SQLite files, Search/Safari export history JSON, Chrome/Chromium/
// Edge/Brave session files (open tabs, SNSS), unpacked extension folders and
// the What's New notes file. Pure GLib (SQLite is opened at runtime through
// libsqlite3.so.0 when present), so everything runs headless in the unit
// tests.
#ifndef SEARCH_MIGRATION_H
#define SEARCH_MIGRATION_H

#include <glib.h>

#include "importer.h"

typedef enum {
    MIGRATION_AUTO,
    MIGRATION_BOOKMARKS_HTML,
    MIGRATION_BOOKMARKS_CHROME_JSON,
    MIGRATION_BOOKMARKS_FIREFOX_JSON,
    MIGRATION_BOOKMARKS_SAFARI_PLIST,
    MIGRATION_HISTORY_CHROME_SQLITE,
    MIGRATION_HISTORY_FIREFOX_SQLITE,
    MIGRATION_HISTORY_SAFARI_SQLITE,
    MIGRATION_HISTORY_JSON,
    MIGRATION_PASSWORDS_CSV,
    MIGRATION_SETTINGS_KEYS,
    MIGRATION_TABS_CHROMIUM_SESSION,
    MIGRATION_EXTENSIONS_DIR,
} MigrationKind;

typedef struct {
    char *url;
    char *title;
    gint64 time; // microseconds since the Unix epoch, 0 when unknown
} ImportedPlace;

// The kinds offered by the import dialog, and their ids/labels.
gsize migration_kind_count(void);
MigrationKind migration_kind_at(gsize index);
const char *migration_kind_id(MigrationKind kind);
const char *migration_kind_label(MigrationKind kind);
MigrationKind migration_kind_from_id(const char *id);

gboolean migration_kind_is_bookmarks(MigrationKind kind);
gboolean migration_kind_is_history(MigrationKind kind);
gboolean migration_kind_is_passwords(MigrationKind kind);
gboolean migration_kind_is_settings(MigrationKind kind);
gboolean migration_kind_is_tabs(MigrationKind kind);
gboolean migration_kind_is_extensions(MigrationKind kind);

// Sniffs the file contents (and path suffix as a hint). Never modifies the
// file and returns MIGRATION_AUTO when nothing matches.
MigrationKind migration_detect(const char *path, const char *data, gsize len);

// ── bookmarks ───────────────────────────────────────────────────────────────
// Each returns ImportedLink* entries; free with importer_links_free().
GPtrArray *migration_bookmarks_chrome_json(const char *json);
GPtrArray *migration_bookmarks_firefox_json(const char *json);
// Safari Bookmarks.plist: XML plist or binary plist ("bplist00"). Needs the
// length, since a binary plist holds NUL bytes.
GPtrArray *migration_bookmarks_safari_plist(const char *data, gsize len);
// Parses a bookmark file by kind (AUTO sniffs it). When `data` is NULL the
// file at `path` is read. Returns NULL with *error set on failure.
GPtrArray *migration_bookmarks_parse(MigrationKind kind, const char *path, const char *data,
                                     gsize len, GError **error);

// ── history ─────────────────────────────────────────────────────────────────
GPtrArray *migration_history_chrome_sqlite(const char *path, GError **error);
GPtrArray *migration_history_firefox_sqlite(const char *path, GError **error);
// Safari History.db (history_items/history_visits, Mac absolute time).
GPtrArray *migration_history_safari_sqlite(const char *path, GError **error);
// Search history export and Safari "Export Browsing Data" history JSON.
GPtrArray *migration_history_json(const char *text, GError **error);
GPtrArray *migration_history_parse(MigrationKind kind, const char *path, const char *data,
                                   gsize len, GError **error);
void migration_places_free(GPtrArray *places);

// Whether libsqlite3.so.0 could be loaded at runtime.
gboolean migration_sqlite_available(void);

// ── open tabs ───────────────────────────────────────────────────────────────
// A Chromium-family (Chrome/Chromium/Edge/Brave) session file: "Current
// Session" or "Session_*" in a profile's Sessions/ folder (SNSS format).
typedef struct {
    char *url;
    char *title;
    gboolean pinned;
    char *group; // group title, or NULL for an ungrouped tab
} ImportedTab;

// Normal windows' tabs, in window and tab order, at most 300. Free with
// migration_tabs_free().
GPtrArray *migration_tabs_chromium_session(const void *data, gsize len);
void migration_tabs_free(GPtrArray *tabs);

// ── extensions ──────────────────────────────────────────────────────────────
// Unpacked Chrome-style extension folders under `dir`: `dir` itself when it
// holds a manifest.json, `<dir>/<id>/manifest.json`, or the highest version
// folder of `<dir>/<id>/<version>/manifest.json` (a browser's Extensions
// folder). Returns a NULL-terminated list of absolute directory paths; free
// with g_strfreev().
char **migration_extension_dirs(const char *dir);

// ── What's New ──────────────────────────────────────────────────────────────
typedef struct {
    char *version; // first word of the "## ..." heading
    char *title;   // the rest of the heading
    char *body;    // notes below the heading, trimmed
} WhatsNewSection;

// Sections in file order (the bundled file lists the newest first).
GPtrArray *whatsnew_sections_parse(const char *text);
void whatsnew_sections_free(GPtrArray *sections);

#endif
