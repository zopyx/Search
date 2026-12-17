#include "address.h"

#include <glib.h>
#include <string.h>

static gboolean is_ours_scheme(const char *text) {
    static const char *ours[] = {"http://", "https://", "file://", "about:", "data:", "search://", NULL};
    for (int i = 0; ours[i]; i++) {
        if (g_ascii_strncasecmp(text, ours[i], strlen(ours[i])) == 0) return TRUE;
    }
    return FALSE;
}

// A name that only means something on this machine or the home network, where
// https is a certificate failure rather than a page (Address.swift's `local`).
static gboolean is_local_host(const char *host) {
    static const char *names[] = {"local", "lan", "home", "home.arpa", "localdomain", "internal", NULL};
    if (strcmp(host, "localhost") == 0 || g_str_has_suffix(host, ".localhost")) return TRUE;
    if (strcmp(host, "127.0.0.1") == 0 || strcmp(host, "0.0.0.0") == 0) return TRUE;
    for (int i = 0; names[i]; i++) {
        if (strcmp(host, names[i]) == 0) return TRUE;
        size_t n = strlen(names[i]);
        if (strlen(host) > n && g_str_has_suffix(host, names[i]) && host[strlen(host) - n - 1] == '.') return TRUE;
    }
    // The private ranges: four numbers, nothing else. 10.io is a website.
    const char *dot = host;
    guint64 parts[4] = {0, 0, 0, 0};
    int count = 0;
    while (count < 4) {
        if (!g_ascii_isdigit(*dot)) return FALSE;
        guint64 v = 0;
        while (g_ascii_isdigit(*dot)) {
            v = v * 10 + (guint64)(*dot - '0');
            if (v > 255) return FALSE;
            dot++;
        }
        parts[count++] = v;
        if (count == 4) break;
        if (*dot != '.') return FALSE;
        dot++;
    }
    if (*dot != '\0') return FALSE;
    if (parts[0] == 10) return TRUE;
    if (parts[0] == 192 && parts[1] == 168) return TRUE;
    if (parts[0] == 172 && parts[1] >= 16 && parts[1] <= 31) return TRUE;
    return FALSE;
}

static gboolean looks_like_host(const char *host, size_t len) {
    if (len == 0) return FALSE;
    if (len == 9 && g_ascii_strncasecmp(host, "localhost", 9) == 0) return TRUE;

    // Four numbers is an address on the local network as often as not.
    const char *p = host, *end = host + len;
    int numbers = 0;
    gboolean all_numbers = TRUE;
    while (p < end && all_numbers) {
        if (!g_ascii_isdigit(*p)) { all_numbers = FALSE; break; }
        guint v = 0;
        while (p < end && g_ascii_isdigit(*p)) {
            v = v * 10 + (guint)(*p - '0');
            if (v > 255) { all_numbers = FALSE; break; }
            p++;
        }
        numbers++;
        if (p < end) {
            if (*p != '.') all_numbers = FALSE;
            else p++;
        }
    }
    if (all_numbers && numbers == 4 && p == end) return TRUE;

    // Labels: no empty ones, no leading or trailing dash, letters digits dash.
    int labels = 0;
    const char *label = host;
    for (const char *q = host; q <= end; q++) {
        if (q == end || *q == '.') {
            size_t n = (size_t)(q - label);
            if (n == 0 || label[0] == '-' || label[n - 1] == '-') return FALSE;
            for (size_t i = 0; i < n; i++) {
                unsigned char c = (unsigned char)label[i];
                if (!(g_ascii_isalnum(c) || c == '-')) return FALSE;
            }
            labels++;
            label = q + 1;
        }
    }
    if (labels < 2) return FALSE;

    // The last label carries the weight: a dotted thing ending in letters is a
    // domain, a dotted thing ending in digits is a version number.
    const char *tld = host + len;
    while (tld > host && tld[-1] != '.') tld--;
    size_t tld_len = (size_t)(end - tld);
    if (tld_len < 2) return FALSE;
    for (const char *q = tld; q < end; q++) {
        if (!g_ascii_isalpha((unsigned char)*q)) return FALSE;
    }
    return TRUE;
}

