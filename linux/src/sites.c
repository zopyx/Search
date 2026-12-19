#include "sites.h"

#include <glib/gstdio.h>
#include <string.h>

struct Sites {
    char *path;
    GPtrArray *entries; // SiteEntry*
};

static void entry_free(gpointer data) {
    SiteEntry *e = data;
    if (e == NULL) return;
    g_free(e->host);
    g_free(e);
}

static SiteEntry *site_entry_new(const char *host) {
    SiteEntry *e = g_new0(SiteEntry, 1);
    e->host = g_strdup(host);
    for (guint i = 0; i < SITE_PERMISSION_COUNT; i++) e->permissions[i] = SITE_DECISION_ASK;
    e->adblock = TRUE;
    e->darken = FALSE;
    return e;
}

static void entry_clear(SiteEntry *e) {
    for (guint i = 0; i < SITE_PERMISSION_COUNT; i++) e->permissions[i] = SITE_DECISION_ASK;
    e->has_adblock = FALSE;
    e->adblock = TRUE;
    e->has_darken = FALSE;
    e->darken = FALSE;
    e->has_reach_local = FALSE;
    e->reach_local = FALSE;
}

static gboolean entry_empty(const SiteEntry *e) {
    if (e->has_adblock || e->has_darken || e->has_reach_local) return FALSE;
    for (guint i = 0; i < SITE_PERMISSION_COUNT; i++) {
        if (e->permissions[i] != SITE_DECISION_ASK) return FALSE;
    }
    return TRUE;
}

static SiteEntry *entry_find(const Sites *sites, const char *host, gboolean create) {
    if (sites == NULL || host == NULL || host[0] == '\0') return NULL;
    for (guint i = 0; i < sites->entries->len; i++) {
        SiteEntry *e = g_ptr_array_index(sites->entries, i);
        if (strcmp(e->host, host) == 0) return e;
    }
    if (!create) return NULL;
    SiteEntry *e = site_entry_new(host);
    g_ptr_array_add(sites->entries, e);
    return e;
}

static void save(Sites *sites) {
    GKeyFile *file = g_key_file_new();
    g_key_file_set_integer(file, "sites", "count", (gint)sites->entries->len);
    for (guint i = 0; i < sites->entries->len; i++) {
        SiteEntry *e = g_ptr_array_index(sites->entries, i);
        char *group = g_strdup_printf("site%u", i);
        g_key_file_set_string(file, group, "host", e->host);
        for (guint p = 0; p < SITE_PERMISSION_COUNT; p++) {
            if (e->permissions[p] == SITE_DECISION_ASK) continue;
            g_key_file_set_string(file, group, sites_permission_name((SitePermission)p),
                                  sites_decision_name(e->permissions[p]));
        }
        if (e->has_adblock) g_key_file_set_boolean(file, group, "adblock", e->adblock);
        if (e->has_darken) g_key_file_set_boolean(file, group, "darken", e->darken);
        if (e->has_reach_local) g_key_file_set_boolean(file, group, "reach-local", e->reach_local);
        g_free(group);
    }
    char *data = g_key_file_to_data(file, NULL, NULL);
    char *dir = g_path_get_dirname(sites->path);
    g_mkdir_with_parents(dir, 0700);
    g_free(dir);
    GError *error = NULL;
    if (!g_file_set_contents(sites->path, data, -1, &error)) {
        g_warning("search: could not save site settings to %s: %s", sites->path, error->message);
        g_error_free(error);
    } else {
        g_chmod(sites->path, 0600);
    }
    g_free(data);
    g_key_file_free(file);
}

const char *sites_permission_name(SitePermission permission) {
    switch (permission) {
    case SITE_PERMISSION_MEDIA: return "media";
    case SITE_PERMISSION_NOTIFICATION: return "notifications";
    case SITE_PERMISSION_COUNT: break;
    }
    return "media";
}

gboolean sites_permission_from_name(const char *name, SitePermission *out) {
    for (guint i = 0; i < SITE_PERMISSION_COUNT; i++) {
        if (g_strcmp0(name, sites_permission_name((SitePermission)i)) == 0) {
            if (out) *out = (SitePermission)i;
            return TRUE;
        }
    }
    return FALSE;
}

const char *sites_decision_name(SiteDecision decision) {
    switch (decision) {
    case SITE_DECISION_ALLOW: return "allow";
    case SITE_DECISION_DENY: return "deny";
    case SITE_DECISION_ASK: break;
    }
    return "ask";
}

SiteDecision sites_decision_from_name(const char *name) {
    if (g_strcmp0(name, "allow") == 0) return SITE_DECISION_ALLOW;
    if (g_strcmp0(name, "deny") == 0) return SITE_DECISION_DENY;
    return SITE_DECISION_ASK;
}

