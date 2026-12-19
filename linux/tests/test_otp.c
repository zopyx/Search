#include "otp.h"
#include "otp_secrets.h"

#include <stdio.h>
#include <string.h>

static int failures = 0;
#define EXPECT(cond, what)                                                       \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FAIL %s\n", what);                                  \
            failures++;                                                          \
        }                                                                        \
    } while (0)

static gboolean expect_code(const guint8 *secret, gsize len, gint64 time,
                            OtpAlgorithm algo, int digits, const char *want, const char *what) {
    char *got = otp_totp(secret, len, time, algo, digits, 30);
    gboolean ok = got != NULL && strcmp(got, want) == 0;
    if (!ok) fprintf(stderr, "FAIL %s (got %s want %s)\n", what, got ? got : "(null)", want);
    g_free(got);
    return ok;
}

int main(void) {
    // ── Base32 ──────────────────────────────────────────────────────────────
    gsize len = 0;
    guint8 *decoded = otp_base32_decode("GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ", &len);
    EXPECT(decoded != NULL && len == 20, "base32 decodes RFC secret length");
    EXPECT(decoded != NULL && memcmp(decoded, "12345678901234567890", 20) == 0, "base32 RFC secret");
    g_free(decoded);

    decoded = otp_base32_decode("gezd gnbv gy3t qojq gezd gnbv gy3t qojq", &len);
    EXPECT(decoded != NULL && len == 20, "base32 ignores spaces and folds case");
    g_free(decoded);

    decoded = otp_base32_decode("MFRGGZDFMZTWQ2LK", &len);
    EXPECT(decoded != NULL && len == 10 && memcmp(decoded, "abcdefghij", 10) == 0, "base32 abcdefghij");
    g_free(decoded);

    decoded = otp_base32_decode("MFRGGZDF====", &len);
    EXPECT(decoded != NULL && len == 5, "base32 padding ignored");
    g_free(decoded);

    decoded = otp_base32_decode("not-base32!", &len);
    EXPECT(decoded == NULL && len == 0, "base32 rejects invalid characters");
    g_free(decoded);

    decoded = otp_base32_decode("", &len);
    EXPECT(decoded == NULL, "base32 rejects empty");
    g_free(decoded);

    decoded = otp_base32_decode(NULL, &len);
    EXPECT(decoded == NULL, "base32 rejects null");
    g_free(decoded);

    char *norm = otp_normalize_secret("gezd-gnbv gy3t");
    EXPECT(norm != NULL && strcmp(norm, "GEZDGNBVGY3T") == 0, "normalize secret");
    g_free(norm);
    EXPECT(otp_normalize_secret("ZZZ1") == NULL, "normalize rejects invalid secret");
    EXPECT(otp_normalize_secret("A") == NULL, "normalize rejects truncated base32");

    // ── RFC 4226 HOTP vectors (SHA1, 6 digits) ──────────────────────────────
    guint8 hotp_secret[20];
    memcpy(hotp_secret, "12345678901234567890", 20);
    struct {
        guint64 counter;
        const char *code;
    } hotp_cases[] = {
        {0, "755224"}, {1, "287082"}, {2, "359152"}, {3, "969429"},
        {4, "338314"}, {5, "254676"}, {6, "287922"}, {7, "162583"},
        {8, "399871"}, {9, "520489"},
    };
    for (gsize i = 0; i < G_N_ELEMENTS(hotp_cases); i++) {
        char *got = otp_hotp(hotp_secret, 20, hotp_cases[i].counter, OTP_ALGO_SHA1, 6);
        char what[64];
        g_snprintf(what, sizeof what, "HOTP counter %" G_GUINT64_FORMAT, hotp_cases[i].counter);
        EXPECT(got != NULL && strcmp(got, hotp_cases[i].code) == 0, what);
        g_free(got);
    }

    // ── RFC 6238 TOTP vectors (8 digits, SHA1/256/512) ──────────────────────
    guint8 sha1_secret[20];
    guint8 sha256_secret[32];
    guint8 sha512_secret[64];
    memcpy(sha1_secret, "12345678901234567890", 20);
    memcpy(sha256_secret, "12345678901234567890123456789012", 32);
    memcpy(sha512_secret, "1234567890123456789012345678901234567890123456789012345678901234", 64);
    struct {
        gint64 time;
        const char *sha1;
        const char *sha256;
        const char *sha512;
    } rfc_cases[] = {
        {59, "94287082", "46119246", "90693936"},
        {1111111109, "07081804", "68084774", "25091201"},
        {1111111111, "14050471", "67062674", "99943326"},
        {1234567890, "89005924", "91819424", "93441116"},
        {2000000000, "69279037", "90698825", "38618901"},
        {20000000000, "65353130", "77737706", "47863826"},
    };
    for (gsize i = 0; i < G_N_ELEMENTS(rfc_cases); i++) {
        EXPECT(expect_code(sha1_secret, 20, rfc_cases[i].time, OTP_ALGO_SHA1, 8, rfc_cases[i].sha1,
                           "RFC 6238 SHA1 vector"),
               "RFC 6238 SHA1 vector accepted");
        EXPECT(expect_code(sha256_secret, 32, rfc_cases[i].time, OTP_ALGO_SHA256, 8, rfc_cases[i].sha256,
                           "RFC 6238 SHA256 vector"),
               "RFC 6238 SHA256 vector accepted");
        EXPECT(expect_code(sha512_secret, 64, rfc_cases[i].time, OTP_ALGO_SHA512, 8, rfc_cases[i].sha512,
                           "RFC 6238 SHA512 vector"),
               "RFC 6238 SHA512 vector accepted");
    }

    // Six digits and period handling.
    char *six = otp_totp(sha1_secret, 20, 59, OTP_ALGO_SHA1, 6, 30);
    EXPECT(six != NULL && strcmp(six, "287082") == 0, "six digit code is 1 and zero padded");
    g_free(six);
    char *period = otp_totp(sha1_secret, 20, 120, OTP_ALGO_SHA1, 8, 60);
    char *period_ref = otp_hotp(sha1_secret, 20, 2, OTP_ALGO_SHA1, 8);
    EXPECT(period != NULL && period_ref != NULL && strcmp(period, period_ref) == 0, "period 60 uses 2-minute step");
    g_free(period);
    g_free(period_ref);
    EXPECT(otp_totp(sha1_secret, 20, -1, OTP_ALGO_SHA1, 8, 30) == NULL, "negative time refused");
    EXPECT(otp_totp(sha1_secret, 20, 59, OTP_ALGO_SHA1, 5, 30) == NULL, "5 digits refused");
    EXPECT(otp_totp(sha1_secret, 20, 59, OTP_ALGO_SHA1, 9, 30) == NULL, "9 digits refused");
    EXPECT(otp_totp(sha1_secret, 20, 59, OTP_ALGO_SHA1, 8, 0) == NULL, "zero period refused");
    EXPECT(otp_totp(NULL, 0, 59, OTP_ALGO_SHA1, 8, 30) == NULL, "empty secret refused");

    // ── otpauth:// URI parsing ──────────────────────────────────────────────
    char *err = NULL;
    OtpEntry *e = otp_entry_from_uri(
        "otpauth://totp/GitHub:octocat?secret=GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ&issuer=GitHub",
        &err);
    EXPECT(e != NULL && err == NULL, "URI parsed");
    EXPECT(e != NULL && strcmp(e->issuer, "GitHub") == 0, "URI issuer");
    EXPECT(e != NULL && strcmp(e->account, "octocat") == 0, "URI account");
    EXPECT(e != NULL && e->digits == 6 && e->period == 30 && e->algorithm == OTP_ALGO_SHA1, "URI defaults");
    EXPECT(e != NULL && strcmp(e->secret, "GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ") == 0, "URI secret");
    if (e != NULL) {
        char *code = otp_entry_code(e, 59);
        EXPECT(code != NULL && strlen(code) == 6, "entry code is six digits");
        EXPECT(code != NULL && otp_entry_code(e, 59) != NULL, "entry code stable");
        g_free(code);
    }
    otp_entry_free(e);

    e = otp_entry_from_uri(
        "otpauth://totp/Example%20Co:alice%40example.com?secret=GEZDGNBVGY3TQOJQ"
        "&issuer=Example%20Co&digits=8&period=60&algorithm=SHA256",
        &err);
    EXPECT(e != NULL && err == NULL, "URI with params parsed");
    EXPECT(e != NULL && strcmp(e->issuer, "Example Co") == 0 && strcmp(e->account, "alice@example.com") == 0,
           "URI percent decoding");
    EXPECT(e != NULL && e->digits == 8 && e->period == 60 && e->algorithm == OTP_ALGO_SHA256,
           "URI digits/period/algorithm");
    otp_entry_free(e);

    // Label without explicit issuer: the account's domain becomes the issuer.
    e = otp_entry_from_uri("otpauth://totp/alice@example.com?secret=GEZDGNBVGY3TQOJQ", &err);
    EXPECT(e != NULL && strcmp(e->issuer, "example.com") == 0 && strcmp(e->account, "alice@example.com") == 0,
           "URI email label becomes issuer domain");
    otp_entry_free(e);

    // Invalid URIs.
    err = NULL;
    e = otp_entry_from_uri("otpauth://hotp/Example:alice?secret=GEZDGNBVGY3TQOJQ&counter=1", &err);
    EXPECT(e == NULL && err != NULL, "HOTP URI refused");
    g_clear_pointer(&err, g_free);
    e = otp_entry_from_uri("https://example.com/?secret=GEZDGNBVGY3TQOJQ", &err);
    EXPECT(e == NULL && err != NULL, "non-otpauth URI refused");
    g_clear_pointer(&err, g_free);
    e = otp_entry_from_uri("otpauth://totp/Example:alice?issuer=Example", &err);
    EXPECT(e == NULL && err != NULL && strstr(err, "GEZD") == NULL, "URI without secret refused");
    g_clear_pointer(&err, g_free);
    e = otp_entry_from_uri("otpauth://totp/Example:alice?secret=not!base32", &err);
    EXPECT(e == NULL && err != NULL && strstr(err, "not!base32") == NULL, "URI bad secret refused, secret not echoed");
    g_clear_pointer(&err, g_free);
    e = otp_entry_from_uri("otpauth://totp/Example:alice?secret=GEZDGNBVGY3TQOJQ&digits=5", &err);
    EXPECT(e == NULL && err != NULL, "URI 5 digits refused");
    g_clear_pointer(&err, g_free);
    e = otp_entry_from_uri("otpauth://totp/Example:alice?secret=GEZDGNBVGY3TQOJQ&algorithm=MD5", &err);
    EXPECT(e == NULL && err != NULL, "URI MD5 refused");
    g_clear_pointer(&err, g_free);
    e = otp_entry_from_uri("not a uri at all", &err);
    EXPECT(e == NULL && err != NULL, "garbage URI refused");
    g_clear_pointer(&err, g_free);
    e = otp_entry_from_uri("", &err);
    EXPECT(e == NULL && err != NULL, "empty URI refused");
    g_clear_pointer(&err, g_free);

    // ── Manual entries ──────────────────────────────────────────────────────
    e = otp_entry_new("", "alice", "GEZDGNBVGY3TQOJQ", 6, 30, OTP_ALGO_SHA1, &err);
    EXPECT(e == NULL && err != NULL, "entry without issuer refused");
    g_clear_pointer(&err, g_free);
    e = otp_entry_new("Example", "alice", "bad!", 6, 30, OTP_ALGO_SHA1, &err);
    EXPECT(e == NULL && err != NULL && strstr(err, "bad!") == NULL, "entry bad secret refused");
    g_clear_pointer(&err, g_free);
    e = otp_entry_new("Example", "alice", "GEZD-GNBV GY3T", 6, 30, OTP_ALGO_SHA1, &err);
    EXPECT(e != NULL && err == NULL && strcmp(e->secret, "GEZDGNBVGY3T") == 0, "manual entry normalizes secret");
    otp_entry_free(e);

    // ── Store round trip ────────────────────────────────────────────────────
    e = otp_entry_new("Example\tCo", "alice@example.com", "GEZDGNBVGY3TQOJQ", 8, 30, OTP_ALGO_SHA512, &err);
    e->id = g_strdup("id-1");
    char *store = otp_entry_to_store(e);
    EXPECT(store != NULL && strchr(store, '\n') == NULL, "store is single line");
    OtpEntry *back = otp_entry_from_store(store);
    EXPECT(back != NULL, "store parsed back");
    EXPECT(back != NULL && strcmp(back->id, "id-1") == 0 && strcmp(back->issuer, "Example Co") == 0 &&
               strcmp(back->account, "alice@example.com") == 0 &&
               strcmp(back->secret, "GEZDGNBVGY3TQOJQ") == 0 && back->digits == 8 &&
               back->period == 30 && back->algorithm == OTP_ALGO_SHA512,
           "store round trip fields");
    otp_entry_free(back);
    otp_entry_free(e);
    g_free(store);
    EXPECT(otp_entry_from_store("garbage") == NULL, "bad store refused");
    EXPECT(otp_entry_from_store(NULL) == NULL, "null store refused");

    // ── Host matching ───────────────────────────────────────────────────────
    struct {
        const char *issuer;
        const char *account;
        const char *host;
        gboolean want;
        const char *what;
    } match_cases[] = {
        {"example.com", "alice", "example.com", TRUE, "exact issuer host"},
        {"GitHub", "octocat", "github.com", TRUE, "brand issuer matches domain"},
        {"Google LLC", "me", "accounts.google.com", TRUE, "issuer word matches subdomain"},
        {"Example Co", "alice@example.com", "login.example.com", TRUE, "email domain matches"},
        {"https://www.example.com/", "", "example.com", TRUE, "issuer URL normalized"},
        {"example.com", "alice", "example.com.evil.test", FALSE, "suffix attack refused"},
        {"example.com", "alice", "notexample.com", FALSE, "prefix attack refused"},
        {"Example", "alice", "unrelated.org", FALSE, "unrelated host refused"},
        {"", "alice@example.com", "other.org", FALSE, "unrelated email host refused"},
        {"", "", "example.com", FALSE, "empty entry refused"},
    };
    for (gsize i = 0; i < G_N_ELEMENTS(match_cases); i++) {
        OtpEntry *m = g_new0(OtpEntry, 1);
        m->issuer = g_strdup(match_cases[i].issuer);
        m->account = g_strdup(match_cases[i].account);
        gboolean got = otp_entry_matches_host(m, match_cases[i].host);
        EXPECT(got == match_cases[i].want, match_cases[i].what);
        otp_entry_free(m);
    }
    EXPECT(otp_entry_matches_host(NULL, "example.com") == FALSE, "null entry no match");
    {
        OtpEntry *m = g_new0(OtpEntry, 1);
        m->issuer = g_strdup("example.com");
        EXPECT(otp_entry_matches_host(m, NULL) == FALSE, "null host no match");
        EXPECT(otp_entry_matches_host(m, "") == FALSE, "empty host no match");
        otp_entry_free(m);
    }

    // ── Keyring degradation (no Secret Service in headless tests) ───────────
    OtpSecrets *vault = otp_secrets_new_for_profile("otp-unit-test-profile");
    EXPECT(vault != NULL, "otp secrets can be created without a running service");
    GPtrArray *entries = otp_secrets_list(vault);
    EXPECT(entries != NULL && entries->len == 0, "listing degrades to empty without a keyring");
    otp_entries_free(entries);
    otp_secrets_free(vault);

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("otp: all passed\n");
    return 0;
}
