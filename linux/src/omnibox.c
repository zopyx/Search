#include "omnibox.h"

#include "address.h"

#include <glib/gstdio.h>
#include <string.h>

// ── keywords ────────────────────────────────────────────────────────────────

struct KeywordBook {
    char *path;
    GPtrArray *items; // Keyword*
};

static Keyword *keyword_new(const char *word, const char *template) {
    Keyword *k = g_new0(Keyword, 1);
    k->word = g_strdup(word);
    k->template = g_strdup(template);
    return k;
}

static void keyword_free(gpointer data) {
    Keyword *k = data;
    if (k == NULL) return;
    g_free(k->word);
    g_free(k->template);
    g_free(k);
}

char *keyword_normalize_template(const char *typed) {
    if (typed == NULL) return g_strdup("");
    char *trimmed = g_strstrip(g_strdup(typed));
    if (trimmed[0] == '\0' || strstr(trimmed, "://") != NULL ||
        !(g_ascii_isalnum(trimmed[0]) || (unsigned char)trimmed[0] >= 0x80)) {
        return trimmed;
    }
    char *out = g_strdup_printf("https://%s", trimmed);
    g_free(trimmed);
    return out;
}

gboolean keyword_template_valid(const char *template) {
    if (template == NULL) return FALSE;
    char *trimmed = g_strstrip(g_strdup(template));
    gboolean ok = FALSE;
    const char *scheme_end = strstr(trimmed, "://");
    if (scheme_end != NULL) {
        size_t scheme_len = (size_t)(scheme_end - trimmed);
        gboolean scheme_ok = (scheme_len == 4 && g_ascii_strncasecmp(trimmed, "http", 4) == 0) ||
                             (scheme_len == 5 && g_ascii_strncasecmp(trimmed, "https", 5) == 0);
        const char *rest = scheme_end + 3;
        const char *mark = strstr(trimmed, "%s");
        if (scheme_ok && mark != NULL && strstr(mark + 2, "%s") == NULL && rest[0] != '\0') {
            // No whitespace or control characters in a template.
            gboolean clean = TRUE;
            for (const char *p = trimmed; *p; p++) {
                if (g_ascii_isspace(*p) || (unsigned char)*p < 0x20) {
                    clean = FALSE;
                    break;
                }
            }
            const char *authority_end = rest;
            while (*authority_end && *authority_end != '/' && *authority_end != '?' &&
                   *authority_end != '#')
                authority_end++;
            gboolean mark_in_authority = mark >= rest && mark < authority_end;
            gboolean has_at = FALSE;
            for (const char *p = rest; p < authority_end; p++) {
                if (*p == '@') has_at = TRUE;
            }
            // The words go in the path, query or fragment, never in the host.
            if (clean && !mark_in_authority && !has_at && authority_end > rest &&
                mark >= authority_end) {
                ok = TRUE;
            }
        }
    }
    g_free(trimmed);
    return ok;
}

char *keyword_name_from_template(const char *template) {
    if (template == NULL) return g_strdup("");
    const char *start = strstr(template, "://");
    start = start ? start + 3 : template;
    const char *end = start;
    while (*end && *end != '/' && *end != '?' && *end != '#') end++;
    const char *host_start = start;
    for (const char *p = start; p < end; p++) {
        if (*p == '@') host_start = p + 1;
    }
    const char *host_end = host_start;
    while (host_end < end && *host_end != ':') host_end++;
    char *host = g_strndup(host_start, (size_t)(host_end - host_start));
    char *lower = g_utf8_strdown(host, -1);
    g_free(host);
    if (g_str_has_prefix(lower, "www.")) {
        char *bare = g_strdup(lower + 4);
        g_free(lower);
        lower = bare;
    }
    return lower;
}

static int keyword_index(const KeywordBook *book, const char *word) {
    if (book == NULL || word == NULL) return -1;
    for (guint i = 0; i < book->items->len; i++) {
        Keyword *k = g_ptr_array_index(book->items, i);
        if (g_ascii_strcasecmp(k->word, word) == 0) return (int)i;
    }
    return -1;
}

KeywordBook *keyword_book_open(const char *path) {
    KeywordBook *book = g_new0(KeywordBook, 1);
    book->path = g_strdup(path);
    book->items = g_ptr_array_new_with_free_func(keyword_free);
    if (path == NULL) return book;
    GKeyFile *file = g_key_file_new();
    if (g_key_file_load_from_file(file, path, G_KEY_FILE_NONE, NULL)) {
        gsize n = 0;
        char **keys = g_key_file_get_keys(file, "keywords", &n, NULL);
        for (gsize i = 0; keys != NULL && i < n; i++) {
            char *word = g_strstrip(g_strdup(keys[i]));
            char *template = g_key_file_get_string(file, "keywords", keys[i], NULL);
            if (template != NULL) {
                char *norm = keyword_normalize_template(template);
                g_free(template);
                if (word[0] != '\0' && keyword_template_valid(norm) && keyword_index(book, word) < 0) {
                    g_ptr_array_add(book->items, keyword_new(word, norm));
                }
                g_free(norm);
            }
            g_free(word);
        }
        g_strfreev(keys);
    }
    g_key_file_free(file);
    return book;
}

