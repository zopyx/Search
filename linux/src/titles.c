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
            gboolean digits = FALSE;
            gboolean valid = TRUE;
            while (*q != '\0') {
                gunichar d = g_utf8_get_char(q);
                if (d == close) break;
                if (g_unichar_isdigit(d)) {
                    digits = TRUE;
                } else if (d != ',' && d != '.' && d != '+' && !g_unichar_isspace(d)) {
                    valid = FALSE;
                    break;
                }
                q = g_utf8_next_char(q);
            }
            if (valid && digits && *q != '\0') {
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
