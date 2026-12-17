// Load failures the browser can explain itself: DNS lookups (with a short
// automatic retry schedule), unreachable/timed-out sites, captive portals and
// TLS errors. Pure logic plus the friendly error page HTML, so the decisions
// run headless in tests.
#ifndef SEARCH_NETERROR_H
#define SEARCH_NETERROR_H

#include <gio/gio.h>
#include <glib.h>

typedef enum {
    NET_ERROR_NONE,
    NET_ERROR_DNS,
    NET_ERROR_OFFLINE,
    NET_ERROR_TIMEOUT,
    NET_ERROR_TLS,
    NET_ERROR_CANCELLED,
    NET_ERROR_PORTAL,
    NET_ERROR_OTHER,
} NetErrorKind;

NetErrorKind neterror_classify(const GError *error);
gboolean neterror_is_handled(NetErrorKind kind);
const char *neterror_kind_name(NetErrorKind kind);

// DNS retry schedule: 1 s, 3 s, 8 s; 0 once the tries are used up.
guint neterror_retry_delay_ms(int done);
gboolean neterror_may_retry_url(const char *uri);
const char *neterror_gave_up_text(void);
const char *neterror_trying_text(void);

// Captive portal probe interpretation. A redirect, non-200 answer or a body
// other than Apple's "Success" means the network is showing a sign-in page.
gboolean neterror_probe_looks_like_portal(const char *probe_url, guint status,
                                          const char *location, const char *body);
// Resolves a Location against the probe URL; returns probe_url when absent/invalid.
char *neterror_probe_target_url(const char *probe_url, const char *location);

// Friendly error page HTML; css may be NULL (the app passes its style.css).
char *neterror_page_html(NetErrorKind kind, const char *failing_uri, const char *detail,
                         const char *portal_url, gboolean dark, const char *css,
                         gboolean trying);

#endif