void keyword_book_free(KeywordBook *book) {
    if (book == NULL) return;
    g_ptr_array_unref(book->items);
    g_free(book->path);
    g_free(book);
}

guint keyword_book_count(const KeywordBook *book) {
    return book ? book->items->len : 0;
}

const Keyword *keyword_book_get(const KeywordBook *book, guint index) {
    if (book == NULL || index >= book->items->len) return NULL;
    return g_ptr_array_index(book->items, index);
}

const char *keyword_book_problem(const KeywordBook *book, const char *word, const char *template) {
    char *w = g_strstrip(g_strdup(word ? word : ""));
    if (w[0] == '\0') {
        g_free(w);
        return "A word to type first, like yt";
    }
    for (const char *p = w; *p; p++) {
        if (g_ascii_isspace(*p)) {
            g_free(w);
            return "One word, with no spaces in it";
        }
    }
    int at = keyword_index(book, w);
    if (at >= 0) {
        Keyword *taken = g_ptr_array_index(book->items, (guint)at);
        char *name = keyword_name_from_template(taken->template);
        static char msg[256];
        g_snprintf(msg, sizeof(msg), "%s already goes to %s", taken->word, name);
        g_free(name);
        g_free(w);
        return msg;
    }
    g_free(w);
    char *norm = keyword_normalize_template(template);
    gboolean ok = keyword_template_valid(norm);
    g_free(norm);
    if (!ok) return "An http or https address with %s once, where the words go";
    return NULL;
}

gboolean keyword_book_add(KeywordBook *book, const char *word, const char *template) {
    if (book == NULL) return FALSE;
    if (keyword_book_problem(book, word, template) != NULL) return FALSE;
    char *w = g_strstrip(g_strdup(word));
    char *norm = keyword_normalize_template(template);
    g_ptr_array_add(book->items, keyword_new(w, norm));
    g_free(w);
    g_free(norm);
    keyword_book_save(book);
    return TRUE;
}

gboolean keyword_book_remove(KeywordBook *book, const char *word) {
    int at = keyword_index(book, word);
    if (at < 0) return FALSE;
    g_ptr_array_remove_index(book->items, (guint)at);
    keyword_book_save(book);
    return TRUE;
}

void keyword_book_save(KeywordBook *book) {
    if (book == NULL || book->path == NULL) return;
    GKeyFile *file = g_key_file_new();
    for (guint i = 0; i < book->items->len; i++) {
        Keyword *k = g_ptr_array_index(book->items, i);
        g_key_file_set_string(file, "keywords", k->word, k->template);
    }
    gsize len = 0;
    char *data = g_key_file_to_data(file, &len, NULL);
    char *dir = g_path_get_dirname(book->path);
    g_mkdir_with_parents(dir, 0700);
    g_free(dir);
    GError *error = NULL;
    if (!g_file_set_contents(book->path, data, (gssize)len, &error)) {
        g_warning("search: could not save keywords to %s: %s", book->path, error->message);
        g_error_free(error);
    } else {
        g_chmod(book->path, 0600);
    }
    g_free(data);
    g_key_file_free(file);
}

char *keyword_expand(const char *typed, const KeywordBook *book, char **matched_word) {
    if (typed == NULL || book == NULL) return NULL;
    char *text = g_strstrip(g_strdup(typed));
    if (text[0] != '@') {
        g_free(text);
        return NULL;
    }
    const char *p = text + 1;
    const char *word_end = p;
    while (*word_end && !g_ascii_isspace(*word_end)) word_end++;
    char *word = g_strndup(p, (size_t)(word_end - p));
    char *rest = g_strstrip(g_strdup(word_end));
    char *result = NULL;
    if (word[0] != '\0' && rest[0] != '\0') {
        int at = keyword_index(book, word);
        if (at >= 0) {
            Keyword *k = g_ptr_array_index(book->items, (guint)at);
            if (keyword_template_valid(k->template)) {
                char *escaped = address_escape_words(rest);
                const char *mark = strstr(k->template, "%s");
                if (mark != NULL) {
                    GString *out = g_string_new(NULL);
                    g_string_append_len(out, k->template, (gssize)(mark - k->template));
                    g_string_append(out, escaped);
                    g_string_append(out, mark + 2);
                    result = g_string_free(out, FALSE);
                } else {
                    result = g_strdup(k->template);
                }
                g_free(escaped);
                if (result != NULL && matched_word != NULL) *matched_word = g_strdup(k->word);
            }
        }
    }
    g_free(word);
    g_free(rest);
    g_free(text);
    return result;
}

// ── e-mail domain typos ─────────────────────────────────────────────────────

