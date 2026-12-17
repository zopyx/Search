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

gboolean privacy_offer_autofill(gboolean is_private) {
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

const char *privacy_range_label(PrivacyRange range) {
    switch (range) {
    case PRIVACY_RANGE_HOUR: return "Last hour";
    case PRIVACY_RANGE_DAY: return "Last 24 hours";
    case PRIVACY_RANGE_WEEK: return "Last 7 days";
    case PRIVACY_RANGE_MONTH: return "Last 4 weeks";
    case PRIVACY_RANGE_ALL: return "All time";
    }
    return "All time";
}

gint64 privacy_range_span_usec(PrivacyRange range) {
    switch (range) {
    case PRIVACY_RANGE_HOUR: return (gint64)G_USEC_PER_SEC * 60 * 60;
    case PRIVACY_RANGE_DAY: return (gint64)G_USEC_PER_SEC * 60 * 60 * 24;
    case PRIVACY_RANGE_WEEK: return (gint64)G_USEC_PER_SEC * 60 * 60 * 24 * 7;
    case PRIVACY_RANGE_MONTH: return (gint64)G_USEC_PER_SEC * 60 * 60 * 24 * 28;
    case PRIVACY_RANGE_ALL: return 0;
    }
    return 0;
}

gint64 privacy_range_cutoff_usec(PrivacyRange range, gint64 now_usec) {
    gint64 span = privacy_range_span_usec(range);
    if (span <= 0) return 0;
    return now_usec > span ? now_usec - span : 0;
}

guint privacy_history_clear(History *history, PrivacyRange range, gint64 now_usec) {
    if (history == NULL) return 0;
    gint64 cutoff = privacy_range_cutoff_usec(range, now_usec);
    return history_remove_since(history, cutoff);
}

guint privacy_history_clear_all(History *history) {
    if (history == NULL) return 0;
    return history_remove_since(history, 0);
}
