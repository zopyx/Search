// Local TOTP (RFC 6238 / RFC 4226) codes and otpauth:// URI handling for the
// Linux port. Plain GLib, no GTK or libsecret, so it runs headless. Secrets
// live in the desktop keyring (otp_secrets.c), never in settings files or logs.
#ifndef SEARCH_OTP_H
#define SEARCH_OTP_H

#include <glib.h>

typedef enum {
    OTP_ALGO_SHA1,
    OTP_ALGO_SHA256,
    OTP_ALGO_SHA512,
} OtpAlgorithm;

typedef struct {
    char *id;
    char *issuer;   // service/site, e.g. "example.com"
    char *account;  // login or email (optional)
    char *secret;   // Base32 secret (normalized uppercase, no padding)
    OtpAlgorithm algorithm;
    int digits;     // 6 or 8
    int period;     // seconds, default 30
} OtpEntry;

void otp_entry_free(OtpEntry *entry);
OtpEntry *otp_entry_copy(const OtpEntry *entry);
void otp_entries_free(GPtrArray *entries);

// Base32 (RFC 4648) decoding; spaces, hyphens and '=' are ignored, case is
// folded. NULL and *len_out = 0 on invalid input.
guint8 *otp_base32_decode(const char *base32, gsize *len_out);
// Normalized Base32 text (uppercase, no separators or padding), or NULL when
// the input is not valid Base32. Free with g_free().
char *otp_normalize_secret(const char *base32);

// HMAC-based code for a counter (RFC 4226) with 6-8 digits. NULL on bad input.
// Free with g_free().
char *otp_hotp(const guint8 *secret, gsize secret_len, guint64 counter,
               OtpAlgorithm algorithm, int digits);
// Time-based code (RFC 6238) for unix_time; period is in seconds. NULL on bad
// input. Free with g_free().
char *otp_totp(const guint8 *secret, gsize secret_len, gint64 unix_time,
               OtpAlgorithm algorithm, int digits, int period);
// Current code for an entry at unix_time; NULL when the secret is invalid.
char *otp_entry_code(const OtpEntry *entry, gint64 unix_time);

// Parses otpauth://totp/... URIs (label, issuer, secret, digits, period,
// algorithm). HOTP URIs and invalid input are refused with *error_out; error
// messages never contain the secret. Free result with otp_entry_free().
OtpEntry *otp_entry_from_uri(const char *uri, char **error_out);
// Builds an entry from manual fields; validates secret, issuer and parameters.
OtpEntry *otp_entry_new(const char *issuer, const char *account, const char *secret,
                        int digits, int period, OtpAlgorithm algorithm, char **error_out);
// TRUE when the entry belongs to host: the issuer matches the host or one of
// its domain labels ("GitHub" / "github.com"), or the account's email domain
// matches. Unrelated hosts never match.
gboolean otp_entry_matches_host(const OtpEntry *entry, const char *host);

// Single-line keyring payload (tab-separated fields, base64-wrapped by the
// caller as needed), NULL on failure. otp_entry_from_store() parses it back.
char *otp_entry_to_store(const OtpEntry *entry);
OtpEntry *otp_entry_from_store(const char *store);

const char *otp_algorithm_name(OtpAlgorithm algorithm);
gboolean otp_algorithm_from_name(const char *name, OtpAlgorithm *out);

#endif
