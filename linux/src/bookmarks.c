#include "bookmarks.h"
#include "atrest.h"
#include "omnibox.h"

#include <gio/gio.h>
#include <glib/gstdio.h>
#include <string.h>

struct Bookmarks {
    char *path;
    GPtrArray *entries; // Bookmark*, file order
    GPtrArray *folders; // char*, folder paths
    guint8 *key;        // 32-byte at-rest key when encrypt is on
    gboolean encrypt;
};

static void bookmark_free(gpointer data) {
    Bookmark *b = data;
    g_free(b->url);
    g_free(b->title);
    g_free(b->folder);
    g_free(b);
}

static Bookmark *bookmark_new(const char *url, const char *title, gint64 time, const char *folder) {
    Bookmark *b = g_new0(Bookmark, 1);
    b->url = g_strdup(url);
    b->title = g_strdup(title ? title : "");
    b->time = time;
    b->folder = g_strdup(folder ? folder : "");
    return b;
}

// " /Work// Team / " -> "Work/Team"; NULL or all slashes -> "".
static char *folder_normalize(const char *path) {
    if (path == NULL) return g_strdup("");
    char **parts = g_strsplit(path, "/", -1);
    GString *out = g_string_new(NULL);
    for (int i = 0; parts[i] != NULL; i++) {
        char *part = g_strstrip(parts[i]);
        if (part[0] == '\0') continue;
        if (out->len > 0) g_string_append_c(out, '/');
        g_string_append(out, part);
    }
    g_strfreev(parts);
    return g_string_free(out, FALSE);
}

// Parent of a normalized folder path; "" for a top-level folder.
static char *folder_parent(const char *path) {
    const char *slash = strrchr(path ? path : "", '/');
    if (slash == NULL) return g_strdup("");
    return g_strndup(path, (gsize)(slash - path));
}

static const char *folder_basename(const char *path) {
    const char *slash = strrchr(path ? path : "", '/');
    return slash ? slash + 1 : (path ? path : "");
}

static gboolean path_within(const char *path, const char *base) {
    if (path == NULL || base == NULL) return FALSE;
    if (base[0] == '\0') return TRUE;
    gsize len = strlen(base);
    if (strncmp(path, base, len) != 0) return FALSE;
    return path[len] == '\0' || path[len] == '/';
}

static gboolean folder_exists_raw(Bookmarks *bookmarks, const char *path) {
    for (guint i = 0; i < bookmarks->folders->len; i++) {
        if (strcmp(g_ptr_array_index(bookmarks->folders, i), path) == 0) return TRUE;
    }
    return FALSE;
}

// Adds `path` and every missing parent. Returns TRUE when anything was added.
static gboolean folder_ensure(Bookmarks *bm, const char *path) {
    char *norm = folder_normalize(path);
    gboolean added = FALSE;
    if (norm[0] == '\0') {
        g_free(norm);
        return FALSE;
    }
    char **parts = g_strsplit(norm, "/", -1);
    GString *prefix = g_string_new(NULL);
    for (int i = 0; parts[i] != NULL; i++) {
        if (parts[i][0] == '\0') continue;
        if (prefix->len > 0) g_string_append_c(prefix, '/');
        g_string_append(prefix, parts[i]);
        if (!folder_exists_raw(bm, prefix->str)) {
            g_ptr_array_add(bm->folders, g_strdup(prefix->str));
            added = TRUE;
        }
    }
    g_string_free(prefix, TRUE);
    g_strfreev(parts);
    g_free(norm);
    return added;
}

