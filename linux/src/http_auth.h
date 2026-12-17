// HTTP authentication spaces, prompt decisions and the small keyring-backed
// store used for "Remember this sign-in" (HTTP and proxy challenges).
#ifndef SEARCH_HTTP_AUTH_H
#define SEARCH_HTTP_AUTH_H

#include <glib.h>

typedef struct {
    char *scheme; // "http" or "https"
    char *host;
    guint port;
    char *realm;
    gboolean proxy;
} HttpAuthSpace;

HttpAuthSpace *http_auth_space_new(const char *scheme, const char *host, guint port,
                                   const char *realm, gboolean proxy);
void http_auth_space_free(HttpAuthSpace *space);

// Stable storage/display identity: http://host[:port] for a site,
// proxy://host[:port] for a proxy. Default ports are omitted.
char *http_auth_origin(const HttpAuthSpace *space);
// "<origin>\n<realm>", the key used to coalesce simultaneous prompts.
char *http_auth_key(const HttpAuthSpace *space);

// Text for the GTK prompt. Free with g_free().
char *http_auth_title(const HttpAuthSpace *space);
char *http_auth_message(const HttpAuthSpace *space);
char *http_auth_realm_message(const HttpAuthSpace *space);
const char *http_auth_retry_message(void);

// Remember is only offered on non-private sessions that allow saving.
gboolean http_auth_can_remember(const HttpAuthSpace *space, gboolean can_save_credentials,
                                gboolean private_tab);
// A stored sign-in answers without a prompt until the server rejects it.
gboolean http_auth_should_auto_answer(gboolean has_stored, gboolean is_retry,
                                      gboolean private_tab);

// Storage backend hooks. http_auth.c owns the policy; http_auth_secrets.c
// supplies libsecret, and http_auth_vault_new_memory() is for tests.
typedef struct {
    gboolean (*save)(gpointer backend, const char *origin, const char *realm,
                     const char *username, const char *password);
    gboolean (*load)(gpointer backend, const char *origin, const char *realm,
                     char **username, char **password);
    gboolean (*remove)(gpointer backend, const char *origin, const char *realm);
    void (*free_backend)(gpointer backend);
} HttpAuthVaultOps;

typedef struct HttpAuthVault HttpAuthVault;

HttpAuthVault *http_auth_vault_new(const HttpAuthVaultOps *ops, gpointer backend);
HttpAuthVault *http_auth_vault_new_memory(void);
// Implemented in http_auth_secrets.c (libsecret schema per profile).
HttpAuthVault *http_auth_vault_new_libsecret(const char *profile_id);
void http_auth_vault_free(HttpAuthVault *vault);

gboolean http_auth_vault_save(HttpAuthVault *vault, const HttpAuthSpace *space,
                              const char *username, const char *password);
gboolean http_auth_vault_lookup(HttpAuthVault *vault, const HttpAuthSpace *space,
                                char **username, char **password);
gboolean http_auth_vault_forget(HttpAuthVault *vault, const HttpAuthSpace *space);

// The Remember checkbox policy: checked stores the credential; unchecked
// forgets an older one for the same space. Private tabs never touch the store.
gboolean http_auth_submit(HttpAuthVault *vault, const HttpAuthSpace *space,
                          const char *username, const char *password,
                          gboolean remember, gboolean can_persist);

#endif
