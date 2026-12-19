#include "password_tools.h"

#include <math.h>
#include <string.h>

static const char lower_chars[] = "abcdefghijklmnopqrstuvwxyz";
static const char upper_chars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
static const char digit_chars[] = "0123456789";
static const char symbol_chars[] = "!@#$%^&*()-_=+[]{};:,.<>?/~";

static const char *class_chars(guint bit) {
    switch (bit) {
    case PW_CHAR_LOWER: return lower_chars;
    case PW_CHAR_UPPER: return upper_chars;
    case PW_CHAR_DIGITS: return digit_chars;
    case PW_CHAR_SYMBOLS: return symbol_chars;
    default: return "";
    }
}

static const guint class_bits[] = {PW_CHAR_LOWER, PW_CHAR_UPPER, PW_CHAR_DIGITS, PW_CHAR_SYMBOLS};

unsigned int password_charset_size(guint classes) {
    unsigned int size = 0;
    for (guint i = 0; i < G_N_ELEMENTS(class_bits); i++) {
        if (classes & class_bits[i]) size += (unsigned int)strlen(class_chars(class_bits[i]));
    }
    return size;
}

double password_entropy_bits(int length, guint classes) {
    unsigned int pool = password_charset_size(classes);
    if (length <= 0 || pool < 2) return 0.0;
    return (double)length * (log((double)pool) / log(2.0));
}

const char *password_strength_label(double bits) {
    if (bits < 50.0) return "Weak";
    if (bits < 70.0) return "Fair";
    if (bits < 90.0) return "Good";
    return "Strong";
}

static void set_error(char **error_out, const char *message) {
    if (error_out != NULL) *error_out = g_strdup(message);
}

gboolean password_generator_validate(int length, guint classes, char **error_out) {
    if (classes == 0 || (classes & ~PW_CHAR_DEFAULT) != 0) {
        set_error(error_out, "Pick at least one character class.");
        return FALSE;
    }
    if (length < PW_LENGTH_MIN || length > PW_LENGTH_MAX) {
        char *msg = g_strdup_printf("Length must be between %d and %d.", PW_LENGTH_MIN, PW_LENGTH_MAX);
        set_error(error_out, msg);
        g_free(msg);
        return FALSE;
    }
    int selected = 0;
    for (guint i = 0; i < G_N_ELEMENTS(class_bits); i++) {
        if (classes & class_bits[i]) selected++;
    }
    if (length < selected) {
        set_error(error_out, "Length is too short for the selected character classes.");
        return FALSE;
    }
    return TRUE;
}

char *password_generate_from_rand(int length, guint classes, GRand *rand, char **error_out) {
    if (!password_generator_validate(length, classes, error_out)) return NULL;
    if (rand == NULL) {
        set_error(error_out, "No random source.");
        return NULL;
    }
    GString *pool = g_string_new(NULL);
    for (guint i = 0; i < G_N_ELEMENTS(class_bits); i++) {
        if (classes & class_bits[i]) g_string_append(pool, class_chars(class_bits[i]));
    }
    char *out = g_new(char, (gsize)length + 1);
    int pos = 0;
    // One character from each selected class first, so none can be missing.
    for (guint i = 0; i < G_N_ELEMENTS(class_bits); i++) {
        if (!(classes & class_bits[i])) continue;
        const char *set = class_chars(class_bits[i]);
        int len = (int)strlen(set);
        out[pos++] = set[g_rand_int_range(rand, 0, len)];
    }
    int pool_len = (int)pool->len;
    while (pos < length) {
        out[pos++] = pool->str[g_rand_int_range(rand, 0, pool_len)];
    }
    // Shuffle so the guaranteed characters are not always at the front.
    for (int i = length - 1; i > 0; i--) {
        int j = g_rand_int_range(rand, 0, i + 1);
        char tmp = out[i];
        out[i] = out[j];
        out[j] = tmp;
    }
    out[length] = '\0';
    g_string_free(pool, TRUE);
    return out;
}

char *password_generate(int length, guint classes, char **error_out) {
    GRand *rand = g_rand_new(); // seeded from the system's random source
    char *out = password_generate_from_rand(length, classes, rand, error_out);
    g_rand_free(rand);
    return out;
}

// ── logins ──────────────────────────────────────────────────────────────────

