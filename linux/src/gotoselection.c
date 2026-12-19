#include "gotoselection.h"

#include "address.h"

#include <string.h>

// Common web TLDs for a bare address among prose (NSDataDetector's judgement
// on the Mac). A dotted word whose last label is not one of these is not a
// website in running text: Node.js, e.g., is left alone.
static const char *const web_tlds[] = {
    "com", "org", "net", "edu", "gov", "mil", "int", "info", "biz", "name",
    "pro", "museum", "coop", "aero", "jobs", "travel", "mobi", "asia", "tel",
    "io", "dev", "app", "ai", "co", "me", "tv", "cc", "ws", "fm", "to", "sh",
    "gg", "ac", "xyz", "online", "site", "tech", "cloud", "blog", "shop",
    "store", "news", "media", "email", "social", "live", "life", "world",
    "today", "design", "studio", "agency", "digital", "group", "team", "work",
    "space", "website", "page", "link", "click", "club", "codes", "cool",
    "farm", "fun", "games", "guru", "host", "house", "land", "love", "money",
    "photo", "pics", "press", "pub", "rocks", "run", "science", "services",
    "software", "solutions", "style", "support", "systems", "tools", "top",
    "tours", "toys", "trade", "training", "video", "vision", "watch", "works",
    "zone", "google", "youtube",
    // Country codes (a bare two-letter label is a site only when it is one).
    "de", "at", "ch", "uk", "fr", "it", "es", "nl", "be", "lu", "dk", "se",
    "no", "fi", "is", "pl", "cz", "sk", "hu", "ro", "bg", "gr", "pt", "ie",
    "ee", "lv", "lt", "si", "hr", "rs", "ba", "mk", "al", "tr", "ru", "ua",
    "by", "md", "kz", "uz", "ge", "am", "az", "cn", "jp", "kr", "tw", "hk",
    "mo", "sg", "my", "id", "th", "vn", "ph", "in", "pk", "bd", "lk", "np",
    "au", "nz", "ca", "us", "mx", "br", "ar", "cl", "pe", "ve", "uy", "za",
    "eg", "ma", "ng", "ke", "il", "sa", "ae", "qa", "kw", "ir", "iq", "jo",
    "lb", "cy", "mt", "ad", "mc", "sm", "va", "eu", "su", "gl", "fo", "ax",
    "im", "je", "pr", "do", "cu", "gt", "cr", "pa", "ec", "bo", "py", "tn",
    "dz", "gh", "tz", "ug", "et", "sn", "ci", "cm", "zw", "zm", "mz", "ao",
    "mm", "kh", "la", "bn", "mn", "kz", "kg", "tj", "tm",
    NULL,
};

static gunichar pair_close(gunichar c) {
    switch (c) {
    case '(': return ')';
    case '[': return ']';
    case '<': return '>';
    case '{': return '}';
    case '"': return '"';
    case '\'': return '\'';
    case 0x201C: return 0x201D;
    case 0x2018: return 0x2019;
    case 0x00AB: return 0x00BB;
    default: return 0;
    }
}

static gunichar pair_open(gunichar c) {
    switch (c) {
    case ')': return '(';
    case ']': return '[';
    case '>': return '<';
    case '}': return '{';
    case '"': return '"';
    case '\'': return '\'';
    case 0x201D: return 0x201C;
    case 0x2019: return 0x2018;
    case 0x00BB: return 0x00AB;
    default: return 0;
    }
}

static gboolean is_sentence_end(gunichar c) {
    return c == '.' || c == ',' || c == ';' || c == ':' || c == '!' || c == '?';
}

static int count_gunichar(const char *start, const char *end, gunichar c) {
    int n = 0;
    for (const char *p = start; p < end; p = g_utf8_next_char(p)) {
        if (g_utf8_get_char(p) == c) n++;
    }
    return n;
}

