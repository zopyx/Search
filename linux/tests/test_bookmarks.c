#include "bookmarks.h"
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

static gboolean has_text(const char *hay, gsize hay_len, const char *needle) {
    gsize n = strlen(needle);
    if (hay_len < n) return FALSE;
    for (gsize i = 0; i + n <= hay_len; i++) {
        if (memcmp(hay + i, needle, n) == 0) return TRUE;
    }
    return FALSE;
}

static void folder_urls(Bookmarks *bookmarks, const char *folder, char *out, size_t cap) {
    GPtrArray *items = bookmarks_in_folder(bookmarks, folder, FALSE);
    out[0] = '\0';
    for (guint i = 0; i < items->len; i++) {
        Bookmark *b = g_ptr_array_index(items, i);
        if (i > 0) g_strlcat(out, ",", cap);
        g_strlcat(out, b->url, cap);
    }
    bookmarks_entries_free(items);
}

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
    // A swapped pair of letters still finds the bookmark.
    GPtrArray *typo = bookmarks_suggest(b, "heies", 10);
    EXPECT(typo->len == 1, "fuzzy typo finds bookmark");
    if (typo->len == 1) {
        EXPECT(strcmp(((Bookmark *)g_ptr_array_index(typo, 0))->title, "heise online") == 0,
               "fuzzy matched title");
    }
    bookmarks_entries_free(typo);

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

    // ── folders, ordering, sort, export ────────────────────────────────
    Bookmarks *f = bookmarks_open(path);
    EXPECT(bookmarks_count(f) == 1, "one bookmark left from earlier section");
    bookmarks_remove(f, "https://www.spiegel.de/");
    EXPECT(bookmarks_folder_count(f) == 0, "no folders at start");
    EXPECT(bookmarks_folder_add(f, "Work/Projects"), "add nested folder creates parents");
    EXPECT(bookmarks_folder_count(f) == 2, "parents created");
    EXPECT(bookmarks_folder_exists(f, "Work"), "parent folder exists");
    EXPECT(bookmarks_folder_exists(f, "Work/Projects"), "child folder exists");
    EXPECT(!bookmarks_folder_add(f, "Work"), "adding an existing folder is false");

    EXPECT(bookmarks_add_in(f, "https://a.example/", "Alpha", "Work/Projects"), "add in folder");
    EXPECT(bookmarks_add_in(f, "https://b.example/", "Beta", "Work/Projects"), "add second in folder");
    EXPECT(bookmarks_add_in(f, "https://c.example/", "Gamma", "Work"), "add in parent");
    EXPECT(bookmarks_add_in(f, "https://d.example/", "Delta", ""), "add at top level");
    EXPECT(!bookmarks_add_in(f, "https://d.example/", "Dup", "Work"), "duplicate url refused");
    EXPECT(bookmarks_count(f) == 4, "four bookmarks across folders");

    GPtrArray *in_projects = bookmarks_in_folder(f, "Work/Projects", FALSE);
    EXPECT(in_projects->len == 2, "two bookmarks in child folder");
    EXPECT(strcmp(((Bookmark *)g_ptr_array_index(in_projects, 0))->url, "https://b.example/") == 0,
           "newest first in folder");
    EXPECT(strcmp(((Bookmark *)g_ptr_array_index(in_projects, 0))->folder, "Work/Projects") == 0,
           "folder saved on bookmark");
    bookmarks_entries_free(in_projects);
    GPtrArray *in_work_all = bookmarks_in_folder(f, "Work", TRUE);
    EXPECT(in_work_all->len == 3, "recursive folder contains child bookmarks");
    bookmarks_entries_free(in_work_all);

    GPtrArray *folders = bookmarks_folders(f);
    EXPECT(folders->len == 2, "two folder paths");
    if (folders->len == 2) {
        EXPECT(strcmp(g_ptr_array_index(folders, 0), "Work") == 0, "parent first");
        EXPECT(strcmp(g_ptr_array_index(folders, 1), "Work/Projects") == 0, "child second");
    }
    bookmarks_strings_free(folders);

    // Reorder inside a folder.
    EXPECT(bookmarks_shift(f, "https://a.example/", -1), "shift bookmark up");
    in_projects = bookmarks_in_folder(f, "Work/Projects", FALSE);
    EXPECT(strcmp(((Bookmark *)g_ptr_array_index(in_projects, 0))->url, "https://a.example/") == 0,
           "shift reordered");
    bookmarks_entries_free(in_projects);
    EXPECT(!bookmarks_shift(f, "https://a.example/", -1), "already on top");

    // Rename bookmark and folder (children follow).
    EXPECT(bookmarks_rename(f, "https://a.example/", "Alpha Two"), "rename bookmark");
    EXPECT(bookmarks_folder_rename(f, "Work/Projects", "Active"), "rename folder");
    EXPECT(bookmarks_folder_exists(f, "Work/Active"), "renamed folder exists");
    EXPECT(!bookmarks_folder_exists(f, "Work/Projects"), "old folder gone");
    GPtrArray *moved = bookmarks_in_folder(f, "Work/Active", FALSE);
    EXPECT(moved->len == 2, "bookmarks followed renamed folder");
    if (moved->len == 2)
        EXPECT(strcmp(((Bookmark *)g_ptr_array_index(moved, 0))->title, "Alpha Two") == 0,
               "renamed title persisted");
    bookmarks_entries_free(moved);
    EXPECT(bookmarks_folder_add(f, "Work/Other"), "add sibling folder");
    EXPECT(!bookmarks_folder_rename(f, "Work/Active", "Other"), "rename refuses existing folder");
    EXPECT(!bookmarks_folder_rename(f, "Work/Active", "Bad/Name"), "rename refuses slash");
    EXPECT(bookmarks_folder_remove(f, "Work/Other"), "remove sibling folder");

    // Move bookmark to another folder (and create folders on the way).
    EXPECT(bookmarks_move_to_folder(f, "https://d.example/", "Links/Daily"), "move creates folder");
    EXPECT(bookmarks_folder_exists(f, "Links/Daily"), "move creates folder path");
    GPtrArray *daily = bookmarks_in_folder(f, "Links/Daily", FALSE);
    EXPECT(daily->len == 1 && strcmp(((Bookmark *)g_ptr_array_index(daily, 0))->url, "https://d.example/") == 0,
           "moved bookmark in target folder");
    bookmarks_entries_free(daily);
    GPtrArray *root_now = bookmarks_in_folder(f, "", FALSE);
    EXPECT(root_now->len == 0, "top level empty after move");
    bookmarks_entries_free(root_now);

    // Sort by title.
    bookmarks_add_in(f, "https://z.example/", "Zeta", "Work");
    bookmarks_sort(f, "Work", BOOKMARK_SORT_TITLE);
    GPtrArray *sorted = bookmarks_in_folder(f, "Work", FALSE);
    EXPECT(sorted->len == 2, "two in Work before sort check");
    if (sorted->len == 2)
        EXPECT(strcmp(((Bookmark *)g_ptr_array_index(sorted, 0))->title, "Gamma") == 0 &&
                   strcmp(((Bookmark *)g_ptr_array_index(sorted, 1))->title, "Zeta") == 0,
               "sorted by title");
    bookmarks_entries_free(sorted);

    // HTML export round-trips folders and titles.
    char *html_path = g_build_filename(dir, "export.html", NULL);
    GError *err = NULL;
    EXPECT(bookmarks_export_html(f, html_path, &err), "export HTML");
    char *html = NULL;
    EXPECT(g_file_get_contents(html_path, &html, NULL, NULL), "read exported HTML");
    if (html) {
        EXPECT(strstr(html, "<!DOCTYPE NETSCAPE-Bookmark-file-1>") != NULL, "Netscape header");
        EXPECT(strstr(html, "<DT><H3>Active</H3>") != NULL, "folder exported");
        EXPECT(strstr(html, "https://a.example/") != NULL, "bookmark exported");
        EXPECT(strstr(html, "Gamma") != NULL, "title exported");
        g_free(html);
    }
    char *ini_out = g_build_filename(dir, "copy.ini", NULL);
    EXPECT(bookmarks_export_file(f, ini_out, &err), "export bookmark file");
    Bookmarks *copy = bookmarks_open(ini_out);
    EXPECT(bookmarks_count(copy) == 5, "exported bookmark file reopens");
    EXPECT(bookmarks_folder_exists(copy, "Links/Daily"), "exported file keeps folders");
    bookmarks_free(copy);
    g_remove(ini_out);
    g_free(ini_out);
    g_remove(html_path);
    g_free(html_path);

    // Removing a folder moves its bookmarks and subfolders up to the parent.
    EXPECT(bookmarks_folder_remove(f, "Work/Active"), "remove nested folder");
    EXPECT(!bookmarks_folder_exists(f, "Work/Active"), "removed folder gone");
    EXPECT(bookmarks_folder_exists(f, "Work/Projects") == FALSE, "child folder removed");
    GPtrArray *after_remove = bookmarks_in_folder(f, "Work", FALSE);
    EXPECT(after_remove->len == 4, "bookmarks moved to parent");
    bookmarks_entries_free(after_remove);
    Bookmarks *reopened = bookmarks_open(path);
    EXPECT(bookmarks_folder_count(reopened) == bookmarks_folder_count(f), "folders persisted");
    EXPECT(bookmarks_count(reopened) == 5, "bookmarks persisted after folder churn");
    bookmarks_free(reopened);
    bookmarks_free(f);

    // ── drag-and-drop order: move_to_index across a folder's bookmarks ─────
    char *order_path = g_build_filename(dir, "order.ini", NULL);
    Bookmarks *o = bookmarks_open(order_path);
    bookmarks_add_in(o, "https://one.example/", "One", "");
    bookmarks_add_in(o, "https://two.example/", "Two", "");
    bookmarks_add_in(o, "https://three.example/", "Three", "");
    char urls[512];
    folder_urls(o, "", urls, sizeof urls);
    EXPECT(strcmp(urls, "https://three.example/,https://two.example/,https://one.example/") == 0,
           "move_to_index starts newest first");

    EXPECT(bookmarks_move_to_index(o, "https://one.example/", "", 0), "move last to front");
    folder_urls(o, "", urls, sizeof urls);
    EXPECT(strcmp(urls, "https://one.example/,https://three.example/,https://two.example/") == 0,
           "move_to_index to front");
    EXPECT(bookmarks_move_to_index(o, "https://one.example/", "", G_MAXINT), "move first to end");
    folder_urls(o, "", urls, sizeof urls);
    EXPECT(strcmp(urls, "https://three.example/,https://two.example/,https://one.example/") == 0,
           "move_to_index past end clamps to end");
    EXPECT(bookmarks_move_to_index(o, "https://three.example/", "", 1), "move to middle");
    folder_urls(o, "", urls, sizeof urls);
    EXPECT(strcmp(urls, "https://two.example/,https://three.example/,https://one.example/") == 0,
           "move_to_index to middle");
    EXPECT(bookmarks_move_to_index(o, "https://three.example/", "", 1), "move to same index no-op");
    folder_urls(o, "", urls, sizeof urls);
    EXPECT(strcmp(urls, "https://two.example/,https://three.example/,https://one.example/") == 0,
           "same index keeps order");
    EXPECT(bookmarks_move_to_index(o, "https://one.example/", "", -3), "negative index clamps to front");
    folder_urls(o, "", urls, sizeof urls);
    EXPECT(strcmp(urls, "https://one.example/,https://two.example/,https://three.example/") == 0,
           "negative index moved to front");

    // Across folders: the top level and the target folder keep their own order.
    EXPECT(bookmarks_add_in(o, "https://x.example/", "X", "F"), "add x to folder");
    EXPECT(bookmarks_add_in(o, "https://y.example/", "Y", "F"), "add y to folder");
    EXPECT(bookmarks_move_to_index(o, "https://two.example/", "F", 1), "move top-level into folder at index");
    folder_urls(o, "F", urls, sizeof urls);
    EXPECT(strcmp(urls, "https://y.example/,https://two.example/,https://x.example/") == 0,
           "cross-folder insert lands at index");
    folder_urls(o, "", urls, sizeof urls);
    EXPECT(strcmp(urls, "https://one.example/,https://three.example/") == 0,
           "source folder order kept");
    EXPECT(bookmarks_move_to_index(o, "https://x.example/", "", 1), "move folder bookmark back to top level");
    folder_urls(o, "", urls, sizeof urls);
    EXPECT(strcmp(urls, "https://one.example/,https://x.example/,https://three.example/") == 0,
           "back to top level at index");
    folder_urls(o, "F", urls, sizeof urls);
    EXPECT(strcmp(urls, "https://y.example/,https://two.example/") == 0, "old folder order kept");
    EXPECT(!bookmarks_move_to_index(o, "https://missing.example/", "", 0), "unknown url refused");
    EXPECT(bookmarks_count(o) == 5, "moves keep every bookmark");
    bookmarks_free(o);

    Bookmarks *o_reopened = bookmarks_open(order_path);
    folder_urls(o_reopened, "", urls, sizeof urls);
    EXPECT(strcmp(urls, "https://one.example/,https://x.example/,https://three.example/") == 0,
           "top-level order persisted");
    folder_urls(o_reopened, "F", urls, sizeof urls);
    EXPECT(strcmp(urls, "https://y.example/,https://two.example/") == 0, "folder order persisted");
    bookmarks_free(o_reopened);
    g_remove(order_path);
    g_free(order_path);

    // The original flat format still loads (no [folders], no folder key).
    char *old_path = g_build_filename(dir, "old.ini", NULL);
    g_file_set_contents(old_path,
                        "[bookmarks]\ncount=2\n\n[bookmark0]\nurl=https://old.example/\ntitle=Old One\ntime=1\n\n"
                        "[bookmark1]\nurl=https://old2.example/\ntitle=Old Two\ntime=2\n",
                        -1, NULL);
    Bookmarks *old = bookmarks_open(old_path);
    EXPECT(bookmarks_count(old) == 2, "old flat file loads");
    EXPECT(bookmarks_folder_count(old) == 0, "old flat file has no folders");
    EXPECT(bookmarks_contains(old, "https://old.example/"), "old bookmark present");
    GPtrArray *old_root = bookmarks_in_folder(old, "", FALSE);
    EXPECT(old_root->len == 2, "old bookmarks at top level");
    bookmarks_entries_free(old_root);
    bookmarks_free(old);
    g_remove(old_path);
    g_free(old_path);

    // ── bookmarks.ini sealed at rest ───────────────────────────────────────
    char *sealed_path = g_build_filename(dir, "sealed-bookmarks.ini", NULL);
    guint8 key[ATREST_KEY_SIZE];
    for (guint i = 0; i < ATREST_KEY_SIZE; i++) key[i] = (guint8)(i * 3 + 7);
    guint8 wrong[ATREST_KEY_SIZE];
    memcpy(wrong, key, sizeof key);
    wrong[0] ^= 0xff;

    Bookmarks *sealed = bookmarks_open(sealed_path);
    EXPECT(bookmarks_add_in(sealed, "https://secret.example/private", "Secret Bookmark", "Private"), "add sealed");
    bookmarks_set_encryption(sealed, key, TRUE);
    char *raw = NULL;
    gsize raw_len = 0;
    EXPECT(g_file_get_contents(sealed_path, &raw, &raw_len, NULL), "read sealed bookmark file");
    EXPECT(atrest_is_encrypted((const guint8 *)raw, raw_len), "sealed bookmarks header");
    EXPECT(raw_len < 36 || !has_text(raw, raw_len, "secret.example"), "sealed bookmarks hide url");
    GStatBuf bst;
    EXPECT(g_stat(sealed_path, &bst) == 0 && (bst.st_mode & 0777) == 0600, "sealed bookmarks mode 0600");
    g_free(raw);

    // A bookmark added while sealed stays sealed on disk.
    EXPECT(bookmarks_add(sealed, "https://second.example/", "Second"), "add while sealed");
    bookmarks_free(sealed);
    raw = NULL;
    raw_len = 0;
    EXPECT(g_file_get_contents(sealed_path, &raw, &raw_len, NULL), "read sealed after add");
    EXPECT(atrest_is_encrypted((const guint8 *)raw, raw_len), "bookmarks stayed sealed");
    EXPECT(raw_len < 36 || !has_text(raw, raw_len, "second.example"), "new url hidden");
    g_free(raw);

    Bookmarks *sealed_reopen = bookmarks_open_ex(sealed_path, key, TRUE);
    EXPECT(bookmarks_count(sealed_reopen) == 2, "sealed bookmarks decrypt");
    EXPECT(bookmarks_contains(sealed_reopen, "https://secret.example/private"), "sealed url kept");
    EXPECT(bookmarks_folder_exists(sealed_reopen, "Private"), "sealed folder kept");
    bookmarks_free(sealed_reopen);

    // No key or the wrong key: empty (like encrypted history), file untouched.
    Bookmarks *sealed_nokey = bookmarks_open_ex(sealed_path, NULL, FALSE);
    EXPECT(bookmarks_count(sealed_nokey) == 0, "sealed bookmarks need key");
    bookmarks_free(sealed_nokey);
    Bookmarks *sealed_wrong = bookmarks_open_ex(sealed_path, wrong, TRUE);
    EXPECT(bookmarks_count(sealed_wrong) == 0, "wrong key gives no bookmarks");
    bookmarks_free(sealed_wrong);

    // Turning encryption off writes plain text again; plain files still load
    // with encryption on and are sealed by the next save.
    Bookmarks *sealed_live = bookmarks_open_ex(sealed_path, key, TRUE);
    bookmarks_set_encryption(sealed_live, NULL, FALSE);
    bookmarks_free(sealed_live);
    raw = NULL;
    raw_len = 0;
    EXPECT(g_file_get_contents(sealed_path, &raw, &raw_len, NULL), "read unsealed bookmarks");
    EXPECT(!atrest_is_encrypted((const guint8 *)raw, raw_len), "bookmarks plain again");
    EXPECT(raw_len >= 14 && has_text(raw, raw_len, "secret.example"), "plain url readable");
    g_free(raw);
    Bookmarks *plain_reopen = bookmarks_open(sealed_path);
    EXPECT(bookmarks_count(plain_reopen) == 2, "plain bookmarks load");
    bookmarks_free(plain_reopen);

    // Plain file opened with encryption on migrates on the next save.
    Bookmarks *migrating = bookmarks_open_ex(sealed_path, key, TRUE);
    EXPECT(bookmarks_count(migrating) == 2, "plain bookmarks load with encryption on");
    EXPECT(bookmarks_add(migrating, "https://migrated.example/", "Migrated"), "save migrates");
    bookmarks_free(migrating);
    raw = NULL;
    raw_len = 0;
    EXPECT(g_file_get_contents(sealed_path, &raw, &raw_len, NULL), "read migrated bookmarks");
    EXPECT(atrest_is_encrypted((const guint8 *)raw, raw_len), "bookmarks sealed after save");
    g_free(raw);
    Bookmarks *migrated = bookmarks_open_ex(sealed_path, key, TRUE);
    EXPECT(bookmarks_count(migrated) == 3, "migrated bookmarks decrypt");
    bookmarks_free(migrated);
    g_remove(sealed_path);
    g_free(sealed_path);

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
