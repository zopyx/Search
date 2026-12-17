#include "neterror.h"

#include <string.h>

static gboolean domain_is(const GError *error, const char *name) {
    if (error == NULL || error->domain == 0) return FALSE;
    const char *domain = g_quark_to_string(error->domain);
    return domain != NULL && strcmp(domain, name) == 0;
}

NetErrorKind neterror_classify(const GError *error) {
    if (error == NULL) return NET_ERROR_NONE;

    if (g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED)) return NET_ERROR_CANCELLED;
    if (domain_is(error, "WebKitNetworkError") &&
        (error->code == 302 || error->code == 204))
        return NET_ERROR_CANCELLED;

    if (g_error_matches(error, G_RESOLVER_ERROR, G_RESOLVER_ERROR_NOT_FOUND) ||
        g_error_matches(error, G_RESOLVER_ERROR, G_RESOLVER_ERROR_TEMPORARY_FAILURE) ||
        g_error_matches(error, G_RESOLVER_ERROR, G_RESOLVER_ERROR_INTERNAL) ||
        g_error_matches(error, G_IO_ERROR, G_IO_ERROR_HOST_NOT_FOUND))
        return NET_ERROR_DNS;
    if (domain_is(error, "WebKitNetworkError") || domain_is(error, "NSURLErrorDomain")) {
        if (error->code == -1003 || error->code == -1006) return NET_ERROR_DNS;
        if (error->code == -1001 || error->code == -1008) return NET_ERROR_TIMEOUT;
        if (error->code == -1004 || error->code == -1005 || error->code == -1009 ||
            error->code == -1020)
            return NET_ERROR_OFFLINE;
    }

    if (error->domain == G_TLS_ERROR) return NET_ERROR_TLS;

    if (g_error_matches(error, G_IO_ERROR, G_IO_ERROR_NETWORK_UNREACHABLE) ||
        g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CONNECTION_REFUSED) ||
        g_error_matches(error, G_IO_ERROR, G_IO_ERROR_NOT_CONNECTED) ||
        g_error_matches(error, G_IO_ERROR, G_IO_ERROR_TIMED_OUT))
        return g_error_matches(error, G_IO_ERROR, G_IO_ERROR_TIMED_OUT) ? NET_ERROR_TIMEOUT
                                                                        : NET_ERROR_OFFLINE;

    if (domain_is(error, "WebKitNetworkError")) {
        if (error->code == 300 || error->code == 399 || error->code == 303)
            return NET_ERROR_OFFLINE;
    }
    if (domain_is(error, "SOUP_SESSION_ERROR")) {
        if (error->code == 504 || error->code == 408) return NET_ERROR_TIMEOUT;
        if (error->code == 502 || error->code == 503 || error->code == 500)
            return NET_ERROR_OFFLINE;
    }
    return NET_ERROR_OTHER;
}

gboolean neterror_is_handled(NetErrorKind kind) {
    switch (kind) {
    case NET_ERROR_DNS:
    case NET_ERROR_OFFLINE:
    case NET_ERROR_TIMEOUT:
    case NET_ERROR_TLS:
    case NET_ERROR_PORTAL:
        return TRUE;
    default:
        return FALSE;
    }
}

const char *neterror_kind_name(NetErrorKind kind) {
    switch (kind) {
    case NET_ERROR_NONE: return "none";
    case NET_ERROR_DNS: return "dns";
    case NET_ERROR_OFFLINE: return "offline";
    case NET_ERROR_TIMEOUT: return "timeout";
    case NET_ERROR_TLS: return "tls";
    case NET_ERROR_CANCELLED: return "cancelled";
    case NET_ERROR_PORTAL: return "portal";
    case NET_ERROR_OTHER: return "other";
    }
    return "other";
}

guint neterror_retry_delay_ms(int done) {
    static const guint delays[] = {1000, 3000, 8000};
    if (done < 0 || (gsize)done >= G_N_ELEMENTS(delays)) return 0;
    return delays[done];
}

gboolean neterror_may_retry_url(const char *uri) {
    if (uri == NULL) return FALSE;
    GUri *parsed = g_uri_parse(uri, G_URI_FLAGS_NONE, NULL);
    if (parsed == NULL) return FALSE;
    const char *scheme = g_uri_get_scheme(parsed);
    const char *host = g_uri_get_host(parsed);
    gboolean ok = FALSE;
    if (scheme != NULL && host != NULL &&
        (g_ascii_strcasecmp(scheme, "http") == 0 || g_ascii_strcasecmp(scheme, "https") == 0)) {
        guint labels = 0;
        const char *p = host;
        while (*p != '\0') {
            if (*p == '.') labels++;
            p++;
        }
        if (*host != '\0' && labels >= 1) ok = TRUE;
    }
    g_uri_unref(parsed);
    return ok;
}

const char *neterror_gave_up_text(void) {
    return "Couldn't find this site.\nCheck the address or your connection.";
}

const char *neterror_trying_text(void) {
    return "Couldn't find this site. Trying again\xe2\x80\xa6";
}

gboolean neterror_probe_looks_like_portal(const char *probe_url, guint status,
                                          const char *location, const char *body) {
    if (status >= 300 && status < 400) return TRUE;
    if (status != 200) return TRUE;
    if (location != NULL && location[0] != '\0') return TRUE;
    if (body == NULL || body[0] == '\0') return TRUE;
    char *lower = g_ascii_strdown(body, -1);
    gboolean has_success = strstr(lower, "success") != NULL;
    g_free(lower);
    (void)probe_url;
    return has_success ? FALSE : TRUE;
}