char *gotoselection_trimmed(const char *text) {
    if (text == NULL) return NULL;
    if (!g_utf8_validate(text, -1, NULL)) return g_strdup(text);
    const char *start = text;
    const char *end = text + strlen(text);
    gboolean changed = TRUE;
    while (changed && start < end) {
        changed = FALSE;
        gunichar first = g_utf8_get_char(start);
        const char *lastp = g_utf8_prev_char(end);
        gunichar last = g_utf8_get_char(lastp);
        // A pair around the whole address goes: (example.com), "example.com".
        if (lastp > start && pair_close(first) == last) {
            start = g_utf8_next_char(start);
            end = lastp;
            changed = TRUE;
            continue;
        }
        // A full stop, comma or other sentence punctuation after it.
        if (is_sentence_end(last)) {
            end = lastp;
            changed = TRUE;
            continue;
        }
        // A closing bracket overhanging what opened it.
        gunichar open = pair_open(last);
        if (open != 0) {
            int opens = count_gunichar(start, end, open);
            int closes = count_gunichar(start, end, last);
            if (open == last ? (closes % 2 == 1) : (closes > opens)) {
                end = lastp;
                changed = TRUE;
                continue;
            }
        }
        // An opening bracket with no matching close before the end.
        gunichar close = pair_close(first);
        if (close != 0) {
            int opens = count_gunichar(start, end, first);
            int closes = count_gunichar(start, end, close);
            if (close == first ? (opens % 2 == 1) : (opens > closes)) {
                start = g_utf8_next_char(start);
                changed = TRUE;
                continue;
            }
        }
    }
    return g_strndup(start, (size_t)(end - start));
}

// Only an address on the web: http or https with a host.
static char *web_url(const char *candidate) {
    if (candidate == NULL) return NULL;
    GUri *uri = g_uri_parse(candidate, G_URI_FLAGS_NONE, NULL);
    if (uri == NULL) {
        // Some paths have characters GUri refuses; the address parser already
        // accepted them, so check the scheme and host by hand.
        const char *sep = strstr(candidate, "://");
        if (sep == NULL) return NULL;
        gboolean web = (sep - candidate == 4 && g_ascii_strncasecmp(candidate, "http", 4) == 0) ||
                       (sep - candidate == 5 && g_ascii_strncasecmp(candidate, "https", 5) == 0);
        const char *host = sep + 3;
        const char *host_end = host;
        while (*host_end && *host_end != '/' && *host_end != '?' && *host_end != '#') host_end++;
        if (web && host_end > host) return g_strdup(candidate);
        return NULL;
    }
    const char *scheme = g_uri_get_scheme(uri);
    const char *host = g_uri_get_host(uri);
    gboolean web = scheme != NULL &&
                   (g_ascii_strcasecmp(scheme, "http") == 0 || g_ascii_strcasecmp(scheme, "https") == 0);
    gboolean ok = web && host != NULL && host[0] != '\0';
    g_uri_unref(uri);
    return ok ? g_strdup(candidate) : NULL;
}

static gboolean is_break_at(const char *p, gsize *len) {
    unsigned char c = (unsigned char)*p;
    if (c == '\n' || c == '\r' || c == '\v' || c == '\f') {
        *len = 1;
        return TRUE;
    }
    unsigned char c1 = (unsigned char)p[1];
    if (c == 0xC2 && c1 == 0x85) {
        *len = 2;
        return TRUE;
    }
    if (c == 0xE2 && c1 == 0x80 && p[2] != '\0') {
        unsigned char c2 = (unsigned char)p[2];
        if (c2 == 0xA8 || c2 == 0xA9) {
            *len = 3;
            return TRUE;
        }
    }
    return FALSE;
}

// An address the page wrapped over two lines (no spaces, only the break) is
// joined again. Lines carrying a space are prose, not one address.
static char *join_lines(const char *text, gboolean *ok) {
    GPtrArray *lines = g_ptr_array_new_with_free_func(g_free);
    const char *p = text;
    const char *start = text;
    while (*p) {
        gsize break_len = 0;
        if (is_break_at(p, &break_len)) {
            char *line = g_strndup(start, (size_t)(p - start));
            char *trimmed = g_strstrip(line);
            if (strchr(trimmed, ' ') != NULL) {
                *ok = FALSE;
                g_free(line);
                g_ptr_array_unref(lines);
                return NULL;
            }
            g_ptr_array_add(lines, g_strdup(trimmed));
            g_free(line);
            p += break_len;
            start = p;
        } else {
            p = g_utf8_next_char(p);
        }
    }
    char *line = g_strndup(start, (size_t)(p - start));
    char *trimmed = g_strstrip(line);
    if (strchr(trimmed, ' ') != NULL) {
        *ok = FALSE;
        g_free(line);
        g_ptr_array_unref(lines);
        return NULL;
    }
    g_ptr_array_add(lines, g_strdup(trimmed));
    g_free(line);

    GString *joined = g_string_new(NULL);
    for (guint i = 0; i < lines->len; i++) g_string_append(joined, g_ptr_array_index(lines, i));
    g_ptr_array_unref(lines);
    return g_string_free(joined, FALSE);
}

