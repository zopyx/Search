// The Settings window's pages and searchable entries, described in one place.
// Plain GLib, no GTK, so the page map and search logic are unit tested
// headless and the window simply renders what is described here.
#ifndef SEARCH_SETTINGS_INDEX_H
#define SEARCH_SETTINGS_INDEX_H

#include <glib.h>

typedef struct {
    const char *id;          // "general", "appearance", …
    const char *title;       // "General"
    const char *description; // shown in the sidebar and page header
    const char *keywords;    // extra words the search should find
} SettingsPageInfo;

typedef struct {
    const char *id;          // "general.engine", "downloads.ask-where", …
    const char *page;        // page id it lives on
    const char *title;       // the row heading
    const char *description; // the row hint
    const char *keywords;    // extra words the search should find
} SettingsEntry;

const SettingsPageInfo *settings_index_pages(gsize *count);
const SettingsPageInfo *settings_index_page(const char *id);
const SettingsEntry *settings_index_entries(gsize *count);
const SettingsEntry *settings_index_entry(const char *id);

// Case-insensitive search over title, description, keywords and page title.
// Every whitespace-separated token must match. Returns a newly allocated
// GPtrArray of const SettingsEntry* in page/entry order; free with
// g_ptr_array_unref(). An empty query returns every entry.
GPtrArray *settings_index_search(const char *query);

// Whether one entry matches the query (same rules as settings_index_search).
gboolean settings_index_matches(const char *id, const char *query);

#endif