char *neterror_probe_target_url(const char *probe_url, const char *location) {
    if (location != NULL && location[0] != '\0') {
        if (g_str_has_prefix(location, "http://") || g_str_has_prefix(location, "https://"))
            return g_strdup(location);
        if (probe_url != NULL && probe_url[0] != '\0') {
            char *resolved = g_uri_resolve_relative(probe_url, location, G_URI_FLAGS_NONE, NULL);
            if (resolved != NULL && (g_str_has_prefix(resolved, "http://") ||
                                     g_str_has_prefix(resolved, "https://")))
                return resolved;
            g_free(resolved);
        }
    }
    if (probe_url != NULL && probe_url[0] != '\0') return g_strdup(probe_url);
    return g_strdup("http://captive.apple.com/");
}

static void append_escaped(GString *out, const char *text) {
    char *escaped = g_markup_escape_text(text ? text : "", -1);
    g_string_append(out, escaped);
    g_free(escaped);
}

static const char *page_heading(NetErrorKind kind, gboolean trying) {
    switch (kind) {
    case NET_ERROR_DNS:
        return trying ? "Couldn't find this site" : "Site not found";
    case NET_ERROR_OFFLINE: return "This site can't be reached";
    case NET_ERROR_TIMEOUT: return "Connection timed out";
    case NET_ERROR_TLS: return "Secure connection failed";
    case NET_ERROR_PORTAL: return "Wi-Fi sign-in required";
    default: return "This page didn't load";
    }
}

static const char *page_body(NetErrorKind kind, gboolean trying) {
    switch (kind) {
    case NET_ERROR_DNS:
        return trying ? "Trying again\xe2\x80\xa6"
                      : "Check the address or your connection.";
    case NET_ERROR_OFFLINE: return "Check your internet connection and try again.";
    case NET_ERROR_TIMEOUT: return "The site took too long to answer. Try again.";
    case NET_ERROR_TLS: return "The secure connection could not be established.";
    case NET_ERROR_PORTAL: return "Sign in to the Wi-Fi network to get online.";
    default: return "Something went wrong while loading this page.";
    }
}

char *neterror_page_html(NetErrorKind kind, const char *failing_uri, const char *detail,
                         const char *portal_url, gboolean dark, const char *css,
                         gboolean trying) {
    static const char *default_css =
        ".neterror-body{margin:0;font:14px/1.5 -apple-system,\"Segoe UI\",Cantarell,sans-serif;}"
        ".neterror-body.light{background-color:#ffffff;color:#171717;}"
        ".neterror-body.dark{background-color:#1c1c1c;color:#ededed;}"
        ".neterror{max-width:560px;margin:0 auto;padding:72px 24px;}"
        ".neterror h1{font-size:22px;font-weight:600;margin:0 0 8px;}"
        ".neterror-message{margin:6px 0;color:#6b6b6b;}"
        ".neterror-body.dark .neterror-message{color:#a0a0a0;}"
        ".neterror-uri,.neterror-detail{font-size:12px;color:#8c8c8c;margin:6px 0;word-break:break-word;}"
        ".neterror-body.dark .neterror-uri,.neterror-body.dark .neterror-detail{color:#949494;}"
        ".neterror-actions{display:flex;gap:10px;margin-top:20px;}"
        ".neterror-retry,.neterror-portal{display:inline-block;padding:8px 16px;border-radius:8px;"
        "text-decoration:none;font-size:13px;font-weight:600;background-color:#171717;color:#ffffff;}"
        ".neterror-body.dark .neterror-retry,.neterror-body.dark .neterror-portal{"
        "background-color:#ededed;color:#171717;}";
    GString *html = g_string_new(NULL);
    const char *theme = dark ? "dark" : "light";
    g_string_append(html,
                    "<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
                    "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">");
    char *title = g_markup_escape_text(page_heading(kind, trying), -1);
    g_string_append_printf(html, "<title>%s</title>", title);
    g_free(title);
    if (css != NULL && css[0] != '\0') {
        g_string_append(html, "<style>");
        g_string_append(html, css);
        g_string_append(html, "</style>");
    }
    g_string_append(html, "<style>");
    g_string_append(html, default_css);
    g_string_append(html, "</style>");
    g_string_append_printf(html, "</head><body class=\"neterror-body %s\">", theme);
    g_string_append(html, "<main class=\"neterror\">");
    g_string_append_printf(html, "<h1>%s</h1>", page_heading(kind, trying));
    g_string_append_printf(html, "<p class=\"neterror-message\">%s</p>", page_body(kind, trying));
    if (kind == NET_ERROR_DNS && trying) {
        g_string_append(html, "<p class=\"neterror-message neterror-trying\">Retrying in a moment.</p>");
    }
    if (detail != NULL && detail[0] != '\0') {
        g_string_append(html, "<p class=\"neterror-detail\">");
        append_escaped(html, detail);
        g_string_append(html, "</p>");
    }
    if (failing_uri != NULL && failing_uri[0] != '\0') {
        g_string_append(html, "<p class=\"neterror-uri\">");
        append_escaped(html, failing_uri);
        g_string_append(html, "</p>");
    }
    g_string_append(html, "<div class=\"neterror-actions\">");
    if (kind == NET_ERROR_PORTAL && portal_url != NULL && portal_url[0] != '\0') {
        g_string_append(html, "<a class=\"neterror-portal\" href=\"");
        append_escaped(html, portal_url);
        g_string_append(html, "\">Open Login Page</a>");
    }
    if (failing_uri != NULL && failing_uri[0] != '\0') {
        g_string_append(html, "<a class=\"neterror-retry\" href=\"");
        append_escaped(html, failing_uri);
        g_string_append(html, "\">Try Again</a>");
    }
    g_string_append(html, "</div></main></body></html>");
    return g_string_free(html, FALSE);
}
