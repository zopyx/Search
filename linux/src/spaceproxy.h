// Per-space proxy settings for the Linux port: a space can follow the
// browser-wide proxy (Settings › Advanced), go direct, or use an HTTP/SOCKS5
// proxy of its own. Plain glib, no GTK or WebKit, so it is tested headless.
//
// The value stored in session.ini ([spaceN] proxy=) is one of:
//   ""                                    the browser-wide proxy
//   "direct"                              no proxy for this space
//   "http://host:port"                    an HTTP proxy
//   "socks5://host:port" (or socks://)    a SOCKS5 proxy
// A stored value that does not parse fails closed: the space's route becomes
// a refused loopback proxy, never a direct connection.
#ifndef SEARCH_SPACEPROXY_H
#define SEARCH_SPACEPROXY_H

#include <glib.h>

#define SPACEPROXY_DIRECT "direct"
// Valid proxy URI that refuses connections: the fail-closed route.
#define SPACEPROXY_BLOCK_URI "http://127.0.0.1:1"

typedef enum {
    SPACEPROXY_ROUTE_DEFAULT, // follow the browser-wide setting / system proxy
    SPACEPROXY_ROUTE_DIRECT,  // no proxy at all
    SPACEPROXY_ROUTE_CUSTOM,  // use the proxy URI returned
} SpaceProxyRoute;

// Canonical stored value for a space setting: "" (browser-wide), "direct",
// or "scheme://host:port" with a lowercase scheme (socks:// becomes
// socks5://). Whitespace is trimmed. NULL when the setting is invalid
// (missing scheme or port, path, sign-in, non-numeric or out-of-range port).
char *spaceproxy_normalize(const char *setting);

// Whether setting can be stored (empty, direct, or a valid proxy URI).
gboolean spaceproxy_valid(const char *setting);

// Whether the space needs a route of its own (anything but the browser-wide
// setting). An invalid stored value counts as its own, fail-closed route.
gboolean spaceproxy_uses_own_route(const char *setting);

// Effective route for a space. `setting` is the space's stored value and
// `browser` the browser-wide proxy from settings.ini (may be NULL or empty;
// empty means the desktop's own proxy). For SPACEPROXY_ROUTE_CUSTOM, *uri_out
// receives a newly allocated proxy URI (free with g_free).
SpaceProxyRoute spaceproxy_route(const char *setting, const char *browser, char **uri_out);

#endif
