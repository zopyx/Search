#include "autofill_secrets.h"

#include <libsecret/secret.h>
#include <string.h>

struct AutofillSecrets {
    SecretSchema *schema;
};

AutofillSecrets *autofill_secrets_new(void) {
    AutofillSecrets *s = g_new0(AutofillSecrets, 1);
    s->schema = secret_schema_new("app.searchbrowser.SearchLinux.Autofill", SECRET_SCHEMA_NONE,
                                  "kind", SECRET_SCHEMA_ATTRIBUTE_STRING,
                                  "id", SECRET_SCHEMA_ATTRIBUTE_STRING, NULL);
    return s;
}

void autofill_secrets_free(AutofillSecrets *secrets) {
    if (secrets == NULL) return;
    if (secrets->schema) secret_schema_unref(secrets->schema);
    g_free(secrets);
}

static gboolean save_item(AutofillSecrets *secrets, const char *kind, const char *id,
                          const char *payload) {
    if (secrets == NULL || kind == NULL || id == NULL || id[0] == '\0' || payload == NULL) return FALSE;
    GHashTable *attrs = g_hash_table_new(g_str_hash, g_str_equal);
    g_hash_table_insert(attrs, (gpointer) "kind", (gpointer)kind);
    g_hash_table_insert(attrs, (gpointer) "id", (gpointer)id);
    // The label stays generic: keyring labels are stored as plain metadata.
    const char *label = strcmp(kind, "card") == 0 ? "Search: Payment card" : "Search: Address";
    GError *error = NULL;
    gboolean ok = secret_password_storev_sync(secrets->schema, attrs, SECRET_COLLECTION_DEFAULT,
                                              label, payload, NULL, &error);
    if (!ok && error) {
        g_warning("search: could not save autofill data: %s", error->message);
        g_error_free(error);
    }
    g_hash_table_unref(attrs);
    return ok;
}

static gboolean ensure_id(char **id) {
    if (*id != NULL && (*id)[0] != '\0') return TRUE;
    g_free(*id);
    *id = g_uuid_string_random();
    return *id != NULL;
}

gboolean autofill_secrets_save_address(AutofillSecrets *secrets, AutofillAddress *address) {
    if (secrets == NULL || address == NULL) return FALSE;
    if (!ensure_id(&address->id)) return FALSE;
    char *store = autofill_address_to_store(address);
    if (store == NULL) return FALSE;
    // Base64 keeps the keyring secret a single line: some keyring backends
    // only keep the first line of a multi-line secret text.
    char *payload = g_base64_encode((const guchar *)store, strlen(store));
    g_free(store);
    gboolean ok = save_item(secrets, "address", address->id, payload);
    g_free(payload);
    return ok;
}

gboolean autofill_secrets_save_card(AutofillSecrets *secrets, AutofillCard *card) {
    if (secrets == NULL || card == NULL) return FALSE;
    if (!ensure_id(&card->id)) return FALSE;
    char *store = autofill_card_to_store(card);
    if (store == NULL) return FALSE;
    char *payload = g_base64_encode((const guchar *)store, strlen(store));
    g_free(store);
    gboolean ok = save_item(secrets, "card", card->id, payload);
    g_free(payload);
    return ok;
}

static void append_found(GPtrArray *out, const char *want_kind, GList *found) {
    for (GList *l = found; l != NULL; l = l->next) {
        SecretRetrievable *item = l->data;
        GHashTable *attrs = secret_retrievable_get_attributes(item);
        const char *kind = attrs ? g_hash_table_lookup(attrs, "kind") : NULL;
        const char *item_id = attrs ? g_hash_table_lookup(attrs, "id") : NULL;
        if (kind == NULL || g_strcmp0(kind, want_kind) != 0) {
            if (attrs) g_hash_table_unref(attrs);
            g_object_unref(item);
            continue;
        }
        SecretValue *value = secret_retrievable_retrieve_secret_sync(item, NULL, NULL);
        const char *text = value ? secret_value_get_text(value) : NULL;
        if (text != NULL && text[0]) {
            gsize decoded_len = 0;
            guchar *decoded = g_base64_decode(text, &decoded_len);
            char *store_text = decoded != NULL ? g_strndup((const char *)decoded, decoded_len) : NULL;
            g_free(decoded);
            if (strcmp(want_kind, "address") == 0) {
                AutofillAddress *a = store_text ? autofill_address_from_store(store_text) : NULL;
                if (a != NULL) {
                    if ((a->id == NULL || a->id[0] == '\0') && item_id != NULL) {
                        g_free(a->id);
                        a->id = g_strdup(item_id);
                    }
                    g_ptr_array_add(out, a);
                }
            } else {
                AutofillCard *c = store_text ? autofill_card_from_store(store_text) : NULL;
                if (c != NULL) {
                    if ((c->id == NULL || c->id[0] == '\0') && item_id != NULL) {
                        g_free(c->id);
                        c->id = g_strdup(item_id);
                    }
                    g_ptr_array_add(out, c);
                }
            }
            g_free(store_text);
        }
        if (value) secret_value_unref(value);
        if (attrs) g_hash_table_unref(attrs);
        g_object_unref(item);
    }
}

static GPtrArray *list_kind(AutofillSecrets *secrets, const char *kind) {
    GPtrArray *out = strcmp(kind, "card") == 0
                         ? g_ptr_array_new_with_free_func(autofill_card_free)
                         : g_ptr_array_new_with_free_func(autofill_address_free);
    if (secrets == NULL) return out;
    GHashTable *attrs = g_hash_table_new(g_str_hash, g_str_equal);
    g_hash_table_insert(attrs, (gpointer) "kind", (gpointer)kind);
    GError *error = NULL;
    GList *found = secret_password_searchv_sync(secrets->schema, attrs,
                                                SECRET_SEARCH_ALL | SECRET_SEARCH_LOAD_SECRETS,
                                                NULL, &error);
    if (error) {
        g_warning("search: could not read autofill data: %s", error->message);
        g_error_free(error);
    }
    append_found(out, kind, found);
    g_list_free(found);
    g_hash_table_unref(attrs);
    return out;
}

GPtrArray *autofill_secrets_list_addresses(AutofillSecrets *secrets) {
    return list_kind(secrets, "address");
}

GPtrArray *autofill_secrets_list_cards(AutofillSecrets *secrets) {
    return list_kind(secrets, "card");
}

gboolean autofill_secrets_remove(AutofillSecrets *secrets, const char *kind, const char *id) {
    if (secrets == NULL || kind == NULL || id == NULL || id[0] == '\0') return FALSE;
    GHashTable *attrs = g_hash_table_new(g_str_hash, g_str_equal);
    g_hash_table_insert(attrs, (gpointer) "kind", (gpointer)kind);
    g_hash_table_insert(attrs, (gpointer) "id", (gpointer)id);
    GError *error = NULL;
    gboolean ok = secret_password_clearv_sync(secrets->schema, attrs, NULL, &error);
    if (error) {
        g_warning("search: could not remove autofill data: %s", error->message);
        g_error_free(error);
    }
    g_hash_table_unref(attrs);
    return ok;
}
