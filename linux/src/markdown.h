// A small, safe Markdown subset renderer for the local/remote Markdown
// preview. Input HTML is never passed through: every character is escaped
// and only the tags this file emits appear in the output. Plain GLib only,
// so the renderer and its sanitizing rules run headless in the tests.
#ifndef SEARCH_MARKDOWN_H
#define SEARCH_MARKDOWN_H

#include <glib.h>

// Render Markdown text to an HTML fragment. Never returns NULL.
char *markdown_render(const char *source);
char *markdown_render_len(const char *source, gsize len);

// Whether a link/image destination may be emitted in an href/src attribute:
// http, https, mailto and file URLs, or a relative path. javascript:, data:,
// vbscript: and other schemes are rejected.
gboolean markdown_url_is_safe(const char *url);

#endif
