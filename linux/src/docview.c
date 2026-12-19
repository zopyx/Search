#include "docview.h"
#include "internal.h"
#include "markdown.h"
#include "textfile.h"

#include <string.h>

static char *esc(const char *s) {
    return internal_html_escape(s ? s : "");
}

static const char *page_css(void) {
    return
        ":root { color-scheme: light dark; }"
        "* { box-sizing: border-box; }"
        "body { margin: 0; font: 15px/1.6 -apple-system, \"Segoe UI\", Cantarell, sans-serif; }"
        "@media (prefers-color-scheme: light) { body { background: #ffffff; color: #171717; } .doc-bar { background: #f6f6f6; border-color: #e8e8e8; } .doc-label { color: #8c8c8c; } .doc-btn { background: #ffffff; border-color: #d8d8d8; color: #171717; } .doc-btn:hover { background: #efefef; } pre, code, .doc-editor { background: #f3f3f3; } blockquote { border-color: #d0d0d0; color: #555555; } .archive-table th, .archive-table td { border-color: #e8e8e8; } .archive-table th { background: #fafafa; } a { color: #0066cc; } }"
        "@media (prefers-color-scheme: dark) { body { background: #1c1c1c; color: #ededed; } .doc-bar { background: #262626; border-color: #333333; } .doc-label { color: #949494; } .doc-btn { background: #2d2d2d; border-color: #444444; color: #ededed; } .doc-btn:hover { background: #3a3a3a; } pre, code, .doc-editor { background: #262626; } blockquote { border-color: #555555; color: #bdbdbd; } .archive-table th, .archive-table td { border-color: #333333; } .archive-table th { background: #222222; } a { color: #6cb4ff; } }"
        ".doc-bar { display: flex; align-items: center; gap: 10px; padding: 7px 12px; border-bottom: 1px solid; position: sticky; top: 0; z-index: 2; min-height: 40px; }"
        ".doc-label { font-size: 12px; font-weight: 600; text-transform: uppercase; letter-spacing: .04em; }"
        ".doc-title { font-size: 13px; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; max-width: 46vw; }"
        ".doc-spacer { flex: 1; }"
        ".doc-status { font-size: 12px; color: #2e8b57; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; max-width: 30vw; }"
        ".doc-status.error { color: #c0392b; }"
        ".doc-btn { border: 1px solid; border-radius: 6px; padding: 4px 10px; font-size: 12px; cursor: pointer; min-height: 26px; }"
        ".doc-btn:disabled { opacity: .5; cursor: default; }"
        ".markdown-body { max-width: 860px; margin: 0 auto; padding: 24px 32px 80px; overflow-wrap: anywhere; }"
        ".markdown-body h1 { font-size: 30px; margin: 0 0 18px; }"
        ".markdown-body h2 { font-size: 24px; margin: 28px 0 12px; }"
        ".markdown-body h3 { font-size: 20px; margin: 24px 0 10px; }"
        ".markdown-body h4, .markdown-body h5, .markdown-body h6 { font-size: 17px; margin: 20px 0 8px; }"
        ".markdown-body p { margin: 0 0 14px; }"
        ".markdown-body ul, .markdown-body ol { padding-left: 26px; margin: 0 0 14px; }"
        ".markdown-body li { margin: 2px 0; }"
        ".markdown-body code { font: 13px/1.45 ui-monospace, SFMono-Regular, Menlo, Consolas, monospace; padding: 1px 5px; border-radius: 4px; }"
        ".markdown-body pre { padding: 12px 14px; border-radius: 7px; overflow-x: auto; }"
        ".markdown-body pre code { padding: 0; background: transparent; }"
        ".markdown-body blockquote { margin: 0 0 14px; padding: 2px 0 2px 14px; border-left: 3px solid; }"
        ".markdown-body hr { border: none; border-top: 1px solid #bdbdbd; margin: 22px 0; }"
        ".markdown-body img { max-width: 100%; height: auto; }"
        ".doc-editor { display: none; width: 100%; height: calc(100vh - 41px); border: 0; padding: 20px 24px; font: 13px/1.5 ui-monospace, SFMono-Regular, Menlo, Consolas, monospace; resize: none; outline: none; color: inherit; }"
        ".doc-text { margin: 0; padding: 20px 24px 80px; font: 13px/1.5 ui-monospace, SFMono-Regular, Menlo, Consolas, monospace; white-space: pre-wrap; overflow-wrap: anywhere; }"
        ".doc-wrap { max-width: 960px; margin: 0 auto; padding: 22px 28px 80px; }"
        ".doc-wrap h2 { font-size: 18px; margin: 0 0 12px; }"
        ".archive-table { width: 100%; border-collapse: collapse; font-size: 13px; }"
        ".archive-table th, .archive-table td { text-align: left; padding: 6px 8px; border-bottom: 1px solid; }"
        ".archive-table th.size, .archive-table td.size { text-align: right; white-space: nowrap; width: 110px; }"
        ".unsafe { color: #c0392b; font-size: 11px; margin-left: 6px; }"
        ".message { max-width: 680px; margin: 60px auto; padding: 0 24px; text-align: center; }"
        ".message h2 { font-size: 22px; margin: 0 0 10px; }"
        ".message p { color: #8c8c8c; white-space: pre-wrap; overflow-wrap: anywhere; }";
}

