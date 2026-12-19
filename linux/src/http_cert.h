// Persistent TLS client-certificate choices (site -> certificate file) and
// the small keyring-backed store used by the certificate picker.
#ifndef SEARCH_HTTP_CERT_H
#define SEARCH_HTTP_CERT_H

#include <glib.h>

typedef struct {
    char *site; // https://host[:port]
    char *path; // PEM bundle or PKCS#12 file
    char *label;
} HttpCertEntry;

// Stable per-site key: https://host, https://host:port or https://[v6]:port.
// NULL for an empty, malformed or control-character host.
char *http_cert_site_key(const char *host, guint port);
// File name for display, falling back to "Client certificate".
char *http_cert_default_label(const char *path);
// Validates the fields; an empty label becomes http_cert_default_label(path).
// Returns NULL for an empty/malformed site or path.
HttpCertEntry *http_cert_entry_new(const char *site, const char *path, const char *label);
void http_cert_entry_free(HttpCertEntry *entry);

// Keyring payload: base64("path\nlabel"). Decoding rejects malformed base64,
// embedded NULs, missing separators and empty paths.
char *http_cert_payload_encode(const char *path, const char *label);
gboolean http_cert_payload_decode(const char *payload, char **path, char **label);

// Remember is only offered on non-private sessions that allow saving.
gboolean http_cert_can_remember(gboolean can_persist, gboolean private_tab);
// A stored selection answers silently until the server rejects it.
gboolean http_cert_should_auto_answer(gboolean has_stored, gboolean is_retry,
                                      gboolean private_tab);

// Storage backend hooks. http_cert.c owns policy and serialization;
// http_cert_secrets.c supplies libsecret, and http_cert_vault_new_memory() is
// for tests.
typedef struct {
    gboolean (*save)(gpointer backend, const HttpCertEntry *entry);
    gboolean (*load)(gpointer backend, const char *site, char **path, char **label);
    GPtrArray *(*list)(gpointer backend); // HttpCertEntry*
    gboolean (*remove)(gpointer backend, const char *site);
    void (*free_backend)(gpointer backend);
} HttpCertVaultOps;

typedef struct HttpCertVault HttpCertVault;

HttpCertVault *http_cert_vault_new(const HttpCertVaultOps *ops, gpointer backend);
HttpCertVault *http_cert_vault_new_memory(void);
// Implemented in http_cert_secrets.c (libsecret schema per profile).
HttpCertVault *http_cert_vault_new_libsecret(const char *profile_id);
void http_cert_vault_free(HttpCertVault *vault);

gboolean http_cert_vault_save(HttpCertVault *vault, const HttpCertEntry *entry);
gboolean http_cert_vault_lookup(HttpCertVault *vault, const char *site,
                                char **path, char **label);
// Every stored certificate choice, sorted by site, label and path. Always
// returns an array (empty when the vault or keyring is unavailable).
GPtrArray *http_cert_vault_list(HttpCertVault *vault);
gboolean http_cert_vault_forget(HttpCertVault *vault, const char *site);

// The Remember checkbox policy: checked stores the choice, unchecked forgets
// an older one for the same site. Private tabs never touch the store.
gboolean http_cert_submit(HttpCertVault *vault, const char *site, const char *path,
                          const char *label, gboolean remember, gboolean can_persist);

#endif
