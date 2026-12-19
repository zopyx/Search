// Password generator, validation, search matching and CSV import for the
// passwords page. Plain glib, no GTK or libsecret, so it runs headless.
#ifndef SEARCH_PASSWORD_TOOLS_H
#define SEARCH_PASSWORD_TOOLS_H

#include <glib.h>

#define PW_CHAR_LOWER 1u
#define PW_CHAR_UPPER 2u
#define PW_CHAR_DIGITS 4u
#define PW_CHAR_SYMBOLS 8u
#define PW_CHAR_DEFAULT (PW_CHAR_LOWER | PW_CHAR_UPPER | PW_CHAR_DIGITS | PW_CHAR_SYMBOLS)

#define PW_LENGTH_MIN 4
#define PW_LENGTH_MAX 128

// ── generator ───────────────────────────────────────────────────────────────

unsigned int password_charset_size(guint classes);
double password_entropy_bits(int length, guint classes);
const char *password_strength_label(double bits);

gboolean password_generator_validate(int length, guint classes, char **error_out);
// A freshly generated password, or NULL with *error_out set. Guarantees at
// least one character from every selected class.
char *password_generate(int length, guint classes, char **error_out);
char *password_generate_from_rand(int length, guint classes, GRand *rand, char **error_out);

// ── logins ──────────────────────────────────────────────────────────────────

// "https://www.Example.com/login" or "example.com" -> "example.com"; NULL
// when the text has no http(s) host.
char *password_origin_from_text(const char *text);
gboolean password_validate(const char *origin, const char *username, const char *password,
                           char **error_out);
// Case-insensitive search over site and username; an empty query matches all.
gboolean password_login_matches(const char *origin, const char *username, const char *query);

// ── one-time codes ──────────────────────────────────────────────────────────

// A one-time verification code found on the clipboard, or NULL when there is
// none or the text is ambiguous. A bare 4-8 digit code is accepted as is, as
// is a bare grouped code ("123 456", "123-456", "1234 5678"; separators are
// dropped). Longer text must name a code ("code", "verification", "OTP",
// "passcode", "one-time", "2FA", "MFA", "authenticator", "verify"; German
// "Bestätigungscode", "Einmalcode", "Sicherheitscode", "TAN") and contain
// exactly one standalone code: a 4-8 digit number (single or grouped), or a
// 6-8 character alphanumeric token with at least two digits and two letters.
// Other 4+ digit numbers make the text ambiguous (so dates, phone numbers and
// pairs of codes are refused); numbers next to a currency symbol or "%" are
// ignored. URLs and email addresses are refused. Free the result.
char *password_otp_from_text(const char *text);

// ── CSV import ──────────────────────────────────────────────────────────────

typedef struct {
    char *origin;
    char *username;
    char *password;
    int line; // 1-based line where the record starts
} ImportedCredential;

typedef struct {
    int line;
    char *message;
} PasswordImportError;

typedef struct {
    GPtrArray *credentials; // ImportedCredential*
    GPtrArray *errors;      // PasswordImportError*
    int rows;               // data rows seen (excluding the header)
} PasswordImport;

// Reads Chrome/Arc/Brave/Edge/Dia exports: columns url, username, password
// found by header name (name may precede them) or the first three columns
// when there is no header. RFC 4180 quotes, commas and newlines inside
// fields, CRLF and a UTF-8 BOM are handled. Bad rows are skipped and reported
// in errors; messages never contain the password.
PasswordImport *password_import_csv(const char *text);
void password_import_free(PasswordImport *import);

#endif