Sites *sites_open(const char *path) {
    Sites *sites = g_new0(Sites, 1);
    sites->path = g_strdup(path);
    sites->entries = g_ptr_array_new_with_free_func(entry_free);

    GKeyFile *file = g_key_file_new();
    GError *error = NULL;
    if (g_key_file_load_from_file(file, path, G_KEY_FILE_NONE, &error)) {
        gint count = g_key_file_get_integer(file, "sites", "count", NULL);
        for (gint i = 0; i < count; i++) {
            char *group = g_strdup_printf("site%d", i);
            char *host = g_key_file_get_string(file, group, "host", NULL);
            if (host != NULL && host[0] != '\0') {
                SiteEntry *e = entry_find(sites, host, TRUE);
                for (guint p = 0; p < SITE_PERMISSION_COUNT; p++) {
                    char *value = g_key_file_get_string(file, group,
                                                        sites_permission_name((SitePermission)p),
                                                        NULL);
                    if (value != NULL) {
                        e->permissions[p] = sites_decision_from_name(value);
                        g_free(value);
                    }
                }
                GError *e2 = NULL;
                gboolean adblock = g_key_file_get_boolean(file, group, "adblock", &e2);
                if (e2 == NULL) {
                    e->has_adblock = TRUE;
                    e->adblock = adblock;
                } else {
                    g_error_free(e2);
                }
                GError *e3 = NULL;
                gboolean darken = g_key_file_get_boolean(file, group, "darken", &e3);
                if (e3 == NULL) {
                    e->has_darken = TRUE;
                    e->darken = darken;
                } else {
                    g_error_free(e3);
                }
                GError *e4 = NULL;
                gboolean reach_local = g_key_file_get_boolean(file, group, "reach-local", &e4);
                if (e4 == NULL) {
                    e->has_reach_local = TRUE;
                    e->reach_local = reach_local;
                } else {
                    g_error_free(e4);
                }
                if (entry_empty(e)) {
                    g_ptr_array_remove(sites->entries, e);
                }
            }
            g_free(host);
            g_free(group);
        }
    }
    if (error) g_error_free(error);
    g_key_file_free(file);
    return sites;
}

void sites_free(Sites *sites) {
    if (sites == NULL) return;
    g_ptr_array_unref(sites->entries);
    g_free(sites->path);
    g_free(sites);
}

SiteDecision sites_permission(const Sites *sites, const char *host, SitePermission permission) {
    if ((guint)permission >= SITE_PERMISSION_COUNT) return SITE_DECISION_ASK;
    SiteEntry *e = entry_find(sites, host, FALSE);
    if (e == NULL) return SITE_DECISION_ASK;
    return e->permissions[permission];
}

void sites_set_permission(Sites *sites, const char *host, SitePermission permission,
                          SiteDecision decision) {
    if (sites == NULL || host == NULL || host[0] == '\0' ||
        (guint)permission >= SITE_PERMISSION_COUNT)
        return;
    SiteEntry *e = entry_find(sites, host, TRUE);
    if (decision == SITE_DECISION_ASK) {
        e->permissions[permission] = SITE_DECISION_ASK;
        if (entry_empty(e)) {
            g_ptr_array_remove(sites->entries, e);
        }
    } else {
        e->permissions[permission] = decision;
    }
    save(sites);
}

void sites_reset_permissions(Sites *sites, const char *host) {
    if (sites == NULL || host == NULL || host[0] == '\0') return;
    SiteEntry *e = entry_find(sites, host, FALSE);
    if (e == NULL) return;
    for (guint i = 0; i < SITE_PERMISSION_COUNT; i++) e->permissions[i] = SITE_DECISION_ASK;
    if (entry_empty(e)) g_ptr_array_remove(sites->entries, e);
    save(sites);
}

gboolean sites_adblock(const Sites *sites, const char *host, gboolean global_on) {
    if (sites == NULL || host == NULL || host[0] == '\0') return global_on;
    SiteEntry *e = entry_find(sites, host, FALSE);
    if (e == NULL || !e->has_adblock) return global_on;
    return e->adblock;
}

void sites_set_adblock(Sites *sites, const char *host, gboolean enabled) {
    if (sites == NULL || host == NULL || host[0] == '\0') return;
    SiteEntry *e = entry_find(sites, host, TRUE);
    e->has_adblock = TRUE;
    e->adblock = enabled;
    save(sites);
}