char *address_escape_words(const char *words) {
    GString *out = g_string_new(NULL);
    for (const unsigned char *p = (const unsigned char *)words; *p; p++) {
        if (g_ascii_isalnum(*p) || *p == '-' || *p == '.' || *p == '_' || *p == '~') {
            g_string_append_c(out, (char)*p);
        } else {
            g_string_append_printf(out, "%%%02X", *p);
        }
    }
    return g_string_free(out, FALSE);
}

static char *search_for(const char *words, const char *template) {
    if (template == NULL) template = SEARCH_DEFAULT_ENGINE;
    char *escaped = address_escape_words(words);
    const char *mark = strstr(template, "%s");
    char *url;
    if (mark != NULL) {
        GString *out = g_string_new(NULL);
        g_string_append_len(out, template, (gssize)(mark - template));
        g_string_append(out, escaped);
        g_string_append(out, mark + 2);
        url = g_string_free(out, FALSE);
    } else {
        url = g_strdup(template);
    }
    g_free(escaped);
    return url;
}

char *address_url_from_text(const char *typed, const char *template) {
    if (typed == NULL) return NULL;
    char *text = g_strstrip(g_strdup(typed));
    if (*text == '\0') {
        g_free(text);
        return NULL;
    }
    char *result = NULL;

    // Written with a scheme, it is taken at its word if the window can show it.
    if (strstr(text, "://") != NULL || g_ascii_strncasecmp(text, "about:", 6) == 0 ||
        g_ascii_strncasecmp(text, "data:", 5) == 0) {
        if (is_ours_scheme(text)) result = g_strdup(text);
        g_free(text);
        if (result) return result;
        return search_for(typed, template);
    }

    // A path on this machine: only when it exists.
    if ((text[0] == '/' && text[1] != '/') || g_str_has_prefix(text, "~/")) {
        char *expanded = g_str_has_prefix(text, "~/")
                             ? g_build_filename(g_get_home_dir(), text + 2, NULL)
                             : g_strdup(text);
        if (g_file_test(expanded, G_FILE_TEST_IS_REGULAR)) {
            char *uri = g_filename_to_uri(expanded, NULL, NULL);
            if (uri) {
                g_free(expanded);
                g_free(text);
                return uri;
            }
        }
        g_free(expanded);
    }

    // A search has spaces in it; an address never does.
    gboolean has_space = FALSE;
    for (const char *q = text; *q; q++) {
        if (g_ascii_isspace(*q)) {
            has_space = TRUE;
            break;
        }
    }
    if (!has_space) {
        // This machine by its IPv6 address, [::1]:3000, is a place too.
        if (g_str_has_prefix(text, "[::1]")) {
            result = g_strdup_printf("http://%s", text);
        } else {
            // Everything before the path, query or fragment is the host.
            const char *head_end = text;
            while (*head_end && *head_end != '/' && *head_end != '?' && *head_end != '#') head_end++;
            size_t head_len = (size_t)(head_end - text);
            char *head = g_strndup(text, head_len);
            if (strchr(head, '@') == NULL) {
                // Port, if any, is not part of the host.
                char *colon = strrchr(head, ':');
                char *host = colon ? g_strndup(head, (size_t)(colon - head)) : g_strdup(head);
                char *lower = g_ascii_strdown(host, -1);
                if (looks_like_host(lower, strlen(lower))) {
                    gboolean local = is_local_host(lower);
                    result = g_strdup_printf("%s%s", local ? "http://" : "https://", text);
                }
                g_free(lower);
                g_free(host);
            }
            g_free(head);
        }
    }

    g_free(text);
    if (result) return result;
    return search_for(typed, template);
}
