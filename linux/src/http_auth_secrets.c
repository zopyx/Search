// HTTP auth credentials in the desktop keyring through libsecret.
//
// Personal profile: schema app.searchbrowser.SearchLinux.HTTPAuth; other
// profiles: app.searchbrowser.SearchLinux.HTTPAuth.Profile.<id>. A sign-in is
// one item per (origin, realm), with the username as an attribute and the
// password as the secret. Proxy sign-ins use origin "proxy://host:port" so
// they never collide with a site on the same machine.
#include "http_auth.h"

#include <libsecret/secret.h>
#include <string.h>

typedef struct {
    SecretSchema *schema;
} LibSecretBackend;

static const char *realm_attribute(const char *realm) {
    return realm != NULL && realm[0] != '\0' ? realm : "-";
}

static gboolean libsecret_save(gpointer backend, const char *origin, const char *realm,
                               const char *username, const char *password) {
    LibSecretBackend *ls = backend;
    if (ls == NULL || ls->schema == NULL || origin == NULL || origin[0] == '\0' || password == NULL)
        return FALSE;
    const char *realm_attr = realm_attribute(realm);
    const char *user = username ? username : "";
    GError *error = NULL;
    GHashTable *clear_attrs = g_hash_table_new(g_str_hash, g_str_equal);
    g_hash_table_insert(clear_attrs, (gpointer) "origin", (gpointer) origin);
    g_hash_table_insert(clear_attrs, (gpointer) "realm", (gpointer) realm_attr);
    secret_password_clearv_sync(ls->schema, clear_attrs, NULL, &error);
    if (error != NULL) {
        g_warning("search: could not replace HTTP sign-in: %s", error->message);
        g_clear_error(&error);
    }
    g_hash_table_unref(clear_attrs);

    GHashTable *attrs = g_hash_table_new(g_str_hash, g_str_equal);
    g_hash_table_insert(attrs, (gpointer) "origin", (gpointer) origin);
    g_hash_table_insert(attrs, (gpointer) "realm", (gpointer) realm_attr);
    g_hash_table_insert(attrs, (gpointer) "username", (gpointer) user);
    char *label = g_strdup_printf("Search: HTTP sign-in for %s", origin);
    gboolean ok = secret_password_storev_sync(ls->schema, attrs, SECRET_COLLECTION_DEFAULT,
                                              label, password, NULL, &error);
    if (!ok && error != NULL) {
        g_warning("search: could not save HTTP sign-in: %s", error->message);
        g_clear_error(&error);
    }
    g_free(label);
    g_hash_table_unref(attrs);
    return ok;
}

static gboolean libsecret_load(gpointer backend, const char *origin, const char *realm,
                               char **username, char **password) {
    LibSecretBackend *ls = backend;
    if (ls == NULL || ls->schema == NULL || origin == NULL || origin[0] == '\0') return FALSE;
    GHashTable *attrs = g_hash_table_new(g_str_hash, g_str_equal);
    g_hash_table_insert(attrs, (gpointer) "origin", (gpointer) origin);
    g_hash_table_insert(attrs, (gpointer) "realm", (gpointer) realm_attribute(realm));
    GError *error = NULL;
    GList *found = secret_password_searchv_sync(ls->schema, attrs,
                                                SECRET_SEARCH_ALL | SECRET_SEARCH_LOAD_SECRETS,
                                                NULL, &error);
    if (error != NULL) {
        g_warning("search: could not read HTTP sign-ins: %s", error->message);
        g_clear_error(&error);
    }
    gboolean ok = FALSE;
    for (GList *l = found; l != NULL && !ok; l = l->next) {
        SecretRetrievable *item = l->data;
        GHashTable *item_attrs = secret_retrievable_get_attributes(item);
        const char *item_user = item_attrs ? g_hash_table_lookup(item_attrs, "username") : NULL;
        SecretValue *value = secret_retrievable_retrieve_secret_sync(item, NULL, NULL);
        const char *text = value ? secret_value_get_text(value) : NULL;
        if (text != NULL) {
            if (username) *username = g_strdup(item_user ? item_user : "");
            if (password) *password = g_strdup(text);
            ok = TRUE;
        }
        if (value) secret_value_unref(value);
        if (item_attrs) g_hash_table_unref(item_attrs);
        g_object_unref(item);
    }
    g_list_free(found);
    g_hash_table_unref(attrs);
    return ok;
}

static gboolean libsecret_remove(gpointer backend, const char *origin, const char *realm) {
    LibSecretBackend *ls = backend;
    if (ls == NULL || ls->schema == NULL || origin == NULL) return FALSE;
    GHashTable *attrs = g_hash_table_new(g_str_hash, g_str_equal);
    g_hash_table_insert(attrs, (gpointer) "origin", (gpointer) origin);
    g_hash_table_insert(attrs, (gpointer) "realm", (gpointer) realm_attribute(realm));
    GError *error = NULL;
    gboolean ok = secret_password_clearv_sync(ls->schema, attrs, NULL, &error);
    if (error != NULL) {
        g_warning("search: could not remove HTTP sign-in: %s", error->message);
        g_clear_error(&error);
    }
    g_hash_table_unref(attrs);
    return ok;
}

static void libsecret_free(gpointer backend) {
    LibSecretBackend *ls = backend;
    if (ls == NULL) return;
    if (ls->schema) secret_schema_unref(ls->schema);
    g_free(ls);
}

HttpAuthVault *http_auth_vault_new_libsecret(const char *profile_id) {
    LibSecretBackend *ls = g_new0(LibSecretBackend, 1);
    char *name;
    if (profile_id == NULL || profile_id[0] == '\0' || strcmp(profile_id, "personal") == 0)
        name = g_strdup("app.searchbrowser.SearchLinux.HTTPAuth");
    else
        name = g_strdup_printf("app.searchbrowser.SearchLinux.HTTPAuth.Profile.%s", profile_id);
    ls->schema = secret_schema_new(name, SECRET_SCHEMA_NONE,
                                   "origin", SECRET_SCHEMA_ATTRIBUTE_STRING,
                                   "realm", SECRET_SCHEMA_ATTRIBUTE_STRING,
                                   "username", SECRET_SCHEMA_ATTRIBUTE_STRING, NULL);
    g_free(name);
    static const HttpAuthVaultOps ops = {
        .save = libsecret_save,
        .load = libsecret_load,
        .remove = libsecret_remove,
        .free_backend = libsecret_free,
    };
    return http_auth_vault_new(&ops, ls);
}
