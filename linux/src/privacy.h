// What a private tab keeps and what it leaves alone. Plain GLib, no GTK, so
// the boundaries are unit tested headless: a private tab writes no history,
// no session entry, no closed-tab entry, no bookmark, no zoom, no hide rule,
// no password and no download, and it has its own ephemeral network session.
#ifndef SEARCH_PRIVACY_H
#define SEARCH_PRIVACY_H

#include <glib.h>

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

// Passwords, downloads, pins and tab groups.
gboolean privacy_offer_passwords(gboolean is_private);
gboolean privacy_accept_download(gboolean is_private);
gboolean privacy_allow_pin(gboolean is_private);
gboolean privacy_allow_group(gboolean is_private);

// UI: a blank private tab is called "Private"; the window title of a private
// tab never names the page.
const char *privacy_blank_title(gboolean is_private);
const char *privacy_window_title(gboolean is_private, const char *page_title);

#endif
