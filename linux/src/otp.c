#include "otp.h"

#include <string.h>

void otp_entry_free(OtpEntry *entry) {
    if (entry == NULL) return;
    g_free(entry->id);
    g_free(entry->issuer);
    g_free(entry->account);
    g_free(entry->secret);
    g_free(entry);
}

void otp_entries_free(GPtrArray *entries) {
    if (entries == NULL) return;
    g_ptr_array_unref(entries);
}

const char *otp_algorithm_name(OtpAlgorithm algorithm) {
    switch (algorithm) {
    case OTP_ALGO_SHA256:
        return "SHA256";
    case OTP_ALGO_SHA512:
        return "SHA512";
    case OTP_ALGO_SHA1:
    default:
        return "SHA1";
    }
}

gboolean otp_algorithm_from_name(const char *name, OtpAlgorithm *out) {
    if (name == NULL || out == NULL) return FALSE;
    if (g_ascii_strcasecmp(name, "SHA1") == 0 || g_ascii_strcasecmp(name, "SHA-1") == 0) {
        *out = OTP_ALGO_SHA1;
        return TRUE;
    }
    if (g_ascii_strcasecmp(name, "SHA256") == 0 || g_ascii_strcasecmp(name, "SHA-256") == 0) {
        *out = OTP_ALGO_SHA256;
        return TRUE;
    }
    if (g_ascii_strcasecmp(name, "SHA512") == 0 || g_ascii_strcasecmp(name, "SHA-512") == 0) {
        *out = OTP_ALGO_SHA512;
        return TRUE;
    }
    return FALSE;
}

static GChecksumType checksum_type(OtpAlgorithm algorithm) {
    switch (algorithm) {
    case OTP_ALGO_SHA256:
        return G_CHECKSUM_SHA256;
    case OTP_ALGO_SHA512:
        return G_CHECKSUM_SHA512;
    case OTP_ALGO_SHA1:
    default:
        return G_CHECKSUM_SHA1;
    }
}

static int base32_value(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a';
    if (c >= '2' && c <= '7') return 26 + (c - '2');
    return -1;
}

static char *base32_clean(const char *base32) {
    if (base32 == NULL) return NULL;
    GString *out = g_string_new(NULL);
    for (const char *p = base32; *p; p++) {
        if (*p == ' ' || *p == '-' || *p == '=' || *p == '\t' || *p == '\r' || *p == '\n') continue;
        if (base32_value(*p) < 0) {
            g_string_free(out, TRUE);
            return NULL;
        }
        g_string_append_c(out, g_ascii_toupper(*p));
    }
    if (out->len == 0) {
        g_string_free(out, TRUE);
        return NULL;
    }
    return g_string_free(out, FALSE);
}

guint8 *otp_base32_decode(const char *base32, gsize *len_out) {
    if (len_out) *len_out = 0;
    char *clean = base32_clean(base32);
    if (clean == NULL) return NULL;
    gsize n = strlen(clean);
    // A valid Base32 string decodes whole bytes: 8 chars -> 5 bytes.
    if (n % 8 == 1 || n % 8 == 3 || n % 8 == 6) {
        g_free(clean);
        return NULL;
    }
    GByteArray *out = g_byte_array_new();
    guint32 buffer = 0;
    int bits = 0;
    for (gsize i = 0; i < n; i++) {
        buffer = (buffer << 5) | (guint32)base32_value(clean[i]);
        bits += 5;
        if (bits >= 8) {
            bits -= 8;
            guint8 byte = (guint8)((buffer >> bits) & 0xff);
            g_byte_array_append(out, &byte, 1);
        }
    }
    g_free(clean);
    gsize len = out->len;
    guint8 *data = g_byte_array_free(out, FALSE);
    if (len == 0) {
        g_free(data);
        return NULL;
    }
    if (len_out) *len_out = len;
    return data;
}

char *otp_normalize_secret(const char *base32) {
    char *clean = base32_clean(base32);
    if (clean == NULL) return NULL;
    gsize len = 0;
    guint8 *decoded = otp_base32_decode(clean, &len);
    g_free(decoded);
    if (decoded == NULL || len == 0) {
        g_free(clean);
        return NULL;
    }
    return clean;
}

static gboolean valid_code_params(const guint8 *secret, gsize secret_len, int digits) {
    return secret != NULL && secret_len > 0 && digits >= 6 && digits <= 8;
}

