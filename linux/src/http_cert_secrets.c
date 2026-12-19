// Persistent TLS client-certificate choices in the desktop keyring through
// libsecret.
//
// Personal profile: schema app.searchbrowser.SearchLinux.HTTPCert; other
// profiles: app.searchbrowser.SearchLinux.HTTPCert.Profile.<id>. One item per
// site, with the site as the attribute and base64("path\nlabel") as the
// secret. Private keys stay in the chosen file; only the file reference and
// its display label are kept.
#include "http_cert.h"

#include <libsecret/secret.h>
#include <string.h>

typedef struct {
    SecretSchema *schema;
    char *schema_name;
} LibSecretBackend;

static GPtrArray *new_entry_array(void) {
    return g_ptr_array_new_with_free_func((GDestroyNotify)http_cert_entry_free);
}

static gboolean libsecret_save(gpointer backend, const HttpCertEntry *entry) {
    LibSecretBackend *ls = backend;
    if (ls == NULL || ls->schema == NULL || entry == NULL || entry->site == NULL ||
        entry->site[0] == '\0' || entry->path == NULL)
        return FALSE;
    char *payload = http_cert_payload_encode(entry->path, entry->label);
    if (payload == NULL) return FALSE;

    GHashTable *clear_attrs = g_hash_table_new(g_str_hash, g_str_equal);
    g_hash_table_insert(clear_attrs, (gpointer) "site", (gpointer)entry->site);
    GError *error = NULL;
    secret_password_clearv_sync(ls->schema, clear_attrs, NULL, &error);
    if (error != NULL) {
        g_warning("search: could not replace HTTP certificate choice: %s", error->message);
        g_clear_error(&error);
    }
    g_hash_table_unref(clear_attrs);

    GHashTable *attrs = g_hash_table_new(g_str_hash, g_str_equal);
    g_hash_table_insert(attrs, (gpointer) "site", (gpointer)entry->site);
    char *label = g_strdup_printf("Search: client certificate for %s", entry->site);
    gboolean ok = secret_password_storev_sync(ls->schema, attrs, SECRET_COLLECTION_DEFAULT,
                                              label, payload, NULL, &error);
    if (!ok && error != NULL) {
        g_warning("search: could not save HTTP certificate choice: %s", error->message);
        g_clear_error(&error);
    }
    g_free(label);
    g_hash_table_unref(attrs);
    g_free(payload);
    return ok;
}

static gboolean entry_from_item(SecretRetrievable *item, HttpCertEntry **out) {
    GHashTable *attrs = secret_retrievable_get_attributes(item);
    const char *site = attrs ? g_hash_table_lookup(attrs, "site") : NULL;
    SecretValue *value = secret_retrievable_retrieve_secret_sync(item, NULL, NULL);
    const char *text = value ? secret_value_get_text(value) : NULL;
    char *path = NULL;
    char *label = NULL;
    gboolean ok = site != NULL && text != NULL &&
                  http_cert_payload_decode(text, &path, &label);
    if (ok) {
        HttpCertEntry *entry = http_cert_entry_new(site, path, label);
        if (entry != NULL) *out = entry;
        else ok = FALSE;
    } else if (text != NULL) {
        g_warning("search: ignoring malformed HTTP certificate choice");
    }
    g_free(path);
    g_free(label);
    if (value) secret_value_unref(value);
    if (attrs) g_hash_table_unref(attrs);
    return ok;
}

static gboolean libsecret_load(gpointer backend, const char *site, char **path, char **label) {
    LibSecretBackend *ls = backend;
    if (ls == NULL || ls->schema == NULL || site == NULL || site[0] == '\0') return FALSE;
    GHashTable *attrs = g_hash_table_new(g_str_hash, g_str_equal);
    g_hash_table_insert(attrs, (gpointer) "site", (gpointer)site);
    GError *error = NULL;
    GList *found = secret_password_searchv_sync(ls->schema, attrs,
                                                SECRET_SEARCH_ALL | SECRET_SEARCH_LOAD_SECRETS,
                                                NULL, &error);
    if (error != NULL) {
        g_warning("search: could not read HTTP certificate choices: %s", error->message);
        g_clear_error(&error);
    }
    gboolean ok = FALSE;
    for (GList *l = found; l != NULL && !ok; l = l->next) {
        SecretRetrievable *item = l->data;
        HttpCertEntry *entry = NULL;
        if (entry_from_item(item, &entry)) {
            if (path) *path = g_strdup(entry->path);
            if (label) *label = g_strdup(entry->label);
            http_cert_entry_free(entry);
            ok = TRUE;
        }
        g_object_unref(item);
    }
    g_list_free(found);
    g_hash_table_unref(attrs);
    return ok;
}

