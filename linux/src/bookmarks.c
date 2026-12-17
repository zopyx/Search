#include "bookmarks.h"

#include <glib/gstdio.h>
#include <string.h>

struct Bookmarks {
    char *path;
    GPtrArray *entries; // Bookmark*, newest first
};

static void bookmark_free(gpointer data) {
    Bookmark *b = data;
    g_free(b->url);
    g_free(b->title);
    g_free(b);
}

static Bookmark *bookmark_new(const char *url, const char *title, gint64 time) {
    Bookmark *b = g_new0(Bookmark, 1);
    b->url = g_strdup(url);
    b->title = g_strdup(title ? title : "");
    b->time = time;
    return b;
}

static void save(Bookmarks *bookmarks) {
    GKeyFile *file = g_key_file_new();
    g_key_file_set_integer(file, "bookmarks", "count", (gint)bookmarks->entries->len);
    for (guint i = 0; i < bookmarks->entries->len; i++) {
        Bookmark *b = g_ptr_array_index(bookmarks->entries, i);
        char *group = g_strdup_printf("bookmark%u", i);
        g_key_file_set_string(file, group, "url", b->url);
        g_key_file_set_string(file, group, "title", b->title);
        g_key_file_set_int64(file, group, "time", b->time);
        g_free(group);
    }
    gsize len = 0;
    char *data = g_key_file_to_data(file, &len, NULL);
    char *dir = g_path_get_dirname(bookmarks->path);
    g_mkdir_with_parents(dir, 0700);
    g_free(dir);
    GError *error = NULL;
    if (!g_file_set_contents(bookmarks->path, data, (gssize)len, &error)) {
        g_warning("search: could not save bookmarks to %s: %s", bookmarks->path, error->message);
        g_error_free(error);
    }
    g_free(data);
    g_key_file_free(file);
}

Bookmarks *bookmarks_open(const char *path) {
    Bookmarks *bookmarks = g_new0(Bookmarks, 1);
    bookmarks->path = g_strdup(path);
    bookmarks->entries = g_ptr_array_new_with_free_func(bookmark_free);

    GKeyFile *file = g_key_file_new();
    GError *error = NULL;
    if (g_key_file_load_from_file(file, path, G_KEY_FILE_NONE, &error)) {
        gint count = g_key_file_get_integer(file, "bookmarks", "count", NULL);
        for (gint i = 0; i < count; i++) {
            char *group = g_strdup_printf("bookmark%d", i);
            char *url = g_key_file_get_string(file, group, "url", NULL);
            char *title = g_key_file_get_string(file, group, "title", NULL);
            gint64 time = g_key_file_get_int64(file, group, "time", NULL);
            if (url && url[0]) g_ptr_array_add(bookmarks->entries, bookmark_new(url, title, time));
            g_free(url);
            g_free(title);
            g_free(group);
        }
    }
    if (error) g_error_free(error);
    g_key_file_free(file);
    return bookmarks;
}

void bookmarks_free(Bookmarks *bookmarks) {
    if (bookmarks == NULL) return;
    g_ptr_array_unref(bookmarks->entries);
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
    g_ptr_array_insert(bookmarks->entries, 0, bookmark_new(url, title, g_get_real_time()));
    save(bookmarks);
    return TRUE;
}

gboolean bookmarks_add(Bookmarks *bookmarks, const char *url, const char *title) {
    if (bookmarks == NULL || url == NULL || url[0] == '\0') return FALSE;
    if (find(bookmarks, url) >= 0) return FALSE;
    g_ptr_array_insert(bookmarks->entries, 0, bookmark_new(url, title, g_get_real_time()));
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

guint bookmarks_count(Bookmarks *bookmarks) {
    return bookmarks ? bookmarks->entries->len : 0;
}

GPtrArray *bookmarks_all(Bookmarks *bookmarks) {
    GPtrArray *out = g_ptr_array_new_with_free_func(bookmark_free);
    if (bookmarks == NULL) return out;
    for (guint i = 0; i < bookmarks->entries->len; i++) {
        Bookmark *b = g_ptr_array_index(bookmarks->entries, i);
        g_ptr_array_add(out, bookmark_new(b->url, b->title, b->time));
    }
    return out;
}

GPtrArray *bookmarks_suggest(Bookmarks *bookmarks, const char *text, guint limit) {
    GPtrArray *out = g_ptr_array_new_with_free_func(bookmark_free);
    if (bookmarks == NULL) return out;
    char *needle = g_utf8_strdown(text ? text : "", -1);
    for (guint i = 0; i < bookmarks->entries->len && out->len < limit; i++) {
        Bookmark *b = g_ptr_array_index(bookmarks->entries, i);
        char *url = g_utf8_strdown(b->url, -1);
        char *title = g_utf8_strdown(b->title, -1);
        if (strstr(url, needle) != NULL || strstr(title, needle) != NULL) {
            g_ptr_array_add(out, bookmark_new(b->url, b->title, b->time));
        }
        g_free(url);
        g_free(title);
    }
    g_free(needle);
    return out;
}

void bookmarks_entries_free(GPtrArray *entries) {
    if (entries) g_ptr_array_unref(entries);
}