static gboolean has_whitespace(const char *s) {
    for (const char *p = s; *p; p = g_utf8_next_char(p)) {
        if (g_unichar_isspace(g_utf8_get_char(p))) return TRUE;
    }
    return FALSE;
}

static char *whole(const char *text) {
    gboolean has_break = FALSE;
    for (const char *p = text; *p;) {
        gsize len = 0;
        if (is_break_at(p, &len)) {
            has_break = TRUE;
            break;
        }
        p = g_utf8_next_char(p);
    }
    char *candidate = NULL;
    if (has_break) {
        gboolean ok = TRUE;
        candidate = join_lines(text, &ok);
        if (!ok) return NULL;
    } else {
        candidate = g_strdup(text);
    }
    char *trim = gotoselection_trimmed(candidate);
    g_free(candidate);
    if (trim[0] == '\0' || has_whitespace(trim)) {
        g_free(trim);
        return NULL;
    }
    char *address = address_url_if_address(trim);
    g_free(trim);
    if (address == NULL) return NULL;
    char *url = web_url(address);
    g_free(address);
    return url;
}

static gboolean tld_is_web(const char *tld) {
    if (tld == NULL || tld[0] == '\0') return FALSE;
    if (g_ascii_strncasecmp(tld, "xn--", 4) == 0) return TRUE;
    char *lower = g_ascii_strdown(tld, -1);
    gboolean found = FALSE;
    for (int i = 0; web_tlds[i] != NULL; i++) {
        if (strcmp(lower, web_tlds[i]) == 0) {
            found = TRUE;
            break;
        }
    }
    g_free(lower);
    return found;
}

// The bare dotted address in a word of prose, as NSDataDetector finds it;
// left to the address parser's rules once the host looks like a website.
static char *detected(const char *word) {
    if (word == NULL || word[0] == '\0') return NULL;
    if (strstr(word, "://") != NULL || strchr(word, '@') != NULL) return NULL;
    const char *head_end = word;
    while (*head_end && *head_end != '/' && *head_end != '?' && *head_end != '#') head_end++;
    char *head = g_strndup(word, (size_t)(head_end - word));
    char *colon = strchr(head, ':');
    if (colon != NULL) *colon = '\0';
    if (strchr(head, '.') == NULL) {
        g_free(head);
        return NULL;
    }
    char *address = address_url_if_address(word);
    g_free(head);
    if (address == NULL) return NULL;
    char *url = web_url(address);
    g_free(address);
    if (url == NULL) return NULL;

    // Check the host's last label against the known web TLDs.
    const char *host_start = word;
    const char *scheme = strstr(word, "://");
    if (scheme != NULL) host_start = scheme + 3;
    const char *host_end = host_start;
    while (*host_end && *host_end != '/' && *host_end != '?' && *host_end != '#' && *host_end != ':')
        host_end++;
    const char *last_dot = NULL;
    for (const char *p = host_start; p < host_end; p++) {
        if (*p == '.') last_dot = p;
    }
    if (last_dot == NULL) {
        g_free(url);
        return NULL;
    }
    char *tld = g_strndup(last_dot + 1, (size_t)(host_end - last_dot - 1));
    gboolean known = tld_is_web(tld);
    g_free(tld);
    if (!known) {
        g_free(url);
        return NULL;
    }
    return url;
}

static gboolean head_is_numbered(const char *head, size_t len) {
    const char *p = head;
    const char *end = head + len;
    int parts = 0;
    while (p < end) {
        const char *part_start = p;
        unsigned int value = 0;
        while (p < end && g_ascii_isdigit(*p)) {
            value = value * 10 + (unsigned int)(*p - '0');
            p++;
        }
        if (p == part_start || value > 255) return FALSE;
        parts++;
        if (p < end) {
            if (*p != '.') return FALSE;
            p++;
        }
    }
    return parts == 4;
}

