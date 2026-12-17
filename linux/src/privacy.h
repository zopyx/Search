// What a private tab keeps and what it leaves alone. Plain GLib, no GTK, so
// the boundaries are unit tested headless: a private tab writes no history,
// no session entry, no closed-tab entry, no bookmark, no zoom, no hide rule,
// no password and no download, and it has its own ephemeral network session.
// Also clear-browsing-data helpers: the time ranges Settings › Privacy offers
// and removing matching entries from history.
#ifndef SEARCH_PRIVACY_H
#define SEARCH_PRIVACY_H

#include <glib.h>

#include "history.h"

// History, the saved session, the recently closed list and bookmarks.
gboolean privacy_record_history(gboolean is_private, const char *uri);
gboolean privacy_save_session_tab(gboolean is_private, const char *uri);
gboolean privacy_push_closed_tab(gboolean is_private, const char *url);
gboolean privacy_allow_bookmark(gboolean is_private);

// Per-site state: zoom levels and hide rules. A private tab may hide
// something for as long as the tab lives, but it never writes the rule out.
gboolean privacy_persist_zoom(gboolean is_private, const char *host);
gboolean privacy_apply_saved_zoom(gboolean is_private, const char *host);
gboolean privacy_persist_hide(gboolean is_private, const char *host, const char *selector);

// Passwords, addresses/cards, downloads, pins and tab groups.
gboolean privacy_offer_passwords(gboolean is_private);
gboolean privacy_offer_autofill(gboolean is_private);
gboolean privacy_accept_download(gboolean is_private);
gboolean privacy_allow_pin(gboolean is_private);
gboolean privacy_allow_group(gboolean is_private);

// UI: a blank private tab is called "Private"; the window title of a private
// tab never names the page.
const char *privacy_blank_title(gboolean is_private);
const char *privacy_window_title(gboolean is_private, const char *page_title);

typedef enum {
    PRIVACY_RANGE_HOUR,
    PRIVACY_RANGE_DAY,
    PRIVACY_RANGE_WEEK,
    PRIVACY_RANGE_MONTH,
    PRIVACY_RANGE_ALL,
} PrivacyRange;

const char *privacy_range_label(PrivacyRange range);
// Length of the range in microseconds; 0 for all time.
gint64 privacy_range_span_usec(PrivacyRange range);
// Oldest time still kept: now - span, or 0 when clearing everything.
gint64 privacy_range_cutoff_usec(PrivacyRange range, gint64 now_usec);

// Removes history entries inside the range and returns how many went.
guint privacy_history_clear(History *history, PrivacyRange range, gint64 now_usec);

// Clears the whole history (range ALL); returns how many went.
guint privacy_history_clear_all(History *history);

#endif
