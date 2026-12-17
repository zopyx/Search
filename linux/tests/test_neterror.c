#include "neterror.h"

#include <stdio.h>
#include <string.h>

static int failures = 0;
#define EXPECT(cond, what)                                                       \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FAIL %s\n", what);                                  \
            failures++;                                                          \
        }                                                                        \
    } while (0)

static GError *error_new(const char *domain, int code, const char *message) {
    return g_error_new_literal(g_quark_from_string(domain), code, message);
}

int main(void) {
    // ── error classification ────────────────────────────────────────────────
    GError *e = g_error_new_literal(G_RESOLVER_ERROR, G_RESOLVER_ERROR_NOT_FOUND, "not found");
    EXPECT(neterror_classify(e) == NET_ERROR_DNS, "resolver not found is DNS");
    g_error_free(e);
    e = g_error_new_literal(G_RESOLVER_ERROR, G_RESOLVER_ERROR_TEMPORARY_FAILURE, "temp");
    EXPECT(neterror_classify(e) == NET_ERROR_DNS, "resolver temporary failure is DNS");
    g_error_free(e);
    e = g_error_new_literal(G_IO_ERROR, G_IO_ERROR_HOST_NOT_FOUND, "host not found");
    EXPECT(neterror_classify(e) == NET_ERROR_DNS, "GIO host not found is DNS");
    g_error_free(e);
    e = error_new("WebKitNetworkError", -1003, "cannot find host");
    EXPECT(neterror_classify(e) == NET_ERROR_DNS, "WebKit -1003 is DNS");
    g_error_free(e);
    e = error_new("WebKitNetworkError", -1006, "dns lookup failed");
    EXPECT(neterror_classify(e) == NET_ERROR_DNS, "WebKit -1006 is DNS");
    g_error_free(e);

    e = g_error_new_literal(G_IO_ERROR, G_IO_ERROR_CANCELLED, "cancelled");
    EXPECT(neterror_classify(e) == NET_ERROR_CANCELLED, "GIO cancelled");
    g_error_free(e);
    e = error_new("WebKitNetworkError", 302, "cancelled");
    EXPECT(neterror_classify(e) == NET_ERROR_CANCELLED, "WebKit cancelled");
    g_error_free(e);

    e = g_error_new_literal(G_IO_ERROR, G_IO_ERROR_NETWORK_UNREACHABLE, "unreachable");
    EXPECT(neterror_classify(e) == NET_ERROR_OFFLINE, "network unreachable is offline");
    g_error_free(e);
    e = g_error_new_literal(G_IO_ERROR, G_IO_ERROR_CONNECTION_REFUSED, "refused");
    EXPECT(neterror_classify(e) == NET_ERROR_OFFLINE, "connection refused is offline");
    g_error_free(e);
    e = g_error_new_literal(G_IO_ERROR, G_IO_ERROR_TIMED_OUT, "timed out");
    EXPECT(neterror_classify(e) == NET_ERROR_TIMEOUT, "GIO timeout");
    g_error_free(e);
    e = error_new("WebKitNetworkError", -1001, "timed out");
    EXPECT(neterror_classify(e) == NET_ERROR_TIMEOUT, "WebKit -1001 timeout");
    g_error_free(e);
    e = g_error_new_literal(G_IO_ERROR, G_IO_ERROR_NOT_FOUND, "no such file");
    EXPECT(neterror_classify(e) == NET_ERROR_OTHER, "generic GIO error is other");
    g_error_free(e);
    e = g_error_new_literal(G_TLS_ERROR, G_TLS_ERROR_BAD_CERTIFICATE, "bad cert");
    EXPECT(neterror_classify(e) == NET_ERROR_TLS, "TLS error classified");
    g_error_free(e);
    EXPECT(neterror_is_handled(NET_ERROR_DNS), "DNS handled");
    EXPECT(neterror_is_handled(NET_ERROR_PORTAL), "portal handled");
    EXPECT(!neterror_is_handled(NET_ERROR_CANCELLED), "cancel not handled");
    EXPECT(!neterror_is_handled(NET_ERROR_OTHER), "other not handled");
    EXPECT(strcmp(neterror_kind_name(NET_ERROR_DNS), "dns") == 0, "kind name dns");

    // ── DNS retry policy ────────────────────────────────────────────────────
    EXPECT(neterror_retry_delay_ms(0) == 1000, "first retry after 1s");
    EXPECT(neterror_retry_delay_ms(1) == 3000, "second retry after 3s");
    EXPECT(neterror_retry_delay_ms(2) == 8000, "third retry after 8s");
    EXPECT(neterror_retry_delay_ms(3) == 0, "no retry after three tries");
    EXPECT(neterror_retry_delay_ms(-1) == 0, "negative retry index ignored");
    EXPECT(neterror_may_retry_url("http://example.com/page"), "dotted http URL may retry");
    EXPECT(neterror_may_retry_url("https://a.b/"), "dotted https URL may retry");
    EXPECT(neterror_may_retry_url("http://127.0.0.1:8080/"), "IPv4 URL may retry");
    EXPECT(!neterror_may_retry_url("http://localhost/"), "single-label host not retried");
    EXPECT(!neterror_may_retry_url("file:///tmp/a.html"), "file URL not retried");
    EXPECT(!neterror_may_retry_url(NULL), "NULL URL not retried");
    EXPECT(strstr(neterror_trying_text(), "Trying again") != NULL, "trying text");
    EXPECT(strstr(neterror_gave_up_text(), "Check the address") != NULL, "gave-up text");

    // ── captive portal probe interpretation ─────────────────────────────────
    EXPECT(!neterror_probe_looks_like_portal("http://captive.apple.com/hotspot-detect.html",
                                             200, NULL, "<html>Success</html>"),
           "expected success body is not portal");
    EXPECT(neterror_probe_looks_like_portal("http://captive.apple.com/hotspot-detect.html",
                                            200, NULL, "<html>Please sign in</html>"),
           "login body is portal");
    EXPECT(neterror_probe_looks_like_portal("http://captive.apple.com/hotspot-detect.html",
                                            302, "http://10.0.0.1/login", ""),
           "redirect is portal");
    EXPECT(neterror_probe_looks_like_portal("http://captive.apple.com/hotspot-detect.html",
                                            200, NULL, ""),
           "empty body is portal");
    EXPECT(neterror_probe_looks_like_portal("http://captive.apple.com/hotspot-detect.html",
                                            503, NULL, "Success"),
           "non-200 is portal");
    char *target = neterror_probe_target_url("http://captive.apple.com/hotspot-detect.html",
                                             "http://10.0.0.1/login");
    EXPECT(strcmp(target, "http://10.0.0.1/login") == 0, "absolute portal target");
    g_free(target);
    target = neterror_probe_target_url("http://10.0.0.1/hotspot-detect.html", "/login");
    EXPECT(strcmp(target, "http://10.0.0.1/login") == 0, "relative portal target resolved");
    g_free(target);
    target = neterror_probe_target_url("http://10.0.0.1/hotspot-detect.html", NULL);
    EXPECT(strcmp(target, "http://10.0.0.1/hotspot-detect.html") == 0, "no location uses probe");
    g_free(target);

    // ── error page HTML ─────────────────────────────────────────────────────
    char *html = neterror_page_html(NET_ERROR_DNS, "http://no-such-host.invalid/a?x=1&y=2",
                                    "Name or service not known", NULL, FALSE, NULL, FALSE);
    EXPECT(html != NULL && strstr(html, "Site not found") != NULL, "DNS page heading");
    EXPECT(strstr(html, "Try Again") != NULL, "DNS page has Retry");
    EXPECT(strstr(html, "no-such-host.invalid/a?x=1&amp;y=2") != NULL, "URI escaped in page");
    EXPECT(strstr(html, "neterror-body light") != NULL, "light page class");
    g_free(html);

    html = neterror_page_html(NET_ERROR_DNS, "http://example.com/", NULL, NULL, TRUE,
                              ".neterror { color: red; }", TRUE);
    EXPECT(strstr(html, "Trying again") != NULL, "trying page says trying again");
    EXPECT(strstr(html, "neterror-body dark") != NULL, "dark page class");
    EXPECT(strstr(html, ".neterror { color: red; }") != NULL, "app css embedded");
    g_free(html);

    html = neterror_page_html(NET_ERROR_PORTAL, "http://example.com/", NULL,
                              "http://10.0.0.1/login", FALSE, NULL, FALSE);
    EXPECT(strstr(html, "Wi-Fi sign-in required") != NULL, "portal page heading");
    EXPECT(strstr(html, "Open Login Page") != NULL, "portal page action");
    EXPECT(strstr(html, "http://10.0.0.1/login") != NULL, "portal page target");
    g_free(html);

    html = neterror_page_html(NET_ERROR_TLS, "https://example.com/", "bad cert", NULL, FALSE, NULL, FALSE);
    EXPECT(strstr(html, "Secure connection failed") != NULL, "TLS page heading");
    g_free(html);

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("neterror: all passed\n");
    return 0;
}