void sites_reset_adblock(Sites *sites, const char *host) {
    if (sites == NULL || host == NULL || host[0] == '\0') return;
    SiteEntry *e = entry_find(sites, host, FALSE);
    if (e == NULL) return;
    e->has_adblock = FALSE;
    e->adblock = TRUE;
    if (entry_empty(e)) g_ptr_array_remove(sites->entries, e);
    save(sites);
}

gboolean sites_darken(const Sites *sites, const char *host, gboolean global_on) {
    if (sites == NULL || host == NULL || host[0] == '\0') return global_on;
    SiteEntry *e = entry_find(sites, host, FALSE);
    if (e == NULL || !e->has_darken) return global_on;
    return e->darken;
}

void sites_set_darken(Sites *sites, const char *host, gboolean enabled) {
    if (sites == NULL || host == NULL || host[0] == '\0') return;
    SiteEntry *e = entry_find(sites, host, TRUE);
    e->has_darken = TRUE;
    e->darken = enabled;
    save(sites);
}

void sites_reset_darken(Sites *sites, const char *host) {
    if (sites == NULL || host == NULL || host[0] == '\0') return;
    SiteEntry *e = entry_find(sites, host, FALSE);
    if (e == NULL) return;
    e->has_darken = FALSE;
    e->darken = FALSE;
    if (entry_empty(e)) g_ptr_array_remove(sites->entries, e);
    save(sites);
}

gboolean sites_darken_overridden(const Sites *sites, const char *host, gboolean *enabled) {
    if (sites == NULL || host == NULL || host[0] == '\0') return FALSE;
    SiteEntry *e = entry_find(sites, host, FALSE);
    if (e == NULL || !e->has_darken) return FALSE;
    if (enabled) *enabled = e->darken;
    return TRUE;
}

gboolean sites_adblock_overridden(const Sites *sites, const char *host, gboolean *enabled) {
    if (sites == NULL || host == NULL || host[0] == '\0') return FALSE;
    SiteEntry *e = entry_find(sites, host, FALSE);
    if (e == NULL || !e->has_adblock) return FALSE;
    if (enabled) *enabled = e->adblock;
    return TRUE;
}

gboolean sites_reach_local(const Sites *sites, const char *host) {
    if (sites == NULL || host == NULL || host[0] == '\0') return FALSE;
    SiteEntry *e = entry_find(sites, host, FALSE);
    return e != NULL && e->has_reach_local && e->reach_local;
}

void sites_set_reach_local(Sites *sites, const char *host, gboolean enabled) {
    if (sites == NULL || host == NULL || host[0] == '\0') return;
    SiteEntry *e = entry_find(sites, host, FALSE);
    if (enabled) {
        if (e == NULL) e = entry_find(sites, host, TRUE);
        e->has_reach_local = TRUE;
        e->reach_local = TRUE;
    } else {
        if (e == NULL) return;
        e->has_reach_local = FALSE;
        e->reach_local = FALSE;
        if (entry_empty(e)) g_ptr_array_remove(sites->entries, e);
    }
    save(sites);
}

void sites_reset_host(Sites *sites, const char *host) {
    if (sites == NULL || host == NULL || host[0] == '\0') return;
    SiteEntry *e = entry_find(sites, host, FALSE);
    if (e == NULL) return;
    entry_clear(e);
    g_ptr_array_remove(sites->entries, e);
    save(sites);
}

gboolean sites_has_exceptions(const Sites *sites, const char *host) {
    return entry_find(sites, host, FALSE) != NULL;
}

static gint entry_compare(gconstpointer a, gconstpointer b) {
    const SiteEntry *ea = *(SiteEntry *const *)a;
    const SiteEntry *eb = *(SiteEntry *const *)b;
    return g_ascii_strcasecmp(ea->host, eb->host);
}

GPtrArray *sites_entries(const Sites *sites) {
    GPtrArray *out = g_ptr_array_new_with_free_func(entry_free);
    if (sites == NULL) return out;
    for (guint i = 0; i < sites->entries->len; i++) {
        SiteEntry *src = g_ptr_array_index(sites->entries, i);
        SiteEntry *copy = site_entry_new(src->host);
        for (guint p = 0; p < SITE_PERMISSION_COUNT; p++) copy->permissions[p] = src->permissions[p];
        copy->has_adblock = src->has_adblock;
        copy->adblock = src->adblock;
        copy->has_darken = src->has_darken;
        copy->darken = src->darken;
        copy->has_reach_local = src->has_reach_local;
        copy->reach_local = src->reach_local;
        g_ptr_array_add(out, copy);
    }
    g_ptr_array_sort(out, entry_compare);
    return out;
}

void sites_entries_free(GPtrArray *entries) {
    if (entries != NULL) g_ptr_array_unref(entries);
}
