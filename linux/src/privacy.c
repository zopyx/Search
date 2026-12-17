#include "privacy.h"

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
