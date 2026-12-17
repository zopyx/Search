#include "devmode.h"

#include <glib/gstdio.h>
#include <string.h>

struct DevMode {
    char *path;
    GHashTable *sites; // host -> gboolean* (TRUE on, FALSE off)
};

char *devmode_host_of(const char *uri) {
    if (uri == NULL || uri[0] == '\0') return NULL;
    GUri *parsed = g_uri_parse(uri, G_URI_FLAGS_NONE, NULL);
    if (parsed == NULL) return NULL;
    const char *scheme = g_uri_get_scheme(parsed);
    char *out = NULL;
    if (scheme != NULL && (g_ascii_strcasecmp(scheme, "http") == 0 ||
                           g_ascii_strcasecmp(scheme, "https") == 0)) {
        const char *host = g_uri_get_host(parsed);
        if (host != NULL && host[0] != '\0') {
            out = g_ascii_strdown(host, -1);
            gsize len = strlen(out);
            if (len >= 2 && out[0] == '[' && out[len - 1] == ']') {
                out[len - 1] = '\0';
                memmove(out, out + 1, len - 1);
                len--;
            }
            while (len > 0 && out[len - 1] == '.') out[--len] = '\0';
            if (len == 0) {
                g_free(out);
                out = NULL;
            }
        }
    }
    g_uri_unref(parsed);
    return out;
}

static gboolean octet(const char *s, gsize len) {
    if (len == 0 || len > 3) return FALSE;
    guint value = 0;
    for (gsize i = 0; i < len; i++) {
        if (!g_ascii_isdigit(s[i])) return FALSE;
        value = value * 10 + (guint)(s[i] - '0');
    }
    return value <= 255;
}

gboolean devmode_is_local_host(const char *host) {
    if (host == NULL || host[0] == '\0') return FALSE;
    char *h = g_ascii_strdown(host, -1);
    gsize len = strlen(h);
    if (len >= 2 && h[0] == '[' && h[len - 1] == ']') {
        h[len - 1] = '\0';
        memmove(h, h + 1, len - 1);
        len--;
    }
    while (len > 0 && h[len - 1] == '.') h[--len] = '\0';
    gboolean local = FALSE;
    if (strcmp(h, "localhost") == 0 || strcmp(h, "::1") == 0 || strcmp(h, "0.0.0.0") == 0)
        local = TRUE;
    else if (g_str_has_suffix(h, ".localhost") || g_str_has_suffix(h, ".test"))
        local = TRUE;
    else {
        // 127.0.0.0/8, written out in full.
        char **parts = g_strsplit(h, ".", -1);
        guint count = g_strv_length(parts);
        if (count == 4 && strcmp(parts[0], "127") == 0) {
            local = TRUE;
            for (guint i = 1; i < 4; i++) {
                if (!octet(parts[i], strlen(parts[i]))) {
                    local = FALSE;
                    break;
                }
            }
        }
        g_strfreev(parts);
    }
    g_free(h);
    return local;
}

gboolean devmode_is_local_uri(const char *uri) {
    char *host = devmode_host_of(uri);
    if (host == NULL) return FALSE;
    gboolean local = devmode_is_local_host(host);
    g_free(host);
    return local;
}

DevMode *devmode_open(const char *path) {
    DevMode *devmode = g_new0(DevMode, 1);
    devmode->path = g_strdup(path);
    devmode->sites = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    if (path == NULL) return devmode;

    GKeyFile *file = g_key_file_new();
    if (g_key_file_load_from_file(file, path, G_KEY_FILE_NONE, NULL)) {
        gsize n = 0;
        char **keys = g_key_file_get_keys(file, "sites", &n, NULL);
        for (gsize i = 0; keys != NULL && i < n; i++) {
            GError *error = NULL;
            gboolean on = g_key_file_get_boolean(file, "sites", keys[i], &error);
            if (error != NULL) {
                g_error_free(error);
                continue;
            }
            gboolean *stored = g_new(gboolean, 1);
            *stored = on;
            g_hash_table_insert(devmode->sites, g_strdup(keys[i]), stored);
        }
        g_strfreev(keys);
    }
    g_key_file_free(file);
    return devmode;
}

void devmode_save(DevMode *devmode) {
    if (devmode == NULL || devmode->path == NULL) return;
    GKeyFile *file = g_key_file_new();
    GList *keys = g_hash_table_get_keys(devmode->sites);
    keys = g_list_sort(keys, (GCompareFunc)g_strcmp0);
    for (GList *l = keys; l != NULL; l = l->next) {
        const char *host = l->data;
        const gboolean *on = g_hash_table_lookup(devmode->sites, host);
        if (on != NULL) g_key_file_set_boolean(file, "sites", host, *on);
    }
    g_list_free(keys);
    gsize len = 0;
    char *data = g_key_file_to_data(file, &len, NULL);
    char *dir = g_path_get_dirname(devmode->path);
    g_mkdir_with_parents(dir, 0700);
    g_free(dir);
    GError *error = NULL;
    if (!g_file_set_contents(devmode->path, data, (gssize)len, &error)) {
        g_warning("search: could not save developer mode to %s: %s", devmode->path, error->message);
        g_error_free(error);
    } else {
        g_chmod(devmode->path, 0600);
    }
    g_free(data);
    g_key_file_free(file);
}

void devmode_free(DevMode *devmode) {
    if (devmode == NULL) return;
    g_hash_table_unref(devmode->sites);
    g_free(devmode->path);
    g_free(devmode);
}

gboolean devmode_is_on(const DevMode *devmode, const char *uri, gboolean local) {
    char *host = devmode_host_of(uri);
    if (host == NULL) return FALSE;
    gboolean on = local && devmode_is_local_host(host);
    if (devmode != NULL) {
        const gboolean *chosen = g_hash_table_lookup(devmode->sites, host);
        if (chosen != NULL) on = *chosen;
    }
    g_free(host);
    return on;
}

void devmode_set(DevMode *devmode, const char *uri, gboolean on, gboolean local) {
    if (devmode == NULL) return;
    char *host = devmode_host_of(uri);
    if (host == NULL) return;
    gboolean by_itself = local && devmode_is_local_host(host);
    if (on == by_itself) {
        g_hash_table_remove(devmode->sites, host);
    } else {
        gboolean *stored = g_new(gboolean, 1);
        *stored = on;
        g_hash_table_replace(devmode->sites, host, stored);
        host = NULL; // owned by the hash table now
    }
    g_free(host);
}

gboolean devmode_toggle(DevMode *devmode, const char *uri, gboolean local) {
    gboolean next = !devmode_is_on(devmode, uri, local);
    devmode_set(devmode, uri, next, local);
    return next;
}