static char *ini_data(Bookmarks *bookmarks, gsize *len) {
    GKeyFile *file = g_key_file_new();
    g_key_file_set_integer(file, "bookmarks", "count", (gint)bookmarks->entries->len);
    g_key_file_set_integer(file, "folders", "count", (gint)bookmarks->folders->len);
    for (guint i = 0; i < bookmarks->folders->len; i++) {
        const char *folder = g_ptr_array_index(bookmarks->folders, i);
        char *group = g_strdup_printf("folder%u", i);
        g_key_file_set_string(file, group, "name", folder);
        g_free(group);
    }
    for (guint i = 0; i < bookmarks->entries->len; i++) {
        Bookmark *b = g_ptr_array_index(bookmarks->entries, i);
        char *group = g_strdup_printf("bookmark%u", i);
        g_key_file_set_string(file, group, "url", b->url);
        g_key_file_set_string(file, group, "title", b->title);
        g_key_file_set_int64(file, group, "time", b->time);
        if (b->folder && b->folder[0]) g_key_file_set_string(file, group, "folder", b->folder);
        g_free(group);
    }
    char *data = g_key_file_to_data(file, len, NULL);
    g_key_file_free(file);
    return data;
}

static void save(Bookmarks *bookmarks) {
    gsize len = 0;
    char *data = ini_data(bookmarks, &len);
    GError *error = NULL;
    if (!atrest_write_text(bookmarks->path, data, (gssize)len, bookmarks->key, bookmarks->encrypt, &error)) {
        g_warning("search: could not save bookmarks to %s: %s", bookmarks->path,
                  error != NULL ? error->message : "unknown error");
        if (error != NULL) g_error_free(error);
    }
    g_free(data);
}

void bookmarks_set_encryption(Bookmarks *bookmarks, const guint8 key[32], gboolean encrypt) {
    if (bookmarks == NULL) return;
    if (bookmarks->key != NULL) {
        memset(bookmarks->key, 0, ATREST_KEY_SIZE);
        g_free(bookmarks->key);
        bookmarks->key = NULL;
    }
    bookmarks->encrypt = FALSE;
    if (encrypt && key != NULL) {
        bookmarks->key = g_malloc(ATREST_KEY_SIZE);
        memcpy(bookmarks->key, key, ATREST_KEY_SIZE);
        bookmarks->encrypt = TRUE;
    }
    save(bookmarks);
}

Bookmarks *bookmarks_open(const char *path) {
    return bookmarks_open_ex(path, NULL, FALSE);
}

Bookmarks *bookmarks_open_ex(const char *path, const guint8 key[32], gboolean encrypt) {
    Bookmarks *bookmarks = g_new0(Bookmarks, 1);
    bookmarks->path = g_strdup(path);
    bookmarks->entries = g_ptr_array_new_with_free_func(bookmark_free);
    bookmarks->folders = g_ptr_array_new_with_free_func(g_free);
    if (encrypt && key != NULL) {
        bookmarks->key = g_malloc(ATREST_KEY_SIZE);
        memcpy(bookmarks->key, key, ATREST_KEY_SIZE);
        bookmarks->encrypt = TRUE;
    }

    char *contents = NULL;
    GError *read_error = NULL;
    if (!atrest_read_text(path, bookmarks->key, bookmarks->encrypt, &contents, NULL, &read_error)) {
        if (read_error != NULL) {
            if (!g_error_matches(read_error, G_FILE_ERROR, G_FILE_ERROR_NOENT) &&
                !g_error_matches(read_error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND))
                g_warning("search: could not read bookmarks from %s: %s", path, read_error->message);
            g_error_free(read_error);
        }
        return bookmarks;
    }

    GKeyFile *file = g_key_file_new();
    GError *error = NULL;
    if (contents != NULL && g_key_file_load_from_data(file, contents, strlen(contents), G_KEY_FILE_NONE, &error)) {
        gint folder_count = g_key_file_get_integer(file, "folders", "count", NULL);
        for (gint i = 0; i < folder_count; i++) {
            char *group = g_strdup_printf("folder%d", i);
            char *name = g_key_file_get_string(file, group, "name", NULL);
            if (name && name[0]) folder_ensure(bookmarks, name);
            g_free(name);
            g_free(group);
        }
        gint count = g_key_file_get_integer(file, "bookmarks", "count", NULL);
        for (gint i = 0; i < count; i++) {
            char *group = g_strdup_printf("bookmark%d", i);
            char *url = g_key_file_get_string(file, group, "url", NULL);
            char *title = g_key_file_get_string(file, group, "title", NULL);
            gint64 time = g_key_file_get_int64(file, group, "time", NULL);
            char *folder = g_key_file_get_string(file, group, "folder", NULL);
            char *norm = folder_normalize(folder);
            if (norm[0]) folder_ensure(bookmarks, norm);
            if (url && url[0]) g_ptr_array_add(bookmarks->entries, bookmark_new(url, title, time, norm));
            g_free(norm);
            g_free(folder);
            g_free(url);
            g_free(title);
            g_free(group);
        }
    }
    if (error) g_error_free(error);
    g_key_file_free(file);
    g_free(contents);
    return bookmarks;
}