char *otp_hotp(const guint8 *secret, gsize secret_len, guint64 counter,
               OtpAlgorithm algorithm, int digits) {
    if (!valid_code_params(secret, secret_len, digits)) return NULL;
    GHmac *hmac = g_hmac_new(checksum_type(algorithm), secret, secret_len);
    if (hmac == NULL) return NULL;
    guint8 msg[8];
    for (int i = 0; i < 8; i++) {
        msg[7 - i] = (guint8)(counter & 0xff);
        counter >>= 8;
    }
    g_hmac_update(hmac, msg, sizeof msg);
    guint8 digest[64];
    gsize digest_len = sizeof digest;
    g_hmac_get_digest(hmac, digest, &digest_len);
    g_hmac_unref(hmac);
    if (digest_len < 20) return NULL;
    gsize offset = digest[digest_len - 1] & 0x0f;
    if (offset + 4 > digest_len) return NULL;
    guint32 binary = ((guint32)(digest[offset] & 0x7f) << 24) |
                     ((guint32)digest[offset + 1] << 16) |
                     ((guint32)digest[offset + 2] << 8) |
                     (guint32)digest[offset + 3];
    guint32 modulus = 1;
    for (int i = 0; i < digits; i++) modulus *= 10;
    guint32 code = binary % modulus;
    return g_strdup_printf("%0*u", digits, code);
}

char *otp_totp(const guint8 *secret, gsize secret_len, gint64 unix_time,
               OtpAlgorithm algorithm, int digits, int period) {
    if (unix_time < 0) return NULL;
    if (period < 1 || period > 3600) return NULL;
    guint64 counter = (guint64)(unix_time / period);
    return otp_hotp(secret, secret_len, counter, algorithm, digits);
}

char *otp_entry_code(const OtpEntry *entry, gint64 unix_time) {
    if (entry == NULL || entry->secret == NULL) return NULL;
    gsize secret_len = 0;
    guint8 *secret = otp_base32_decode(entry->secret, &secret_len);
    if (secret == NULL) return NULL;
    char *code = otp_totp(secret, secret_len, unix_time, entry->algorithm,
                          entry->digits, entry->period);
    if (secret_len > 0) memset(secret, 0, secret_len);
    g_free(secret);
    return code;
}

static char *clean_field(const char *text) {
    if (text == NULL) return g_strdup("");
    char *copy = g_strdup(text);
    for (char *p = copy; *p; p++) {
        if (*p == '\t' || *p == '\r' || *p == '\n') *p = ' ';
    }
    g_strstrip(copy);
    return copy;
}

OtpEntry *otp_entry_new(const char *issuer, const char *account, const char *secret,
                        int digits, int period, OtpAlgorithm algorithm, char **error_out) {
    if (error_out) *error_out = NULL;
    char *clean_issuer = clean_field(issuer);
    if (clean_issuer[0] == '\0') {
        g_free(clean_issuer);
        if (error_out) *error_out = g_strdup("Enter the service or site this code belongs to.");
        return NULL;
    }
    char *normalized = otp_normalize_secret(secret);
    if (normalized == NULL) {
        g_free(clean_issuer);
        if (error_out) *error_out = g_strdup("The secret is not valid Base32 (A-Z, 2-7).");
        return NULL;
    }
    if (digits < 6 || digits > 8) {
        g_free(clean_issuer);
        g_free(normalized);
        if (error_out) *error_out = g_strdup("Digits must be between 6 and 8.");
        return NULL;
    }
    if (period < 1 || period > 3600) {
        g_free(clean_issuer);
        g_free(normalized);
        if (error_out) *error_out = g_strdup("Period must be between 1 and 3600 seconds.");
        return NULL;
    }
    OtpEntry *entry = g_new0(OtpEntry, 1);
    entry->issuer = clean_issuer;
    entry->account = clean_field(account);
    entry->secret = normalized;
    entry->algorithm = algorithm;
    entry->digits = digits;
    entry->period = period;
    return entry;
}

static gboolean parse_int_param(const char *value, int min, int max, int *out) {
    if (value == NULL || value[0] == '\0') return FALSE;
    char *end = NULL;
    long parsed = strtol(value, &end, 10);
    if (end == NULL || *end != '\0') return FALSE;
    if (parsed < min || parsed > max) return FALSE;
    *out = (int)parsed;
    return TRUE;
}

static char *uri_label(GUri *uri) {
    const char *path = g_uri_get_path(uri);
    if (path == NULL) return g_strdup("");
    while (*path == '/') path++;
    char *unescaped = g_uri_unescape_string(path, NULL);
    if (unescaped == NULL) unescaped = g_strdup(path);
    g_strstrip(unescaped);
    return unescaped;
}