char *password_origin_from_text(const char *text) {
    if (text == NULL) return NULL;
    char *trimmed = g_strstrip(g_strdup(text));
    if (trimmed[0] == '\0' || strpbrk(trimmed, " \t\r\n") != NULL) {
        g_free(trimmed);
        return NULL;
    }
    char *candidate = strstr(trimmed, "://") != NULL ? g_strdup(trimmed)
                                                     : g_strdup_printf("https://%s", trimmed);
    char *out = NULL;
    GUri *uri = g_uri_parse(candidate, G_URI_FLAGS_NONE, NULL);
    if (uri != NULL) {
        const char *scheme = g_uri_get_scheme(uri);
        const char *host = g_uri_get_host(uri);
        if (scheme != NULL && host != NULL && host[0] != '\0' &&
            (g_ascii_strcasecmp(scheme, "http") == 0 || g_ascii_strcasecmp(scheme, "https") == 0)) {
            out = g_ascii_strdown(host, -1);
            if (g_str_has_prefix(out, "www.")) {
                memmove(out, out + 4, strlen(out + 4) + 1);
            }
            if (out[0] == '\0') {
                g_free(out);
                out = NULL;
            }
        }
        g_uri_unref(uri);
    }
    g_free(candidate);
    g_free(trimmed);
    return out;
}

gboolean password_validate(const char *origin, const char *username, const char *password,
                           char **error_out) {
    if (origin == NULL || origin[0] == '\0') {
        set_error(error_out, "Site is required.");
        return FALSE;
    }
    if (strpbrk(origin, " \t\r\n/\\") != NULL) {
        set_error(error_out, "Site must be a host name, not a URL.");
        return FALSE;
    }
    if (username != NULL && strlen(username) > 1024) {
        set_error(error_out, "Username is too long.");
        return FALSE;
    }
    if (password == NULL || password[0] == '\0') {
        set_error(error_out, "Password is required.");
        return FALSE;
    }
    if (strlen(password) > 4096) {
        set_error(error_out, "Password is too long.");
        return FALSE;
    }
    return TRUE;
}

gboolean password_login_matches(const char *origin, const char *username, const char *query) {
    if (query == NULL || query[0] == '\0') return TRUE;
    char *needle = g_utf8_casefold(query, -1);
    char *o = g_utf8_casefold(origin ? origin : "", -1);
    char *u = g_utf8_casefold(username ? username : "", -1);
    gboolean match = strstr(o, needle) != NULL || strstr(u, needle) != NULL;
    g_free(o);
    g_free(u);
    g_free(needle);
    return match;
}

// ── one-time codes ──────────────────────────────────────────────────────────

static gboolean ascii_all_digits(const char *text, gsize len) {
    if (len == 0) return FALSE;
    for (gsize i = 0; i < len; i++) {
        if (!g_ascii_isdigit(text[i])) return FALSE;
    }
    return TRUE;
}

static gboolean followed_by_currency(const char *p) {
    if (p == NULL || *p == '\0') return FALSE;
    return *p == '%' || *p == '$' || g_str_has_prefix(p, "\xe2\x82\xac") ||
           g_str_has_prefix(p, "\xc2\xa3") || g_str_has_prefix(p, "\xc2\xa5");
}

static gboolean preceded_by_currency(const char *base, const char *start) {
    if (start <= base) return FALSE;
    if (start[-1] == '$') return TRUE;
    // Currency symbols are multi-byte UTF-8: € (E2 82 AC), £ (C2 A3), ¥ (C2 A5).
    static const char *const symbols[] = {"\xe2\x82\xac", "\xc2\xa3", "\xc2\xa5"};
    for (gsize i = 0; i < G_N_ELEMENTS(symbols); i++) {
        gsize n = strlen(symbols[i]);
        if ((gsize)(start - base) >= n && memcmp(start - n, symbols[i], n) == 0) return TRUE;
    }
    return FALSE;
}