void bookmarks_free(Bookmarks *bookmarks) {
    if (bookmarks == NULL) return;
    if (bookmarks->key != NULL) {
        memset(bookmarks->key, 0, ATREST_KEY_SIZE);
        g_free(bookmarks->key);
    }
    g_ptr_array_unref(bookmarks->entries);
    g_ptr_array_unref(bookmarks->folders);
    g_free(bookmarks->path);
    g_free(bookmarks);
}

static int find(Bookmarks *bookmarks, const char *url) {
    for (guint i = 0; i < bookmarks->entries->len; i++) {
        Bookmark *b = g_ptr_array_index(bookmarks->entries, i);
        if (strcmp(b->url, url) == 0) return (int)i;
    }
    return -1;
}

gboolean bookmarks_contains(Bookmarks *bookmarks, const char *url) {
    if (bookmarks == NULL || url == NULL) return FALSE;
    return find(bookmarks, url) >= 0;
}

gboolean bookmarks_toggle(Bookmarks *bookmarks, const char *url, const char *title) {
    if (bookmarks == NULL || url == NULL || url[0] == '\0') return FALSE;
    int at = find(bookmarks, url);
    if (at >= 0) {
        g_ptr_array_remove_index(bookmarks->entries, (guint)at);
        save(bookmarks);
        return FALSE;
    }
    g_ptr_array_insert(bookmarks->entries, 0, bookmark_new(url, title, g_get_real_time(), ""));
    save(bookmarks);
    return TRUE;
}

gboolean bookmarks_add(Bookmarks *bookmarks, const char *url, const char *title) {
    if (bookmarks == NULL || url == NULL || url[0] == '\0') return FALSE;
    if (find(bookmarks, url) >= 0) return FALSE;
    g_ptr_array_insert(bookmarks->entries, 0, bookmark_new(url, title, g_get_real_time(), ""));
    save(bookmarks);
    return TRUE;
}

gboolean bookmarks_add_in(Bookmarks *bookmarks, const char *url, const char *title, const char *folder) {
    if (bookmarks == NULL || url == NULL || url[0] == '\0') return FALSE;
    if (find(bookmarks, url) >= 0) return FALSE;
    char *norm = folder_normalize(folder);
    if (norm[0]) folder_ensure(bookmarks, norm);
    g_ptr_array_insert(bookmarks->entries, 0, bookmark_new(url, title, g_get_real_time(), norm));
    g_free(norm);
    save(bookmarks);
    return TRUE;
}

gboolean bookmarks_remove(Bookmarks *bookmarks, const char *url) {
    if (bookmarks == NULL || url == NULL) return FALSE;
    int at = find(bookmarks, url);
    if (at < 0) return FALSE;
    g_ptr_array_remove_index(bookmarks->entries, (guint)at);
    save(bookmarks);
    return TRUE;
}

gboolean bookmarks_rename(Bookmarks *bookmarks, const char *url, const char *title) {
    if (bookmarks == NULL || url == NULL) return FALSE;
    int at = find(bookmarks, url);
    if (at < 0) return FALSE;
    Bookmark *b = g_ptr_array_index(bookmarks->entries, (guint)at);
    g_free(b->title);
    b->title = g_strdup(title ? title : "");
    save(bookmarks);
    return TRUE;
}

