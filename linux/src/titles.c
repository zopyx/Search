#include "titles.h"

#include <string.h>

// Site names browsers commonly append to a page title. Compared
// case-insensitively against the trimmed suffix after a separator.
static const char *const noisy_sites[] = {
    "youtube", "youtube music", "google", "google search", "google drive",
    "gmail", "google maps", "google docs", "github", "github.com", "reddit",
    "twitter", "x", "facebook", "instagram", "linkedin", "wikipedia",
    "amazon", "netflix", "stack overflow", "stackexchange", "bing",
    "duckduckgo", "yahoo", "pinterest", "tiktok", "twitch", "spotify",
    "apple", "microsoft", "notion", "slack", "discord", "outlook",
    "proton mail", "protonmail", "startpage", "kagi", "qwant", "brave search",
    "ecosia", "heise online", "spiegel online", "der spiegel", "zeit online",
    "bbc", "cnn", "the guardian", "nytimes", "arxiv",
};

static gboolean is_noisy_site(const char *suffix, gsize length) {
    char *low = g_ascii_strdown(suffix, (gssize)length);
    gboolean found = FALSE;
    for (gsize i = 0; i < G_N_ELEMENTS(noisy_sites); i++) {
        if (strcmp(low, noisy_sites[i]) == 0) {
            found = TRUE;
            break;
        }
    }
    g_free(low);
    return found;
}

char *titles_trim(const char *title) {
    if (title == NULL) return g_strdup("");
    char *valid = g_utf8_make_valid(title, -1);
    GString *out = g_string_new(NULL);
    gboolean pending_space = FALSE;
    const char *p = valid;
    while (*p != '\0') {
        gunichar c = g_utf8_get_char(p);
        const char *next = g_utf8_next_char(p);
        if (g_unichar_isspace(c)) {
            if (out->len > 0) pending_space = TRUE;
        } else {
            if (pending_space) g_string_append_c(out, ' ');
            pending_space = FALSE;
            g_string_append_len(out, p, next - p);
        }
        p = next;
    }
    g_free(valid);
    return g_string_free(out, FALSE);
}

static const char *skip_bullets_and_counters(const char *text) {
    const char *p = text;
    while (*p != '\0') {
        gunichar c = g_utf8_get_char(p);
        const char *next = g_utf8_next_char(p);
        if (g_unichar_isspace(c)) {
            p = next;
            continue;
        }
        if (c == '*' || c == 0x2022 || c == 0x25cf) { // * • ●
            p = next;
            continue;
        }
        if (c == '(' || c == '[') {
            gunichar close = c == '(' ? ')' : ']';
            const char *q = next;
            gboolean any = FALSE;
            gboolean valid = TRUE;
            while (*q != '\0') {
                gunichar d = g_utf8_get_char(q);
                if (d == close) break;
                if (g_unichar_isdigit(d) || d == ',' || d == '.' || d == '+') {
                    any = TRUE;
                } else {
                    valid = FALSE;
                    break;
                }
                q = g_utf8_next_char(q);
            }
            if (valid && any && *q != '\0') {
                p = g_utf8_next_char(q);
                continue;
            }
        }
        break;
    }
    return p;
}

static gsize find_noisy_suffix(const char *text) {
    static const char *const separators[] = {
        " - ", " \xe2\x80\x93 ", " \xe2\x80\x94 ", " | ", " \xc2\xb7 ",
        " \xe2\x80\xa2 ", " :: ",
    };
    const char *cut = NULL;
    for (gsize i = 0; i < G_N_ELEMENTS(separators); i++) {
        const char *hit = g_strrstr(text, separators[i]);
        if (hit == NULL) continue;
        const char *after = hit + strlen(separators[i]);
        while (*after != '\0' && g_unichar_isspace(g_utf8_get_char(after)))
            after = g_utf8_next_char(after);
        const char *end = text + strlen(text);
        while (end > after) {
            const char *prev = g_utf8_prev_char(end);
            if (!g_unichar_isspace(g_utf8_get_char(prev))) break;
            end = prev;
        }
        if (end <= after) continue;
        if (after > text && is_noisy_site(after, (gsize)(end - after))) {
            if (cut == NULL || hit < cut) cut = hit;
        }
    }
    return cut != NULL ? (gsize)(cut - text) : (gsize)-1;
}

char *titles_strip_noise(const char *title) {
    char *trimmed = titles_trim(title);
    if (trimmed[0] == '\0') return trimmed;
    const char *start = skip_bullets_and_counters(trimmed);
    char *body = titles_trim(start);
    if (body[0] == '\0') {
        g_free(body);
        return trimmed;
    }
    gsize cut = find_noisy_suffix(body);
    if (cut != (gsize)-1) {
        char *head = g_strndup(body, cut);
        char *cleaned = titles_trim(head);
        g_free(head);
        if (cleaned[0] != '\0') {
            g_free(body);
            body = cleaned;
        } else {
            g_free(cleaned);
        }
    }
    g_free(trimmed);
    return body;
}