// A code written in equal groups ("123 456", "123-456", "1234 5678") starting
// at p. Returns the total number of digits (4-8) and sets *consumed to the
// number of bytes the grouped token spans, or 0 when p is not grouped.
static gsize grouped_digits_at(const char *p, gsize *consumed) {
    *consumed = 0;
    const char *q = p;
    while (g_ascii_isdigit(*q)) q++;
    gsize group = (gsize)(q - p);
    if (group < 3 || group > 4) return 0;
    gsize total = group;
    const char *end = q;
    while ((*end == ' ' || *end == '-') && g_ascii_isdigit(end[1])) {
        const char *g = end + 1;
        gsize n = 0;
        while (g_ascii_isdigit(g[n])) n++;
        if (n != group) return 0;
        // Another group must not follow with a different length.
        total += n;
        if (total > 8) return 0;
        end = g + n;
    }
    if (q == end) return 0; // only one group: a plain digit run
    if (g_ascii_isalnum(*end)) return 0;
    *consumed = (gsize)(end - p);
    return total;
}

static char *digits_without_separators(const char *text, gsize len) {
    GString *out = g_string_new(NULL);
    for (gsize i = 0; i < len; i++) {
        if (g_ascii_isdigit(text[i])) g_string_append_c(out, text[i]);
    }
    return g_string_free(out, FALSE);
}

// Text must name a code ("code", "verification", "OTP", "passcode",
// "one-time", "2FA", "MFA", "authenticator"; German words like
// "Bestätigungscode", "Einmalcode", "Sicherheitscode" and the standalone TAN).
static gboolean otp_text_has_keyword(const char *trimmed) {
    char *folded = g_utf8_casefold(trimmed, -1);
    gboolean has_keyword = strstr(folded, "code") != NULL || strstr(folded, "otp") != NULL ||
                           strstr(folded, "passcode") != NULL ||
                           strstr(folded, "verification") != NULL || strstr(folded, "verify") != NULL ||
                           strstr(folded, "verifizier") != NULL || strstr(folded, "one-time") != NULL ||
                           strstr(folded, "2fa") != NULL || strstr(folded, "mfa") != NULL ||
                           strstr(folded, "authenticator") != NULL ||
                           strstr(folded, "authentifizierung") != NULL ||
                           strstr(folded, "best\xc3\xa4tigungs") != NULL ||
                           strstr(folded, "einmal") != NULL || strstr(folded, "sicherheits") != NULL;
    if (!has_keyword) {
        // "TAN" (German transaction number) only as a whole word, so words
        // like "instant" or "Tanz" do not count.
        const char *p = folded;
        while ((p = strstr(p, "tan")) != NULL) {
            gboolean left_ok = (p == folded) || !g_ascii_isalnum(p[-1]);
            gboolean right_ok = !g_ascii_isalnum(p[3]);
            if (left_ok && right_ok) {
                has_keyword = TRUE;
                break;
            }
            p += 3;
        }
    }
    g_free(folded);
    return has_keyword;
}