gboolean bookmarks_move_to_folder(Bookmarks *bookmarks, const char *url, const char *folder) {
    if (bookmarks == NULL || url == NULL) return FALSE;
    int at = find(bookmarks, url);
    if (at < 0) return FALSE;
    char *norm = folder_normalize(folder);
    if (norm[0]) folder_ensure(bookmarks, norm);
    Bookmark *b = g_ptr_array_index(bookmarks->entries, (guint)at);
    if (strcmp(b->folder, norm) == 0) {
        g_free(norm);
        return TRUE;
    }
    g_ptr_array_steal_index(bookmarks->entries, (guint)at);
    g_free(b->folder);
    b->folder = norm;
    g_ptr_array_insert(bookmarks->entries, 0, b);
    save(bookmarks);
    return TRUE;
}

gboolean bookmarks_shift(Bookmarks *bookmarks, const char *url, int delta) {
    if (bookmarks == NULL || url == NULL || delta == 0) return FALSE;
    int at = find(bookmarks, url);
    if (at < 0) return FALSE;
    Bookmark *b = g_ptr_array_index(bookmarks->entries, (guint)at);
    GArray *indices = g_array_new(FALSE, FALSE, sizeof(guint));
    guint pos = 0;
    for (guint i = 0; i < bookmarks->entries->len; i++) {
        Bookmark *it = g_ptr_array_index(bookmarks->entries, i);
        if (strcmp(it->folder, b->folder) == 0) {
            if ((int)i == at) pos = indices->len;
            g_array_append_val(indices, i);
        }
    }
    int target = (int)pos + delta;
    if (target < 0 || (guint)target >= indices->len) {
        g_array_free(indices, TRUE);
        return FALSE;
    }
    guint a = g_array_index(indices, guint, (guint)target);
    guint c = g_array_index(indices, guint, pos);
    gpointer tmp = bookmarks->entries->pdata[a];
    bookmarks->entries->pdata[a] = bookmarks->entries->pdata[c];
    bookmarks->entries->pdata[c] = tmp;
    g_array_free(indices, TRUE);
    save(bookmarks);
    return TRUE;
}

gboolean bookmarks_move_to_index(Bookmarks *bookmarks, const char *url, const char *folder, int index) {
    if (bookmarks == NULL || url == NULL) return FALSE;
    int at = find(bookmarks, url);
    if (at < 0) return FALSE;
    char *norm = folder_normalize(folder);
    if (norm[0]) folder_ensure(bookmarks, norm);
    Bookmark *b = g_ptr_array_steal_index(bookmarks->entries, (guint)at);
    g_free(b->folder);
    b->folder = norm;

    if (index < 0) index = 0;
    // Walk the remaining entries: note where the index-th bookmark of the
    // target folder sits and where the folder's last bookmark ends.
    int count = 0;
    int before = -1;
    int after = -1;
    for (guint i = 0; i < bookmarks->entries->len; i++) {
        Bookmark *it = g_ptr_array_index(bookmarks->entries, i);
        if (strcmp(it->folder, norm) != 0) continue;
        if (count == index) before = (int)i;
        after = (int)i + 1;
        count++;
    }
    int pos;
    if (count == 0) pos = 0;
    else if (index >= count) pos = after;
    else pos = before;
    g_ptr_array_insert(bookmarks->entries, pos, b);
    save(bookmarks);
    return TRUE;
}

guint bookmarks_count(Bookmarks *bookmarks) {
    return bookmarks ? bookmarks->entries->len : 0;
}

