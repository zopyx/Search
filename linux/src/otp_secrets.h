// Local TOTP secrets in the desktop keyring through libsecret (Secret
// Service), schema app.searchbrowser.SearchLinux.TOTP (.Profile.<id> for
// non-personal profiles). Secrets are base64 single-line payloads; nothing is
// written to settings files or logs.
#ifndef SEARCH_OTP_SECRETS_H
#define SEARCH_OTP_SECRETS_H

#include <glib.h>

#include "otp.h"

typedef struct OtpSecrets OtpSecrets;

OtpSecrets *otp_secrets_new(void);
OtpSecrets *otp_secrets_new_for_profile(const char *profile_id);
void otp_secrets_free(OtpSecrets *secrets);

// Saves an entry; a new id is generated when entry->id is empty. FALSE when
// no Secret Service is available (the caller reports that to the user).
gboolean otp_secrets_save(OtpSecrets *secrets, OtpEntry *entry);
// Every saved entry, sorted by issuer and account. Free with
// otp_entries_free(). Empty when no Secret Service is available.
GPtrArray *otp_secrets_list(OtpSecrets *secrets);
gboolean otp_secrets_remove(OtpSecrets *secrets, const char *id);

#endif
