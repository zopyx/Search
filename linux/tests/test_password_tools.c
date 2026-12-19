#include "password_tools.h"

#include <math.h>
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

static gboolean has_class(const char *s, guint bit) {
    const char *sets[] = {
        [0] = "abcdefghijklmnopqrstuvwxyz",
        [1] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ",
        [2] = "0123456789",
        [3] = "!@#$%^&*()-_=+[]{};:,.<>?/~",
    };
    const char *set = NULL;
    if (bit == PW_CHAR_LOWER) set = sets[0];
    if (bit == PW_CHAR_UPPER) set = sets[1];
    if (bit == PW_CHAR_DIGITS) set = sets[2];
    if (bit == PW_CHAR_SYMBOLS) set = sets[3];
    for (const char *p = s; *p; p++) {
        if (strchr(set, *p) != NULL) return TRUE;
    }
    return FALSE;
}

static gboolean only_classes(const char *s, guint classes) {
    for (const char *p = s; *p; p++) {
        gboolean ok = FALSE;
        if ((classes & PW_CHAR_LOWER) && *p >= 'a' && *p <= 'z') ok = TRUE;
        if ((classes & PW_CHAR_UPPER) && *p >= 'A' && *p <= 'Z') ok = TRUE;
        if ((classes & PW_CHAR_DIGITS) && *p >= '0' && *p <= '9') ok = TRUE;
        if ((classes & PW_CHAR_SYMBOLS) && strchr("!@#$%^&*()-_=+[]{};:,.<>?/~", *p)) ok = TRUE;
        if (!ok) return FALSE;
    }
    return TRUE;
}

