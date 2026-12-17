// Clear-browsing-data helpers: the time ranges Settings › Privacy offers and
// removing matching entries from history.
#ifndef SEARCH_PRIVACY_H
#define SEARCH_PRIVACY_H

#include <glib.h>

#include "history.h"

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
