#include "settings_index.h"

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

static gboolean results_contain(GPtrArray *hits, const char *id) {
    for (guint i = 0; i < hits->len; i++) {
        const SettingsEntry *entry = g_ptr_array_index(hits, i);
        if (strcmp(entry->id, id) == 0) return TRUE;
    }
    return FALSE;
}

static guint count_matches(const char *query) {
    GPtrArray *hits = settings_index_search(query);
    guint n = hits->len;
    g_ptr_array_unref(hits);
    return n;
}

int main(void) {
    // Pages are all present, described, and in the sidebar's order.
    static const char *wanted_pages[] = {
        "general", "appearance", "layout", "accessibility", "omnibox", "profiles", "tabs",
        "downloads", "updates", "privacy", "passwords", "ai", "security", "adblock", "sites", "bookmarks",
        "keyboard", "autofill", "developer", "extensions", "advanced", "integration",
    };
    gsize page_count = 0;
    const SettingsPageInfo *pages = settings_index_pages(&page_count);
    EXPECT(page_count == G_N_ELEMENTS(wanted_pages), "page count");
    for (gsize i = 0; i < G_N_ELEMENTS(wanted_pages); i++) {
        EXPECT(settings_index_page(wanted_pages[i]) != NULL, wanted_pages[i]);
        if (i < page_count) {
            EXPECT(strcmp(pages[i].id, wanted_pages[i]) == 0, "page order");
            EXPECT(pages[i].title != NULL && pages[i].title[0] != '\0', "page title");
            EXPECT(pages[i].description != NULL && pages[i].description[0] != '\0',
                   "page description");
        }
    }
    EXPECT(settings_index_page("nope") == NULL, "unknown page is NULL");
    GPtrArray *ahits = settings_index_search("tidy titles");
    EXPECT(results_contain(ahits, "accessibility.tidy-titles"), "search tidy titles");
    g_ptr_array_unref(ahits);

    // Every entry belongs to a known page and has a title and description.
    gsize entry_count = 0;
    const SettingsEntry *entries = settings_index_entries(&entry_count);
    EXPECT(entry_count >= 30, "entry count");
    for (gsize i = 0; i < entry_count; i++) {
        const SettingsEntry *entry = &entries[i];
        EXPECT(entry->id != NULL && entry->id[0] != '\0', "entry id");
        EXPECT(entry->title != NULL && entry->title[0] != '\0', "entry title");
        EXPECT(entry->description != NULL && entry->description[0] != '\0', "entry description");
        EXPECT(settings_index_page(entry->page) != NULL, "entry page exists");
        EXPECT(settings_index_entry(entry->id) == entry, "entry lookup by id");
    }
    EXPECT(settings_index_entry("nope") == NULL, "unknown entry is NULL");

    // Search finds entries across pages, case-insensitively, by title,
    // description and keywords.
    GPtrArray *hits = settings_index_search("proxy");
    EXPECT(hits->len >= 1 && results_contain(hits, "advanced.proxy"), "search proxy");
    g_ptr_array_unref(hits);

    hits = settings_index_search("default browser");
    EXPECT(results_contain(hits, "integration.default-browser"), "search default browser");
    g_ptr_array_unref(hits);

    hits = settings_index_search("THEME");
    EXPECT(results_contain(hits, "appearance.theme"), "search theme case-insensitive");
    g_ptr_array_unref(hits);

    hits = settings_index_search("dark");
    EXPECT(results_contain(hits, "appearance.theme"), "search dark by keyword");
    g_ptr_array_unref(hits);

    hits = settings_index_search("download");
    EXPECT(results_contain(hits, "downloads.warn-duplicates"), "search download duplicate");
    EXPECT(results_contain(hits, "downloads.always-show-button"), "search download button");
    EXPECT(settings_index_matches("downloads.screenshots", "screenshots"), "search downloads screenshots");
    g_ptr_array_unref(hits);

    hits = settings_index_search("export settings");
    EXPECT(results_contain(hits, "advanced.transfer"), "search multiple words");
    g_ptr_array_unref(hits);

    hits = settings_index_search("shortcut");
    EXPECT(results_contain(hits, "keyboard.shortcuts"), "search shortcut");
    g_ptr_array_unref(hits);

    hits = settings_index_search("selected address");
    EXPECT(results_contain(hits, "keyboard.go-to-selection"), "search selected address");
    g_ptr_array_unref(hits);

    hits = settings_index_search("glass");
    EXPECT(results_contain(hits, "appearance.glass"), "search glass");
    g_ptr_array_unref(hits);

    hits = settings_index_search("scrollbar");
    EXPECT(results_contain(hits, "appearance.scrollbars"), "search scrollbar");
    g_ptr_array_unref(hits);

    hits = settings_index_search("reduce motion");
    EXPECT(results_contain(hits, "appearance.reduce-motion"), "search reduce motion");
    g_ptr_array_unref(hits);

    hits = settings_index_search("stickers");
    EXPECT(results_contain(hits, "appearance.newtab-stickers"), "search stickers");
    EXPECT(results_contain(hits, "appearance.newtab-background"), "search stickers background");
    g_ptr_array_unref(hits);

    hits = settings_index_search("sticker density");
    EXPECT(results_contain(hits, "appearance.newtab-stickers"), "search sticker density");
    g_ptr_array_unref(hits);

    hits = settings_index_search("fullscreen");
    EXPECT(results_contain(hits, "layout.fullscreen-hide-sidebar"), "search fullscreen sidebar");
    g_ptr_array_unref(hits);

    hits = settings_index_search("vault");
    EXPECT(results_contain(hits, "security.at-rest"), "search vault encryption");
    EXPECT(results_contain(hits, "security.status"), "search vault status");
    g_ptr_array_unref(hits);

    hits = settings_index_search("encrypt");
    EXPECT(results_contain(hits, "security.at-rest"), "search encrypt at rest");
    g_ptr_array_unref(hits);

    hits = settings_index_search("secure input");
    EXPECT(results_contain(hits, "security.secure-input"), "search secure input");
    EXPECT(results_contain(hits, "security.status"), "search secure input status");
    g_ptr_array_unref(hits);

    hits = settings_index_search("bookmarks at rest");
    EXPECT(results_contain(hits, "security.at-rest"), "search bookmarks at rest");
    g_ptr_array_unref(hits);

    hits = settings_index_search("zzzznotathing");
    EXPECT(hits->len == 0, "search no results");
    g_ptr_array_unref(hits);

    // Empty and whitespace queries return every entry, in registry order.
    guint all = count_matches("");
    EXPECT(all == entry_count, "empty query returns all");
    EXPECT(count_matches("   \t\n") == entry_count, "whitespace query returns all");
    hits = settings_index_search(NULL);
    EXPECT(hits->len == entry_count, "NULL query returns all");
    g_ptr_array_unref(hits);

    // Per-entry matching agrees with the search.
    EXPECT(settings_index_matches("advanced.proxy", "PROXY"), "matches ignores case");
    EXPECT(settings_index_matches("advanced.proxy", ""), "matches empty query");
    EXPECT(!settings_index_matches("advanced.proxy", "downloads"), "matches rejects other words");
    EXPECT(!settings_index_matches("nope", "proxy"), "matches unknown id");
    EXPECT(!settings_index_matches(NULL, "proxy"), "matches NULL id");

    // Every entry is discoverable by its own title.
    for (gsize i = 0; i < entry_count; i++) {
        hits = settings_index_search(entries[i].title);
        if (!results_contain(hits, entries[i].id)) {
            fprintf(stderr, "FAIL title search misses %s\n", entries[i].id);
            failures++;
        }
        g_ptr_array_unref(hits);
    }

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("settings_index: all passed\n");
    return 0;
}