OtpEntry *otp_entry_from_uri(const char *uri, char **error_out) {
    if (error_out) *error_out = NULL;
    if (uri == NULL) {
        if (error_out) *error_out = g_strdup("Paste an otpauth:// URI or fill in the fields.");
        return NULL;
    }
    char *trimmed = g_strstrip(g_strdup(uri));
    GError *error = NULL;
    GUri *parsed = g_uri_parse(trimmed, G_URI_FLAGS_NONE, &error);
    g_free(trimmed);
    if (parsed == NULL) {
        g_clear_error(&error);
        if (error_out) *error_out = g_strdup("That is not a valid otpauth:// URI.");
        return NULL;
    }
    const char *scheme = g_uri_get_scheme(parsed);
    const char *host = g_uri_get_host(parsed);
    if (scheme == NULL || g_ascii_strcasecmp(scheme, "otpauth") != 0 || host == NULL) {
        g_uri_unref(parsed);
        if (error_out) *error_out = g_strdup("That is not a valid otpauth:// URI.");
        return NULL;
    }
    if (g_ascii_strcasecmp(host, "totp") != 0) {
        g_uri_unref(parsed);
        if (error_out) *error_out = g_strdup("Only time-based (TOTP) codes are supported; HOTP/counter URIs are refused.");
        return NULL;
    }
    char *label = uri_label(parsed);
    const char *query = g_uri_get_query(parsed);
    GHashTable *params = query != NULL
                             ? g_uri_parse_params(query, -1, "&", G_URI_PARAMS_CASE_INSENSITIVE, &error)
                             : NULL;
    if (error != NULL) {
        g_clear_error(&error);
        g_free(label);
        g_uri_unref(parsed);
        if (error_out) *error_out = g_strdup("The URI parameters could not be read.");
        return NULL;
    }
    const char *secret = params ? g_hash_table_lookup(params, "secret") : NULL;
    const char *issuer_param = params ? g_hash_table_lookup(params, "issuer") : NULL;
    const char *digits_param = params ? g_hash_table_lookup(params, "digits") : NULL;
    const char *period_param = params ? g_hash_table_lookup(params, "period") : NULL;
    const char *algo_param = params ? g_hash_table_lookup(params, "algorithm") : NULL;

    char *issuer = NULL;
    char *account = NULL;
    char *colon = strchr(label, ':');
    if (colon != NULL) {
        *colon = '\0';
        issuer = g_strdup(label);
        account = g_strdup(colon + 1);
    } else {
        account = g_strdup(label);
    }
    if (issuer_param != NULL && issuer_param[0] != '\0') {
        g_free(issuer);
        issuer = g_strdup(issuer_param);
    }
    if (issuer == NULL || issuer[0] == '\0') {
        // No issuer in the URI: use the account's email domain, else the label.
        g_free(issuer);
        const char *at = account != NULL ? strrchr(account, '@') : NULL;
        if (at != NULL && at[1] != '\0') {
            issuer = g_strdup(at + 1);
        } else if (colon != NULL) {
            issuer = g_strdup(account && account[0] ? account : label);
            g_clear_pointer(&account, g_free);
            account = g_strdup("");
        } else {
            issuer = g_strdup(label);
            g_free(account);
            account = g_strdup("");
        }
    }
    int digits = 6;
    if (digits_param != NULL && !parse_int_param(digits_param, 6, 8, &digits)) {
        g_free(label);
        g_free(issuer);
        g_free(account);
        if (params) g_hash_table_unref(params);
        g_uri_unref(parsed);
        if (error_out) *error_out = g_strdup("Only 6- to 8-digit TOTP codes are supported.");
        return NULL;
    }
    int period = 30;
    if (period_param != NULL && !parse_int_param(period_param, 1, 3600, &period)) {
        g_free(label);
        g_free(issuer);
        g_free(account);
        if (params) g_hash_table_unref(params);
        g_uri_unref(parsed);
        if (error_out) *error_out = g_strdup("Period must be between 1 and 3600 seconds.");
        return NULL;
    }
    OtpAlgorithm algorithm = OTP_ALGO_SHA1;
    if (algo_param != NULL && algo_param[0] != '\0' && !otp_algorithm_from_name(algo_param, &algorithm)) {
        g_free(label);
        g_free(issuer);
        g_free(account);
        if (params) g_hash_table_unref(params);
        g_uri_unref(parsed);
        if (error_out) *error_out = g_strdup("Algorithm must be SHA1, SHA256 or SHA512.");
        return NULL;
    }
    char *entry_error = NULL;
    OtpEntry *entry = otp_entry_new(issuer, account, secret, digits, period, algorithm, &entry_error);
    g_free(label);
    g_free(issuer);
    g_free(account);
    if (params) g_hash_table_unref(params);
    g_uri_unref(parsed);
    if (entry == NULL && error_out) *error_out = entry_error;
    else g_free(entry_error);
    return entry;
}

static gboolean domain_matches(const char *host, const char *candidate) {
    if (host == NULL || candidate == NULL || candidate[0] == '\0') return FALSE;
    if (g_ascii_strcasecmp(host, candidate) == 0) return TRUE;
    gsize hl = strlen(host);
    gsize cl = strlen(candidate);
    if (hl > cl + 1 && host[hl - cl - 1] == '.' && g_ascii_strcasecmp(host + hl - cl, candidate) == 0)
        return TRUE;
    if (cl > hl + 1 && candidate[cl - hl - 1] == '.' && g_ascii_strcasecmp(candidate + cl - hl, host) == 0)
        return TRUE;
    return FALSE;
}