int email_typo_distance(const char *a, const char *b) {
    if (a == NULL || b == NULL) return 0;
    size_t alen = strlen(a), blen = strlen(b);
    if (alen == 0 || blen == 0) return (int)(alen > blen ? alen : blen);
    int *d = g_new0(int, (alen + 1) * (blen + 1));
#define D(i, j) d[(size_t)(i) * (blen + 1) + (size_t)(j)]
    for (size_t i = 0; i <= alen; i++) D(i, 0) = (int)i;
    for (size_t j = 0; j <= blen; j++) D(0, j) = (int)j;
    for (size_t i = 1; i <= alen; i++) {
        for (size_t j = 1; j <= blen; j++) {
            int cost = a[i - 1] == b[j - 1] ? 0 : 1;
            int best = D(i - 1, j) + 1;
            if (D(i, j - 1) + 1 < best) best = D(i, j - 1) + 1;
            if (D(i - 1, j - 1) + cost < best) best = D(i - 1, j - 1) + cost;
            if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1]) {
                if (D(i - 2, j - 2) + 1 < best) best = D(i - 2, j - 2) + 1;
            }
            D(i, j) = best;
        }
    }
    int result = D(alen, blen);
#undef D
    g_free(d);
    return result;
}

static gboolean string_in_list(const char *value, const char *const *list) {
    for (int i = 0; list[i] != NULL; i++) {
        if (strcmp(value, list[i]) == 0) return TRUE;
    }
    return FALSE;
}

static const char *const email_providers[] = {
    "gmail.com", "icloud.com", "me.com", "mac.com", "outlook.com", "hotmail.com",
    "live.com", "yahoo.com", "proton.me", "protonmail.com", "pm.me", "fastmail.com",
    "hey.com", "aol.com", "gmx.com", "web.de", "qq.com", "163.com", NULL,
};

static const char *const email_also_real[] = {
    "mail.com", "email.com", "ymail.com", "foxmail.com", "googlemail.com",
    "126.com", "msn.com", "gmx.de", "gmx.net", NULL,
};

static const char *const email_tlds[] = {
    "com", "co", "net", "org", "io", "me", "app", "dev", "fr", "de", "uk", NULL,
};

static const struct {
    const char *slip;
    const char *right;
} email_slips[] = {
    {"gmail.con", "gmail.com"}, {"gmail.cin", "gmail.com"}, {"gnail.com", "gmail.com"},
    {"gmial.com", "gmail.com"}, {"gmal.com", "gmail.com"}, {"gamil.com", "gmail.com"},
    {"icloud.con", "icloud.com"}, {"iclod.com", "icloud.com"}, {"outlok.com", "outlook.com"},
    {"hotmial.com", "hotmail.com"}, {"yaho.com", "yahoo.com"}, {NULL, NULL},
};

static const struct {
    const char *slip;
    const char *right;
} email_tld_slips[] = {
    {"col", "com"}, {"cmo", "com"}, {"vom", "com"}, {NULL, NULL},
};

static int email_reach(const char *provider) {
    size_t n = strlen(provider);
    if (n >= 9) return 2;
    if (n >= 7) return 1;
    return 0;
}

static char *email_fix_domain(const char *domain) {
    if (string_in_list(domain, email_providers) || string_in_list(domain, email_also_real)) return NULL;
    for (int i = 0; email_slips[i].slip != NULL; i++) {
        if (strcmp(domain, email_slips[i].slip) == 0) return g_strdup(email_slips[i].right);
    }
    const char *best = NULL;
    int best_distance = 1000;
    for (int i = 0; email_providers[i] != NULL; i++) {
        int n = email_typo_distance(domain, email_providers[i]);
        if (n > 0 && n <= email_reach(email_providers[i]) && n < best_distance) {
            best = email_providers[i];
            best_distance = n;
        }
    }
    if (best != NULL) return g_strdup(best);
    const char *dot = strrchr(domain, '.');
    if (dot == NULL) return NULL;
    char *name = g_strndup(domain, (size_t)(dot - domain));
    const char *tld = dot + 1;
    char *fixed = NULL;
    if (name[0] != '\0' && !string_in_list(tld, email_tlds)) {
        gboolean slipped = FALSE;
        for (int i = 0; email_tld_slips[i].slip != NULL; i++) {
            if (strcmp(tld, email_tld_slips[i].slip) == 0) {
                fixed = g_strdup_printf("%s.%s", name, email_tld_slips[i].right);
                slipped = TRUE;
                break;
            }
        }
        if (!slipped && strlen(tld) >= 3) {
            for (int i = 0; email_tlds[i] != NULL; i++) {
                if (strlen(email_tlds[i]) < 3) continue;
                if (email_typo_distance(tld, email_tlds[i]) == 1) {
                    fixed = g_strdup_printf("%s.%s", name, email_tlds[i]);
                    break;
                }
            }
        }
    }
    g_free(name);
    return fixed;
}

