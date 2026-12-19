// Go to a selected address (GoToSelection.swift): which selections are a
// place to go, what the page context menu item says, and where it sits.
#ifndef SEARCH_GOTOSELECTION_H
#define SEARCH_GOTOSELECTION_H

#include <glib.h>

// How long a selection told by the page stays the menu's: the menu comes up
// at once and the next right-click tells its own (SelectedAddress.fresh).
#define GOTOSELECTION_FRESH_SECONDS 1.0

// The address the selected words are, or the one address in them, or NULL.
// Only addresses on the web (http/https with a host); never mailto:,
// javascript: or file:.
char *gotoselection_url(const char *selection);

// Quotes, brackets and sentence punctuation that prose puts around an
// address, taken off its ends; a closing bracket stays when the address
// opened one.
char *gotoselection_trimmed(const char *text);

// The menu item's name: "Go to example.com/docs", cut short in the middle of
// a long one, without the scheme or a lone "/".
char *gotoselection_title(const char *url);

// Whether the title is WebKitGTK's search item ("Search the Web", German
// "Im Netz suchen"), which Go to sits above.
gboolean gotoselection_is_search_title(const char *title);

#endif
