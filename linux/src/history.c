#include "history.h"
#include "atrest.h"
#include "omnibox.h"

#include <glib/gstdio.h>
#include <gio/gio.h>
#include <string.h>

#define HISTORY_MOST 5000

struct History {
    char *path;
    GPtrArray *entries; // HistoryEntry*, newest first
    guint8 *key;        // 32-byte at-rest key when encrypt is on
    gboolean encrypt;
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
    GError *read_error = NULL;
    if (!atrest_read_text(history->path, history->key, history->encrypt, &contents, NULL, &read_error)) {
        if (read_error != NULL) {
            if (!g_error_matches(read_error, G_FILE_ERROR, G_FILE_ERROR_NOENT) &&
                !g_error_matches(read_error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND))
                g_warning("search: could not read history from %s: %s", history->path, read_error->message);
            g_error_free(read_error);
        }
        return;
    }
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
    GError *error = NULL;
    if (!atrest_write_text(history->path, out->str, (gssize)out->len, history->key, history->encrypt, &error)) {
        g_warning("search: could not save history to %s: %s", history->path, error->message);
        g_error_free(error);
    }
    g_string_free(out, TRUE);
}

History *history_open(const char *path) {
    return history_open_ex(path, NULL, FALSE);
}

History *history_open_ex(const char *path, const guint8 key[32], gboolean encrypt) {
    History *history = g_new0(History, 1);
    history->path = g_strdup(path);
    history->entries = g_ptr_array_new_with_free_func(entry_free);
    if (encrypt && key != NULL) {
        history->key = g_malloc(ATREST_KEY_SIZE);
        memcpy(history->key, key, ATREST_KEY_SIZE);
        history->encrypt = TRUE;
    }
    load(history);
    return history;
}

void history_set_encryption(History *history, const guint8 key[32], gboolean encrypt) {
    if (history == NULL) return;
    if (history->key != NULL) memset(history->key, 0, ATREST_KEY_SIZE);
    g_free(history->key);
    history->key = NULL;
    history->encrypt = FALSE;
    if (encrypt && key != NULL) {
        history->key = g_malloc(ATREST_KEY_SIZE);
        memcpy(history->key, key, ATREST_KEY_SIZE);
        history->encrypt = TRUE;
    }
    save(history);
}