GPtrArray *bookmarks_all(Bookmarks *bookmarks) {
    GPtrArray *out = g_ptr_array_new_with_free_func(bookmark_free);
    if (bookmarks == NULL) return out;
    for (guint i = 0; i < bookmarks->entries->len; i++) {
        Bookmark *b = g_ptr_array_index(bookmarks->entries, i);
        g_ptr_array_add(out, bookmark_new(b->url, b->title, b->time, b->folder));
    }
    return out;
}

GPtrArray *bookmarks_suggest(Bookmarks *bookmarks, const char *text, guint limit) {
    GPtrArray *out = g_ptr_array_new_with_free_func(bookmark_free);
    if (bookmarks == NULL) return out;
    char *needle = g_utf8_strdown(text ? text : "", -1);
    GHashTable *seen = g_hash_table_new(g_direct_hash, g_direct_equal);
    // Exact words first, then rows one typo away.
    for (int pass = 0; pass < 2 && out->len < limit; pass++) {
        for (guint i = 0; i < bookmarks->entries->len && out->len < limit; i++) {
            Bookmark *b = g_ptr_array_index(bookmarks->entries, i);
            if (g_hash_table_contains(seen, b)) continue;
            char *url = g_utf8_strdown(b->url, -1);
            char *title = g_utf8_strdown(b->title, -1);
            gboolean match;
            if (pass == 0) {
                match = strstr(url, needle) != NULL || strstr(title, needle) != NULL;
            } else {
                match = needle[0] != '\0' &&
                        (fuzzy_match_score(needle, url) >= 0 ||
                         fuzzy_match_score(needle, title) >= 0);
            }
            g_free(url);
            g_free(title);
            if (match) {
                g_hash_table_add(seen, b);
                g_ptr_array_add(out, bookmark_new(b->url, b->title, b->time, b->folder));
            }
        }
    }
    g_hash_table_unref(seen);
    g_free(needle);
    return out;
}

GPtrArray *bookmarks_in_folder(Bookmarks *bookmarks, const char *folder, gboolean recursive) {
    GPtrArray *out = g_ptr_array_new_with_free_func(bookmark_free);
    if (bookmarks == NULL) return out;
    char *norm = folder_normalize(folder);
    for (guint i = 0; i < bookmarks->entries->len; i++) {
        Bookmark *b = g_ptr_array_index(bookmarks->entries, i);
        gboolean take = recursive ? path_within(b->folder, norm) : strcmp(b->folder, norm) == 0;
        if (take) g_ptr_array_add(out, bookmark_new(b->url, b->title, b->time, b->folder));
    }
    g_free(norm);
    return out;
}

void bookmarks_entries_free(GPtrArray *entries) {
    if (entries) g_ptr_array_unref(entries);
}

// ── folders ─────────────────────────────────────────────────────────────────

guint bookmarks_folder_count(Bookmarks *bookmarks) {
    return bookmarks ? bookmarks->folders->len : 0;
}

static int folder_path_compare(const char *a, const char *b) {
    char **sa = g_strsplit(a, "/", -1);
    char **sb = g_strsplit(b, "/", -1);
    int result = 0;
    int i = 0;
    for (; sa[i] && sb[i]; i++) {
        result = strcmp(sa[i], sb[i]);
        if (result != 0) break;
    }
    if (result == 0) {
        gboolean a_more = sa[i] != NULL;
        gboolean b_more = sb[i] != NULL;
        if (a_more != b_more) result = a_more ? 1 : -1;
    }
    g_strfreev(sa);
    g_strfreev(sb);
    return result;
}

static int folder_cmp(gconstpointer pa, gconstpointer pb) {
    const char *a = *(char *const *)pa;
    const char *b = *(char *const *)pb;
    return folder_path_compare(a, b);
}

GPtrArray *bookmarks_folders(Bookmarks *bookmarks) {
    GPtrArray *out = g_ptr_array_new_with_free_func(g_free);
    if (bookmarks == NULL) return out;
    for (guint i = 0; i < bookmarks->folders->len; i++) {
        g_ptr_array_add(out, g_strdup(g_ptr_array_index(bookmarks->folders, i)));
    }
    g_ptr_array_sort(out, folder_cmp);
    return out;
}

