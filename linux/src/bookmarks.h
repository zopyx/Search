// Bookmarks, as a small key file under ~/.config/search-linux/bookmarks.ini.
#ifndef SEARCH_BOOKMARKS_H
#define SEARCH_BOOKMARKS_H

#include <glib.h>

typedef struct {
    char *url;
    char *title;
    gint64 time; // microseconds since the epoch
} Bookmark;

typedef struct Bookmarks Bookmarks;

Bookmarks *bookmarks_open(const char *path);
void bookmarks_free(Bookmarks *bookmarks);

gboolean bookmarks_contains(Bookmarks *bookmarks, const char *url);
// Adds the page, or removes it if it is already there. TRUE when it was added.
gboolean bookmarks_toggle(Bookmarks *bookmarks, const char *url, const char *title);
// Adds the page if it is not there yet. TRUE when it was added.
gboolean bookmarks_add(Bookmarks *bookmarks, const char *url, const char *title);
gboolean bookmarks_remove(Bookmarks *bookmarks, const char *url);

guint bookmarks_count(Bookmarks *bookmarks);
// All bookmarks, newest first. Free with bookmarks_entries_free().
GPtrArray *bookmarks_all(Bookmarks *bookmarks);
// Rows whose address or title contains `text`, newest first.
GPtrArray *bookmarks_suggest(Bookmarks *bookmarks, const char *text, guint limit);
void bookmarks_entries_free(GPtrArray *entries);

#endif
