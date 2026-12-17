// The search:// pages: history, bookmarks and downloads drawn as a page of
// their own (typed in the field, like about: pages). Plain text in, HTML out.
#ifndef SEARCH_INTERNAL_H
#define SEARCH_INTERNAL_H

#include <glib.h>

typedef struct {
    const char *title;
    const char *url;
} PageLink;

char *internal_html_escape(const char *text);

// name: "history", "bookmarks", "downloads" (anything else gets "Not found").
char *internal_page(const char *name, const PageLink *links, guint count);

#endif