gboolean bookmarks_folder_exists(Bookmarks *bookmarks, const char *path) {
    if (bookmarks == NULL) return FALSE;
    char *norm = folder_normalize(path);
    gboolean yes = folder_exists_raw(bookmarks, norm);
    g_free(norm);
    return yes;
}

gboolean bookmarks_folder_add(Bookmarks *bookmarks, const char *path) {
    if (bookmarks == NULL) return FALSE;
    char *norm = folder_normalize(path);
    gboolean added = FALSE;
    if (norm[0]) added = folder_ensure(bookmarks, norm);
    g_free(norm);
    if (added) save(bookmarks);
    return added;
}

gboolean bookmarks_folder_rename(Bookmarks *bookmarks, const char *path, const char *new_name) {
    if (bookmarks == NULL || new_name == NULL) return FALSE;
    char *norm = folder_normalize(path);
    if (norm[0] == '\0' || !folder_exists_raw(bookmarks, norm)) {
        g_free(norm);
        return FALSE;
    }
    char *name = g_strstrip(g_strdup(new_name));
    if (name[0] == '\0' || strchr(name, '/') != NULL) {
        g_free(name);
        g_free(norm);
        return FALSE;
    }
    char *parent = folder_parent(norm);
    char *new_path = parent[0] ? g_strdup_printf("%s/%s", parent, name) : g_strdup(name);
    if (strcmp(new_path, norm) == 0) {
        g_free(new_path);
        g_free(name);
        g_free(parent);
        g_free(norm);
        return TRUE;
    }
    if (folder_exists_raw(bookmarks, new_path)) {
        g_free(new_path);
        g_free(name);
        g_free(parent);
        g_free(norm);
        return FALSE;
    }

    // Rewrite bookmark folder paths under the old prefix.
    gsize plen = strlen(norm);
    for (guint i = 0; i < bookmarks->entries->len; i++) {
        Bookmark *b = g_ptr_array_index(bookmarks->entries, i);
        if (!path_within(b->folder, norm)) continue;
        const char *suffix = b->folder + plen; // "" or "/..."
        char *updated = g_strconcat(new_path, suffix, NULL);
        g_free(b->folder);
        b->folder = updated;
    }

    // Rewrite the folder list (a fresh array; parents must stay).
    GPtrArray *next = g_ptr_array_new_with_free_func(g_free);
    for (guint i = 0; i < bookmarks->folders->len; i++) {
        const char *f = g_ptr_array_index(bookmarks->folders, i);
        char *updated;
        if (path_within(f, norm)) {
            const char *suffix = (f + plen); // "" or "/..."
            updated = g_strconcat(new_path, suffix, NULL);
        } else {
            updated = g_strdup(f);
        }
        gboolean dup = FALSE;
        for (guint j = 0; j < next->len; j++) {
            if (strcmp(g_ptr_array_index(next, j), updated) == 0) {
                dup = TRUE;
                break;
            }
        }
        if (!dup) g_ptr_array_add(next, updated);
        else g_free(updated);
    }
    g_ptr_array_unref(bookmarks->folders);
    bookmarks->folders = next;
    save(bookmarks);
    g_free(new_path);
    g_free(name);
    g_free(parent);
    g_free(norm);
    return TRUE;
}

