#include "http_cert.h"

#include <string.h>

static gboolean has_control_char(const char *text) {
    if (text == NULL) return TRUE;
    for (const unsigned char *p = (const unsigned char *)text; *p != '\0'; p++) {
        if (*p < 0x20 || *p == 0x7f) return TRUE;
    }
    return FALSE;
}

char *http_cert_site_key(const char *host, guint port) {
    if (host == NULL || host[0] == '\0' || has_control_char(host)) return NULL;
    char *lower = g_ascii_strdown(host, -1);
    g_strstrip(lower);
    if (lower[0] == '\0' || strchr(lower, '/') != NULL || strchr(lower, '@') != NULL) {
        g_free(lower);
        return NULL;
    }
    if (port == 0) port = 443;
    gboolean v6 = strchr(lower, ':') != NULL && lower[0] != '[';
    char *site;
    if (port == 443)
        site = v6 ? g_strdup_printf("https://[%s]", lower)
                  : g_strdup_printf("https://%s", lower);
    else
        site = v6 ? g_strdup_printf("https://[%s]:%u", lower, port)
                  : g_strdup_printf("https://%s:%u", lower, port);
    g_free(lower);
    return site;
}

char *http_cert_default_label(const char *path) {
    if (path == NULL) return g_strdup("Client certificate");
    const char *slash = strrchr(path, '/');
    const char *base = slash != NULL ? slash + 1 : path;
    if (base[0] == '\0') return g_strdup("Client certificate");
    return g_strdup(base);
}

HttpCertEntry *http_cert_entry_new(const char *site, const char *path, const char *label) {
    if (site == NULL || site[0] == '\0' || has_control_char(site)) return NULL;
    if (path == NULL || path[0] == '\0' || strchr(path, '\n') != NULL ||
        strchr(path, '\r') != NULL)
        return NULL;
    HttpCertEntry *entry = g_new0(HttpCertEntry, 1);
    entry->site = g_strdup(site);
    entry->path = g_strdup(path);
    if (label != NULL && label[0] != '\0' && strchr(label, '\n') == NULL &&
        strchr(label, '\r') == NULL) {
        char *clean = g_strstrip(g_strdup(label));
        entry->label = clean[0] != '\0' ? clean : http_cert_default_label(path);
        if (clean[0] == '\0') g_free(clean);
    } else {
        entry->label = http_cert_default_label(path);
    }
    return entry;
}

void http_cert_entry_free(HttpCertEntry *entry) {
    if (entry == NULL) return;
    g_free(entry->site);
    g_free(entry->path);
    g_free(entry->label);
    g_free(entry);
}

static HttpCertEntry *entry_copy(const HttpCertEntry *entry) {
    if (entry == NULL) return NULL;
    return http_cert_entry_new(entry->site, entry->path, entry->label);
}

char *http_cert_payload_encode(const char *path, const char *label) {
    if (path == NULL || path[0] == '\0' || strchr(path, '\n') != NULL ||
        strchr(path, '\r') != NULL)
        return NULL;
    char *clean_label = NULL;
    if (label != NULL && label[0] != '\0' && strchr(label, '\n') == NULL &&
        strchr(label, '\r') == NULL) {
        clean_label = g_strstrip(g_strdup(label));
        if (clean_label[0] == '\0') g_clear_pointer(&clean_label, g_free);
    }
    char *fallback = clean_label == NULL ? http_cert_default_label(path) : NULL;
    const char *use_label = clean_label != NULL ? clean_label : fallback;
    char *payload = g_strdup_printf("%s\n%s", path, use_label);
    char *encoded = g_base64_encode((const guchar *)payload, strlen(payload));
    g_free(payload);
    g_free(fallback);
    g_free(clean_label);
    return encoded;
}

gboolean http_cert_payload_decode(const char *payload, char **path, char **label) {
    if (path) *path = NULL;
    if (label) *label = NULL;
    if (payload == NULL || payload[0] == '\0') return FALSE;
    gsize len = 0;
    guchar *decoded = g_base64_decode(payload, &len);
    if (decoded == NULL || len == 0) {
        g_free(decoded);
        return FALSE;
    }
    if (memchr(decoded, '\0', len) != NULL) {
        g_free(decoded);
        return FALSE;
    }
    char *text = g_strndup((const char *)decoded, len);
    g_free(decoded);
    char *nl = strchr(text, '\n');
    if (nl == NULL) {
        g_free(text);
        return FALSE;
    }
    *nl = '\0';
    const char *decoded_path = text;
    const char *decoded_label = nl + 1;
    if (decoded_path[0] == '\0' || strchr(decoded_path, '\r') != NULL ||
        strchr(decoded_label, '\r') != NULL) {
        g_free(text);
        return FALSE;
    }
    if (path) *path = g_strdup(decoded_path);
    if (label) {
        *label = decoded_label[0] != '\0' ? g_strdup(decoded_label)
                                          : http_cert_default_label(decoded_path);
    }
    g_free(text);
    return TRUE;
}

gboolean http_cert_can_remember(gboolean can_persist, gboolean private_tab) {
    return can_persist && !private_tab ? TRUE : FALSE;
}

gboolean http_cert_should_auto_answer(gboolean has_stored, gboolean is_retry,
                                      gboolean private_tab) {
    return has_stored && !is_retry && !private_tab ? TRUE : FALSE;
}

struct HttpCertVault {
    HttpCertVaultOps ops;
    gpointer backend;
};

