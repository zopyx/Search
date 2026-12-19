#include "reach_local.h"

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

int main(void) {
    // Hosts: localhost, all of 127.0.0.0/8 and ::1, nothing else.
    EXPECT(reach_local_host_is_local("localhost"), "localhost is local");
    EXPECT(reach_local_host_is_local("LOCALHOST"), "localhost case");
    EXPECT(reach_local_host_is_local("127.0.0.1"), "127.0.0.1 is local");
    EXPECT(reach_local_host_is_local("127.5.6.7"), "127.0.0.0/8 is local");
    EXPECT(reach_local_host_is_local("::1"), "::1 is local");
    EXPECT(reach_local_host_is_local("[::1]"), "[::1] is local");
    EXPECT(!reach_local_host_is_local("example.com"), "public host is not local");
    EXPECT(!reach_local_host_is_local("localhost.example.com"), "subdomain is not local");
    EXPECT(!reach_local_host_is_local("128.0.0.1"), "128.0.0.1 is not local");
    EXPECT(!reach_local_host_is_local("0.0.0.0"), "0.0.0.0 is not allowed");
    EXPECT(!reach_local_host_is_local(""), "empty host");
    EXPECT(!reach_local_host_is_local(NULL), "NULL host");

    // URLs.
    EXPECT(reach_local_is_https_uri("https://smith.langchain.com/studio"), "https uri");
    EXPECT(!reach_local_is_https_uri("http://smith.langchain.com/"), "http is not https");
    EXPECT(!reach_local_is_https_uri("searchlocal://localhost/__search_reach/t/a"), "custom not https");
    EXPECT(!reach_local_is_https_uri(NULL), "NULL uri");
    EXPECT(reach_local_is_local_http_uri("http://127.0.0.1:2024/api"), "local http");
    EXPECT(reach_local_is_local_http_uri("http://localhost:2024/"), "localhost http");
    EXPECT(reach_local_is_local_http_uri("http://[::1]:2024/"), "IPv6 local http");
    EXPECT(!reach_local_is_local_http_uri("https://127.0.0.1:2024/"), "https is not plain http");
    EXPECT(!reach_local_is_local_http_uri("http://example.com:2024/"), "remote http rejected");
    EXPECT(!reach_local_is_local_http_uri("http://user@127.0.0.1:2024/"), "userinfo rejected");

    // Tokens.
    EXPECT(reach_local_token_valid("550e8400-e29b-41d4-a716-446655440000"), "uuid token");
    EXPECT(!reach_local_token_valid(""), "empty token");
    EXPECT(!reach_local_token_valid("bad/token"), "slash token");
    EXPECT(!reach_local_token_valid("bad token"), "space token");
    EXPECT(!reach_local_token_valid(NULL), "NULL token");

    // Page rewrite and server-side parse are mirrors.
    char *rewritten = reach_local_rewrite_url("http://127.0.0.1:2024/echo?q=1", "tok-1");
    EXPECT(rewritten != NULL && strcmp(rewritten, "searchlocal://127.0.0.1:2024/__search_reach/tok-1/echo?q=1") == 0,
           "rewrite ipv4 url");
    char *token = NULL, *target = NULL;
    EXPECT(reach_local_parse_request_uri(rewritten, &token, &target), "parse rewritten");
    EXPECT(token != NULL && strcmp(token, "tok-1") == 0, "token parsed");
    EXPECT(target != NULL && strcmp(target, "http://127.0.0.1:2024/echo?q=1") == 0, "target restored");
    g_free(token);
    g_free(target);
    g_free(rewritten);

    rewritten = reach_local_rewrite_url("http://[::1]:2024/", "tok-2");
    EXPECT(rewritten != NULL && strcmp(rewritten, "searchlocal://[::1]:2024/__search_reach/tok-2/") == 0,
           "rewrite ipv6 url");
    token = target = NULL;
    EXPECT(reach_local_parse_request_uri(rewritten, &token, &target), "parse ipv6 rewritten");
    EXPECT(token != NULL && strcmp(token, "tok-2") == 0, "ipv6 token parsed");
    EXPECT(target != NULL && strcmp(target, "http://[::1]:2024/") == 0, "ipv6 target restored");
    g_free(token);
    g_free(target);
    g_free(rewritten);

    EXPECT(reach_local_rewrite_url("http://example.com/", "tok") == NULL, "rewrite refuses remote");
    EXPECT(reach_local_rewrite_url("http://127.0.0.1/", "bad/tok") == NULL, "rewrite refuses bad token");

    // Server-side validation refuses anything that is not a local searchlocal URI.
    EXPECT(!reach_local_parse_request_uri("searchlocal://example.com/__search_reach/tok/x", NULL, NULL),
           "remote host rejected");
    EXPECT(!reach_local_parse_request_uri("searchlocal://127.0.0.1/__search_reach//x", NULL, NULL),
           "empty token rejected");
    EXPECT(!reach_local_parse_request_uri("searchlocal://127.0.0.1/__search_reach/tok", NULL, NULL),
           "missing path after token rejected");
    EXPECT(!reach_local_parse_request_uri("https://127.0.0.1/__search_reach/tok/x", NULL, NULL),
           "https scheme rejected");
    EXPECT(!reach_local_parse_request_uri("searchlocal://127.0.0.1:2024/other/tok/x", NULL, NULL),
           "wrong prefix rejected");
    EXPECT(!reach_local_parse_request_uri(NULL, NULL, NULL), "NULL uri rejected");

    // CORS preflight decision.
    const char *simple_headers[] = {"Accept", "Accept-Language", "User-Agent"};
    const char *event_headers[] = {"Accept", "Cache-Control"};
    const char *custom_headers[] = {"Content-Type", "X-Custom"};
    EXPECT(!reach_local_needs_preflight("GET", NULL, simple_headers, 3), "simple GET no preflight");
    EXPECT(!reach_local_needs_preflight("GET", NULL, event_headers, 2),
           "EventSource browser headers (Cache-Control) do not preflight");
    EXPECT(reach_local_needs_preflight("POST", "application/json", simple_headers, 3),
           "JSON content type preflights");
    EXPECT(!reach_local_needs_preflight("POST", "text/plain; charset=utf-8", simple_headers, 3),
           "text/plain POST no preflight");
    EXPECT(reach_local_needs_preflight("PUT", NULL, simple_headers, 3), "PUT preflights");
    EXPECT(reach_local_needs_preflight("DELETE", NULL, simple_headers, 3), "DELETE preflights");
    EXPECT(reach_local_needs_preflight("GET", NULL, custom_headers, 2), "custom header preflights");
    EXPECT(!reach_local_needs_preflight("POST", "multipart/form-data; boundary=x", custom_headers, 1),
           "multipart without custom headers stays simple");

    // CORS response checks.
    EXPECT(reach_local_cors_origin_matches("*", "https://smith.langchain.com"), "wildcard origin");
    EXPECT(reach_local_cors_origin_matches("https://smith.langchain.com", "https://smith.langchain.com"),
           "echoed origin");
    EXPECT(!reach_local_cors_origin_matches("https://other.test", "https://smith.langchain.com"),
           "other origin refused");
    EXPECT(!reach_local_cors_origin_matches(NULL, "https://smith.langchain.com"),
           "missing ACAO refused");
    EXPECT(reach_local_cors_list_has("GET, POST, PUT", "POST"), "method in list");
    EXPECT(reach_local_cors_list_has("*", "DELETE"), "wildcard method");
    EXPECT(!reach_local_cors_list_has("GET, POST", "DELETE"), "missing method");
    EXPECT(reach_local_cors_list_has("X-Custom, Content-Type", "x-custom"), "header case-insensitive");

    // Header forwarding.
    EXPECT(reach_local_request_header_forwardable("Content-Type"), "forward content type");
    EXPECT(reach_local_request_header_forwardable("Origin"), "forward origin");
    EXPECT(reach_local_request_header_forwardable("X-Api-Key"), "forward custom header");
    EXPECT(!reach_local_request_header_forwardable("Cookie"), "never forward cookies");
    EXPECT(!reach_local_request_header_forwardable("Host"), "never forward host");
    EXPECT(!reach_local_request_header_forwardable("Content-Length"), "never forward content length");
    EXPECT(!reach_local_request_header_forwardable("Transfer-Encoding"), "never forward transfer encoding");
    EXPECT(!reach_local_request_header_forwardable("Accept-Encoding"), "no browser accept-encoding");
    EXPECT(!reach_local_response_header_forwardable("Set-Cookie"), "never pass set-cookie");
    EXPECT(!reach_local_response_header_forwardable("Set-Cookie2"), "never pass set-cookie2");
    EXPECT(!reach_local_response_header_forwardable("Transfer-Encoding"), "no transfer encoding back");
    EXPECT(!reach_local_response_header_forwardable("Content-Length"), "no content length back");
    EXPECT(reach_local_response_header_forwardable("Access-Control-Allow-Origin"), "CORS header back");
    EXPECT(reach_local_response_header_forwardable("Content-Type"), "content type back");
    EXPECT(reach_local_response_header_forwardable("Cache-Control"), "cache control back");

    // Redirects: same local server allowed, another server refused.
    char *next = NULL;
    EXPECT(reach_local_redirect_target("http://127.0.0.1:2024/a", "/b?x=1", &next), "relative redirect");
    EXPECT(next != NULL && strcmp(next, "http://127.0.0.1:2024/b?x=1") == 0, "relative redirect resolved");
    g_free(next);
    next = NULL;
    EXPECT(reach_local_redirect_target("http://127.0.0.1:2024/a", "http://127.0.0.1:2024/b", &next),
           "same server absolute redirect");
    EXPECT(next != NULL && strcmp(next, "http://127.0.0.1:2024/b") == 0, "same server redirect resolved");
    g_free(next);
    next = NULL;
    EXPECT(!reach_local_redirect_target("http://127.0.0.1:2024/a", "http://127.0.0.1:9999/b", &next),
           "other port refused");
    EXPECT(!reach_local_redirect_target("http://127.0.0.1:2024/a", "http://example.com/b", &next),
           "public server refused");
    EXPECT(!reach_local_redirect_target("http://127.0.0.1:2024/a", "https://127.0.0.1:2024/b", &next),
           "https redirect refused");
    EXPECT(!reach_local_redirect_target("http://127.0.0.1:2024/a", "http://localhost:2024/b", &next),
           "other host name refused");
    EXPECT(next == NULL, "no redirect target left behind");

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("reach_local: all passed\n");
    return 0;
}