int main(void) {
    // ── generator ───────────────────────────────────────────────────────────
    EXPECT(password_charset_size(PW_CHAR_LOWER) == 26, "lower pool is 26");
    EXPECT(password_charset_size(PW_CHAR_UPPER) == 26, "upper pool is 26");
    EXPECT(password_charset_size(PW_CHAR_DIGITS) == 10, "digit pool is 10");
    EXPECT(password_charset_size(PW_CHAR_SYMBOLS) > 20, "symbol pool");
    EXPECT(password_charset_size(PW_CHAR_DEFAULT) ==
               password_charset_size(PW_CHAR_LOWER) + password_charset_size(PW_CHAR_UPPER) +
                   password_charset_size(PW_CHAR_DIGITS) + password_charset_size(PW_CHAR_SYMBOLS),
           "default pool adds up");

    double bits = password_entropy_bits(16, PW_CHAR_LOWER | PW_CHAR_UPPER | PW_CHAR_DIGITS);
    EXPECT(fabs(bits - 16.0 * log2(62.0)) < 0.0001, "entropy of 16 chars from 62");
    EXPECT(password_entropy_bits(0, PW_CHAR_DEFAULT) == 0.0, "zero length entropy");
    EXPECT(strcmp(password_strength_label(20.0), "Weak") == 0, "weak label");
    EXPECT(strcmp(password_strength_label(60.0), "Fair") == 0, "fair label");
    EXPECT(strcmp(password_strength_label(80.0), "Good") == 0, "good label");
    EXPECT(strcmp(password_strength_label(120.0), "Strong") == 0, "strong label");

    char *err = NULL;
    EXPECT(!password_generator_validate(3, PW_CHAR_DEFAULT, &err), "too short rejected");
    EXPECT(err != NULL && strstr(err, "Length") != NULL, "too short message");
    g_clear_pointer(&err, g_free);
    EXPECT(!password_generator_validate(129, PW_CHAR_DEFAULT, &err), "too long rejected");
    g_clear_pointer(&err, g_free);
    EXPECT(!password_generator_validate(16, 0, &err), "no classes rejected");
    EXPECT(err != NULL, "no classes message");
    g_clear_pointer(&err, g_free);

    GRand *rand = g_rand_new_with_seed(12345);
    char *p1 = password_generate_from_rand(20, PW_CHAR_DEFAULT, rand, &err);
    char *p2 = password_generate_from_rand(20, PW_CHAR_DEFAULT, rand, &err);
    EXPECT(err == NULL, "generator succeeds");
    EXPECT(p1 != NULL && strlen(p1) == 20, "generated length");
    EXPECT(p2 != NULL && strlen(p2) == 20, "second generated length");
    EXPECT(p1 != NULL && strcmp(p1, p2) != 0, "two generated differ");
    EXPECT(p1 != NULL && has_class(p1, PW_CHAR_LOWER), "has lower");
    EXPECT(p1 != NULL && has_class(p1, PW_CHAR_UPPER), "has upper");
    EXPECT(p1 != NULL && has_class(p1, PW_CHAR_DIGITS), "has digits");
    EXPECT(p1 != NULL && has_class(p1, PW_CHAR_SYMBOLS), "has symbols");
    EXPECT(p1 != NULL && only_classes(p1, PW_CHAR_DEFAULT), "only selected classes");
    g_free(p1);
    g_free(p2);

    // Every selected class even at the minimum length.
    for (int i = 0; i < 50; i++) {
        char *p = password_generate_from_rand(4, PW_CHAR_DEFAULT, rand, &err);
        EXPECT(p != NULL && has_class(p, PW_CHAR_LOWER) && has_class(p, PW_CHAR_UPPER) &&
                   has_class(p, PW_CHAR_DIGITS) && has_class(p, PW_CHAR_SYMBOLS),
               "length 4 has all classes");
        g_free(p);
    }
    // Only digits requested.
    char *digits = password_generate_from_rand(12, PW_CHAR_DIGITS, rand, &err);
    EXPECT(digits != NULL && strlen(digits) == 12 && only_classes(digits, PW_CHAR_DIGITS), "digits only");
    g_free(digits);
    g_rand_free(rand);

    char *fresh = password_generate(16, PW_CHAR_DEFAULT, &err);
    EXPECT(fresh != NULL && strlen(fresh) == 16, "public generate");
    g_free(fresh);
    EXPECT(password_generate(2, PW_CHAR_DEFAULT, &err) == NULL, "invalid generate returns null");
    g_clear_pointer(&err, g_free);

    // ── origin and validation ───────────────────────────────────────────────
    char *o = password_origin_from_text("https://www.Example.com/login?x=1");
    EXPECT(o != NULL && strcmp(o, "example.com") == 0, "origin from https www");
    g_free(o);
    o = password_origin_from_text("  example.com/path  ");
    EXPECT(o != NULL && strcmp(o, "example.com") == 0, "origin from bare host");
    g_free(o);
    o = password_origin_from_text("http://sub.example.com:8080/a");
    EXPECT(o != NULL && strcmp(o, "sub.example.com") == 0, "origin keeps subdomain drops port");
    g_free(o);
    EXPECT(password_origin_from_text("ftp://example.com") == NULL, "ftp rejected");
    EXPECT(password_origin_from_text("") == NULL, "empty origin rejected");
    EXPECT(password_origin_from_text("not a url") == NULL, "spaces rejected");

    EXPECT(password_validate("example.com", "alice", "secret", &err), "valid login");
    EXPECT(err == NULL, "valid login has no error");
    EXPECT(!password_validate(NULL, "alice", "secret", &err), "missing origin rejected");
    EXPECT(err != NULL && strstr(err, "Site") != NULL, "missing origin message");
    g_clear_pointer(&err, g_free);
    EXPECT(!password_validate("example.com", "alice", "", &err), "empty password rejected");
    EXPECT(err != NULL && strstr(err, "Password") != NULL, "empty password message");
    g_clear_pointer(&err, g_free);
    EXPECT(!password_validate("exa mple.com", "alice", "secret", &err), "origin with space rejected");
    g_clear_pointer(&err, g_free);
    EXPECT(password_validate("example.com", "", "secret", &err), "empty username allowed");
    g_clear_pointer(&err, g_free);

    EXPECT(password_login_matches("example.com", "alice", ""), "empty query matches");
    EXPECT(password_login_matches("example.com", "alice", "EXAM"), "site case-insensitive");
    EXPECT(password_login_matches("example.com", "alice", "lic"), "username substring");
    EXPECT(!password_login_matches("example.com", "alice", "bob"), "no match");

    // ── CSV import ──────────────────────────────────────────────────────────
    const char *chrome =
        "\xEF\xBB\xBFname,url,username,password,note\r\n"
        "Example,https://www.example.com/login,alice,\"p,w\"\"x\",note\r\n"
        "Two,https://two.example.org/,bob@example.org,\"line1\nline2\",\r\n"
        "Multi,http://sub.three.example.net:8080/,carol,third\r\n";
    PasswordImport *im = password_import_csv(chrome);
    EXPECT(im->credentials->len == 3, "chrome csv imports three");
    EXPECT(im->errors->len == 0, "chrome csv no errors");
    EXPECT(im->rows == 3, "three rows counted");
    if (im->credentials->len == 3) {
        ImportedCredential *a = g_ptr_array_index(im->credentials, 0);
        EXPECT(strcmp(a->origin, "example.com") == 0, "csv first origin");
        EXPECT(strcmp(a->username, "alice") == 0, "csv first user");
        EXPECT(strcmp(a->password, "p,w\"x") == 0, "csv quoted comma and quote");
        EXPECT(a->line == 2, "csv first line");
        ImportedCredential *b = g_ptr_array_index(im->credentials, 1);
        EXPECT(strcmp(b->origin, "two.example.org") == 0, "csv second origin");
        EXPECT(strcmp(b->password, "line1\nline2") == 0, "csv newline inside quotes");
        ImportedCredential *c = g_ptr_array_index(im->credentials, 2);
        EXPECT(strcmp(c->origin, "sub.three.example.net") == 0, "csv subdomain and port");
    }
    password_import_free(im);

    const char *headerless = "https://a.example.com,u1,p1\nexample.net,u2,p2\n";
    im = password_import_csv(headerless);
    EXPECT(im->credentials->len == 2, "headerless imports two");
    EXPECT(im->errors->len == 0, "headerless no errors");
    password_import_free(im);

    const char *headerless2 = "a.example.com,u1,p1\n";
    im = password_import_csv(headerless2);
    EXPECT(im->credentials->len == 1, "headerless bare host");
    password_import_free(im);

    // Arc/Dia/Brave style header without name, extra columns, and errors.
    const char *messy =
        "origin,login,secret,extra\n"
        "https://ok.example.com,user,\"secretvalue\",x\n"
        "not a url,user2,supersecret\n"
        "https://x.example.com,user3,\n"
        "https://x.example.com,user4,pass\n"
        "https://x.example.com,user4,pass\n"
        "https://short.example.com\n"
        "https://q.example.com,\"bad\"quote,pw\n"
        "https://z.example.com,user5,\"unterminated\n";
    im = password_import_csv(messy);
    EXPECT(im->credentials->len == 2, "messy imports only valid rows");
    EXPECT(im->errors->len == 6, "messy reports each bad row");
    if (im->credentials->len == 2) {
        ImportedCredential *a = g_ptr_array_index(im->credentials, 0);
        EXPECT(strcmp(a->origin, "ok.example.com") == 0, "alias header origin");
        EXPECT(strcmp(a->username, "user") == 0, "alias header login");
        EXPECT(strcmp(a->password, "secretvalue") == 0, "alias header secret");
        ImportedCredential *b = g_ptr_array_index(im->credentials, 1);
        EXPECT(strcmp(b->origin, "x.example.com") == 0, "later valid row imported");
        EXPECT(strcmp(b->username, "user4") == 0, "later valid user");
    }
    for (guint i = 0; i < im->errors->len; i++) {
        PasswordImportError *e = g_ptr_array_index(im->errors, i);
        EXPECT(e->line > 1, "error line recorded");
        EXPECT(strstr(e->message, "supersecret") == NULL, "error does not leak password");
        EXPECT(strstr(e->message, "secretvalue") == NULL, "error does not leak second password");
    }
    password_import_free(im);

    // Missing header column is reported and stops the import.
    im = password_import_csv("name,url,username\nhttps://a.example.com,u,p\n");
    EXPECT(im->credentials->len == 0, "bad header imports nothing");
    EXPECT(im->errors->len == 1, "bad header reports error");
    if (im->errors->len == 1) {
        PasswordImportError *e = g_ptr_array_index(im->errors, 0);
        EXPECT(strstr(e->message, "password") != NULL, "missing password column named");
    }
    password_import_free(im);

    // Quoted spaces and empty username are fine; blank lines ignored.
    im = password_import_csv("url,username,password\n\nhttps://a.example.com,,\"  spaced  \"\n");
    EXPECT(im->credentials->len == 1, "blank lines skipped");
    EXPECT(im->errors->len == 0, "spaced password ok");
    if (im->credentials->len == 1) {
        ImportedCredential *a = g_ptr_array_index(im->credentials, 0);
        EXPECT(strcmp(a->username, "") == 0, "empty username allowed");
        EXPECT(strcmp(a->password, "  spaced  ") == 0, "password whitespace preserved");
    }
    password_import_free(im);

    im = password_import_csv(NULL);
    EXPECT(im->credentials->len == 0 && im->errors->len == 0, "null csv empty");
    password_import_free(im);

    // ── one-time codes ──────────────────────────────────────────────────────
    struct {
        const char *text;
        const char *want;
        const char *what;
    } otp_cases[] = {
        {"123456", "123456", "bare six digits"},
        {" 004821 \n", "004821", "bare code with whitespace"},
        {"1234", "1234", "bare four digits"},
        {"Your code is 123456.", "123456", "sentence with code"},
        {"Ihr Code lautet: 654321", "654321", "case-insensitive keyword"},
        {"Code: 123456 (valid for 10 minutes)", "123456", "short number ignored"},
        {"G-123456 is your Google verification code", "123456", "hyphenated prefix"},
        {"One-time code 99887766", "99887766", "eight digit code"},
        {"Your code is 123456 or 654321", NULL, "two codes ambiguous"},
        {"Code 123456, code 123456", NULL, "repeated code still ambiguous"},
        {"Your code is 123456789", NULL, "overlong digit run refused"},
        {"Call 1234567890 for your code", NULL, "phone number refused"},
        {"abc123456 is your code", NULL, "embedded digits refused"},
        {"Your code is 123 and 456", NULL, "too short refused"},
        {"Order 2024-12-17", NULL, "date without keyword refused"},
        {"Order 2024-12-17, code 123456", NULL, "date plus code ambiguous"},
        {"https://example.com/?code=123456", NULL, "URL refused"},
        {"mail user@example.com code 123456", NULL, "email refused"},
        {"No code here", NULL, "keyword without digits"},
        {"123", NULL, "bare three digits"},
        {"123456789", NULL, "bare nine digits"},
        {"", NULL, "empty text"},
        {NULL, NULL, "null text"},
        // Grouped codes, alphanumeric codes and German wording.
        {"123 456", "123456", "bare spaced groups"},
        {"123-456", "123456", "bare hyphen groups"},
        {" 1234-5678 ", "12345678", "bare four digit groups"},
        {"Your code is 123 456", "123456", "grouped code in sentence"},
        {"Verification code: 123-456", "123456", "hyphenated code with keyword"},
        {"Your code is A7B9C2", "A7B9C2", "alphanumeric code"},
        {"Bestätigungscode: 654321", "654321", "German compound keyword"},
        {"Ihr Sicherheitscode lautet 778899", "778899", "German security code"},
        {"Ihre TAN: 4711", "4711", "German TAN"},
        {"TAN 123456", "123456", "leading German TAN"},
        {"Einmalcode 445566", "445566", "German one-time code"},
        {"Ihr Verifizierungscode ist 192837", "192837", "German verification code"},
        {"Your code is A1B2C3 or 4D5E6F", NULL, "two alphanumeric codes ambiguous"},
        {"Your code is A7B9C2 and 123456", NULL, "alphanumeric plus numeric ambiguous"},
        {"Discount code: save 5000%", NULL, "percentage after number ignored"},
        {"Ihr Code kostet 12 € und gilt noch", NULL, "currency after short number ignored"},
        {"Your code is $1234", NULL, "currency before number ignored"},
        {"Ihr Code gilt am 2024-12-17", NULL, "date in keyword sentence refused"},
        {"Order 2024-12-17", NULL, "date without keyword refused"},
        {"Your code is abc123456", NULL, "nine char alphanumeric refused"},
        {"Your code is abcdef", NULL, "letters only refused"},
        {"Your code is 12ab", NULL, "short alphanumeric refused"},
        {"Your code is A1B", NULL, "three char alphanumeric refused"},
        {"Instant 123456", NULL, "TAN inside word does not count"},
        {"Please Tanz 123456", NULL, "TAN prefix word does not count"},
        {"Your code is 123456-7890", NULL, "digit range refused"},
    };
    for (gsize i = 0; i < G_N_ELEMENTS(otp_cases); i++) {
        char *got = password_otp_from_text(otp_cases[i].text);
        if (otp_cases[i].want == NULL) {
            EXPECT(got == NULL, otp_cases[i].what);
        } else {
            EXPECT(got != NULL && strcmp(got, otp_cases[i].want) == 0, otp_cases[i].what);
        }
        g_free(got);
    }

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("password_tools: all passed\n");
    return 0;
}
