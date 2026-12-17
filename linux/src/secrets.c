#include "secrets.h"

#include <libsecret/secret.h>
#include <string.h>

struct Secrets {
    SecretSchema *schema;
    char *schema_name;
};

Secrets *secrets_new(void) {
    return secrets_new_for_profile(NULL);
}

Secrets *secrets_new_for_profile(const char *profile_id) {
    Secrets *s = g_new0(Secrets, 1);
    char *name;
    if (profile_id == NULL || profile_id[0] == '\0' || strcmp(profile_id, "personal") == 0) {
        name = g_strdup("app.searchbrowser.SearchLinux.Password");
    } else {
        name = g_strdup_printf("app.searchbrowser.SearchLinux.Password.Profile.%s", profile_id);
    }
    s->schema = secret_schema_new(name, SECRET_SCHEMA_NONE,
                                  "origin", SECRET_SCHEMA_ATTRIBUTE_STRING,
                                  "username", SECRET_SCHEMA_ATTRIBUTE_STRING, NULL);
    s->schema_name = name; // owned by s, freed in secrets_free
    return s;
}

void secrets_free(Secrets *secrets) {
    if (secrets == NULL) return;
    if (secrets->schema) secret_schema_unref(secrets->schema);
    g_free(secrets->schema_name);
    g_free(secrets);
}

static void credential_free(gpointer data) {
    Credential *c = data;
    g_free(c->origin);
    g_free(c->username);
    g_free(c->password);
    g_free(c);
}

gboolean secrets_store(Secrets *secrets, const char *origin, const char *username, const char *password) {
    if (secrets == NULL || origin == NULL || origin[0] == '\0' || password == NULL) return FALSE;
    GHashTable *attrs = g_hash_table_new(g_str_hash, g_str_equal);
    g_hash_table_insert(attrs, (gpointer) "origin", (gpointer)origin);
    g_hash_table_insert(attrs, (gpointer) "username", (gpointer)(username ? username : ""));
    char *label = g_strdup_printf("Search: %s @ %s", username ? username : "", origin);
    GError *error = NULL;
    gboolean ok = secret_password_storev_sync(secrets->schema, attrs, SECRET_COLLECTION_DEFAULT, label, password,
                                              NULL, &error);
    if (!ok && error) {
        g_warning("search: could not save the password: %s", error->message);
        g_error_free(error);
    }
    g_free(label);
    g_hash_table_unref(attrs);
    return ok;
}

static void append_found(GPtrArray *out, const char *fallback_origin, GList *found) {
    for (GList *l = found; l != NULL; l = l->next) {
        SecretRetrievable *item = l->data;
        GHashTable *item_attrs = secret_retrievable_get_attributes(item);
        const char *user = item_attrs ? g_hash_table_lookup(item_attrs, "username") : NULL;
        const char *item_origin = item_attrs ? g_hash_table_lookup(item_attrs, "origin") : NULL;
        const char *origin = (item_origin && item_origin[0]) ? item_origin : fallback_origin;
        SecretValue *value = secret_retrievable_retrieve_secret_sync(item, NULL, NULL);
        const char *password = value ? secret_value_get_text(value) : NULL;
        if (password != NULL && password[0] && origin != NULL && origin[0]) {
            Credential *c = g_new0(Credential, 1);
            c->origin = g_strdup(origin);
            c->username = g_strdup(user ? user : "");
            c->password = g_strdup(password);
            g_ptr_array_add(out, c);
        }
        if (value) secret_value_unref(value);
        if (item_attrs) g_hash_table_unref(item_attrs);
        g_object_unref(item);
    }
}

GPtrArray *secrets_list(Secrets *secrets, const char *origin) {
    GPtrArray *out = g_ptr_array_new_with_free_func(credential_free);
    if (secrets == NULL || origin == NULL || origin[0] == '\0') return out;
    GHashTable *attrs = g_hash_table_new(g_str_hash, g_str_equal);
    g_hash_table_insert(attrs, (gpointer) "origin", (gpointer)origin);
    GError *error = NULL;
    GList *found = secret_password_searchv_sync(secrets->schema, attrs, SECRET_SEARCH_ALL | SECRET_SEARCH_LOAD_SECRETS,
                                                NULL, &error);
    if (error) {
        g_warning("search: could not read the password store: %s", error->message);
        g_error_free(error);
    }
    append_found(out, origin, found);
    g_list_free(found);
    g_hash_table_unref(attrs);
    return out;
}

GPtrArray *secrets_list_all(Secrets *secrets) {
    GPtrArray *out = g_ptr_array_new_with_free_func(credential_free);
    if (secrets == NULL) return out;
    GHashTable *attrs = g_hash_table_new(g_str_hash, g_str_equal);
    GError *error = NULL;
    GList *found = secret_password_searchv_sync(secrets->schema, attrs, SECRET_SEARCH_ALL | SECRET_SEARCH_LOAD_SECRETS,
                                                NULL, &error);
    if (error) {
        g_warning("search: could not read the password store: %s", error->message);
        g_error_free(error);
    }
    append_found(out, NULL, found);
    g_list_free(found);
    g_hash_table_unref(attrs);
    return out;
}

gboolean secrets_remove(Secrets *secrets, const char *origin, const char *username) {
    if (secrets == NULL || origin == NULL) return FALSE;
    GHashTable *attrs = g_hash_table_new(g_str_hash, g_str_equal);
    g_hash_table_insert(attrs, (gpointer) "origin", (gpointer)origin);
    g_hash_table_insert(attrs, (gpointer) "username", (gpointer)(username ? username : ""));
    GError *error = NULL;
    gboolean ok = secret_password_clearv_sync(secrets->schema, attrs, NULL, &error);
    if (error) {
        g_warning("search: could not remove the password: %s", error->message);
        g_error_free(error);
    }
    g_hash_table_unref(attrs);
    return ok;
}

void secrets_credentials_free(GPtrArray *credentials) {
    if (credentials) g_ptr_array_unref(credentials);
}
