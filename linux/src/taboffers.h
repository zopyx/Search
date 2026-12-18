// Tab offers: the open tabs and pins that answer to what is typed in a tab's
// address field, the way Sources/Search/Browser.swift `tabOffers(for:)` ranks
// them: the name or address starting with what was typed first, then every
// typed word starting a word of the name or a part of the address, then every
// word somewhere in them; only a whole word of two or more letters counts
// there, or "e" would name every tab. Open tabs come first (at most three),
// then pins (at most two); the tab being edited is never offered, nor is a
// blank new tab. Plain glib, no GTK, so the tests run headless.
#ifndef SEARCH_TABOFFERS_H
#define SEARCH_TABOFFERS_H

#include <glib.h>

#define TABOFFERS_MAX_OPEN 3
#define TABOFFERS_MAX_PINS 2

typedef struct {
    const char *id;      // caller's identifier, handed back in the offer
    const char *label;   // the tab's shown name
    const char *address; // page address; NULL/empty for a page-less entry
    gboolean pinned;     // a pin rather than an open tab
    gint64 touched;      // last looked at; the later, the higher
    gboolean blank;      // a blank new tab, never offered
} TabOfferInput;

typedef struct {
    char *id;
    char *label;
    char *address; // as the row shows it (address_pretty)
    gboolean pinned;
} TabOffer;

// How well what is typed names a tab: 3 when its label or address starts with
// it, 2 when every word typed starts a word of the label or a part of the
// address, 1 when every word is somewhere in them, 0 not at all.
int taboffers_relevance(const char *label, const char *address, const char *typed);

// The offers for `typed` among `count` entries, the active one never offered.
// The returned GPtrArray owns its TabOffer* and is freed with
// g_ptr_array_unref().
GPtrArray *taboffers_collect(const TabOfferInput *tabs, guint count, const char *active_id,
                             const char *typed);

#endif
