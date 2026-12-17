// The AI endpoint's API key, in the desktop's keyring through libsecret (the
// Secret Service), separate from saved website passwords. One key per endpoint
// origin ("scheme://host:port"); the key is read only when a request is about
// to go out and is never put in settings.ini, a log line or the UI.
#ifndef SEARCH_AI_SECRETS_H
#define SEARCH_AI_SECRETS_H

#include <glib.h>

typedef struct AiSecrets AiSecrets;

AiSecrets *ai_secrets_new(void);
void ai_secrets_free(AiSecrets *secrets);

gboolean ai_secrets_store(AiSecrets *secrets, const char *endpoint, const char *key);
// The saved key for this endpoint, or NULL; free with ai_secrets_key_free.
char *ai_secrets_lookup(AiSecrets *secrets, const char *endpoint);
void ai_secrets_key_free(char *key);
gboolean ai_secrets_has(AiSecrets *secrets, const char *endpoint);
gboolean ai_secrets_clear(AiSecrets *secrets, const char *endpoint);

#endif