char *password_otp_from_text(const char *text) {
    if (text == NULL) return NULL;
    char *trimmed = g_strstrip(g_strdup(text));
    gsize len = strlen(trimmed);
    if (len == 0) {
        g_free(trimmed);
        return NULL;
    }
    // A link or a mail address is not a pasted code, even when it has "code=".
    if (strstr(trimmed, "://") != NULL || strchr(trimmed, '@') != NULL) {
        g_free(trimmed);
        return NULL;
    }
    if (len >= 4 && len <= 8 && ascii_all_digits(trimmed, len)) return trimmed;
    // A bare grouped code such as "123 456" or "123-456" as the whole clipboard.
    gsize grouped_consumed = 0;
    gsize grouped_total = grouped_digits_at(trimmed, &grouped_consumed);
    if (grouped_total > 0 && grouped_consumed == len) {
        return digits_without_separators(trimmed, len);
    }
    if (!otp_text_has_keyword(trimmed)) {
        g_free(trimmed);
        return NULL;
    }

    char *found = NULL;
    gboolean ambiguous = FALSE;
    const char *p = trimmed;
    while (*p && !ambiguous) {
        if (!g_ascii_isalnum(*p)) {
            p++;
            continue;
        }
        const char *start = p;
        gboolean standalone = start == trimmed || !g_ascii_isalnum(start[-1]);
        if (g_ascii_isdigit(*p)) {
            gsize consumed = 0;
            gsize total = standalone ? grouped_digits_at(p, &consumed) : 0;
            if (total > 0 && total >= 4 && total <= 8) {
                const char *end = p + consumed;
                if (!preceded_by_currency(trimmed, start) && !followed_by_currency(end)) {
                    if (found != NULL) {
                        ambiguous = TRUE;
                        break;
                    }
                    found = digits_without_separators(p, consumed);
                }
                p = end;
                continue;
            }
        }
        while (g_ascii_isalnum(*p)) p++;
        gsize token_len = (gsize)(p - start);
        gboolean end_ok = *p == '\0' || !g_ascii_isalnum(*p);
        if (!standalone || !end_ok) continue;
        if (ascii_all_digits(start, token_len)) {
            if (token_len > 8) {
                ambiguous = TRUE;
                break;
            }
            if (token_len < 4) continue; // "10 minutes", "2FA" style short numbers
            if (preceded_by_currency(trimmed, start) || followed_by_currency(p)) continue;
            // A number joined to another by "-" or "/" is a date or a range,
            // not a verification code ("Ihr Code gilt am 2024-12-17").
            gboolean date_like = (*p == '-' || *p == '/') && g_ascii_isdigit(p[1]);
            if (!date_like && start - trimmed >= 2 && (start[-1] == '-' || start[-1] == '/') &&
                g_ascii_isdigit(start[-2]))
                date_like = TRUE;
            if (date_like) {
                ambiguous = TRUE;
                break;
            }
            if (found != NULL) {
                ambiguous = TRUE;
                break;
            }
            found = g_strndup(start, token_len);
        } else {
            // Alphanumeric code: 6-8 characters with at least two digits and
            // two letters, e.g. "A7B9C2" in "Your code is A7B9C2".
            gsize digits = 0;
            gsize letters = 0;
            for (const char *q = start; q < p; q++) {
                if (g_ascii_isdigit(*q)) digits++;
                else letters++;
            }
            if (token_len < 6 || token_len > 8 || digits < 2 || letters < 2) continue;
            if (preceded_by_currency(trimmed, start) || followed_by_currency(p)) continue;
            if (found != NULL) {
                ambiguous = TRUE;
                break;
            }
            found = g_strndup(start, token_len);
        }
    }
    g_free(trimmed);
    if (ambiguous) {
        g_free(found);
        return NULL;
    }
    return found;
}

// ── CSV parsing ─────────────────────────────────────────────────────────────

typedef struct {
    GPtrArray *fields; // char*
    int line;
} CsvRecord;

static void csv_record_free(gpointer data) {
    CsvRecord *record = data;
    if (record == NULL) return;
    g_ptr_array_unref(record->fields);
    g_free(record);
}

static void import_error_free(gpointer data) {
    PasswordImportError *e = data;
    if (e == NULL) return;
    g_free(e->message);
    g_free(e);
}

static void parse_error_add(GPtrArray *errors, int line, const char *message) {
    PasswordImportError *e = g_new0(PasswordImportError, 1);
    e->line = line;
    e->message = g_strdup(message);
    g_ptr_array_add(errors, e);
}

static void csv_finish_record(GPtrArray *records, GPtrArray *fields, GString *field,
                              gboolean *record_started, gboolean *field_started,
                              gboolean *had_error, int record_line) {
    if (*had_error) {
        g_ptr_array_set_size(fields, 0);
        g_string_truncate(field, 0);
        *had_error = FALSE;
        *record_started = FALSE;
        *field_started = FALSE;
        return;
    }
    if (!*record_started && field->len == 0 && fields->len == 0) {
        *field_started = FALSE;
        return; // blank line
    }
    g_ptr_array_add(fields, g_strdup(field->str));
    g_string_truncate(field, 0);
    CsvRecord *record = g_new0(CsvRecord, 1);
    record->fields = g_ptr_array_new_with_free_func(g_free);
    while (fields->len > 0) g_ptr_array_add(record->fields, g_ptr_array_steal_index(fields, 0));
    record->line = record_line;
    g_ptr_array_add(records, record);
    *record_started = FALSE;
    *field_started = FALSE;
}

