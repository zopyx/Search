// Saved passwords, in the desktop's keyring through libsecret (the Secret
// Service): encrypted by the system keyring, readable only by this user.
#ifndef SEARCH_SECRETS_H
#define SEARCH_SECRETS_H

#include <glib.h>

typedef struct {
    char *origin; // host, e.g. example.com
    char *username;
    char *password;
} Credential;

typedef struct Secrets Secrets;

Secrets *secrets_new(void);
// Separate libsecret schema (keyring namespace) per profile; NULL or
// "personal" uses the original SearchLinux schema so existing logins remain.
Secrets *secrets_new_for_profile(const char *profile_id);
void secrets_free(Secrets *secrets);

gboolean secrets_store(Secrets *secrets, const char *origin, const char *username, const char *password);
// Saved credentials for a host, most recent first (as the keyring gives them).
// Free with secrets_credentials_free().
GPtrArray *secrets_list(Secrets *secrets, const char *origin);
// Every saved credential in the schema, for the password manager. Free with
// secrets_credentials_free().
GPtrArray *secrets_list_all(Secrets *secrets);
gboolean secrets_remove(Secrets *secrets, const char *origin, const char *username);
void secrets_credentials_free(GPtrArray *credentials);

// At-rest encryption key in the desktop keyring (base64 text). Returns NULL /
// FALSE when no Secret Service is available; the caller then falls back to a
// 0600 key file.
char *secrets_vault_key_load(Secrets *secrets, const char *profile_id);
gboolean secrets_vault_key_store(Secrets *secrets, const char *profile_id, const char *key_base64);

#endif