char *email_typo_suggest(const char *email) {
    if (email == NULL) return NULL;
    char *trimmed = g_strstrip(g_strdup(email));
    const char *at = strrchr(trimmed, '@');
    char *result = NULL;
    if (at != NULL && at > trimmed) {
        char *domain = g_ascii_strdown(at + 1, -1);
        gboolean dotted = strchr(domain, '.') != NULL && domain[0] != '.' &&
                          domain[strlen(domain) - 1] != '.';
        if (dotted) {
            char *fixed = email_fix_domain(domain);
            if (fixed != NULL && strcmp(fixed, domain) != 0) {
                char *local = g_strndup(trimmed, (size_t)(at - trimmed));
                result = g_strdup_printf("%s@%s", local, fixed);
                g_free(local);
            }
            g_free(fixed);
        }
        g_free(domain);
    }
    g_free(trimmed);
    return result;
}

// ── Clean Link ──────────────────────────────────────────────────────────────

static const char *const clean_link_tracking[] = {
    "fbclid", "gclid", "dclid", "gbraid", "wbraid", "msclkid", "yclid", "twclid",
    "ttclid", "mc_eid", "igshid", "igsh", "_hsenc", "_hsmi", "mkt_tok", NULL,
};

static const char *const clean_link_signatures[] = {
    "x-amz-signature", "x-goog-signature", "signature", "sig", NULL,
};

static const char *const clean_link_youtube[] = {
    "youtube.com", "youtu.be", "spotify.com", NULL,
};

static gboolean clean_link_tracks(const char *name, const char *host) {
    if (g_str_has_prefix(name, "utm_")) return TRUE;
    if (string_in_list(name, clean_link_tracking)) return TRUE;
    if (strcmp(name, "si") == 0) {
        for (int i = 0; clean_link_youtube[i] != NULL; i++) {
            const char *site = clean_link_youtube[i];
            size_t n = strlen(site);
            if (strcmp(host, site) == 0 ||
                (strlen(host) > n && g_str_has_suffix(host, site) &&
                 host[strlen(host) - n - 1] == '.'))
                return TRUE;
        }
    }
    return FALSE;
}

static char *percent_decode_lower(const char *raw, size_t len) {
    GString *out = g_string_new(NULL);
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)raw[i];
        if (c == '+' ) {
            g_string_append_c(out, ' ');
        } else if (c == '%' && i + 2 < len && g_ascii_isxdigit(raw[i + 1]) &&
                   g_ascii_isxdigit(raw[i + 2])) {
            int hi = g_ascii_xdigit_value(raw[i + 1]);
            int lo = g_ascii_xdigit_value(raw[i + 2]);
            g_string_append_c(out, (char)((hi << 4) | lo));
            i += 2;
        } else {
            g_string_append_c(out, (char)g_ascii_tolower(c));
        }
    }
    return g_string_free(out, FALSE);
}

static char *clean_link_host(const char *start, const char *end) {
    const char *host_start = start;
    for (const char *p = start; p < end; p++) {
        if (*p == '@') host_start = p + 1;
    }
    const char *host_end = host_start;
    while (host_end < end && *host_end != ':') host_end++;
    return g_ascii_strdown(host_start, (gssize)(host_end - host_start));
}

char *clean_link(const char *url) {
    if (url == NULL) return NULL;
    gboolean http = g_ascii_strncasecmp(url, "http://", 7) == 0;
    gboolean https = g_ascii_strncasecmp(url, "https://", 8) == 0;
    if (!http && !https) return g_strdup(url);
    const char *scheme_end = strstr(url, "://") + 3;
    const char *qmark = strchr(scheme_end, '?');
    if (qmark == NULL) return g_strdup(url);
    const char *hash = strchr(qmark + 1, '#');
    if (hash == NULL) hash = url + strlen(url);
    const char *query_start = qmark + 1;
    size_t query_len = (size_t)(hash - query_start);
    if (query_len == 0) return g_strdup(url);

    // The host is everything before the path, query or fragment.
    const char *authority_end = scheme_end;
    while (*authority_end && *authority_end != '/' && *authority_end != '?' && *authority_end != '#')
        authority_end++;
    char *host = clean_link_host(scheme_end, authority_end);

    guint piece_count = 1;
    for (size_t i = 0; i < query_len; i++) {
        if (query_start[i] == '&') piece_count++;
    }
    char **pieces = g_new0(char *, piece_count + 1);
    char **names = g_new0(char *, piece_count + 1);
    guint count = 0;
    size_t piece_start = 0;
    for (size_t i = 0; i <= query_len; i++) {
        if (i == query_len || query_start[i] == '&') {
            size_t len = i - piece_start;
            pieces[count] = g_strndup(query_start + piece_start, len);
            const char *eq = memchr(pieces[count], '=', len);
            size_t name_len = eq ? (size_t)(eq - pieces[count]) : len;
            names[count] = percent_decode_lower(pieces[count], name_len);
            count++;
            piece_start = i + 1;
        }
    }
    gboolean signed_url = FALSE;
    for (guint i = 0; i < count; i++) {
        if (string_in_list(names[i], clean_link_signatures)) {
            signed_url = TRUE;
            break;
        }
    }
    guint kept = 0;
    for (guint i = 0; i < count; i++) {
        if (!signed_url && !clean_link_tracks(names[i], host)) kept++;
    }
    char *result;
    if (signed_url || kept == count) {
        result = g_strdup(url);
    } else {
        GString *out = g_string_new_len(url, (gssize)(qmark - url));
        if (kept > 0) {
            g_string_append_c(out, '?');
            gboolean first = TRUE;
            for (guint i = 0; i < count; i++) {
                if (clean_link_tracks(names[i], host)) continue;
                if (!first) g_string_append_c(out, '&');
                g_string_append(out, pieces[i]);
                first = FALSE;
            }
        }
        g_string_append(out, hash);
        result = g_string_free(out, FALSE);
    }
    for (guint i = 0; i < count; i++) {
        g_free(pieces[i]);
        g_free(names[i]);
    }
    g_free(pieces);
    g_free(names);
    g_free(host);
    return result;
}