static char *page_start(const char *title) {
    char *t = esc(title ? title : "Search");
    char *head = g_strdup_printf(
        "<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
        "<meta name=\"color-scheme\" content=\"light dark\">"
        "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        "<title>%s</title><style>%s</style></head>",
        t, page_css());
    g_free(t);
    return head;
}

static void append_js(GString *out, const char *js) {
    if (js != NULL && js[0] != '\0') {
        g_string_append(out, "<script>");
        g_string_append(out, js);
        g_string_append(out, "</script>");
    }
    g_string_append(out, "</body></html>");
}

char *docview_markdown_page(const char *title, const char *source, gboolean editable,
                            const char *status, const char *js) {
    const char *src = source ? source : "";
    char *head = page_start(title);
    char *fragment = markdown_render(src);
    char *src_esc = esc(src);
    char *title_esc = esc(title);
    char *status_esc = esc(status ? status : "");
    GString *out = g_string_new(head);
    g_free(head);
    g_string_append(out, "<body>");
    g_string_append(out, "<header class=\"doc-bar\">");
    if (editable) {
        g_string_append(out, "<button id=\"edit-toggle\" class=\"doc-btn\" type=\"button\">Edit</button>");
    } else {
        g_string_append(out, "<button id=\"reload-btn\" class=\"doc-btn\" type=\"button\">Reload</button>");
    }
    g_string_append_printf(
        out,
        "<span class=\"doc-label\">%s</span>"
        "<span class=\"doc-title\">%s</span>"
        "<span class=\"doc-spacer\"></span>"
        "<span id=\"doc-status\" class=\"doc-status%s\">%s</span>"
        "</header>",
        editable ? "Markdown" : "Remote Markdown", title_esc, status && status[0] ? "" : "", status_esc);
    g_string_append_printf(out, "<main id=\"preview\" class=\"markdown-body\">%s</main>", fragment);
    if (editable) {
        g_string_append_printf(out,
                               "<textarea id=\"editor\" class=\"doc-editor\" spellcheck=\"false\" "
                               "aria-label=\"Markdown source\">%s</textarea>",
                               src_esc);
    }
    g_free(fragment);
    g_free(src_esc);
    g_free(title_esc);
    g_free(status_esc);
    append_js(out, js);
    return g_string_free(out, FALSE);
}

char *docview_text_page(const char *title, const char *text, const char *encoding, const char *js) {
    char *head = page_start(title);
    char *title_esc = esc(title);
    char *enc_esc = esc(encoding ? encoding : "UTF-8");
    char *body = esc(text ? text : "");
    GString *out = g_string_new(head);
    g_free(head);
    g_string_append_printf(
        out,
        "<body><header class=\"doc-bar\">"
        "<span class=\"doc-label\">Text</span>"
        "<span class=\"doc-title\">%s</span>"
        "<span class=\"doc-spacer\"></span>"
        "<span id=\"doc-status\" class=\"doc-status\">%s</span>"
        "</header><pre class=\"doc-text\">%s</pre>",
        title_esc, enc_esc, body);
    g_free(title_esc);
    g_free(enc_esc);
    g_free(body);
    append_js(out, js);
    return g_string_free(out, FALSE);
}