static gint entry_compare(gconstpointer pa, gconstpointer pb) {
    const HttpCertEntry *a = *(HttpCertEntry *const *)pa;
    const HttpCertEntry *b = *(HttpCertEntry *const *)pb;
    int c = g_ascii_strcasecmp(a->site ? a->site : "", b->site ? b->site : "");
    if (c != 0) return c;
    c = g_ascii_strcasecmp(a->label ? a->label : "", b->label ? b->label : "");
    if (c != 0) return c;
    return g_ascii_strcasecmp(a->path ? a->path : "", b->path ? b->path : "");
}

static GPtrArray *libsecret_list(gpointer backend) {
    LibSecretBackend *ls = backend;
    GPtrArray *out = new_entry_array();
    if (ls == NULL || ls->schema == NULL) return out;
    GHashTable *attrs = g_hash_table_new(g_str_hash, g_str_equal);
    GError *error = NULL;
    GList *found = secret_password_searchv_sync(ls->schema, attrs,
                                                SECRET_SEARCH_ALL | SECRET_SEARCH_LOAD_SECRETS,
                                                NULL, &error);
    if (error != NULL) {
        g_warning("search: could not read HTTP certificate choices: %s", error->message);
        g_clear_error(&error);
    }
    for (GList *l = found; l != NULL; l = l->next) {
        SecretRetrievable *item = l->data;
        HttpCertEntry *entry = NULL;
        if (entry_from_item(item, &entry)) g_ptr_array_add(out, entry);
        g_object_unref(item);
    }
    g_list_free(found);
    g_hash_table_unref(attrs);
    g_ptr_array_sort(out, entry_compare);
    return out;
}

static gboolean libsecret_remove(gpointer backend, const char *site) {
    LibSecretBackend *ls = backend;
    if (ls == NULL || ls->schema == NULL || site == NULL) return FALSE;
    GHashTable *attrs = g_hash_table_new(g_str_hash, g_str_equal);
    g_hash_table_insert(attrs, (gpointer) "site", (gpointer)site);
    GError *error = NULL;
    gboolean ok = secret_password_clearv_sync(ls->schema, attrs, NULL, &error);
    if (error != NULL) {
        g_warning("search: could not remove HTTP certificate choice: %s", error->message);
        g_clear_error(&error);
    }
    g_hash_table_unref(attrs);
    return ok;
}

static void libsecret_free(gpointer backend) {
    LibSecretBackend *ls = backend;
    if (ls == NULL) return;
    if (ls->schema != NULL) secret_schema_unref(ls->schema);
    g_free(ls->schema_name);
    g_free(ls);
}

HttpCertVault *http_cert_vault_new_libsecret(const char *profile_id) {
    LibSecretBackend *ls = g_new0(LibSecretBackend, 1);
    char *name;
    if (profile_id == NULL || profile_id[0] == '\0' || strcmp(profile_id, "personal") == 0)
        name = g_strdup("app.searchbrowser.SearchLinux.HTTPCert");
    else
        name = g_strdup_printf("app.searchbrowser.SearchLinux.HTTPCert.Profile.%s", profile_id);
    ls->schema = secret_schema_new(name, SECRET_SCHEMA_NONE,
                                   "site", SECRET_SCHEMA_ATTRIBUTE_STRING, NULL);
    ls->schema_name = name;
    static const HttpCertVaultOps ops = {
        .save = libsecret_save,
        .load = libsecret_load,
        .list = libsecret_list,
        .remove = libsecret_remove,
        .free_backend = libsecret_free,
    };
    return http_cert_vault_new(&ops, ls);
}
