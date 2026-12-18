#include "spaceproxy.h"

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

static void expect_normalized(const char *in, const char *want) {
    char *got = spaceproxy_normalize(in);
    if (want == NULL) {
        if (got != NULL) {
            fprintf(stderr, "FAIL normalize(%s) = %s, expected invalid\n", in, got);
            failures++;
        }
    } else if (got == NULL || strcmp(got, want) != 0) {
        fprintf(stderr, "FAIL normalize(%s) = %s, expected %s\n", in, got ? got : "(null)", want);
        failures++;
    }
    g_free(got);
}

int main(void) {
    // Empty means the browser-wide setting.
    EXPECT(spaceproxy_valid(NULL), "NULL setting is the browser-wide setting");
    EXPECT(spaceproxy_valid(""), "empty setting is the browser-wide setting");
    EXPECT(spaceproxy_valid("   "), "blank setting is the browser-wide setting");
    EXPECT(!spaceproxy_uses_own_route(NULL), "NULL has no route of its own");
    EXPECT(!spaceproxy_uses_own_route("  "), "blank has no route of its own");
    char *uri = NULL;
    EXPECT(spaceproxy_route(NULL, NULL, &uri) == SPACEPROXY_ROUTE_DEFAULT && uri == NULL,
           "no browser proxy, no space proxy: desktop default");
    EXPECT(spaceproxy_route("", "  http://browser:3128  ", &uri) == SPACEPROXY_ROUTE_CUSTOM &&
               g_strcmp0(uri, "http://browser:3128") == 0,
           "browser-wide proxy applies when the space has no setting");
    g_free(uri);
    uri = NULL;

    // Direct / custom overrides.
    EXPECT(spaceproxy_uses_own_route("direct"), "direct is a space route");
    EXPECT(spaceproxy_route("direct", "http://browser:3128", &uri) == SPACEPROXY_ROUTE_DIRECT &&
               uri == NULL,
           "direct ignores the browser-wide proxy");
    EXPECT(spaceproxy_route("  Direct ", "socks5://browser:1080", &uri) == SPACEPROXY_ROUTE_DIRECT,
           "direct is case-insensitive and trimmed");

    // Valid proxy URIs.
    expect_normalized("", "");
    expect_normalized("  ", "");
    expect_normalized("direct", "direct");
    expect_normalized("DIRECT", "direct");
    expect_normalized("http://127.0.0.1:3128", "http://127.0.0.1:3128");
    expect_normalized("  http://proxy.example:8080  ", "http://proxy.example:8080");
    expect_normalized("socks5://proxy.example:1080", "socks5://proxy.example:1080");
    expect_normalized("SOCKS5://Proxy.Example:1080", "socks5://Proxy.Example:1080");
    expect_normalized("socks://proxy.example:1080", "socks5://proxy.example:1080");
    expect_normalized("http://[::1]:3128", "http://[::1]:3128");
    expect_normalized("socks5://[fe80::1]:1080", "socks5://[fe80::1]:1080");
    expect_normalized("http://my-proxy_1.internal:0090", "http://my-proxy_1.internal:90");
    EXPECT(spaceproxy_valid("http://proxy.example:3128"), "valid http proxy");
    EXPECT(spaceproxy_valid("direct"), "valid direct");
    EXPECT(spaceproxy_route("  http://proxy.example:3128 ", "http://browser:1", &uri) ==
                   SPACEPROXY_ROUTE_CUSTOM &&
               g_strcmp0(uri, "http://proxy.example:3128") == 0,
           "custom proxy wins over browser-wide");
    g_free(uri);
    uri = NULL;

    // Invalid values are refused, never treated as direct or browser-wide.
    const char *bad[] = {
        "proxy.example:3128",     // no scheme
        "ftp://proxy.example:21", // unsupported scheme
        "http://proxy.example",   // no port
        "http://proxy.example:",  // empty port
        "http://proxy.example:0", // port 0
        "http://proxy.example:65536",
        "http://proxy.example:port",
        "http://user:pass@proxy.example:3128", // sign-in belongs in the auth dialog
        "http://proxy.example:3128/path",
        "http://proxy.example:3128?x=1",
        "http://[::1]",           // bracketed IPv6 without a port
        "http://[::1:3128",       // unclosed bracket
        "http://::1:3128",        // ambiguous colons
        "socks5://:1080",         // no host
        "http://proxy example:3128",
        "http://[]:3128",
        "direct:3128",
        "socks4://proxy.example:1080",
    };
    for (gsize i = 0; i < G_N_ELEMENTS(bad); i++) {
        char *what = g_strdup_printf("invalid proxy rejected: %s", bad[i]);
        EXPECT(!spaceproxy_valid(bad[i]), what);
        g_free(what);
        expect_normalized(bad[i], NULL);
    }

    // A stored value that no longer parses fails closed.
    EXPECT(spaceproxy_uses_own_route("http://broken"), "invalid stored value is its own route");
    EXPECT(spaceproxy_route("http://broken", "http://browser:3128", &uri) == SPACEPROXY_ROUTE_CUSTOM &&
               g_strcmp0(uri, SPACEPROXY_BLOCK_URI) == 0,
           "invalid stored space value fails closed instead of going direct");
    g_free(uri);
    uri = NULL;
    // An invalid browser-wide value is passed on unchanged (existing setting
    // behaviour), so validation stays with the Settings field.
    EXPECT(spaceproxy_route("", "not a proxy", &uri) == SPACEPROXY_ROUTE_CUSTOM &&
               g_strcmp0(uri, "not a proxy") == 0,
           "browser-wide value is passed through unchanged");
    g_free(uri);

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("spaceproxy: all passed\n");
    return 0;
}
