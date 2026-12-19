// Bookmarks, as a small key file under ~/.config/search-linux/bookmarks.ini.
// Flat entries (the original format: [bookmarkN] url/title/time) still load
// unchanged; folders are stored as a folder path ("Work" or "Work/Projects")
// on each bookmark plus a list of folder names so empty folders survive.
#ifndef SEARCH_BOOKMARKS_H
#define SEARCH_BOOKMARKS_H

#include <glib.h>

typedef struct {
    char *url;
    char *title;
    gint64 time;   // microseconds since the epoch
    char *folder;  // "" for the top level, "A/B" for nested folders
} Bookmark;

typedef enum {
    BOOKMARK_SORT_TITLE, // A to Z by title
    BOOKMARK_SORT_DATE,  // newest first
    BOOKMARK_SORT_URL,   // A to Z by address
} BookmarkSort;

typedef struct Bookmarks Bookmarks;

Bookmarks *bookmarks_open(const char *path);
// Opens the bookmarks, decrypting a sealed bookmarks.ini with key when encrypt
// is on (plain files still load unchanged and are sealed on the next save).
Bookmarks *bookmarks_open_ex(const char *path, const guint8 key[32], gboolean encrypt);
// Switches sealing on/off and rewrites bookmarks.ini at once (key NULL turns
// it off and writes plain text with mode 0600).
void bookmarks_set_encryption(Bookmarks *bookmarks, const guint8 key[32], gboolean encrypt);
void bookmarks_free(Bookmarks *bookmarks);

gboolean bookmarks_contains(Bookmarks *bookmarks, const char *url);
// Adds the page at the top level, or removes it if it is already there.
// TRUE when it was added.
gboolean bookmarks_toggle(Bookmarks *bookmarks, const char *url, const char *title);
// Adds the page to the top level if it is not there yet. TRUE when added.
gboolean bookmarks_add(Bookmarks *bookmarks, const char *url, const char *title);
// Adds the page to a folder (creating the folder if needed) if the URL is new.
gboolean bookmarks_add_in(Bookmarks *bookmarks, const char *url, const char *title, const char *folder);
gboolean bookmarks_remove(Bookmarks *bookmarks, const char *url);
gboolean bookmarks_rename(Bookmarks *bookmarks, const char *url, const char *title);
// Moves a bookmark into `folder` ("" for the top level). TRUE when moved.
gboolean bookmarks_move_to_folder(Bookmarks *bookmarks, const char *url, const char *folder);
// Reorders a bookmark among the bookmarks of the same folder (-1 up, +1 down).
gboolean bookmarks_shift(Bookmarks *bookmarks, const char *url, int delta);
// Moves a bookmark into `folder` at `index` among that folder's bookmarks
// (0 = first; out-of-range values clamp to the start or the end). The index
// counts the folder's list without the moved bookmark. Persists the new order.
gboolean bookmarks_move_to_index(Bookmarks *bookmarks, const char *url, const char *folder, int index);

guint bookmarks_count(Bookmarks *bookmarks);
// All bookmarks in file order. Free with bookmarks_entries_free().
GPtrArray *bookmarks_all(Bookmarks *bookmarks);
// Bookmarks whose address or title contains `text`, newest first.
GPtrArray *bookmarks_suggest(Bookmarks *bookmarks, const char *text, guint limit);
// Bookmarks in one folder. `recursive` includes nested folders.
GPtrArray *bookmarks_in_folder(Bookmarks *bookmarks, const char *folder, gboolean recursive);
void bookmarks_entries_free(GPtrArray *entries);

// ── folders ─────────────────────────────────────────────────────────────────
guint bookmarks_folder_count(Bookmarks *bookmarks);
// Folder paths in tree order (parent before its children, siblings A-Z).
// Free the array with bookmarks_strings_free().
GPtrArray *bookmarks_folders(Bookmarks *bookmarks);
gboolean bookmarks_folder_exists(Bookmarks *bookmarks, const char *path);
// Creates the folder and any missing parents. TRUE when a folder was added.
gboolean bookmarks_folder_add(Bookmarks *bookmarks, const char *path);
// Renames the last segment of `path` in place. FALSE for a bad or taken name.
gboolean bookmarks_folder_rename(Bookmarks *bookmarks, const char *path, const char *new_name);
// Removes the folder; its bookmarks and subfolders move up to its parent.
gboolean bookmarks_folder_remove(Bookmarks *bookmarks, const char *path);
// Sorts the bookmarks of one folder (or all folders when `folder` is NULL).
void bookmarks_sort(Bookmarks *bookmarks, const char *folder, BookmarkSort sort);
void bookmarks_strings_free(GPtrArray *strings);

// ── export ──────────────────────────────────────────────────────────────────
// Netscape bookmark HTML for all folders and bookmarks. Free with g_free().
char *bookmarks_html_export(Bookmarks *bookmarks);
gboolean bookmarks_export_html(Bookmarks *bookmarks, const char *path, GError **error);
// Writes the bookmark key file to `path` (a backup/transfer copy).
gboolean bookmarks_export_file(Bookmarks *bookmarks, const char *path, GError **error);

#endif
