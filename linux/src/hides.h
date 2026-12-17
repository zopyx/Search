// "Hide anything, for good": CSS selectors per site, saved in
// ~/.config/search-linux/hides.ini, applied before the page draws (a user
// style sheet per host). The picker in main.c sends the selector for a
// clicked element here.
#ifndef SEARCH_HIDES_H
#define SEARCH_HIDES_H

#include <glib.h>

typedef struct Hides Hides;

Hides *hides_open(const char *path);
void hides_free(Hides *hides);

// Adds a selector for a host ("example.com"). FALSE when it was already there.
gboolean hides_add(Hides *hides, const char *host, const char *selector);
guint hides_count(Hides *hides);

// The CSS for a host, to be used as a user style sheet: "sel { display: none
// !important; }\n" for each selector, or NULL when the host has none.
char *hides_css_for(Hides *hides, const char *host);

// The selectors hidden for a host, in the order they were added (char*, free
// with hides_selectors_free()).
GPtrArray *hides_list(const Hides *hides, const char *host);
void hides_selectors_free(GPtrArray *selectors);

// Removes a selector for a host. FALSE when it was not there.
gboolean hides_remove(Hides *hides, const char *host, const char *selector);

// Changes a saved selector for a host. FALSE when the old one was not there,
// the new one is empty, or another rule already uses it.
gboolean hides_replace(Hides *hides, const char *host, const char *old_selector,
                       const char *new_selector);

#endif