static void parse_csv_records(GPtrArray *records, GPtrArray *errors, const char *text) {
    const char *p = text;
    if (p == NULL) return;
    if ((unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF) p += 3;

    enum { CSV_NORMAL, CSV_QUOTED, CSV_AFTER_QUOTE } state = CSV_NORMAL;
    int line = 1;
    int record_line = 1;
    gboolean record_started = FALSE;
    gboolean field_started = FALSE;
    gboolean had_error = FALSE;
    gboolean record_error_reported = FALSE;

    GString *field = g_string_new(NULL);
    GPtrArray *fields = g_ptr_array_new_with_free_func(g_free);

    while (*p != '\0') {
        char c = *p;
        if (state == CSV_QUOTED) {
            if (c == '"') {
                if (p[1] == '"') {
                    g_string_append_c(field, '"');
                    p += 2;
                    continue;
                }
                state = CSV_AFTER_QUOTE;
                p++;
                continue;
            }
            if (c == '\r' || c == '\n') {
                if (c == '\r' && p[1] == '\n') p += 2;
                else p++;
                g_string_append_c(field, '\n');
                line++;
                continue;
            }
            g_string_append_c(field, c);
            p++;
            continue;
        }
        if (state == CSV_AFTER_QUOTE) {
            if (c == ',') {
                g_ptr_array_add(fields, g_strdup(field->str));
                g_string_truncate(field, 0);
                state = CSV_NORMAL;
                field_started = FALSE;
                record_started = TRUE;
                p++;
                continue;
            }
            if (c == '\r' || c == '\n') {
                if (c == '\r' && p[1] == '\n') p += 2;
                else p++;
                state = CSV_NORMAL;
                csv_finish_record(records, fields, field, &record_started, &field_started, &had_error,
                                  record_line);
                line++;
                record_line = line;
                record_error_reported = FALSE;
                continue;
            }
            if (c == ' ' || c == '\t') {
                p++;
                continue;
            }
            if (!had_error && !record_error_reported) {
                parse_error_add(errors, record_line, "Unexpected character after closing quote");
                had_error = TRUE;
                record_error_reported = TRUE;
            }
            g_string_append_c(field, c);
            state = CSV_NORMAL;
            p++;
            continue;
        }

        // CSV_NORMAL
        if (c == '"') {
            if (!field_started) {
                state = CSV_QUOTED;
                field_started = TRUE;
                record_started = TRUE;
                p++;
                continue;
            }
            if (!had_error && !record_error_reported) {
                parse_error_add(errors, record_line, "Unexpected quote in unquoted field");
                had_error = TRUE;
                record_error_reported = TRUE;
            }
            g_string_append_c(field, c);
            p++;
            continue;
        }
        if (c == ',') {
            g_ptr_array_add(fields, g_strdup(field->str));
            g_string_truncate(field, 0);
            field_started = FALSE;
            record_started = TRUE;
            p++;
            continue;
        }
        if (c == '\r' || c == '\n') {
            if (c == '\r' && p[1] == '\n') p += 2;
            else p++;
            csv_finish_record(records, fields, field, &record_started, &field_started, &had_error,
                              record_line);
            line++;
            record_line = line;
            record_error_reported = FALSE;
            continue;
        }
        g_string_append_c(field, c);
        field_started = TRUE;
        record_started = TRUE;
        p++;
    }

    if (state == CSV_QUOTED) {
        if (!had_error) parse_error_add(errors, record_line, "Unterminated quoted field");
    } else if (record_started || field->len > 0 || fields->len > 0) {
        csv_finish_record(records, fields, field, &record_started, &field_started, &had_error,
                          record_line);
    }
    g_string_free(field, TRUE);
    g_ptr_array_unref(fields);
}

static char *trimmed_field(GPtrArray *fields, int index) {
    if (index < 0 || (guint)index >= fields->len) return g_strdup("");
    return g_strstrip(g_strdup((const char *)g_ptr_array_index(fields, index)));
}

static int field_index(GPtrArray *fields, const char *const *aliases, gsize alias_count) {
    for (guint i = 0; i < fields->len; i++) {
        const char *name = g_ptr_array_index(fields, i);
        char *trim = g_strstrip(g_strdup(name ? name : ""));
        char *low = g_ascii_strdown(trim, -1);
        gboolean hit = FALSE;
        for (gsize j = 0; j < alias_count; j++) {
            if (strcmp(low, aliases[j]) == 0) {
                hit = TRUE;
                break;
            }
        }
        g_free(low);
        g_free(trim);
        if (hit) return (int)i;
    }
    return -1;
}

static gboolean all_fields_blank(GPtrArray *fields) {
    for (guint i = 0; i < fields->len; i++) {
        const char *s = g_ptr_array_index(fields, i);
        if (s == NULL) continue;
        while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') s++;
        if (*s != '\0') return FALSE;
    }
    return TRUE;
}

PasswordImport *password_import_csv(const char *text) {
    PasswordImport *result = g_new0(PasswordImport, 1);
    result->credentials = g_ptr_array_new();
    result->errors = g_ptr_array_new_with_free_func(import_error_free);
    if (text == NULL) return result;

    GPtrArray *records = g_ptr_array_new_with_free_func(csv_record_free);
    parse_csv_records(records, result->errors, text);

    static const char *const url_aliases[] = {"url", "website", "origin", "site", "host"};
    static const char *const user_aliases[] = {"username", "user", "login", "email"};
    static const char *const pass_aliases[] = {"password", "pass", "secret"};

    gboolean header_seen = FALSE;
    int url_col = 0, user_col = 1, pass_col = 2;
    GHashTable *seen = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);

    for (guint r = 0; r < records->len; r++) {
        CsvRecord *record = g_ptr_array_index(records, r);
        if (all_fields_blank(record->fields)) continue;

        if (!header_seen) {
            header_seen = TRUE;
            int u = field_index(record->fields, url_aliases, G_N_ELEMENTS(url_aliases));
            int un = field_index(record->fields, user_aliases, G_N_ELEMENTS(user_aliases));
            int pw = field_index(record->fields, pass_aliases, G_N_ELEMENTS(pass_aliases));
            if (u >= 0 || un >= 0 || pw >= 0) {
                if (u < 0) parse_error_add(result->errors, record->line, "Header is missing a url column");
                if (un < 0) parse_error_add(result->errors, record->line, "Header is missing a username column");
                if (pw < 0) parse_error_add(result->errors, record->line, "Header is missing a password column");
                if (u < 0 || un < 0 || pw < 0) break;
                url_col = u;
                user_col = un;
                pass_col = pw;
                continue;
            }
            // No header: the columns are url, username, password.
        }

        result->rows++;
        int need = MAX(url_col, MAX(user_col, pass_col)) + 1;
        if ((int)record->fields->len < need) {
            char *msg = g_strdup_printf("Row has %u columns, needs %d", record->fields->len, need);
            parse_error_add(result->errors, record->line, msg);
            g_free(msg);
            continue;
        }
        char *url = trimmed_field(record->fields, url_col);
        char *username = trimmed_field(record->fields, user_col);
        const char *raw_password = g_ptr_array_index(record->fields, pass_col);
        char *password = g_strdup(raw_password ? raw_password : "");
        char *origin = password_origin_from_text(url);
        gboolean ok = TRUE;
        const char *reason = NULL;
        char *verr = NULL;
        if (origin == NULL) {
            reason = "Invalid or missing URL";
            ok = FALSE;
        } else if (!password_validate(origin, username, password, &verr)) {
            reason = verr;
            ok = FALSE;
        }
        if (ok) {
            char *key = g_strdup_printf("%s\n%s", origin, username);
            if (g_hash_table_contains(seen, key)) {
                reason = "Duplicate login for this site and username";
                ok = FALSE;
            } else {
                g_hash_table_add(seen, g_strdup(key));
            }
            g_free(key);
        }
        if (!ok) {
            parse_error_add(result->errors, record->line, reason ? reason : "Invalid row");
        } else {
            ImportedCredential *cred = g_new0(ImportedCredential, 1);
            cred->origin = origin;
            cred->username = username;
            cred->password = password;
            cred->line = record->line;
            origin = NULL;
            username = NULL;
            password = NULL;
            g_ptr_array_add(result->credentials, cred);
        }
        g_free(verr);
        g_free(origin);
        g_free(username);
        g_free(password);
        g_free(url);
    }

    g_hash_table_unref(seen);
    g_ptr_array_unref(records);
    return result;
}

void password_import_free(PasswordImport *import) {
    if (import == NULL) return;
    if (import->credentials != NULL) {
        for (guint i = 0; i < import->credentials->len; i++) {
            ImportedCredential *c = g_ptr_array_index(import->credentials, i);
            g_free(c->origin);
            g_free(c->username);
            g_free(c->password);
            g_free(c);
        }
        g_ptr_array_unref(import->credentials);
    }
    if (import->errors != NULL) g_ptr_array_unref(import->errors);
    g_free(import);
}
