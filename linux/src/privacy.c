#include "privacy.h"

#include <string.h>

static gboolean nonempty(const char *text) {
    return text != NULL && text[0] != '\0';
}

gboolean privacy_record_history(gboolean is_private, const char *uri) {
    if (is_private || uri == NULL) return FALSE;
    return g_str_has_prefix(uri, "http://") || g_str_has_prefix(uri, "https://");
}

gboolean privacy_save_session_tab(gboolean is_private, const char *uri) {
    return !is_private && nonempty(uri);
}

gboolean privacy_push_closed_tab(gboolean is_private, const char *url) {
    return !is_private && nonempty(url);
}

gboolean privacy_allow_bookmark(gboolean is_private) {
    return !is_private;
}

gboolean privacy_persist_zoom(gboolean is_private, const char *host) {
    return !is_private && nonempty(host);
}

gboolean privacy_apply_saved_zoom(gboolean is_private, const char *host) {
    // Private tabs start at 100% and keep their zoom to themselves.
    return !is_private && nonempty(host);
}

gboolean privacy_persist_hide(gboolean is_private, const char *host, const char *selector) {
    return !is_private && nonempty(host) && nonempty(selector);
}

gboolean privacy_offer_passwords(gboolean is_private) {
    return !is_private;
}

gboolean privacy_accept_download(gboolean is_private) {
    return !is_private;
}

gboolean privacy_allow_pin(gboolean is_private) {
    return !is_private;
}

gboolean privacy_allow_group(gboolean is_private) {
    return !is_private;
}

const char *privacy_blank_title(gboolean is_private) {
    return is_private ? "Private" : "New Tab";
}

const char *privacy_window_title(gboolean is_private, const char *page_title) {
    if (is_private) return "Private Tab";
    return page_title != NULL ? page_title : "Search";
}
