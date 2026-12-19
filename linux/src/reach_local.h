// "Reach Servers on This Computer": an https site in Developer Mode may
// reach http servers on localhost, 127.0.0.0/8 and [::1]. WebKit blocks those
// requests as mixed content, so the page script (data/reach-local.js) sends
// them through the custom scheme below and main.c proxies them with libsoup.
// This module holds the pure URL, token, CORS and redirect rules so they are
// unit tested headless.
#ifndef SEARCH_REACH_LOCAL_H
#define SEARCH_REACH_LOCAL_H

#include <glib.h>

// The custom URI scheme and the path prefix carrying the per-tab token:
//   searchlocal://<host>[:port]/__search_reach/<token>/<path>?<query>
#define REACH_LOCAL_SCHEME "searchlocal"
#define REACH_LOCAL_PREFIX "/__search_reach/"

// https://... with a host.
gboolean reach_local_is_https_uri(const char *uri);

// localhost, a loopback IPv4 address (127.0.0.0/8) or ::1 (brackets optional).
gboolean reach_local_host_is_local(const char *host);

// http:// URL pointing at a local host, without userinfo. Plain http only.
gboolean reach_local_is_local_http_uri(const char *uri);

// The token must be a non-empty run of [A-Za-z0-9_.-].
gboolean reach_local_token_valid(const char *token);

// Rewrites an allowed http://local URL into the custom scheme URL for token;
// NULL when the URL is not a local http target or the token is invalid.
char *reach_local_rewrite_url(const char *http_url, const char *token);

// Picks the token and target http URL out of a custom-scheme request URI.
// FALSE for anything that is not an allowed local target or a malformed URI.
gboolean reach_local_parse_request_uri(const char *custom_uri, char **token_out, char **http_url_out);

// Whether the browser would have sent a CORS preflight for this request.
// `header_names` are the request header names WebKit reported, `content_type`
// the Content-Type header value (or NULL).
gboolean reach_local_needs_preflight(const char *method, const char *content_type,
                                     const char *const *header_names, guint n_header_names);

// Preflight response checks (Access-Control-Allow-Origin / -Methods / -Headers).
gboolean reach_local_cors_origin_matches(const char *allow_origin, const char *origin);
gboolean reach_local_cors_list_has(const char *list, const char *item);

// Request headers forwarded to the local server (no Host, Cookie, hop-by-hop,
// Accept-Encoding) and response headers passed back (no Set-Cookie, hop-by-hop,
// Content-Length).
gboolean reach_local_request_header_forwardable(const char *name);
gboolean reach_local_response_header_forwardable(const char *name);

// Resolves a redirect Location against the current target URL; TRUE only for
// the same http origin (same local server). Another server is refused.
gboolean reach_local_redirect_target(const char *current_url, const char *location, char **next_out);

#endif
