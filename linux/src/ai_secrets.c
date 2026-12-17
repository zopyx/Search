#include "ai_secrets.h"

#include "ai.h"

#include <libsecret/secret.h>
#include <string.h>

struct AiSecrets {
    SecretSchema *schema;
};

AiSecrets *ai_secrets_new(void) {
    AiSecrets *s = g_new0(AiSecrets, 1);
    s->schema = secret_schema_new("app.searchbrowser.SearchLinux.AI", SECRET_SCHEMA_NONE,
                                  "endpoint", SECRET_SCHEMA_ATTRIBUTE_STRING,
                                  "account", SECRET_SCHEMA_ATTRIBUTE_STRING, NULL);
    return s;
}

void ai_secrets_free(AiSecrets *secrets) {
    if (secrets == NULL) return;
    if (secrets->schema) secret_schema_unref(secrets->schema);
    g_free(secrets);
}

static char *endpoint_key(const char *endpoint) {
    char *id = ai_endpoint_id(endpoint);
    if (id != NULL) return id;
    return g_strdup(endpoint ? endpoint : "");
}

static GHashTable *attrs_for(const char *id) {
    GHashTable *attrs = g_hash_table_new(g_str_hash, g_str_equal);
    g_hash_table_insert(attrs, (gpointer) "endpoint", (gpointer)id);
    g_hash_table_insert(attrs, (gpointer) "account", (gpointer) "ai");
    return attrs;
}

gboolean ai_secrets_store(AiSecrets *secrets, const char *endpoint, const char *key) {
    if (secrets == NULL || key == NULL) return FALSE;
    char *id = endpoint_key(endpoint);
    char *trimmed = g_strstrip(g_strdup(key));
    gboolean ok = FALSE;
    if (trimmed[0] != '\0' && id[0] != '\0') {
        GHashTable *attrs = attrs_for(id);
        GError *error = NULL;
        ok = secret_password_storev_sync(secrets->schema, attrs, SECRET_COLLECTION_DEFAULT,
                                         "Search: AI endpoint API key", trimmed, NULL, &error);
        if (!ok && error != NULL) {
            // Never include the key in the message or a log line.
            g_warning("search: could not save the AI key to the system keyring: %s", error->message);
            g_error_free(error);
        }
        g_hash_table_unref(attrs);
    }
    if (trimmed) {
        memset(trimmed, 0, strlen(trimmed));
        g_free(trimmed);
    }
    g_free(id);
    return ok;
}

char *ai_secrets_lookup(AiSecrets *secrets, const char *endpoint) {
    if (secrets == NULL) return NULL;
    char *id = endpoint_key(endpoint);
    if (id[0] == '\0') {
        g_free(id);
        return NULL;
    }
    GHashTable *attrs = attrs_for(id);
    GError *error = NULL;
    char *password = secret_password_lookupv_sync(secrets->schema, attrs, NULL, &error);
    if (error != NULL) {
        g_warning("search: could not read the AI key from the system keyring: %s", error->message);
        g_error_free(error);
    }
    g_hash_table_unref(attrs);
    g_free(id);
    if (password == NULL || password[0] == '\0') {
        if (password) secret_password_free(password);
        return NULL;
    }
    return password;
}

void ai_secrets_key_free(char *key) {
    if (key != NULL) secret_password_free(key);
}

gboolean ai_secrets_has(AiSecrets *secrets, const char *endpoint) {
    char *key = ai_secrets_lookup(secrets, endpoint);
    if (key == NULL) return FALSE;
    secret_password_free(key);
    return TRUE;
}

gboolean ai_secrets_clear(AiSecrets *secrets, const char *endpoint) {
    if (secrets == NULL) return FALSE;
    char *id = endpoint_key(endpoint);
    if (id[0] == '\0') {
        g_free(id);
        return FALSE;
    }
    GHashTable *attrs = attrs_for(id);
    GError *error = NULL;
    gboolean ok = secret_password_clearv_sync(secrets->schema, attrs, NULL, &error);
    if (error != NULL) {
        g_warning("search: could not remove the AI key from the system keyring: %s", error->message);
        g_error_free(error);
    }
    g_hash_table_unref(attrs);
    g_free(id);
    return ok;
}