char *titles_limit(const char *title, int max_chars) {
    char *valid = g_utf8_make_valid(title ? title : "", -1);
    if (max_chars <= 1) {
        g_free(valid);
        return g_strdup(max_chars == 1 ? "\xe2\x80\xa6" : "");
    }
    glong len = g_utf8_strlen(valid, -1);
    if (len <= max_chars) return valid;

    // Keep max_chars - 1 characters for the text and one for the ellipsis.
    glong keep = max_chars - 1;
    const char *cut = g_utf8_offset_to_pointer(valid, keep);
    const char *space = NULL;
    for (const char *p = valid; p < cut; p = g_utf8_next_char(p)) {
        gunichar c = g_utf8_get_char(p);
        if (g_unichar_isspace(c)) space = p;
    }
    // Prefer a word boundary when it does not throw away most of the title.
    if (space != NULL && space > valid) {
        glong at = g_utf8_pointer_to_offset(valid, space);
        if (at * 2 >= keep) cut = space;
    }
    const char *end = cut;
    while (end > valid) {
        const char *prev = g_utf8_prev_char(end);
        if (!g_unichar_isspace(g_utf8_get_char(prev))) break;
        end = prev;
    }
    char *head = g_strndup(valid, (gsize)(end - valid));
    char *out = g_strconcat(head, "\xe2\x80\xa6", NULL);
    g_free(head);
    g_free(valid);
    return out;
}

char *titles_tidy(const char *title) {
    char *clean = titles_strip_noise(title);
    char *limited = titles_limit(clean, TITLES_DEFAULT_MAX);
    g_free(clean);
    return limited;
}

char *titles_plain(const char *title) {
    if (title == NULL) return g_strdup("");
    char *valid = g_utf8_make_valid(title, -1);
    const char *rest = skip_bullets_and_counters(valid);
    char *out = *rest == '\0' ? g_strdup(valid) : g_strdup(rest);
    g_free(valid);
    return out;
}

char *titles_place(const char *url) {
    if (url == NULL || url[0] == '\0') return g_strdup("");
    GUri *uri = g_uri_parse(url, G_URI_FLAGS_NONE, NULL);
    if (uri == NULL) return g_strdup("");
    const char *scheme = g_uri_get_scheme(uri);
    const char *host = g_uri_get_host(uri);
    char *out = NULL;
    if (scheme != NULL && host != NULL && host[0] != '\0' &&
        (g_ascii_strcasecmp(scheme, "http") == 0 || g_ascii_strcasecmp(scheme, "https") == 0)) {
        const char *path = g_uri_get_path(uri);
        if (path == NULL) path = "";
        glong len = g_utf8_strlen(path, -1);
        char *short_path = len > 80 ? g_utf8_substring(path, 0, 80) : g_strdup(path);
        out = g_strconcat(host, short_path, NULL);
        g_free(short_path);
    }
    g_uri_unref(uri);
    return out != NULL ? out : g_strdup("");
}

static gboolean is_trim_char(gunichar c) {
    if (g_unichar_isspace(c)) return TRUE;
    switch (c) {
    case '"': case '\'': case '*':
    case 0x201c: case 0x201d: // “ ”
    case 0x2018: case 0x2019: // ‘ ’
    case 0x00ab: case 0x00bb: // « »
        return TRUE;
    default:
        return FALSE;
    }
}

static char *trim_title_answer(const char *text) {
    const char *start = text;
    const char *end = text + strlen(text);
    while (*start != '\0') {
        gunichar c = g_utf8_get_char(start);
        if (!is_trim_char(c)) break;
        start = g_utf8_next_char(start);
    }
    while (end > start) {
        const char *prev = g_utf8_prev_char(end);
        if (!is_trim_char(g_utf8_get_char(prev))) break;
        end = prev;
    }
    return g_strndup(start, (gsize)(end - start));
}

char *titles_clean_answer(const char *answer, const char *title) {
    char *valid_title = g_utf8_make_valid(title != NULL ? title : "", -1);
    if (answer == NULL) {
        g_free(valid_title);
        return g_strdup("");
    }
    char *valid = g_utf8_make_valid(answer, -1);

    // First line only.
    const char *line_end = valid;
    while (*line_end != '\0' && *line_end != '\n' && *line_end != '\r')
        line_end = g_utf8_next_char(line_end);
    char *line = g_strndup(valid, (gsize)(line_end - valid));
    g_free(valid);

    const char *body = line;
    if (g_str_has_prefix(body, "Short title:")) body += strlen("Short title:");

    char *text = trim_title_answer(body);
    g_free(line);

    // No trailing full stops (ASCII or CJK).
    for (;;) {
        gsize len = strlen(text);
        if (len == 0) break;
        const char *last = g_utf8_prev_char(text + len);
        gunichar c = g_utf8_get_char(last);
        if (c != '.' && c != 0x3002) break; // . 。
        *((char *)last) = '\0';
    }
    char *trimmed = trim_title_answer(text);
    g_free(text);
    text = trimmed;

    glong count = g_utf8_strlen(text, -1);
    glong max = TITLES_LONGEST;
    if (count > max) {
        const char *cut = g_utf8_offset_to_pointer(text, max);
        const char *space = NULL;
        for (const char *p = text; p < cut; p = g_utf8_next_char(p)) {
            if (g_unichar_isspace(g_utf8_get_char(p))) space = p;
        }
        const char *end = space != NULL ? space : cut;
        char *head = g_strndup(text, (gsize)(end - text));
        char *next = g_strconcat(head, "\xe2\x80\xa6", NULL);
        g_free(head);
        g_free(text);
        text = next;
        count = g_utf8_strlen(text, -1);
    }

    glong title_count = g_utf8_strlen(valid_title, -1);
    if (count * 4 > title_count * 3) {
        g_free(text);
        text = g_strdup("");
    }
    g_free(valid_title);
    return text;
}
