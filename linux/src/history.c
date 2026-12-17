#include "history.h"

#include <glib/gstdio.h>
#include <string.h>

#define HISTORY_MOST 5000

struct History {
    char *path;
    GPtrArray *entries; // HistoryEntry*, newest first
};

static void entry_free(gpointer data) {
    HistoryEntry *e = data;
    g_free(e->url);
    g_free(e->title);
    g_free(e);
}

static HistoryEntry *entry_new(const char *url, const char *title, gint64 time) {
    HistoryEntry *e = g_new0(HistoryEntry, 1);
    e->url = g_strdup(url);
    e->title = g_strdup(title ? title : "");
    e->time = time;
    return e;
}

char *history_json_escape(const char *text) {
    GString *out = g_string_new(NULL);
    for (const char *p = text ? text : ""; *p; p++) {
        unsigned char c = (unsigned char)*p;
        switch (c) {
        case '"': g_string_append(out, "\\\""); break;
        case '\\': g_string_append(out, "\\\\"); break;
        case '\n': g_string_append(out, "\\n"); break;
        case '\r': g_string_append(out, "\\r"); break;
        case '\t': g_string_append(out, "\\t"); break;
        default:
            if (c < 0x20) g_string_append_printf(out, "\\u%04x", c);
            else g_string_append_c(out, (char)c);
        }
    }
    return g_string_free(out, FALSE);
}

char *history_json_unescape(const char *text) {
    GString *out = g_string_new(NULL);
    for (const char *p = text; *p; p++) {
        if (*p != '\\' || p[1] == '\0') {
            g_string_append_c(out, *p);
            continue;
        }
        p++;
        switch (*p) {
        case 'n': g_string_append_c(out, '\n'); break;
        case 'r': g_string_append_c(out, '\r'); break;
        case 't': g_string_append_c(out, '\t'); break;
        case 'u': {
            // \uXXXX, the low control characters and nothing more.
            unsigned int value = 0;
            gboolean ok = TRUE;
            for (int i = 1; i <= 4; i++) {
                if (!g_ascii_isxdigit(p[i])) { ok = FALSE; break; }
                value = value * 16 + (unsigned int)g_ascii_xdigit_value(p[i]);
            }
            if (ok && value < 0x80) {
                g_string_append_c(out, (char)value);
                p += 4;
            } else {
                g_string_append_c(out, 'u');
            }
            break;
        }
        default: g_string_append_c(out, *p); break;
        }
    }
    return g_string_free(out, FALSE);
}

// The value of `"key":"..."` in one line, unescaped; NULL when absent.
static char *field(const char *line, const char *key) {
    char *needle = g_strdup_printf("\"%s\":\"", key);
    const char *at = strstr(line, needle);
    if (at == NULL) {
        g_free(needle);
        return NULL;
    }
    at += strlen(needle); // past `"key":"`
    g_free(needle);
    GString *raw = g_string_new(NULL);
    for (const char *p = at; *p; p++) {
        if (*p == '\\' && p[1] != '\0') {
            g_string_append_c(raw, *p);
            g_string_append_c(raw, *++p);
            continue;
        }
        if (*p == '"') break;
        g_string_append_c(raw, *p);
    }
    char *value = history_json_unescape(raw->str);
    g_string_free(raw, TRUE);
    return value;
}

static void load(History *history) {
    char *contents = NULL;
    if (!g_file_get_contents(history->path, &contents, NULL, NULL)) return;
    char **lines = g_strsplit(contents, "\n", -1);
    GPtrArray *loaded = g_ptr_array_new_with_free_func(entry_free);
    for (int i = 0; lines[i]; i++) {
        if (lines[i][0] == '\0') continue;
        char *url = field(lines[i], "url");
        if (url == NULL || url[0] == '\0') {
            g_free(url);
            continue;
        }
        char *title = field(lines[i], "title");
        gint64 time = 0;
        const char *t = strstr(lines[i], "\"time\":");
        if (t != NULL) time = g_ascii_strtoll(t + 7, NULL, 10);
        g_ptr_array_insert(loaded, 0, entry_new(url, title, time));
        g_free(url);
        g_free(title);
    }
    g_strfreev(lines);
    g_free(contents);
    // Newest first already after reversing, but lines may be oldest first.
    // Only the last HISTORY_MOST matter.
    guint n = loaded->len;
    if (n > HISTORY_MOST) g_ptr_array_remove_range(loaded, HISTORY_MOST, n - HISTORY_MOST);
    if (history->entries) g_ptr_array_unref(history->entries);
    history->entries = loaded;
}

