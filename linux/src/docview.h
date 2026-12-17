// HTML pages for the built-in document views: Markdown preview/editor, local
// text viewer, archive listing and error pages. Every dynamic value is escaped
// here; page scripts live in data/doc.js. Plain GLib (except for reading the
// Archive entry table), so the generated markup can be tested headless.
#ifndef SEARCH_DOCVIEW_H
#define SEARCH_DOCVIEW_H

#include <glib.h>
#include "archive.h"

char *docview_markdown_page(const char *title, const char *source, gboolean editable,
                            const char *status, const char *js);
char *docview_text_page(const char *title, const char *text, const char *encoding, const char *js);
char *docview_archive_page(const char *title, const Archive *archive, const char *status, const char *js);
char *docview_message_page(const char *title, const char *message, gboolean retry, const char *js);

// True when the path/name ends in .md or .markdown (case-insensitive), with
// an optional query/fragment when a URL is passed.
gboolean docview_is_markdown_name(const char *name);
gboolean docview_is_archive_name(const char *name);
gboolean docview_is_pdf_name(const char *name);

#endif