// ── international domains ───────────────────────────────────────────────────

gboolean idn_is_international(const char *host) {
    if (host == NULL || host[0] == '\0') return FALSE;
    gboolean non_ascii = FALSE;
    const char *p = host;
    while (*p) {
        if ((unsigned char)*p >= 0x80) {
            non_ascii = TRUE;
            break;
        }
        p++;
    }
    if (non_ascii) return TRUE;
    char *lower = g_ascii_strdown(host, -1);
    char **labels = g_strsplit(lower, ".", -1);
    gboolean xn = FALSE;
    for (int i = 0; labels[i] != NULL; i++) {
        if (g_str_has_prefix(labels[i], "xn--")) {
            xn = TRUE;
            break;
        }
    }
    g_strfreev(labels);
    g_free(lower);
    return xn;
}

gboolean idn_label_safe(const char *label) {
    if (label == NULL) return FALSE;
    enum {
        SCRIPT_LATIN = 1 << 0,
        SCRIPT_LATIN_EXTRA = 1 << 1,
        SCRIPT_CJK = 1 << 2,
        SCRIPT_HANGUL = 1 << 3,
        SCRIPT_ARABIC = 1 << 4,
        SCRIPT_HEBREW = 1 << 5,
        SCRIPT_THAI = 1 << 6,
        SCRIPT_DEVANAGARI = 1 << 7,
    };
    unsigned scripts = 0;
    gboolean strokes = FALSE;
    for (const char *p = label; *p;) {
        gunichar c = g_utf8_get_char_validated(p, -1);
        if (c == (gunichar)-1 || c == (gunichar)-2) return FALSE;
        p = g_utf8_next_char(p);
        if ((c >= 0x30 && c <= 0x39) || c == '-') continue;
        if (c >= 0x61 && c <= 0x7A) {
            scripts |= SCRIPT_LATIN;
            continue;
        }
        // Latin letters that pass for plain ones (dotless i, kra, thorn...).
        if (c == 0xF0 || c == 0xFE || c == 0x131 || c == 0x138 || c == 0x13F ||
            c == 0x140 || c == 0x149 || c == 0x17F)
            return FALSE;
        if ((c >= 0xDF && c <= 0xF6) || (c >= 0xF8 && c <= 0xFF) ||
            (c >= 0x100 && c <= 0x17F)) {
            scripts |= SCRIPT_LATIN_EXTRA;
            continue;
        }
        if (c == 0x30FC || c == 0x30CE || c == 0x4E00 || c == 0x4E28 || c == 0x4E36 ||
            c == 0x30FD || c == 0x30FE) {
            strokes = TRUE;
            scripts |= SCRIPT_CJK;
            continue;
        }
        if ((c >= 0x3041 && c <= 0x3096) || (c >= 0x309D && c <= 0x309F) ||
            (c >= 0x30A1 && c <= 0x30FA) || c == 0x30FF ||
            (c >= 0x3400 && c <= 0x4DBF) || (c >= 0x4E00 && c <= 0x9FFF)) {
            scripts |= SCRIPT_CJK;
            continue;
        }
        if (c >= 0xAC00 && c <= 0xD7A3) {
            scripts |= SCRIPT_HANGUL;
            continue;
        }
        if ((c >= 0x0620 && c <= 0x064A) || (c >= 0x0660 && c <= 0x0669) ||
            (c >= 0x0671 && c <= 0x06D3) || (c >= 0x06F0 && c <= 0x06FF)) {
            scripts |= SCRIPT_ARABIC;
            continue;
        }
        if (c >= 0x05D0 && c <= 0x05EA) {
            scripts |= SCRIPT_HEBREW;
            continue;
        }
        if ((c >= 0x0E01 && c <= 0x0E3A) || (c >= 0x0E40 && c <= 0x0E4E) ||
            (c >= 0x0E50 && c <= 0x0E59)) {
            scripts |= SCRIPT_THAI;
            continue;
        }
        if ((c >= 0x0901 && c <= 0x0939) || (c >= 0x093C && c <= 0x094D) || c == 0x0950 ||
            (c >= 0x0966 && c <= 0x096F)) {
            scripts |= SCRIPT_DEVANAGARI;
            continue;
        }
        return FALSE;
    }
    gboolean latin = (scripts & (SCRIPT_LATIN | SCRIPT_LATIN_EXTRA)) != 0;
    unsigned others = scripts & ~(unsigned)(SCRIPT_LATIN | SCRIPT_LATIN_EXTRA);
    if (__builtin_popcount(others) > 1) return FALSE;
    if (strokes && latin) return FALSE;
    if (others == 0) return TRUE;
    return !latin || others == SCRIPT_CJK || others == SCRIPT_HANGUL;
}

