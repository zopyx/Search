#include "http_auth.h"

#include <string.h>

static gboolean is_default_port(const char *scheme, guint port) {
    if (scheme == NULL) return FALSE;
    if (strcmp(scheme, "http") == 0 && port == 80) return TRUE;
    if (strcmp(scheme, "https") == 0 && port == 443) return TRUE;
    return FALSE;
}

static char *lower_dup(const char *text) {
    return g_ascii_strdown(text ? text : "", -1);
}

HttpAuthSpace *http_auth_space_new(const char *scheme, const char *host, guint port,
                                   const char *realm, gboolean proxy) {
    HttpAuthSpace *space = g_new0(HttpAuthSpace, 1);
    char *lower_scheme = lower_dup(scheme ? scheme : "http");
    if (strcmp(lower_scheme, "https") != 0 && strcmp(lower_scheme, "http") != 0) {
        g_free(lower_scheme);
        lower_scheme = g_strdup("http");
    }
    space->scheme = lower_scheme;
    space->host = lower_dup(host);
    if (port == 0) port = strcmp(space->scheme, "https") == 0 ? 443 : 80;
    space->port = port;
    space->realm = g_strdup(realm ? realm : "");
    space->proxy = proxy ? TRUE : FALSE;
    return space;
}

void http_auth_space_free(HttpAuthSpace *space) {
    if (space == NULL) return;
    g_free(space->scheme);
    g_free(space->host);
    g_free(space->realm);
    g_free(space);
}

char *http_auth_origin(const HttpAuthSpace *space) {
    if (space == NULL) return g_strdup("");
    const char *host = space->host ? space->host : "";
    gboolean v6 = strchr(host, ':') != NULL && host[0] != '[';
    if (space->proxy) {
        return v6 ? g_strdup_printf("proxy://[%s]:%u", host, space->port)
                  : g_strdup_printf("proxy://%s:%u", host, space->port);
    }
    if (is_default_port(space->scheme, space->port)) {
        return v6 ? g_strdup_printf("%s://[%s]", space->scheme, host)
                  : g_strdup_printf("%s://%s", space->scheme, host);
    }
    return v6 ? g_strdup_printf("%s://[%s]:%u", space->scheme, host, space->port)
              : g_strdup_printf("%s://%s:%u", space->scheme, host, space->port);
}

char *http_auth_key(const HttpAuthSpace *space) {
    char *origin = http_auth_origin(space);
    char *key = g_strdup_printf("%s\n%s", origin, space && space->realm ? space->realm : "");
    g_free(origin);
    return key;
}

char *http_auth_title(const HttpAuthSpace *space) {
    return g_strdup(space != NULL && space->proxy ? "Proxy Sign-In" : "Sign In");
}

char *http_auth_message(const HttpAuthSpace *space) {
    if (space == NULL) return g_strdup("This site asks you to sign in");
    const char *host = space->host ? space->host : "";
    gboolean default_port = !space->proxy && is_default_port(space->scheme, space->port);
    if (space->proxy) {
        return g_strdup_printf("The proxy at %s:%u asks you to sign in", host, space->port);
    }
    if (default_port) return g_strdup_printf("%s asks you to sign in", host);
    return g_strdup_printf("%s:%u asks you to sign in", host, space->port);
}

char *http_auth_realm_message(const HttpAuthSpace *space) {
    if (space == NULL || space->realm == NULL || space->realm[0] == '\0') return NULL;
    return g_strdup_printf("The site says: \xe2\x80\x9c%s\xe2\x80\x9d", space->realm);
}

const char *http_auth_retry_message(void) {
    return "That wasn't accepted. Try again.";
}

gboolean http_auth_can_remember(const HttpAuthSpace *space, gboolean can_save_credentials,
                                gboolean private_tab) {
    (void)space;
    return can_save_credentials && !private_tab ? TRUE : FALSE;
}

gboolean http_auth_should_auto_answer(gboolean has_stored, gboolean is_retry,
                                      gboolean private_tab) {
    return has_stored && !is_retry && !private_tab ? TRUE : FALSE;
}

struct HttpAuthVault {
    HttpAuthVaultOps ops;
    gpointer backend;
};

HttpAuthVault *http_auth_vault_new(const HttpAuthVaultOps *ops, gpointer backend) {
    if (ops == NULL) return NULL;
    HttpAuthVault *vault = g_new0(HttpAuthVault, 1);
    vault->ops = *ops;
    vault->backend = backend;
    return vault;
}

