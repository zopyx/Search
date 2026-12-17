#include "markdown.h"

#include <string.h>

static void append_escaped(GString *out, const char *s, gsize len) {
    for (gsize i = 0; i < len; i++) {
        char c = s[i];
        switch (c) {
        case '&': g_string_append(out, "&amp;"); break;
        case '<': g_string_append(out, "&lt;"); break;
        case '>': g_string_append(out, "&gt;"); break;
        case '"': g_string_append(out, "&quot;"); break;
        case '\'': g_string_append(out, "&#39;"); break;
        default: g_string_append_c(out, c); break;
        }
    }
}

static void append_attr_escaped(GString *out, const char *s, gsize len) {
    append_escaped(out, s, len);
}

static gboolean is_space(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

gboolean markdown_url_is_safe(const char *url) {
    if (url == NULL) return FALSE;
    while (*url && is_space(*url)) url++;
    if (*url == '\0') return FALSE;
    // A scheme is ASCII letters/digits/+/-/. before ':'; a slash, '?' or '#'
    // before that means the destination is relative.
    const char *p = url;
    while (*p && *p != ':' && *p != '/' && *p != '?' && *p != '#') {
        unsigned char c = (unsigned char)*p;
        if (c < 0x20 || c == 0x7f) return FALSE;
        p++;
    }
    if (*p != ':') {
        if (url[0] == '/' && url[1] == '/') return FALSE; // protocol-relative
        return TRUE; // relative path or fragment
    }
    gsize n = (gsize)(p - url);
    if (n == 0) return FALSE;
    char *scheme = g_ascii_strdown(url, (gint)n);
    gboolean ok = strcmp(scheme, "http") == 0 || strcmp(scheme, "https") == 0 ||
                  strcmp(scheme, "mailto") == 0 || strcmp(scheme, "file") == 0;
    if (ok) {
        const char *rest = p + 1;
        for (const char *q = rest; *q; q++) {
            unsigned char c = (unsigned char)*q;
            if (c < 0x20 || c == 0x7f) {
                ok = FALSE;
                break;
            }
        }
    }
    g_free(scheme);
    return ok;
}

static void render_inline(GString *out, const char *s, gsize len, int depth);

static gboolean find_closing(const char *s, gsize len, gsize start, const char *marker, gsize *pos) {
    gsize mlen = strlen(marker);
    for (gsize i = start; i + mlen <= len; i++) {
        if (s[i] == '\\') {
            i++;
            continue;
        }
        if (memcmp(s + i, marker, mlen) == 0) {
            *pos = i;
            return TRUE;
        }
    }
    return FALSE;
}

static gboolean is_word(unsigned char c) {
    return g_ascii_isalnum(c) || c >= 0x80;
}

static void render_inline(GString *out, const char *s, gsize len, int depth) {
    if (depth > 12) {
        append_escaped(out, s, len);
        return;
    }
    gsize i = 0;
    while (i < len) {
        char c = s[i];
        if (c == '\\' && i + 1 < len && strchr("\\`*_{}[]()#+-.!~|>", s[i + 1])) {
            append_escaped(out, &s[i + 1], 1);
            i += 2;
            continue;
        }
        if (c == '`') {
            gsize end = 0;
            if (find_closing(s, len, i + 1, "`", &end)) {
                g_string_append(out, "<code>");
                append_escaped(out, s + i + 1, end - i - 1);
                g_string_append(out, "</code>");
                i = end + 1;
                continue;
            }
        }
        if ((c == '*' || c == '_') && i + 1 < len) {
            const char *marker = (i + 1 < len && s[i + 1] == c) ? (c == '*' ? "**" : "__") : (c == '*' ? "*" : "_");
            gsize mlen = strlen(marker);
            if (mlen == 2 || !(i > 0 && is_word((unsigned char)s[i - 1]))) {
                gsize end = 0;
                if (find_closing(s, len, i + mlen, marker, &end) && end > i + mlen) {
                    // For a single underscore/delimiter require the closing one
                    // not to sit in the middle of a word.
                    gboolean close_ok = mlen == 2 || end + 1 >= len || !is_word((unsigned char)s[end + 1]);
                    if (close_ok) {
                        g_string_append(out, mlen == 2 ? "<strong>" : "<em>");
                        render_inline(out, s + i + mlen, end - i - mlen, depth + 1);
                        g_string_append(out, mlen == 2 ? "</strong>" : "</em>");
                        i = end + mlen;
                        continue;
                    }
                }
            }
        }
        if (c == '~' && i + 1 < len && s[i + 1] == '~') {
            gsize end = 0;
            if (find_closing(s, len, i + 2, "~~", &end) && end > i + 2) {
                g_string_append(out, "<del>");
                render_inline(out, s + i + 2, end - i - 2, depth + 1);
                g_string_append(out, "</del>");
                i = end + 2;
                continue;
            }
        }
        // Images and links: [label](url) and ![alt](url)
        gboolean image = (c == '!' && i + 1 < len && s[i + 1] == '[');
        if (c == '[' || image) {
            gsize label_start = i + (image ? 2 : 1);
            gsize close = 0;
            if (find_closing(s, len, label_start, "]", &close) && close + 1 < len && s[close + 1] == '(') {
                gsize paren = 0;
                if (find_closing(s, len, close + 2, ")", &paren)) {
                    gsize ustart = close + 2;
                    while (ustart < paren && is_space(s[ustart])) ustart++;
                    gsize uend = paren;
                    while (uend > ustart && is_space(s[uend - 1])) uend--;
                    char *url = g_strndup(s + ustart, uend - ustart);
                    if (markdown_url_is_safe(url)) {
                        if (image) {
                            g_string_append(out, "<img src=\"");
                            append_attr_escaped(out, url, strlen(url));
                            g_string_append(out, "\" alt=\"");
                            append_attr_escaped(out, s + label_start, close - label_start);
                            g_string_append(out, "\">");
                        } else {
                            g_string_append(out, "<a href=\"");
                            append_attr_escaped(out, url, strlen(url));
                            g_string_append(out, "\">");
                            render_inline(out, s + label_start, close - label_start, depth + 1);
                            g_string_append(out, "</a>");
                        }
                        i = paren + 1;
                        g_free(url);
                        continue;
                    }
                    g_free(url);
                }
            }
        }
        if (c == '<') {
            // Safe autolink <https://…>; anything else is escaped as text.
            gsize end = 0;
            for (gsize j = i + 1; j < len && j - i < 300; j++) {
                if (s[j] == '>') {
                    end = j;
                    break;
                }
                if (s[j] == '<' || is_space(s[j])) break;
            }
            if (end > i + 1) {
                char *url = g_strndup(s + i + 1, end - i - 1);
                if ((g_str_has_prefix(url, "http://") || g_str_has_prefix(url, "https://") ||
                     g_str_has_prefix(url, "mailto:")) &&
                    markdown_url_is_safe(url)) {
                    g_string_append(out, "<a href=\"");
                    append_attr_escaped(out, url, strlen(url));
                    g_string_append(out, "\">");
                    append_escaped(out, url, strlen(url));
                    g_string_append(out, "</a>");
                    i = end + 1;
                    g_free(url);
                    continue;
                }
                g_free(url);
            }
        }
        if (c == '\n') {
            // Two trailing spaces are a hard break; handled by caller.
            g_string_append_c(out, '\n');
            i++;
            continue;
        }
        append_escaped(out, &s[i], 1);
        i++;
    }
}

static gboolean line_is_hr(const char *line, gsize len) {
    int dash = 0, star = 0, under = 0;
    for (gsize i = 0; i < len; i++) {
        char c = line[i];
        if (c == ' ') continue;
        if (c == '-') dash++;
        else if (c == '*') star++;
        else if (c == '_') under++;
        else return FALSE;
    }
    return dash >= 3 || star >= 3 || under >= 3;
}

static gboolean line_fence(const char *line, gsize len, char *fence_char, gsize *fence_len) {
    gsize i = 0;
    while (i < len && line[i] == ' ') i++;
    if (i + 3 > len) return FALSE;
    char c = line[i];
    if (c != '`' && c != '~') return FALSE;
    gsize n = 0;
    while (i + n < len && line[i + n] == c) n++;
    if (n < 3) return FALSE;
    *fence_char = c;
    *fence_len = n;
    return TRUE;
}

typedef struct {
    const char *s;
    gsize len;
    gsize pos;
} LineReader;

static gboolean next_line(LineReader *r, const char **line, gsize *len) {
    if (r->pos >= r->len) return FALSE;
    const char *start = r->s + r->pos;
    const char *nl = memchr(start, '\n', r->len - r->pos);
    gsize l = nl ? (gsize)(nl - start) : r->len - r->pos;
    if (l > 0 && start[l - 1] == '\r') l--;
    *line = start;
    *len = l;
    r->pos += (nl ? (gsize)(nl - start) + 1 : r->len - r->pos);
    return TRUE;
}

static gboolean is_list_item(const char *line, gsize len, gboolean *ordered, gsize *content_start) {
    gsize i = 0;
    while (i < len && line[i] == ' ') i++;
    if (i + 1 < len && (line[i] == '-' || line[i] == '*' || line[i] == '+') && is_space(line[i + 1])) {
        *ordered = FALSE;
        *content_start = i + 2;
        return TRUE;
    }
    gsize j = i;
    while (j < len && g_ascii_isdigit(line[j])) j++;
    if (j > i && j + 1 < len && (line[j] == '.' || line[j] == ')') && is_space(line[j + 1])) {
        *ordered = TRUE;
        *content_start = j + 2;
        return TRUE;
    }
    return FALSE;
}

static gboolean line_blank(const char *line, gsize len) {
    for (gsize i = 0; i < len; i++)
        if (!is_space(line[i])) return FALSE;
    return TRUE;
}

char *markdown_render_len(const char *source, gsize len) {
    GString *out = g_string_new(NULL);
    if (source == NULL) return g_string_free(out, FALSE);
    LineReader r = {source, len, 0};
    const char *line;
    gsize llen;
    gboolean in_para = FALSE;
    gboolean in_list = FALSE;
    gboolean list_ordered = FALSE;
    gboolean in_quote = FALSE;
    gboolean in_code = FALSE;
    char fence_char = 0;
    gsize fence_len = 0;
    GString *code = NULL;
    GString *para = NULL;

    #define FLUSH_PARA() do { \
        if (in_para && para != NULL) { \
            g_string_append(out, "<p>"); \
            render_inline(out, para->str, para->len, 0); \
            g_string_append(out, "</p>\n"); \
            g_string_truncate(para, 0); \
            in_para = FALSE; \
        } \
    } while (0)
    #define CLOSE_LIST() do { \
        if (in_list) { \
            g_string_append(out, list_ordered ? "</ol>\n" : "</ul>\n"); \
            in_list = FALSE; \
        } \
    } while (0)
    #define CLOSE_QUOTE() do { \
        if (in_quote) { \
            g_string_append(out, "</blockquote>\n"); \
            in_quote = FALSE; \
        } \
    } while (0)

    while (next_line(&r, &line, &llen)) {
        if (in_code) {
            char fc;
            gsize fl;
            if (line_fence(line, llen, &fc, &fl) && fc == fence_char && fl >= fence_len) {
                g_string_append(out, "<pre><code>");
                append_escaped(out, code->str, code->len);
                g_string_append(out, "</code></pre>\n");
                g_string_truncate(code, 0);
                in_code = FALSE;
            } else {
                g_string_append_len(code, line, (gssize)llen);
                g_string_append_c(code, '\n');
            }
            continue;
        }
        gsize indent = 0;
        while (indent < llen && line[indent] == ' ') indent++;
        char fc;
        gsize fl;
        if (indent <= 3 && line_fence(line, llen, &fc, &fl)) {
            FLUSH_PARA();
            CLOSE_LIST();
            CLOSE_QUOTE();
            in_code = TRUE;
            fence_char = fc;
            fence_len = fl;
            if (code == NULL) code = g_string_new(NULL);
            continue;
        }
        if (line_blank(line, llen)) {
            FLUSH_PARA();
            // Blank lines end a paragraph but allow lists to continue; close
            // lists on a following non-list line.
            continue;
        }
        // Setext heading (--- under a paragraph line).
        if (in_para && para != NULL && indent <= 3 && llen >= 1 && (line[0] == '=' || line[0] == '-')) {
            gboolean all = TRUE;
            char ch = line[0];
            for (gsize k = 0; k < llen; k++)
                if (line[k] != ch && line[k] != ' ') all = FALSE;
            if (all && line[0] == '=') {
                g_string_append(out, "<h1>");
                render_inline(out, para->str, para->len, 0);
                g_string_append(out, "</h1>\n");
                g_string_truncate(para, 0);
                in_para = FALSE;
                continue;
            }
        }
        if (indent <= 3 && llen > indent && line[indent] == '#') {
            gsize hashes = 0;
            while (indent + hashes < llen && line[indent + hashes] == '#') hashes++;
            if (hashes >= 1 && hashes <= 6 &&
                (indent + hashes == llen || is_space(line[indent + hashes]))) {
                FLUSH_PARA();
                CLOSE_LIST();
                CLOSE_QUOTE();
                gsize start = indent + hashes;
                while (start < llen && is_space(line[start])) start++;
                gsize end = llen;
                while (end > start && is_space(line[end - 1])) end--;
                while (end > start && line[end - 1] == '#') end--;
                while (end > start && is_space(line[end - 1])) end--;
                g_string_append_printf(out, "<h%u>", (unsigned)hashes);
                render_inline(out, line + start, end - start, 0);
                g_string_append_printf(out, "</h%u>\n", (unsigned)hashes);
                continue;
            }
        }
        if (indent <= 3 && line_is_hr(line, llen)) {
            FLUSH_PARA();
            CLOSE_LIST();
            CLOSE_QUOTE();
            g_string_append(out, "<hr>\n");
            continue;
        }
        if (indent <= 3 && llen > indent && line[indent] == '>') {
            FLUSH_PARA();
            CLOSE_LIST();
            if (!in_quote) {
                g_string_append(out, "<blockquote>\n");
                in_quote = TRUE;
            }
            gsize start = indent + 1;
            if (start < llen && line[start] == ' ') start++;
            g_string_append(out, "<p>");
            render_inline(out, line + start, llen - start, 0);
            g_string_append(out, "</p>\n");
            continue;
        }
        if (indent < 4) {
            gboolean ordered = FALSE;
            gsize content = 0;
            if (is_list_item(line, llen, &ordered, &content)) {
                FLUSH_PARA();
                CLOSE_QUOTE();
                if (!in_list || list_ordered != ordered) {
                    CLOSE_LIST();
                    g_string_append(out, ordered ? "<ol>\n" : "<ul>\n");
                    in_list = TRUE;
                    list_ordered = ordered;
                }
                g_string_append(out, "<li>");
                render_inline(out, line + content, llen - content, 0);
                g_string_append(out, "</li>\n");
                continue;
            }
        }
        if (in_list) {
            // A non-list line after a list ends the list and starts a paragraph.
            CLOSE_LIST();
        }
        if (in_quote && !(indent <= 3 && llen > indent && line[indent] == '>')) CLOSE_QUOTE();
        if (!in_para) {
            if (para == NULL) para = g_string_new(NULL);
            g_string_truncate(para, 0);
            in_para = TRUE;
            g_string_append_len(para, line, (gssize)llen);
        } else {
            g_string_append_c(para, '\n');
            g_string_append_len(para, line, (gssize)llen);
        }
    }
    if (in_code && code != NULL) {
        g_string_append(out, "<pre><code>");
        append_escaped(out, code->str, code->len);
        g_string_append(out, "</code></pre>\n");
    }
    FLUSH_PARA();
    CLOSE_LIST();
    CLOSE_QUOTE();
    if (code) g_string_free(code, TRUE);
    if (para) g_string_free(para, TRUE);
    #undef FLUSH_PARA
    #undef CLOSE_LIST
    #undef CLOSE_QUOTE
    return g_string_free(out, FALSE);
}

char *markdown_render(const char *source) {
    return markdown_render_len(source ? source : "", source ? strlen(source) : 0);
}