static void strip_host_prefix(char *text) {
    if (text == NULL) return;
    const char *p = text;
    if (g_str_has_prefix(p, "https://")) p += 8;
    else if (g_str_has_prefix(p, "http://")) p += 7;
    if (g_str_has_prefix(p, "www.")) p += 4;
    if (p != text) memmove(text, p, strlen(p) + 1);
    char *slash = strchr(text, '/');
    if (slash != NULL) *slash = '\0';
    for (char *q = text; *q; q++) *q = g_ascii_tolower(*q);
}

static gboolean host_has_brand(const char *host, const char *brand) {
    // "GitHub" matches github.com; "Google" matches accounts.google.com; a
    // phishing host such as github.com.evil.test does not (the brand must be
    // the site's second-level label or its only label).
    char **labels = g_strsplit(host, ".", -1);
    guint n = g_strv_length(labels);
    gboolean match = FALSE;
    if (n == 2 && g_ascii_strcasecmp(labels[0], brand) == 0) match = TRUE;
    if (n >= 2 && g_ascii_strcasecmp(labels[n - 2], brand) == 0) match = TRUE;
    g_strfreev(labels);
    return match;
}

gboolean otp_entry_matches_host(const OtpEntry *entry, const char *host) {
    if (entry == NULL || host == NULL || host[0] == '\0') return FALSE;
    char *clean_host = g_strdup(host);
    strip_host_prefix(clean_host);
    if (clean_host[0] == '\0') {
        g_free(clean_host);
        return FALSE;
    }
    gboolean match = FALSE;
    if (entry->issuer != NULL && entry->issuer[0] != '\0') {
        char *issuer = g_strdup(entry->issuer);
        strip_host_prefix(issuer);
        if (strchr(issuer, '.') != NULL) {
            // Domain or URL: only exact/suffix matches.
            if (strlen(issuer) >= 3 && domain_matches(clean_host, issuer)) match = TRUE;
        } else {
            // Brand name such as "GitHub" or "Google LLC".
            char **words = g_strsplit_set(issuer, " .,;:()[]/|+-_", -1);
            for (int i = 0; words[i] != NULL && !match; i++) {
                if (strlen(words[i]) < 3) continue;
                if (host_has_brand(clean_host, words[i])) match = TRUE;
            }
            g_strfreev(words);
        }
        g_free(issuer);
    }
    if (!match && entry->account != NULL) {
        const char *at = strrchr(entry->account, '@');
        if (at != NULL && at[1] != '\0') {
            char *domain = g_strdup(at + 1);
            strip_host_prefix(domain);
            if (domain_matches(clean_host, domain)) match = TRUE;
            g_free(domain);
        }
    }
    g_free(clean_host);
    return match;
}

OtpEntry *otp_entry_copy(const OtpEntry *entry) {
    if (entry == NULL) return NULL;
    OtpEntry *copy = g_new0(OtpEntry, 1);
    copy->id = g_strdup(entry->id);
    copy->issuer = g_strdup(entry->issuer);
    copy->account = g_strdup(entry->account);
    copy->secret = g_strdup(entry->secret);
    copy->algorithm = entry->algorithm;
    copy->digits = entry->digits;
    copy->period = entry->period;
    return copy;
}

char *otp_entry_to_store(const OtpEntry *entry) {
    if (entry == NULL || entry->issuer == NULL || entry->secret == NULL) return NULL;
    return g_strdup_printf("%s\t%s\t%s\t%s\t%s\t%d\t%d",
                           entry->id ? entry->id : "",
                           entry->issuer,
                           entry->account ? entry->account : "",
                           entry->secret,
                           otp_algorithm_name(entry->algorithm),
                           entry->digits,
                           entry->period);
}

OtpEntry *otp_entry_from_store(const char *store) {
    if (store == NULL) return NULL;
    char **parts = g_strsplit(store, "\t", 7);
    OtpEntry *entry = NULL;
    if (g_strv_length(parts) == 7) {
        OtpAlgorithm algorithm = OTP_ALGO_SHA1;
        int digits = 0;
        int period = 0;
        if (otp_algorithm_from_name(parts[4], &algorithm) &&
            parse_int_param(parts[5], 6, 8, &digits) &&
            parse_int_param(parts[6], 1, 3600, &period)) {
            char *error = NULL;
            entry = otp_entry_new(parts[1], parts[2], parts[3], digits, period, algorithm, &error);
            g_free(error);
            if (entry != NULL && parts[0][0] != '\0') entry->id = g_strdup(parts[0]);
        }
    }
    g_strfreev(parts);
    return entry;
}
