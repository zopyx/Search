#include "importer.h"

#include <string.h>

static void link_free(gpointer data) {
    ImportedLink *l = data;
    g_free(l->url);
    g_free(l->title);
    g_free(l);
}

static void append_unescaped(GString *out, const char *start, const char *end) {
    for (const char *p = start; p < end; p++) {
        if (*p != '&') {
            g_string_append_c(out, *p);
            continue;
        }
        const char *semi = p;
        while (semi < end && *semi != ';' && semi - p < 10) semi++;
        if (semi >= end || *semi != ';') {
            g_string_append_c(out, *p);
            continue;
        }
        const char *entity = p + 1;
        gsize len = (gsize)(semi - entity);
        if (len == 3 && g_ascii_strncasecmp(entity, "amp", 3) == 0) g_string_append_c(out, '&');
        else if (len == 2 && g_ascii_strncasecmp(entity, "lt", 2) == 0) g_string_append_c(out, '<');
        else if (len == 2 && g_ascii_strncasecmp(entity, "gt", 2) == 0) g_string_append_c(out, '>');
        else if (len == 4 && g_ascii_strncasecmp(entity, "quot", 4) == 0) g_string_append_c(out, '"');
        else if (len == 4 && g_ascii_strncasecmp(entity, "apos", 4) == 0) g_string_append_c(out, '\'');
        else if (len == 1 && entity[0] == '#') {
            long code = 0;
            gboolean ok = TRUE;
            for (const char *q = entity + 1; q < semi; q++) {
                if (!g_ascii_isdigit(*q)) { ok = FALSE; break; }
                code = code * 10 + (*q - '0');
            }
            if (ok && code > 0 && code < 0x110000) {
                char buf[8] = {0};
                int n = g_unichar_to_utf8((gunichar)code, buf);
                g_string_append_len(out, buf, n);
            } else {
                g_string_append_len(out, p, semi - p + 1);
            }
        } else if (len == 4 && g_ascii_strncasecmp(entity, "nbsp", 4) == 0) {
            g_string_append_c(out, ' ');
        } else {
            g_string_append_len(out, p, semi - p + 1);
        }
        p = semi;
    }
}

static char *unescape_range(const char *start, const char *end) {
    GString *out = g_string_new(NULL);
    append_unescaped(out, start, end);
    return g_string_free(out, FALSE);
}

// Case-insensitive search for `needle` in the rest of the text.
static const char *find_ci(const char *haystack, const char *needle) {
    gsize n = strlen(needle);
    for (const char *p = haystack; *p; p++) {
        if (g_ascii_strncasecmp(p, needle, n) == 0) return p;
    }
    return NULL;
}

GPtrArray *importer_bookmarks_html(const char *html) {
    GPtrArray *links = g_ptr_array_new_with_free_func(link_free);
    if (html == NULL) return links;
    const char *cursor = html;
    while ((cursor = find_ci(cursor, "<a ")) != NULL) {
        const char *tag_end = strchr(cursor, '>');
        if (tag_end == NULL) break;
        const char *href = find_ci(cursor, "href=");
        char *url = NULL;
        if (href && href < tag_end) {
            href += 5;
            while (href < tag_end && g_ascii_isspace(*href)) href++;
            if (href < tag_end && (*href == '"' || *href == '\'')) {
                char quote = *href++;
                const char *close = memchr(href, quote, (size_t)(tag_end - href));
                if (close) url = unescape_range(href, close);
            } else {
                const char *close = href;
                while (close < tag_end && !g_ascii_isspace(*close) && *close != '>') close++;
                url = unescape_range(href, close);
            }
        }
        const char *body = tag_end + 1;
        const char *close_a = find_ci(body, "</a>");
        if (url && url[0] && close_a) {
            char *title = unescape_range(body, close_a);
            const char *t = title;
            while (g_ascii_isspace(*t)) t++;
            if (t[0] == '\0') {
                g_free(title);
                title = g_strdup(url);
            } else if (t != title) {
                char *trimmed = g_strdup(t);
                g_free(title);
                title = trimmed;
            }
            if (g_ascii_strncasecmp(url, "http://", 7) == 0 || g_ascii_strncasecmp(url, "https://", 8) == 0 ||
                g_ascii_strncasecmp(url, "ftp://", 6) == 0) {
                ImportedLink *link = g_new0(ImportedLink, 1);
                link->url = url;
                link->title = title;
                g_ptr_array_add(links, link);
                url = NULL;
            } else {
                g_free(title);
            }
        }
        g_free(url);
        cursor = close_a ? close_a + 4 : tag_end + 1;
    }
    return links;
}

void importer_links_free(GPtrArray *links) {
    if (links) g_ptr_array_unref(links);
}