// The words with an explicit scheme, or this machine/the network by name or
// number, which the detector leaves out.
static char *words_address(const char *word) {
    if (strstr(word, "://") != NULL) return whole(word);
    const char *head_end = word;
    while (*head_end && *head_end != '/' && *head_end != ':') head_end++;
    size_t head_len = (size_t)(head_end - word);
    char *head = g_ascii_strdown(word, (gssize)head_len);
    gboolean local = strcmp(head, "localhost") == 0;
    gboolean numbered = head_is_numbered(head, head_len);
    g_free(head);
    if (!local && !numbered) return NULL;
    return whole(word);
}

static char *within(const char *text) {
    char **tokens = g_strsplit_set(text, " \t\r\n\f\v", -1);
    GPtrArray *found = g_ptr_array_new_with_free_func(g_free);
    for (char **tok = tokens; tok != NULL && *tok != NULL; tok++) {
        if (**tok == '\0') continue;
        char *word = gotoselection_trimmed(*tok);
        if (word == NULL || word[0] == '\0') {
            g_free(word);
            continue;
        }
        char *url = words_address(word);
        if (url != NULL) g_ptr_array_add(found, url);
        char *det = detected(word);
        if (det != NULL) g_ptr_array_add(found, det);
        g_free(word);
    }
    g_strfreev(tokens);

    // Exactly one address: two or more give nothing, as there is no telling
    // which was meant; the same address twice is still one.
    char *result = NULL;
    if (found->len > 0) {
        const char *first = g_ptr_array_index(found, 0);
        gboolean same = TRUE;
        for (guint i = 1; i < found->len; i++) {
            if (strcmp(first, g_ptr_array_index(found, i)) != 0) {
                same = FALSE;
                break;
            }
        }
        if (same) result = g_strdup(first);
    }
    g_ptr_array_unref(found);
    return result;
}

char *gotoselection_url(const char *selection) {
    if (selection == NULL) return NULL;
    char *text = g_strstrip(g_strdup(selection));
    if (text[0] == '\0') {
        g_free(text);
        return NULL;
    }
    glong length = g_utf8_validate(text, -1, NULL) ? g_utf8_strlen(text, -1) : (glong)strlen(text);
    if (length > 2048) {
        g_free(text);
        return NULL;
    }
    char *url = whole(text);
    if (url == NULL) url = within(text);
    g_free(text);
    return url;
}

char *gotoselection_title(const char *url) {
    if (url == NULL) return g_strdup("Go to ");
    const char *shown = url;
    const char *scheme = strstr(url, "://");
    if (scheme != NULL) shown = scheme + 3;
    char *copy = g_strdup(shown);
    size_t len = strlen(copy);
    if (len > 0 && copy[len - 1] == '/' && strchr(copy, '/') == copy + len - 1) copy[len - 1] = '\0';

    const glong limit = 40;
    glong chars = g_utf8_strlen(copy, -1);
    char *shortened = NULL;
    if (chars > limit) {
        glong half = limit / 2;
        const char *prefix_end = g_utf8_offset_to_pointer(copy, half);
        const char *suffix_start = g_utf8_offset_to_pointer(copy, chars - (half - 1));
        char *head = g_strndup(copy, (size_t)(prefix_end - copy));
        shortened = g_strdup_printf("%s\xe2\x80\xa6%s", head, suffix_start);
        g_free(head);
    }
    char *title = g_strdup_printf("Go to %s", shortened != NULL ? shortened : copy);
    g_free(shortened);
    g_free(copy);
    return title;
}

gboolean gotoselection_is_search_title(const char *title) {
    if (title == NULL) return FALSE;
    char *lower = g_utf8_strdown(title, -1);
    // A whole word only: German "Element untersuchen" (Inspect Element)
    // contains "suchen" as letters but is not the search item.
    static const char *const words[] = {"search", "suchen", "suche", NULL};
    gboolean found = FALSE;
    for (int w = 0; words[w] != NULL && !found; w++) {
        const char *word = words[w];
        size_t n = strlen(word);
        for (const char *p = strstr(lower, word); p != NULL; p = strstr(p + 1, word)) {
            gboolean before = p == lower || !g_ascii_isalnum((unsigned char)p[-1]);
            gboolean after = p[n] == '\0' || !g_ascii_isalnum((unsigned char)p[n]);
            if (before && after) {
                found = TRUE;
                break;
            }
        }
    }
    g_free(lower);
    return found;
}
