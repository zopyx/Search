#include "hides.h"

#include <glib/gstdio.h>
#include <string.h>

typedef struct {
    char *host;
    GPtrArray *selectors; // char*
} HostRules;

struct Hides {
    char *path;
    GPtrArray *hosts; // HostRules*
};

static void host_free(gpointer data) {
    HostRules *h = data;
    g_free(h->host);
    g_ptr_array_unref(h->selectors);
    g_free(h);
}

static HostRules *host_find(Hides *hides, const char *host, gboolean create) {
    for (guint i = 0; i < hides->hosts->len; i++) {
        HostRules *h = g_ptr_array_index(hides->hosts, i);
        if (strcmp(h->host, host) == 0) return h;
    }
    if (!create) return NULL;
    HostRules *h = g_new0(HostRules, 1);
    h->host = g_strdup(host);
    h->selectors = g_ptr_array_new_with_free_func(g_free);
    g_ptr_array_add(hides->hosts, h);
    return h;
}

static void save(Hides *hides) {
    GKeyFile *file = g_key_file_new();
    g_key_file_set_integer(file, "hides", "count", (gint)hides->hosts->len);
    for (guint i = 0; i < hides->hosts->len; i++) {
        HostRules *h = g_ptr_array_index(hides->hosts, i);
        char *group = g_strdup_printf("host%u", i);
        g_key_file_set_string(file, group, "host", h->host);
        const char **list = g_new0(const char *, h->selectors->len + 1);
        for (guint j = 0; j < h->selectors->len; j++) list[j] = g_ptr_array_index(h->selectors, j);
        g_key_file_set_string_list(file, group, "selectors", list, h->selectors->len);
        g_free(list);
        g_free(group);
    }
    char *data = g_key_file_to_data(file, NULL, NULL);
    char *dir = g_path_get_dirname(hides->path);
    g_mkdir_with_parents(dir, 0700);
    g_free(dir);
    GError *error = NULL;
    if (!g_file_set_contents(hides->path, data, -1, &error)) {
        g_warning("search: could not save hiderules to %s: %s", hides->path, error->message);
        g_error_free(error);
    } else {
        g_chmod(hides->path, 0600);
    }
    g_free(data);
    g_key_file_free(file);
}

Hides *hides_open(const char *path) {
    Hides *hides = g_new0(Hides, 1);
    hides->path = g_strdup(path);
    hides->hosts = g_ptr_array_new_with_free_func(host_free);

    GKeyFile *file = g_key_file_new();
    GError *error = NULL;
    if (g_key_file_load_from_file(file, path, G_KEY_FILE_NONE, &error)) {
        gint count = g_key_file_get_integer(file, "hides", "count", NULL);
        for (gint i = 0; i < count; i++) {
            char *group = g_strdup_printf("host%d", i);
            char *host = g_key_file_get_string(file, group, "host", NULL);
            gsize len = 0;
            char **selectors = g_key_file_get_string_list(file, group, "selectors", &len, NULL);
            if (host && host[0] && selectors) {
                HostRules *h = host_find(hides, host, TRUE);
                for (gsize j = 0; j < len; j++) {
                    if (selectors[j] && selectors[j][0]) g_ptr_array_add(h->selectors, g_strdup(selectors[j]));
                }
            }
            g_free(host);
            g_strfreev(selectors);
            g_free(group);
        }
    }
    if (error) g_error_free(error);
    g_key_file_free(file);
    return hides;
}

void hides_free(Hides *hides) {
    if (hides == NULL) return;
    g_ptr_array_unref(hides->hosts);
    g_free(hides->path);
    g_free(hides);
}

gboolean hides_add(Hides *hides, const char *host, const char *selector) {
    if (hides == NULL || host == NULL || host[0] == '\0' || selector == NULL || selector[0] == '\0') return FALSE;
    HostRules *h = host_find(hides, host, TRUE);
    for (guint i = 0; i < h->selectors->len; i++) {
        if (strcmp(g_ptr_array_index(h->selectors, i), selector) == 0) return FALSE;
    }
    g_ptr_array_add(h->selectors, g_strdup(selector));
    save(hides);
    return TRUE;
}

guint hides_count(Hides *hides) {
    guint total = 0;
    if (hides == NULL) return 0;
    for (guint i = 0; i < hides->hosts->len; i++) {
        HostRules *h = g_ptr_array_index(hides->hosts, i);
        total += h->selectors->len;
    }
    return total;
}

char *hides_css_for(Hides *hides, const char *host) {
    if (hides == NULL || host == NULL) return NULL;
    HostRules *h = host_find(hides, host, FALSE);
    if (h == NULL || h->selectors->len == 0) return NULL;
    GString *css = g_string_new(NULL);
    for (guint i = 0; i < h->selectors->len; i++) {
        const char *selector = g_ptr_array_index(h->selectors, i);
        g_string_append_printf(css, "%s { display: none !important; }\n", selector);
    }
    return g_string_free(css, FALSE);
}

GPtrArray *hides_list(const Hides *hides, const char *host) {
    GPtrArray *out = g_ptr_array_new_with_free_func(g_free);
    if (hides == NULL || host == NULL) return out;
    HostRules *h = host_find((Hides *)hides, host, FALSE);
    if (h == NULL) return out;
    for (guint i = 0; i < h->selectors->len; i++) {
        g_ptr_array_add(out, g_strdup(g_ptr_array_index(h->selectors, i)));
    }
    return out;
}

void hides_selectors_free(GPtrArray *selectors) {
    if (selectors != NULL) g_ptr_array_unref(selectors);
}

gboolean hides_replace(Hides *hides, const char *host, const char *old_selector,
                       const char *new_selector) {
    if (hides == NULL || host == NULL || host[0] == '\0' || old_selector == NULL ||
        old_selector[0] == '\0' || new_selector == NULL || new_selector[0] == '\0')
        return FALSE;
    HostRules *h = host_find(hides, host, FALSE);
    if (h == NULL) return FALSE;
    gint found = -1;
    for (guint i = 0; i < h->selectors->len; i++) {
        const char *sel = g_ptr_array_index(h->selectors, i);
        if (strcmp(sel, new_selector) == 0) return FALSE;
        if (strcmp(sel, old_selector) == 0) found = (gint)i;
    }
    if (found < 0) return FALSE;
    g_free(g_ptr_array_index(h->selectors, (guint)found));
    g_ptr_array_index(h->selectors, (guint)found) = g_strdup(new_selector);
    save(hides);
    return TRUE;
}

gboolean hides_remove(Hides *hides, const char *host, const char *selector) {
    if (hides == NULL || host == NULL || host[0] == '\0' || selector == NULL ||
        selector[0] == '\0')
        return FALSE;
    HostRules *h = host_find(hides, host, FALSE);
    if (h == NULL) return FALSE;
    for (guint i = 0; i < h->selectors->len; i++) {
        if (strcmp(g_ptr_array_index(h->selectors, i), selector) == 0) {
            g_ptr_array_remove_index(h->selectors, i);
            save(hides);
            return TRUE;
        }
    }
    return FALSE;
}