gboolean bookmarks_folder_remove(Bookmarks *bookmarks, const char *path) {
    if (bookmarks == NULL) return FALSE;
    char *norm = folder_normalize(path);
    if (norm[0] == '\0' || !folder_exists_raw(bookmarks, norm)) {
        g_free(norm);
        return FALSE;
    }
    char *parent = folder_parent(norm);
    gsize plen = strlen(norm);

    for (guint i = 0; i < bookmarks->entries->len; i++) {
        Bookmark *b = g_ptr_array_index(bookmarks->entries, i);
        if (!path_within(b->folder, norm)) continue;
        const char *suffix = b->folder + plen;
        char *updated;
        if (suffix[0] == '/') {
            updated = parent[0] ? g_strconcat(parent, suffix, NULL) : g_strdup(suffix + 1);
        } else {
            updated = g_strdup(parent);
        }
        g_free(b->folder);
        b->folder = updated;
    }

    GPtrArray *next = g_ptr_array_new_with_free_func(g_free);
    for (guint i = 0; i < bookmarks->folders->len; i++) {
        const char *f = g_ptr_array_index(bookmarks->folders, i);
        char *updated;
        if (path_within(f, norm)) {
            const char *suffix = f + plen;
            if (suffix[0] == '/') {
                updated = parent[0] ? g_strconcat(parent, suffix, NULL) : g_strdup(suffix + 1);
            } else {
                // The folder itself disappears.
                continue;
            }
        } else {
            updated = g_strdup(f);
        }
        if (updated[0] == '\0') {
            g_free(updated);
            continue;
        }
        gboolean dup = FALSE;
        for (guint j = 0; j < next->len; j++) {
            if (strcmp(g_ptr_array_index(next, j), updated) == 0) {
                dup = TRUE;
                break;
            }
        }
        if (!dup) g_ptr_array_add(next, updated);
        else g_free(updated);
    }
    g_ptr_array_unref(bookmarks->folders);
    bookmarks->folders = next;
    save(bookmarks);
    g_free(parent);
    g_free(norm);
    return TRUE;
}

static int bookmark_compare(gconstpointer pa, gconstpointer pb, gpointer data) {
    const Bookmark *a = *(Bookmark *const *)pa;
    const Bookmark *b = *(Bookmark *const *)pb;
    BookmarkSort sort = (BookmarkSort)GPOINTER_TO_INT(data);
    int cmp = 0;
    if (sort == BOOKMARK_SORT_DATE) {
        if (a->time > b->time) cmp = -1;
        else if (a->time < b->time) cmp = 1;
        if (cmp == 0) cmp = g_utf8_collate(a->title ? a->title : "", b->title ? b->title : "");
    } else if (sort == BOOKMARK_SORT_URL) {
        cmp = g_utf8_collate(a->url ? a->url : "", b->url ? b->url : "");
    } else {
        cmp = g_utf8_collate(a->title && a->title[0] ? a->title : a->url,
                             b->title && b->title[0] ? b->title : b->url);
    }
    if (cmp == 0) cmp = g_utf8_collate(a->url ? a->url : "", b->url ? b->url : "");
    return cmp;
}

void bookmarks_sort(Bookmarks *bookmarks, const char *folder, BookmarkSort sort) {
    if (bookmarks == NULL) return;
    char *norm = folder ? folder_normalize(folder) : NULL;
    GArray *indices = g_array_new(FALSE, FALSE, sizeof(guint));
    for (guint i = 0; i < bookmarks->entries->len; i++) {
        Bookmark *b = g_ptr_array_index(bookmarks->entries, i);
        if (norm == NULL || strcmp(b->folder, norm) == 0) g_array_append_val(indices, i);
    }
    guint n = indices->len;
    if (n > 1) {
        Bookmark **sorted = g_new0(Bookmark *, n);
        for (guint i = 0; i < n; i++)
            sorted[i] = g_ptr_array_index(bookmarks->entries, g_array_index(indices, guint, i));
        g_qsort_with_data(sorted, (int)n, sizeof(Bookmark *), bookmark_compare, GINT_TO_POINTER((int)sort));
        for (guint i = 0; i < n; i++)
            bookmarks->entries->pdata[g_array_index(indices, guint, i)] = sorted[i];
        g_free(sorted);
    }
    g_array_free(indices, TRUE);
    g_free(norm);
    if (n > 1) save(bookmarks);
}

void bookmarks_strings_free(GPtrArray *strings) {
    if (strings) g_ptr_array_unref(strings);
}