void http_auth_vault_free(HttpAuthVault *vault) {
    if (vault == NULL) return;
    if (vault->ops.free_backend != NULL) vault->ops.free_backend(vault->backend);
    g_free(vault);
}

gboolean http_auth_vault_save(HttpAuthVault *vault, const HttpAuthSpace *space,
                              const char *username, const char *password) {
    if (vault == NULL || vault->ops.save == NULL || space == NULL || password == NULL) return FALSE;
    char *origin = http_auth_origin(space);
    gboolean ok = vault->ops.save(vault->backend, origin, space->realm ? space->realm : "",
                                  username ? username : "", password);
    g_free(origin);
    return ok;
}

gboolean http_auth_vault_lookup(HttpAuthVault *vault, const HttpAuthSpace *space,
                                char **username, char **password) {
    if (username) *username = NULL;
    if (password) *password = NULL;
    if (vault == NULL || vault->ops.load == NULL || space == NULL) return FALSE;
    char *origin = http_auth_origin(space);
    gboolean ok = vault->ops.load(vault->backend, origin, space->realm ? space->realm : "",
                                  username, password);
    g_free(origin);
    return ok;
}

gboolean http_auth_vault_forget(HttpAuthVault *vault, const HttpAuthSpace *space) {
    if (vault == NULL || vault->ops.remove == NULL || space == NULL) return FALSE;
    char *origin = http_auth_origin(space);
    gboolean ok = vault->ops.remove(vault->backend, origin, space->realm ? space->realm : "");
    g_free(origin);
    return ok;
}

gboolean http_auth_submit(HttpAuthVault *vault, const HttpAuthSpace *space,
                          const char *username, const char *password,
                          gboolean remember, gboolean can_persist) {
    if (vault == NULL || space == NULL || !can_persist) return FALSE;
    if (remember) {
        if (password == NULL || password[0] == '\0') return FALSE;
        return http_auth_vault_save(vault, space, username ? username : "", password);
    }
    return http_auth_vault_forget(vault, space);
}

// ── in-memory vault used by the unit tests ─────────────────────────────────

typedef struct {
    char *username;
    char *password;
} MemoryCredential;

typedef struct {
    GHashTable *items; // "origin\nrealm" -> MemoryCredential*
} MemoryBackend;

static void memory_credential_free(gpointer data) {
    MemoryCredential *c = data;
    g_free(c->username);
    g_free(c->password);
    g_free(c);
}

static char *memory_key(const char *origin, const char *realm) {
    return g_strdup_printf("%s\n%s", origin ? origin : "", realm ? realm : "");
}

static gboolean memory_save(gpointer backend, const char *origin, const char *realm,
                            const char *username, const char *password) {
    MemoryBackend *mem = backend;
    if (mem == NULL || password == NULL) return FALSE;
    char *key = memory_key(origin, realm);
    MemoryCredential *c = g_new0(MemoryCredential, 1);
    c->username = g_strdup(username ? username : "");
    c->password = g_strdup(password);
    g_hash_table_replace(mem->items, key, c);
    return TRUE;
}

static gboolean memory_load(gpointer backend, const char *origin, const char *realm,
                            char **username, char **password) {
    MemoryBackend *mem = backend;
    if (mem == NULL) return FALSE;
    char *key = memory_key(origin, realm);
    MemoryCredential *c = g_hash_table_lookup(mem->items, key);
    g_free(key);
    if (c == NULL) return FALSE;
    if (username) *username = g_strdup(c->username);
    if (password) *password = g_strdup(c->password);
    return TRUE;
}

static gboolean memory_remove(gpointer backend, const char *origin, const char *realm) {
    MemoryBackend *mem = backend;
    if (mem == NULL) return FALSE;
    char *key = memory_key(origin, realm);
    gboolean removed = g_hash_table_remove(mem->items, key);
    g_free(key);
    return removed || TRUE; // removing an absent sign-in is not an error
}

static void memory_free(gpointer backend) {
    MemoryBackend *mem = backend;
    if (mem == NULL) return;
    g_hash_table_unref(mem->items);
    g_free(mem);
}

HttpAuthVault *http_auth_vault_new_memory(void) {
    static const HttpAuthVaultOps ops = {
        .save = memory_save,
        .load = memory_load,
        .remove = memory_remove,
        .free_backend = memory_free,
    };
    MemoryBackend *mem = g_new0(MemoryBackend, 1);
    mem->items = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, memory_credential_free);
    return http_auth_vault_new(&ops, mem);
}