void history_free(History *history) {
    if (history == NULL) return;
    if (history->key != NULL) {
        memset(history->key, 0, ATREST_KEY_SIZE);
        g_free(history->key);
    }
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

guint history_add_many(History *history, const char *const *urls, const char *const *titles,
                       const gint64 *times, guint count) {
    if (history == NULL || urls == NULL) return 0;
    guint added = 0;
    for (guint n = 0; n < count; n++) {
        const char *url = urls[n];
        if (url == NULL || url[0] == '\0') continue;
        for (guint i = 0; i < history->entries->len; i++) {
            HistoryEntry *e = g_ptr_array_index(history->entries, i);
            if (strcmp(e->url, url) == 0) {
                g_ptr_array_remove_index(history->entries, i);
                break;
            }
        }
        g_ptr_array_insert(history->entries, 0,
                           entry_new(url, titles != NULL ? titles[n] : "", times != NULL ? times[n] : 0));
        if (history->entries->len > HISTORY_MOST) {
            g_ptr_array_remove_range(history->entries, HISTORY_MOST,
                                     history->entries->len - HISTORY_MOST);
        }
        added++;
    }
    if (added > 0) save(history);
    return added;
}

GPtrArray *history_suggest(History *history, const char *text, guint limit) {
    GPtrArray *found = g_ptr_array_new_with_free_func(entry_free);
    if (history == NULL) return found;
    char *needle = g_utf8_strdown(text ? text : "", -1);
    GHashTable *seen = g_hash_table_new(g_direct_hash, g_direct_equal);
    // Exact words first, then rows one typo away, both newest first.
    for (int pass = 0; pass < 2 && found->len < limit; pass++) {
        for (guint i = 0; i < history->entries->len && found->len < limit; i++) {
            HistoryEntry *e = g_ptr_array_index(history->entries, i);
            if (g_hash_table_contains(seen, e)) continue;
            char *url = g_utf8_strdown(e->url, -1);
            char *title = g_utf8_strdown(e->title, -1);
            gboolean match;
            if (pass == 0) {
                match = e->url[0] != '\0' &&
                        (strstr(url, needle) != NULL || strstr(title, needle) != NULL);
            } else {
                match = e->url[0] != '\0' && needle[0] != '\0' &&
                        (fuzzy_match_score(needle, url) >= 0 ||
                         fuzzy_match_score(needle, title) >= 0);
            }
            g_free(url);
            g_free(title);
            if (match) {
                g_hash_table_add(seen, e);
                g_ptr_array_add(found, entry_new(e->url, e->title, e->time));
            }
        }
    }
    g_hash_table_unref(seen);
    g_free(needle);
    return found;
}

void history_entries_free(GPtrArray *entries) {
    if (entries) g_ptr_array_unref(entries);
}

guint history_count(const History *history) {
    return history ? history->entries->len : 0;
}

gboolean history_remove(History *history, const char *url) {
    if (history == NULL || url == NULL) return FALSE;
    for (guint i = 0; i < history->entries->len; i++) {
        HistoryEntry *e = g_ptr_array_index(history->entries, i);
        if (strcmp(e->url, url) == 0) {
            g_ptr_array_remove_index(history->entries, i);
            save(history);
            return TRUE;
        }
    }
    return FALSE;
}

char *history_host(const char *url) {
    if (url == NULL || url[0] == '\0') return NULL;
    GUri *parsed = g_uri_parse(url, G_URI_FLAGS_NONE, NULL);
    if (parsed == NULL) return NULL;
    const char *host = g_uri_get_host(parsed);
    char *result = host && host[0] ? g_strdup(host) : NULL;
    g_uri_unref(parsed);
    return result;
}

guint history_remove_host(History *history, const char *host) {
    if (history == NULL || host == NULL || host[0] == '\0') return 0;
    guint removed = 0;
    for (guint i = 0; i < history->entries->len;) {
        HistoryEntry *e = g_ptr_array_index(history->entries, i);
        char *entry_host = history_host(e->url);
        gboolean same = entry_host != NULL && g_ascii_strcasecmp(entry_host, host) == 0;
        g_free(entry_host);
        if (same) {
            g_ptr_array_remove_index(history->entries, i);
            removed++;
        } else {
            i++;
        }
    }
    if (removed > 0) save(history);
    return removed;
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

guint history_clear(History *history) {
    if (history == NULL) return 0;
    guint removed = history->entries->len;
    if (removed == 0) return 0;
    g_ptr_array_set_size(history->entries, 0);
    save(history);
    return removed;
}

static void append_html_escaped(GString *out, const char *text) {
    for (const char *p = text ? text : ""; *p; p++) {
        switch (*p) {
        case '&': g_string_append(out, "&amp;"); break;
        case '<': g_string_append(out, "&lt;"); break;
        case '>': g_string_append(out, "&gt;"); break;
        case '"': g_string_append(out, "&quot;"); break;
        case '\'': g_string_append(out, "&#39;"); break;
        default: g_string_append_c(out, *p); break;
        }
    }
}

char *history_export_json(const History *history) {
    GString *out = g_string_new("{\n  \"metadata\": {\"data_type\": \"history\", \"version\": 1},\n  \"history\": [");
    if (history != NULL) {
        for (guint i = 0; i < history->entries->len; i++) {
            HistoryEntry *e = g_ptr_array_index(history->entries, i);
            char *url = history_json_escape(e->url);
            char *title = history_json_escape(e->title);
            g_string_append_printf(out,
                                   "%s\n    {\"url\": \"%s\", \"title\": \"%s\", \"visits_count\": 1, "
                                   "\"time_usec\": %" G_GINT64_FORMAT "}",
                                   i == 0 ? "" : ",", url, title, e->time);
            g_free(url);
            g_free(title);
        }
        if (history->entries->len > 0) g_string_append(out, "\n  ");
    }
    g_string_append(out, "]\n}\n");
    return g_string_free(out, FALSE);
}

char *history_export_html(const History *history) {
    GString *out = g_string_new(
        "<!DOCTYPE html>\n<html>\n<head>\n<meta charset=\"utf-8\">\n<title>Search History</title>\n"
        "<style>body{font-family:system-ui,sans-serif;margin:2em;max-width:900px}"
        "h1{font-size:1.4em}li{margin:.35em 0}.url{color:#777;font-size:.85em;word-break:break-all}"
        "time{color:#999;font-size:.85em;margin-left:.4em}</style>\n</head>\n<body>\n"
        "<h1>Search History</h1>\n<ul>\n");
    if (history != NULL) {
        for (guint i = 0; i < history->entries->len; i++) {
            HistoryEntry *e = g_ptr_array_index(history->entries, i);
            g_string_append(out, "<li><a href=\"");
            append_html_escaped(out, e->url);
            g_string_append(out, "\">");
            append_html_escaped(out, e->title && e->title[0] ? e->title : e->url);
            g_string_append(out, "</a><span class=\"url\"> ");
            append_html_escaped(out, e->url);
            g_string_append(out, "</span>");
            if (e->time > 0) {
                GDateTime *dt = g_date_time_new_from_unix_local(e->time / 1000000);
                char *when = dt ? g_date_time_format(dt, "%Y-%m-%d %H:%M") : NULL;
                if (when) {
                    g_string_append(out, "<time>");
                    append_html_escaped(out, when);
                    g_string_append(out, "</time>");
                    g_free(when);
                }
                if (dt) g_date_time_unref(dt);
            }
            g_string_append(out, "</li>\n");
        }
    }
    g_string_append(out, "</ul>\n</body>\n</html>\n");
    return g_string_free(out, FALSE);
}