char *idn_ascii_host(const char *host) {
    if (host == NULL || host[0] == '\0') return NULL;
    char *trimmed = g_strstrip(g_strdup(host));
    if (trimmed[0] == '\0' || strchr(trimmed, '/') || strchr(trimmed, ' ') ||
        strchr(trimmed, '\t') || strchr(trimmed, '\n')) {
        g_free(trimmed);
        return NULL;
    }
    if (strchr(trimmed, '@') != NULL || strchr(trimmed, ':') != NULL) {
        g_free(trimmed);
        return NULL;
    }
    char *ascii = g_hostname_to_ascii(trimmed);
    g_free(trimmed);
    if (ascii == NULL) return NULL;
    char *lower = g_ascii_strdown(ascii, -1);
    g_free(ascii);
    if (lower[0] == '\0' || strchr(lower, ' ') != NULL) {
        g_free(lower);
        return NULL;
    }
    return lower;
}

char *idn_display_host(const char *host) {
    if (!idn_is_international(host)) return NULL;
    char *lower = g_ascii_strdown(host, -1);
    char **ascii_labels = g_strsplit(lower, ".", -1);
    gboolean has_xn = FALSE;
    for (int i = 0; ascii_labels[i] != NULL; i++) {
        if (g_str_has_prefix(ascii_labels[i], "xn--")) {
            has_xn = TRUE;
            break;
        }
    }
    g_strfreev(ascii_labels);
    if (!has_xn) {
        g_free(lower);
        return NULL;
    }
    char *unicode = g_hostname_to_unicode(lower);
    if (unicode == NULL || strcmp(unicode, lower) == 0) {
        g_free(lower);
        g_free(unicode);
        return NULL;
    }
    char *back = g_hostname_to_ascii(unicode);
    if (back == NULL || g_ascii_strcasecmp(back, lower) != 0) {
        g_free(lower);
        g_free(unicode);
        g_free(back);
        return NULL;
    }
    g_free(back);
    g_free(lower);
    char **labels = g_strsplit(unicode, ".", -1);
    gboolean any_non_ascii = FALSE;
    gboolean safe = TRUE;
    for (int i = 0; labels[i] != NULL; i++) {
        gboolean ascii = TRUE;
        for (const char *p = labels[i]; *p; p++) {
            if ((unsigned char)*p >= 0x80) {
                ascii = FALSE;
                break;
            }
        }
        if (!ascii) {
            any_non_ascii = TRUE;
            if (!idn_label_safe(labels[i])) {
                safe = FALSE;
                break;
            }
        }
    }
    g_strfreev(labels);
    if (!any_non_ascii || !safe) {
        g_free(unicode);
        return NULL;
    }
    return unicode;
}

char *idn_display_url(const char *url) {
    if (url == NULL) return NULL;
    const char *scheme_end = strstr(url, "://");
    if (scheme_end == NULL) return g_strdup(url);
    const char *authority = scheme_end + 3;
    const char *authority_end = authority;
    while (*authority_end && *authority_end != '/' && *authority_end != '?' &&
           *authority_end != '#')
        authority_end++;
    const char *host_start = authority;
    for (const char *p = authority; p < authority_end; p++) {
        if (*p == '@') host_start = p + 1;
    }
    if (host_start != authority) return g_strdup(url); // userinfo: leave alone
    const char *host_end = host_start;
    if (host_end < authority_end && *host_end == '[') return g_strdup(url);
    while (host_end < authority_end && *host_end != ':') host_end++;
    char *host = g_strndup(host_start, (size_t)(host_end - host_start));
    char *display = idn_display_host(host);
    g_free(host);
    if (display == NULL) return g_strdup(url);
    GString *out = g_string_new_len(url, (gssize)(host_start - url));
    g_string_append(out, display);
    g_string_append(out, host_end);
    g_free(display);
    return g_string_free(out, FALSE);
}

// ── fuzzy matching ──────────────────────────────────────────────────────────

static gboolean fuzzy_in_word(unsigned char c) {
    return c >= 0x80 || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z');
}