static void save(History *history) {
    GString *out = g_string_new(NULL);
    // The file holds the oldest visit first, so appending would do; newest
    // first in memory, so write it backwards.
    for (gint i = (gint)history->entries->len - 1; i >= 0; i--) {
        HistoryEntry *e = g_ptr_array_index(history->entries, (guint)i);
        char *url = history_json_escape(e->url);
        char *title = history_json_escape(e->title);
        g_string_append_printf(out, "{\"url\":\"%s\",\"title\":\"%s\",\"time\":%" G_GINT64_FORMAT "}\n", url,
                               title, e->time);
        g_free(url);
        g_free(title);
    }
    char *dir = g_path_get_dirname(history->path);
    g_mkdir_with_parents(dir, 0700);
    g_free(dir);
    GError *error = NULL;
    if (!g_file_set_contents(history->path, out->str, (gssize)out->len, &error)) {
        g_warning("search: could not save history to %s: %s", history->path, error->message);
        g_error_free(error);
    }
    g_string_free(out, TRUE);
}

History *history_open(const char *path) {
    History *history = g_new0(History, 1);
    history->path = g_strdup(path);
    history->entries = g_ptr_array_new_with_free_func(entry_free);
    load(history);
    return history;
}

void history_free(History *history) {
    if (history == NULL) return;
    g_ptr_array_unref(history->entries);
    g_free(history->path);
    g_free(history);
}

void history_add(History *history, const char *url, const char *title, gint64 time) {
    if (history == NULL || url == NULL || url[0] == '\0') return;
    for (guint i = 0; i < history->entries->len; i++) {
        HistoryEntry *e = g_ptr_array_index(history->entries, i);
        if (strcmp(e->url, url) == 0) {
            g_ptr_array_remove_index(history->entries, i);
            break;
        }
    }
    g_ptr_array_insert(history->entries, 0, entry_new(url, title, time));
    if (history->entries->len > HISTORY_MOST) {
        g_ptr_array_remove_range(history->entries, HISTORY_MOST, history->entries->len - HISTORY_MOST);
    }
    save(history);
}

GPtrArray *history_suggest(History *history, const char *text, guint limit) {
    GPtrArray *found = g_ptr_array_new_with_free_func(entry_free);
    if (history == NULL) return found;
    char *needle = g_utf8_strdown(text ? text : "", -1);
    for (guint i = 0; i < history->entries->len && found->len < limit; i++) {
        HistoryEntry *e = g_ptr_array_index(history->entries, i);
        char *url = g_utf8_strdown(e->url, -1);
        char *title = g_utf8_strdown(e->title, -1);
        gboolean match = e->url[0] != '\0' && (strstr(url, needle) != NULL || strstr(title, needle) != NULL);
        g_free(url);
        g_free(title);
        if (match) g_ptr_array_add(found, entry_new(e->url, e->title, e->time));
    }
    g_free(needle);
    return found;
}

void history_entries_free(GPtrArray *entries) {
    if (entries) g_ptr_array_unref(entries);
}

guint history_count(const History *history) {
    return history ? history->entries->len : 0;
}

guint history_remove_since(History *history, gint64 cutoff_usec) {
    if (history == NULL) return 0;
    guint removed = 0;
    for (gint i = (gint)history->entries->len - 1; i >= 0; i--) {
        HistoryEntry *e = g_ptr_array_index(history->entries, (guint)i);
        if (cutoff_usec <= 0 || e->time >= cutoff_usec) {
            g_ptr_array_remove_index(history->entries, (guint)i);
            removed++;
        }
    }
    if (removed > 0) save(history);
    return removed;
}