// ── export ──────────────────────────────────────────────────────────────────

static void html_escape(GString *out, const char *text) {
    if (text == NULL) return;
    for (const char *p = text; *p; p++) {
        switch (*p) {
        case '&': g_string_append(out, "&amp;"); break;
        case '<': g_string_append(out, "&lt;"); break;
        case '>': g_string_append(out, "&gt;"); break;
        case '"': g_string_append(out, "&quot;"); break;
        default: g_string_append_c(out, *p); break;
        }
    }
}

static void indent(GString *out, int depth) {
    for (int i = 0; i < depth; i++) g_string_append(out, "    ");
}

static gboolean folder_is_child(const char *folder, const char *parent) {
    if (folder == NULL || folder[0] == '\0') return FALSE;
    const char *slash = strrchr(folder, '/');
    if (parent == NULL || parent[0] == '\0') return slash == NULL;
    gsize plen = strlen(parent);
    return slash != NULL && (gsize)(slash - folder) == plen && strncmp(folder, parent, plen) == 0;
}

static void export_folder(GString *out, Bookmarks *bm, GPtrArray *folders, const char *folder, int depth) {
    // Subfolders first (alphabetical, from the tree-ordered folder list).
    for (guint i = 0; i < folders->len; i++) {
        const char *f = g_ptr_array_index(folders, i);
        if (!folder_is_child(f, folder)) continue;
        indent(out, depth);
        g_string_append(out, "<DT><H3>");
        html_escape(out, folder_basename(f));
        g_string_append(out, "</H3>\n");
        indent(out, depth);
        g_string_append(out, "<DL><p>\n");
        export_folder(out, bm, folders, f, depth + 1);
        indent(out, depth);
        g_string_append(out, "</DL><p>\n");
    }
    GPtrArray *marks = bookmarks_in_folder(bm, folder, FALSE);
    for (guint i = 0; i < marks->len; i++) {
        Bookmark *b = g_ptr_array_index(marks, i);
        indent(out, depth);
        g_string_append(out, "<DT><A HREF=\"");
        html_escape(out, b->url);
        char *date = g_strdup_printf("\" ADD_DATE=\"%" G_GINT64_FORMAT "\">", b->time / 1000000);
        g_string_append(out, date);
        g_free(date);
        html_escape(out, b->title && b->title[0] ? b->title : b->url);
        g_string_append(out, "</A>\n");
    }
    bookmarks_entries_free(marks);
}

char *bookmarks_html_export(Bookmarks *bookmarks) {
    GString *out = g_string_new(NULL);
    g_string_append(out,
                    "<!DOCTYPE NETSCAPE-Bookmark-file-1>\n"
                    "<META HTTP-EQUIV=\"Content-Type\" CONTENT=\"text/html; charset=UTF-8\">\n"
                    "<TITLE>Bookmarks</TITLE>\n"
                    "<H1>Bookmarks</H1>\n"
                    "<DL><p>\n");
    if (bookmarks != NULL) {
        GPtrArray *folders = bookmarks_folders(bookmarks);
        export_folder(out, bookmarks, folders, "", 1);
        bookmarks_strings_free(folders);
    }
    g_string_append(out, "</DL><p>\n");
    return g_string_free(out, FALSE);
}

gboolean bookmarks_export_html(Bookmarks *bookmarks, const char *path, GError **error) {
    if (bookmarks == NULL || path == NULL) return FALSE;
    char *html = bookmarks_html_export(bookmarks);
    gboolean ok = g_file_set_contents(path, html, -1, error);
    g_free(html);
    return ok;
}

gboolean bookmarks_export_file(Bookmarks *bookmarks, const char *path, GError **error) {
    if (bookmarks == NULL || path == NULL) return FALSE;
    gsize len = 0;
    char *data = ini_data(bookmarks, &len);
    gboolean ok = g_file_set_contents(path, data, (gssize)len, error);
    g_free(data);
    return ok;
}