// Whether `typed` starts a word of `text` within `allowed` edits.
static gboolean fuzzy_nearly(const char *typed, const char *text, int allowed) {
    size_t m = strlen(typed);
    if (allowed <= 0 || m == 0 || m < 4) return FALSE;
    size_t width = m + (size_t)allowed + 1;
    int *before = g_new0(int, width);
    int *above = g_new0(int, width);
    int *row = g_new0(int, width);
    gboolean found = FALSE;
    const char *p = text;
    while (*p && !found) {
        if (!fuzzy_in_word((unsigned char)*p)) {
            p++;
            continue;
        }
        const char *start = p;
        while (*p && fuzzy_in_word((unsigned char)*p)) p++;
        size_t wlen = (size_t)(p - start);
        if (wlen < 2 || wlen + (size_t)allowed < m) continue;
        if (!(start[0] == typed[0] ||
              (m >= 2 && wlen >= 2 && start[0] == typed[1] && start[1] == typed[0])))
            continue;
        size_t columns = wlen < width - 1 ? wlen : width - 1;
        for (size_t j = 0; j <= columns; j++) above[j] = (int)j;
        gboolean far = FALSE;
        for (size_t i = 1; i <= m; i++) {
            row[0] = (int)i;
            int least = (int)i;
            for (size_t j = 1; j <= columns; j++) {
                int cost = typed[i - 1] == start[j - 1] ? 0 : 1;
                int best = above[j] + 1;
                if (row[j - 1] + 1 < best) best = row[j - 1] + 1;
                if (above[j - 1] + cost < best) best = above[j - 1] + cost;
                if (i > 1 && j > 1 && typed[i - 1] == start[j - 2] && typed[i - 2] == start[j - 1]) {
                    if (before[j - 2] + 1 < best) best = before[j - 2] + 1;
                }
                row[j] = best;
                if (best < least) least = best;
            }
            if (least > allowed) {
                far = TRUE;
                break;
            }
            int *swap = before;
            before = above;
            above = row;
            row = swap;
        }
        if (!far) {
            for (size_t j = 1; j <= columns; j++) {
                if (above[j] <= allowed) {
                    found = TRUE;
                    break;
                }
            }
        }
    }
    g_free(before);
    g_free(above);
    g_free(row);
    return found;
}

int fuzzy_match_score(const char *typed, const char *text) {
    if (typed == NULL || text == NULL) return -1;
    char *t = g_utf8_strdown(typed, -1);
    char *body = g_utf8_strdown(text, -1);
    char **words = g_strsplit_set(t, " \t", -1);
    gboolean slipped = FALSE;
    gboolean ok = TRUE;
    for (int i = 0; words[i] != NULL; i++) {
        const char *word = words[i];
        if (word[0] == '\0') continue;
        if (strstr(body, word) != NULL) continue;
        size_t n = strlen(word);
        int allowed = n < 4 ? 0 : n < 8 ? 1 : 2;
        if (fuzzy_nearly(word, body, allowed)) {
            slipped = TRUE;
            continue;
        }
        ok = FALSE;
        break;
    }
    g_strfreev(words);
    g_free(t);
    g_free(body);
    if (!ok) return -1;
    return slipped ? 0 : 1;
}

gboolean fuzzy_abbreviates(const char *typed, const char *word) {
    if (typed == NULL || word == NULL || typed[0] == '\0' || word[0] == '\0') return FALSE;
    if (g_ascii_tolower(typed[0]) != g_ascii_tolower(word[0])) return FALSE;
    const char *rest = typed + 1;
    for (const char *p = word + 1; *p && *rest; p++) {
        if (g_ascii_tolower(*p) == g_ascii_tolower(*rest)) rest++;
    }
    return *rest == '\0';
}

// ── omnibox commands ────────────────────────────────────────────────────────

static const OmniCommand command_table[] = {
    {"settings", "Settings", "settings|preferences"},
    {"new-tab", "New Tab", "new tab"},
    {"new-private-tab", "New Private Tab", "new private tab|private tab"},
    {"new-window", "New Window", "new window"},
    {"new-space", "New Space", "new space"},
    {"show-bookmarks", "Bookmarks", "bookmarks|show bookmarks"},
    {"show-history", "History", "history|show history"},
    {"show-downloads", "Downloads", "downloads|show downloads"},
    {"hide-elements", "Hide Elements", "hide elements|hide el"},
    {"hidden-on-site", "Hidden on This Site", "hidden on this site|hidden here"},
    {"site-settings", "Site Settings", "site settings"},
    {"reader", "Reading Mode", "reading mode|reader|reader view"},
    {"summarize-page", "Summarize Page", "summarize page|summarize this page"},
    {"ask-about-page", "Ask About This Page", "ask about page|ask about this page|ask page"},
    {"draft-from-page", "Draft from Page", "draft from page|draft this page"},
    {"web-inspector", "Web Inspector", "web inspector|inspector|devtools"},
    {"developer-mode", "Developer Mode", "developer mode"},
    {"find", "Find on Page", "find on page|find"},
    {"copy-address", "Copy Address", "copy address"},
    {"copy-clean-link", "Copy Clean Link", "copy clean link|copy clean"},
    {"paste-and-go", "Paste and Go", "paste and go"},
    {"print", "Print", "print"},
    {"shortcuts", "Keyboard Shortcuts", "keyboard shortcuts|shortcuts"},
    {"about", "About Search", "about|about search"},
    {"full-screen", "Full Screen", "full screen"},
    {"quit", "Quit", "quit"},
};

