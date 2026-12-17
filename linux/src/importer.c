#include "importer.h"

#include <string.h>

static void link_free(gpointer data) {
    ImportedLink *l = data;
    g_free(l->url);
    g_free(l->title);
    g_free(l->folder);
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

static char *trim_text(const char *text) {
    char *copy = g_strdup(text ? text : "");
    g_strstrip(copy);
    char *out = g_strdup(copy);
    g_free(copy);
    return out;
}

// The current folder nesting as "Parent/Child", or "" at the top level.
static char *stack_path(GPtrArray *stack) {
    GString *out = g_string_new(NULL);
    for (guint i = 0; i < stack->len; i++) {
        const char *name = g_ptr_array_index(stack, i);
        if (name == NULL || name[0] == '\0') continue;
        if (out->len > 0) g_string_append_c(out, '/');
        g_string_append(out, name);
    }
    return g_string_free(out, FALSE);
}

static gboolean tag_boundary(char c) {
    return c == '\0' || c == '>' || g_ascii_isspace(c);
}

GPtrArray *importer_bookmarks_html(const char *html) {
    GPtrArray *links = g_ptr_array_new_with_free_func(link_free);
    if (html == NULL) return links;

    // Each <DL> pushes the folder named by the <H3> just before it (NULL for
    // the unnamed root list that wraps the whole file).
    GPtrArray *stack = g_ptr_array_new_with_free_func(g_free);
    char *pending = NULL;
    const char *p = html;

    while ((p = strchr(p, '<')) != NULL) {
        if (g_ascii_strncasecmp(p, "<dl", 3) == 0 && tag_boundary(p[3])) {
            g_ptr_array_add(stack, pending ? g_strdup(pending) : NULL);
            g_clear_pointer(&pending, g_free);
            p += 3;
            continue;
        }
        if (g_ascii_strncasecmp(p, "</dl", 4) == 0) {
            if (stack->len > 0) g_ptr_array_remove_index(stack, stack->len - 1);
            p += 4;
            continue;
        }
        if (g_ascii_strncasecmp(p, "<h3", 3) == 0 && tag_boundary(p[3])) {
            const char *tag_end = strchr(p, '>');
            if (tag_end == NULL) break;
            const char *close = find_ci(tag_end + 1, "</h3>");
            if (close == NULL) break;
            char *raw = unescape_range(tag_end + 1, close);
            g_free(pending);
            pending = trim_text(raw);
            g_free(raw);
            p = close + 5;
            continue;
        }
        if (g_ascii_strncasecmp(p, "<a ", 3) == 0) {
            const char *tag_end = strchr(p, '>');
            if (tag_end == NULL) break;
            const char *href = find_ci(p, "href=");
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
                char *trimmed = trim_text(title);
                g_free(title);
                title = trimmed;
                if (title[0] == '\0') {
                    g_free(title);
                    title = g_strdup(url);
                }
                if (g_ascii_strncasecmp(url, "http://", 7) == 0 ||
                    g_ascii_strncasecmp(url, "https://", 8) == 0 ||
                    g_ascii_strncasecmp(url, "ftp://", 6) == 0) {
                    ImportedLink *link = g_new0(ImportedLink, 1);
                    link->url = url;
                    link->title = title;
                    link->folder = stack_path(stack);
                    g_ptr_array_add(links, link);
                    url = NULL;
                } else {
                    g_free(title);
                }
            }
            g_free(url);
            p = close_a ? close_a + 4 : tag_end + 1;
            continue;
        }
        p++;
    }

    g_free(pending);
    g_ptr_array_unref(stack);
    return links;
}

void importer_links_free(GPtrArray *links) {
    if (links) g_ptr_array_unref(links);
}