HttpCertVault *http_cert_vault_new(const HttpCertVaultOps *ops, gpointer backend) {
    if (ops == NULL) return NULL;
    HttpCertVault *vault = g_new0(HttpCertVault, 1);
    vault->ops = *ops;
    vault->backend = backend;
    return vault;
}

void http_cert_vault_free(HttpCertVault *vault) {
    if (vault == NULL) return;
    if (vault->ops.free_backend != NULL) vault->ops.free_backend(vault->backend);
    g_free(vault);
}

gboolean http_cert_vault_save(HttpCertVault *vault, const HttpCertEntry *entry) {
    if (vault == NULL || vault->ops.save == NULL || entry == NULL) return FALSE;
    HttpCertEntry *checked = entry_copy(entry);
    if (checked == NULL) return FALSE;
    gboolean ok = vault->ops.save(vault->backend, checked);
    http_cert_entry_free(checked);
    return ok;
}

gboolean http_cert_vault_lookup(HttpCertVault *vault, const char *site,
                                char **path, char **label) {
    if (path) *path = NULL;
    if (label) *label = NULL;
    if (vault == NULL || vault->ops.load == NULL || site == NULL || site[0] == '\0')
        return FALSE;
    if (has_control_char(site)) return FALSE;
    return vault->ops.load(vault->backend, site, path, label);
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

static GPtrArray *new_entry_array(void) {
    return g_ptr_array_new_with_free_func((GDestroyNotify)http_cert_entry_free);
}

GPtrArray *http_cert_vault_list(HttpCertVault *vault) {
    GPtrArray *out = new_entry_array();
    if (vault == NULL || vault->ops.list == NULL) return out;
    GPtrArray *found = vault->ops.list(vault->backend);
    if (found == NULL) return out;
    for (guint i = 0; i < found->len; i++) {
        HttpCertEntry *entry = g_ptr_array_index(found, i);
        if (entry == NULL) continue;
        HttpCertEntry *copy = entry_copy(entry);
        if (copy != NULL) g_ptr_array_add(out, copy);
    }
    // Backends may hand over ownership of their entries; prefer the copies so
    // both conventions free cleanly.
    g_ptr_array_unref(found);
    g_ptr_array_sort(out, entry_compare);
    return out;
}

gboolean http_cert_vault_forget(HttpCertVault *vault, const char *site) {
    if (vault == NULL || vault->ops.remove == NULL || site == NULL || site[0] == '\0')
        return FALSE;
    if (has_control_char(site)) return FALSE;
    return vault->ops.remove(vault->backend, site);
}

gboolean http_cert_submit(HttpCertVault *vault, const char *site, const char *path,
                          const char *label, gboolean remember, gboolean can_persist) {
    if (vault == NULL || site == NULL || !can_persist) return FALSE;
    if (remember) {
        if (path == NULL || path[0] == '\0') return FALSE;
        HttpCertEntry *entry = http_cert_entry_new(site, path, label);
        if (entry == NULL) return FALSE;
        gboolean ok = http_cert_vault_save(vault, entry);
        http_cert_entry_free(entry);
        return ok;
    }
    return http_cert_vault_forget(vault, site);
}

// ── in-memory vault used by the unit tests ─────────────────────────────────

typedef struct {
    GHashTable *items; // site -> HttpCertEntry*
} MemoryBackend;

static gboolean memory_save(gpointer backend, const HttpCertEntry *entry) {
    MemoryBackend *mem = backend;
    if (mem == NULL || entry == NULL) return FALSE;
    HttpCertEntry *copy = entry_copy(entry);
    if (copy == NULL) return FALSE;
    g_hash_table_replace(mem->items, g_strdup(copy->site), copy);
    return TRUE;
}

static gboolean memory_load(gpointer backend, const char *site, char **path, char **label) {
    MemoryBackend *mem = backend;
    if (mem == NULL) return FALSE;
    HttpCertEntry *entry = g_hash_table_lookup(mem->items, site);
    if (entry == NULL) return FALSE;
    if (path) *path = g_strdup(entry->path);
    if (label) *label = g_strdup(entry->label);
    return TRUE;
}

static GPtrArray *memory_list(gpointer backend) {
    MemoryBackend *mem = backend;
    GPtrArray *out = new_entry_array();
    if (mem == NULL) return out;
    GHashTableIter iter;
    gpointer key, value;
    g_hash_table_iter_init(&iter, mem->items);
    while (g_hash_table_iter_next(&iter, &key, &value)) {
        HttpCertEntry *copy = entry_copy(value);
        if (copy != NULL) g_ptr_array_add(out, copy);
    }
    return out;
}

static gboolean memory_remove(gpointer backend, const char *site) {
    MemoryBackend *mem = backend;
    if (mem == NULL) return FALSE;
    g_hash_table_remove(mem->items, site);
    return TRUE; // removing an absent choice is not an error
}

static void memory_free(gpointer backend) {
    MemoryBackend *mem = backend;
    if (mem == NULL) return;
    g_hash_table_unref(mem->items);
    g_free(mem);
}

HttpCertVault *http_cert_vault_new_memory(void) {
    static const HttpCertVaultOps ops = {
        .save = memory_save,
        .load = memory_load,
        .list = memory_list,
        .remove = memory_remove,
        .free_backend = memory_free,
    };
    MemoryBackend *mem = g_new0(MemoryBackend, 1);
    mem->items = g_hash_table_new_full(g_str_hash, g_str_equal, g_free,
                                       (GDestroyNotify)http_cert_entry_free);
    return http_cert_vault_new(&ops, mem);
}