const OmniCommand *omnibox_commands(gsize *count) {
    if (count != NULL) *count = G_N_ELEMENTS(command_table);
    return command_table;
}

const OmniCommand *omnibox_command_find(const char *id) {
    if (id == NULL) return NULL;
    for (gsize i = 0; i < G_N_ELEMENTS(command_table); i++) {
        if (strcmp(command_table[i].id, id) == 0) return &command_table[i];
    }
    return NULL;
}

static gboolean command_looks_like_address(const char *low) {
    if (low[0] == '/' || strchr(low, '@') != NULL || strchr(low, ':') != NULL ||
        strchr(low, '.') != NULL || strchr(low, '/') != NULL || strchr(low, '?') != NULL)
        return TRUE;
    return FALSE;
}

// Normalized, single-spaced lowercase copy.
static char *command_normalize(const char *typed) {
    if (typed == NULL) return g_strdup("");
    char *lower = g_utf8_strdown(typed, -1);
    char *trimmed = g_strstrip(lower);
    GString *out = g_string_new(NULL);
    gboolean space = FALSE;
    for (const char *p = trimmed; *p; p++) {
        if (g_ascii_isspace(*p)) {
            space = out->len > 0;
            continue;
        }
        if (space) g_string_append_c(out, ' ');
        space = FALSE;
        g_string_append_c(out, *p);
    }
    g_free(lower);
    return g_string_free(out, FALSE);
}

static gboolean alias_exact(const OmniCommand *cmd, const char *needle) {
    char **aliases = g_strsplit(cmd->aliases, "|", -1);
    gboolean match = FALSE;
    for (int i = 0; aliases[i] != NULL && !match; i++) {
        if (g_strcmp0(aliases[i], needle) == 0) match = TRUE;
    }
    g_strfreev(aliases);
    return match;
}

static gboolean command_words_match(const OmniCommand *cmd, char **typed_words, gboolean allow_typos) {
    // The candidate's words: title words plus every alias word, separated on
    // spaces. Built once per check.
    GString *pool = g_string_new(cmd->title);
    g_string_append_c(pool, ' ');
    for (const char *p = cmd->aliases; *p; p++) {
        g_string_append_c(pool, *p == '|' ? ' ' : *p);
    }
    char **cwords = g_strsplit_set(pool->str, " \t", -1);
    gboolean all = TRUE;
    for (int i = 0; typed_words[i] != NULL && all; i++) {
        const char *tw = typed_words[i];
        if (tw[0] == '\0') continue;
        gboolean hit = FALSE;
        for (int j = 0; cwords[j] != NULL && !hit; j++) {
            const char *cw = cwords[j];
            if (cw[0] == '\0') continue;
            if (g_str_has_prefix(cw, tw)) {
                hit = TRUE;
            } else if (allow_typos && strlen(tw) >= 4 && fuzzy_match_score(tw, cw) >= 0) {
                hit = TRUE;
            }
        }
        if (!hit) all = FALSE;
    }
    g_strfreev(cwords);
    g_string_free(pool, TRUE);
    return all;
}

const char *omnibox_command_match(const char *typed) {
    char *low = command_normalize(typed);
    const char *found = NULL;
    if (low[0] != '\0' && !command_looks_like_address(low)) {
        for (gsize i = 0; i < G_N_ELEMENTS(command_table); i++) {
            if (alias_exact(&command_table[i], low)) {
                found = command_table[i].id;
                break;
            }
        }
        if (found == NULL && strlen(low) >= 3) {
            char **words = g_strsplit(low, " ", -1);
            for (gsize i = 0; i < G_N_ELEMENTS(command_table); i++) {
                if (command_words_match(&command_table[i], words, TRUE)) {
                    found = command_table[i].id;
                    break;
                }
            }
            g_strfreev(words);
        }
    }
    g_free(low);
    return found;
}

GPtrArray *omnibox_command_suggest(const char *typed, guint limit) {
    GPtrArray *out = g_ptr_array_new();
    if (limit == 0) return out;
    char *low = command_normalize(typed);
    if (low[0] == '\0' || strlen(low) < 2 || command_looks_like_address(low)) {
        g_free(low);
        return out;
    }
    char **words = g_strsplit(low, " ", -1);
    for (gsize i = 0; i < G_N_ELEMENTS(command_table) && out->len < limit; i++) {
        if (alias_exact(&command_table[i], low) ||
            command_words_match(&command_table[i], words, TRUE)) {
            g_ptr_array_add(out, (gpointer)command_table[i].id);
        }
    }
    g_strfreev(words);
    g_free(low);
    return out;
}
