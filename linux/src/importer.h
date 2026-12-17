// Reading bookmarks out of another browser's HTML export (the Netscape
// bookmark format Chrome, Firefox, Safari and Search's own export write).
// Pure text in, links and their folder paths out; no GTK, so it can be
// tested headless.
#ifndef SEARCH_IMPORTER_H
#define SEARCH_IMPORTER_H

#include <glib.h>

typedef struct {
    char *url;
    char *title;
    char *folder; // "" for the top level, "A/B" inside nested folders
} ImportedLink;

// Links in the document, in page order. Free with importer_links_free().
GPtrArray *importer_bookmarks_html(const char *html);
void importer_links_free(GPtrArray *links);

#endif