static char *format_size(guint64 size) {
    if (size >= 1024ull * 1024ull * 1024ull) return g_strdup_printf("%.1f GB", (double)size / (1024.0 * 1024.0 * 1024.0));
    if (size >= 1024ull * 1024ull) return g_strdup_printf("%.1f MB", (double)size / (1024.0 * 1024.0));
    if (size >= 1024ull) return g_strdup_printf("%.1f KB", (double)size / 1024.0);
    return g_strdup_printf("%llu B", (unsigned long long)size);
}

char *docview_archive_page(const char *title, const Archive *archive, const char *status, const char *js) {
    char *head = page_start(title);
    char *title_esc = esc(title);
    char *status_esc = esc(status ? status : "");
    GString *out = g_string_new(head);
    g_free(head);
    g_string_append_printf(
        out,
        "<body><header class=\"doc-bar\">"
        "<button id=\"extract-btn\" class=\"doc-btn\" type=\"button\">Extract All</button>"
        "<span class=\"doc-label\">Archive</span>"
        "<span class=\"doc-title\">%s</span>"
        "<span class=\"doc-spacer\"></span>"
        "<span id=\"doc-status\" class=\"doc-status\">%s</span>"
        "</header><div class=\"doc-wrap\">",
        title_esc, status_esc);
    guint count = archive ? archive_entry_count(archive) : 0;
    if (count == 0) {
        g_string_append(out, "<p>This archive has no entries.</p>");
    } else {
        g_string_append_printf(out, "<h2>%u entries</h2><table class=\"archive-table\"><thead><tr><th>Name</th><th class=\"size\">Size</th></tr></thead><tbody>", count);
        for (guint i = 0; i < count; i++) {
            const ArchiveEntry *e = archive_entry(archive, i);
            char *name = esc(e->name);
            char *size = e->is_dir ? g_strdup("\xe2\x80\x94") : format_size(e->size);
            g_string_append_printf(out, "<tr><td>%s%s%s%s", name,
                                   e->is_symlink ? "<span class=\"unsafe\">symlink (skipped)</span>" : "",
                                   e->encrypted ? "<span class=\"unsafe\">encrypted (password required)</span>" : "",
                                   "");
            if (!archive_path_is_safe(e->name)) g_string_append(out, "<span class=\"unsafe\">unsafe path (refused)</span>");
            g_string_append_printf(out, "</td><td class=\"size\">%s</td></tr>", size);
            g_free(name);
            g_free(size);
        }
        g_string_append(out, "</tbody></table>");
    }
    g_string_append(out, "</div>");
    g_free(title_esc);
    g_free(status_esc);
    append_js(out, js);
    return g_string_free(out, FALSE);
}

char *docview_message_page(const char *title, const char *message, gboolean retry, const char *js) {
    char *head = page_start(title);
    char *title_esc = esc(title);
    char *msg_esc = esc(message);
    GString *out = g_string_new(head);
    g_free(head);
    g_string_append(out, "<body><div class=\"message\">");
    g_string_append_printf(out, "<h2>%s</h2><p>%s</p>", title_esc, msg_esc);
    if (retry) g_string_append(out, "<button id=\"reload-btn\" class=\"doc-btn\" type=\"button\">Reload</button>");
    g_string_append(out, "</div>");
    g_free(title_esc);
    g_free(msg_esc);
    append_js(out, js);
    return g_string_free(out, FALSE);
}

static gboolean name_has_ext(const char *name, const char *ext) {
    if (name == NULL || name[0] == '\0') return FALSE;
    // Strip query and fragment for URLs.
    const char *end = name + strlen(name);
    const char *q = strchr(name, '?');
    const char *h = strchr(name, '#');
    if (q && q < end) end = q;
    if (h && h < end) end = h;
    const char *slash = NULL;
    for (const char *p = name; p < end; p++)
        if (*p == '/') slash = p;
    const char *base = slash ? slash + 1 : name;
    gsize blen = (gsize)(end - base);
    gsize elen = strlen(ext);
    if (blen < elen) return FALSE;
    return g_ascii_strncasecmp(base + blen - elen, ext, elen) == 0;
}

gboolean docview_is_markdown_name(const char *name) {
    return name_has_ext(name, ".md") || name_has_ext(name, ".markdown");
}

gboolean docview_is_archive_name(const char *name) {
    return name_has_ext(name, ".zip") || name_has_ext(name, ".tar") || name_has_ext(name, ".tar.gz") ||
           name_has_ext(name, ".tgz");
}

gboolean docview_is_pdf_name(const char *name) {
    return name_has_ext(name, ".pdf");
}
