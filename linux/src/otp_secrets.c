#include "otp_secrets.h"

#include <libsecret/secret.h>
#include <string.h>

struct OtpSecrets {
    SecretSchema *schema;
    char *schema_name;
};

OtpSecrets *otp_secrets_new(void) {
    return otp_secrets_new_for_profile(NULL);
}

OtpSecrets *otp_secrets_new_for_profile(const char *profile_id) {
    OtpSecrets *s = g_new0(OtpSecrets, 1);
    char *name;
    if (profile_id == NULL || profile_id[0] == '\0' || strcmp(profile_id, "personal") == 0) {
        name = g_strdup("app.searchbrowser.SearchLinux.TOTP");
    } else {
        name = g_strdup_printf("app.searchbrowser.SearchLinux.TOTP.Profile.%s", profile_id);
    }
    s->schema = secret_schema_new(name, SECRET_SCHEMA_NONE,
                                  "id", SECRET_SCHEMA_ATTRIBUTE_STRING, NULL);
    s->schema_name = name; // libsecret keeps the pointer; freed after the schema
    return s;
}

void otp_secrets_free(OtpSecrets *secrets) {
    if (secrets == NULL) return;
    if (secrets->schema) secret_schema_unref(secrets->schema);
    g_free(secrets->schema_name);
    g_free(secrets);
}

static gboolean save_item(OtpSecrets *secrets, const char *id, const char *payload) {
    if (secrets == NULL || secrets->schema == NULL || id == NULL || id[0] == '\0' || payload == NULL)
        return FALSE;
    GHashTable *attrs = g_hash_table_new(g_str_hash, g_str_equal);
    g_hash_table_insert(attrs, (gpointer) "id", (gpointer)id);
    // The keyring label stays generic: labels are plain metadata.
    GError *error = NULL;
    gboolean ok = secret_password_storev_sync(secrets->schema, attrs, SECRET_COLLECTION_DEFAULT,
                                              "Search: Authenticator code", payload, NULL, &error);
    if (!ok && error) {
        g_warning("search: could not save the authenticator code: %s", error->message);
        g_error_free(error);
    }
    g_hash_table_unref(attrs);
    return ok;
}

gboolean otp_secrets_save(OtpSecrets *secrets, OtpEntry *entry) {
    if (secrets == NULL || entry == NULL) return FALSE;
    if (entry->id == NULL || entry->id[0] == '\0') {
        g_free(entry->id);
        entry->id = g_uuid_string_random();
    }
    char *store = otp_entry_to_store(entry);
    if (store == NULL) return FALSE;
    char *payload = g_base64_encode((const guchar *)store, strlen(store));
    g_free(store);
    gboolean ok = save_item(secrets, entry->id, payload);
    g_free(payload);
    return ok;
}

static void append_found(GPtrArray *out, GList *found) {
    for (GList *l = found; l != NULL; l = l->next) {
        SecretRetrievable *item = l->data;
        GHashTable *attrs = secret_retrievable_get_attributes(item);
        const char *item_id = attrs ? g_hash_table_lookup(attrs, "id") : NULL;
        SecretValue *value = secret_retrievable_retrieve_secret_sync(item, NULL, NULL);
        const char *text = value ? secret_value_get_text(value) : NULL;
        if (text != NULL && text[0]) {
            gsize decoded_len = 0;
            guchar *decoded = g_base64_decode(text, &decoded_len);
            char *store = decoded != NULL ? g_strndup((const char *)decoded, decoded_len) : NULL;
            if (decoded != NULL && decoded_len > 0) memset(decoded, 0, decoded_len);
            g_free(decoded);
            OtpEntry *entry = store != NULL ? otp_entry_from_store(store) : NULL;
            if (entry != NULL) {
                if ((entry->id == NULL || entry->id[0] == '\0') && item_id != NULL) {
                    g_free(entry->id);
                    entry->id = g_strdup(item_id);
                }
                g_ptr_array_add(out, entry);
            }
            g_free(store);
        }
        if (value) secret_value_unref(value);
        if (attrs) g_hash_table_unref(attrs);
        g_object_unref(item);
    }
}

static int entry_compare(gconstpointer pa, gconstpointer pb) {
    const OtpEntry *a = *(OtpEntry *const *)pa;
    const OtpEntry *b = *(OtpEntry *const *)pb;
    int c = g_ascii_strcasecmp(a->issuer ? a->issuer : "", b->issuer ? b->issuer : "");
    if (c != 0) return c;
    return g_ascii_strcasecmp(a->account ? a->account : "", b->account ? b->account : "");
}

GPtrArray *otp_secrets_list(OtpSecrets *secrets) {
    GPtrArray *out = g_ptr_array_new_with_free_func((GDestroyNotify)otp_entry_free);
    if (secrets == NULL || secrets->schema == NULL) return out;
    GHashTable *attrs = g_hash_table_new(g_str_hash, g_str_equal);
    GError *error = NULL;
    GList *found = secret_password_searchv_sync(secrets->schema, attrs,
                                                SECRET_SEARCH_ALL | SECRET_SEARCH_LOAD_SECRETS,
                                                NULL, &error);
    if (error) {
        g_warning("search: could not read authenticator codes: %s", error->message);
        g_error_free(error);
    }
    append_found(out, found);
    g_list_free(found);
    g_hash_table_unref(attrs);
    g_ptr_array_sort(out, entry_compare);
    return out;
}

gboolean otp_secrets_remove(OtpSecrets *secrets, const char *id) {
    if (secrets == NULL || secrets->schema == NULL || id == NULL || id[0] == '\0') return FALSE;
    GHashTable *attrs = g_hash_table_new(g_str_hash, g_str_equal);
    g_hash_table_insert(attrs, (gpointer) "id", (gpointer)id);
    GError *error = NULL;
    gboolean ok = secret_password_clearv_sync(secrets->schema, attrs, NULL, &error);
    if (!ok && error) {
        g_warning("search: could not remove the authenticator code: %s", error->message);
        g_error_free(error);
    }
    g_hash_table_unref(attrs);
    return ok;
}
