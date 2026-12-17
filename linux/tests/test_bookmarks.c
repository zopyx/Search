#include "bookmarks.h"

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
    char *dir = g_dir_make_tmp("search-bookmarks-XXXXXX", NULL);
    char *path = g_build_filename(dir, "bookmarks.ini", NULL);

    Bookmarks *b = bookmarks_open(path);
    EXPECT(bookmarks_count(b) == 0, "new bookmarks empty");
    EXPECT(!bookmarks_contains(b, "https://example.com/"), "nothing contained yet");

    EXPECT(bookmarks_toggle(b, "https://example.com/", "Example Domain") == TRUE, "add bookmark");
    EXPECT(bookmarks_toggle(b, "https://www.heise.de/", "heise online") == TRUE, "add second");
    EXPECT(bookmarks_count(b) == 2, "two bookmarks");
    EXPECT(bookmarks_contains(b, "https://example.com/"), "contains added");

    // Toggling again removes it.
    EXPECT(bookmarks_toggle(b, "https://example.com/", "Example Domain") == FALSE, "toggle removes");
    EXPECT(bookmarks_count(b) == 1, "one left");
    EXPECT(!bookmarks_contains(b, "https://example.com/"), "removed");

    GPtrArray *found = bookmarks_suggest(b, "HEISE", 10);
    EXPECT(found->len == 1, "suggest matches title case-insensitively");
    if (found->len == 1) {
        Bookmark *m = g_ptr_array_index(found, 0);
        EXPECT(strcmp(m->title, "heise online") == 0, "matched title");
    }
    bookmarks_entries_free(found);
    EXPECT(bookmarks_suggest(b, "nope", 10)->len == 0, "no match");
    bookmarks_entries_free(bookmarks_suggest(b, "nope", 10));

    // Newest first.
    bookmarks_toggle(b, "https://www.spiegel.de/", "DER SPIEGEL");
    GPtrArray *all = bookmarks_all(b);
    EXPECT(all->len == 2, "two again");
    EXPECT(strcmp(((Bookmark *)g_ptr_array_index(all, 0))->url, "https://www.spiegel.de/") == 0, "newest first");
    bookmarks_entries_free(all);

    bookmarks_free(b);

    // Saved and read back.
    Bookmarks *again = bookmarks_open(path);
    EXPECT(bookmarks_count(again) == 2, "persisted");
    EXPECT(bookmarks_contains(again, "https://www.heise.de/"), "persisted entry");
    EXPECT(bookmarks_remove(again, "https://www.heise.de/") == TRUE, "remove returns true");
    EXPECT(bookmarks_remove(again, "https://www.heise.de/") == FALSE, "remove twice false");
    bookmarks_free(again);

    g_remove(path);
    g_rmdir(dir);
    g_free(path);
    g_free(dir);

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("bookmarks: all passed\n");
    return 0;
}
