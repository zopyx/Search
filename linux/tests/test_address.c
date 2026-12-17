#include "address.h"
#include "omnibox.h"

#include <glib.h>
#include <stdio.h>
#include <string.h>

static int failures = 0;

static void check(const char *typed, const char *expected) {
    char *got = address_url_from_text(typed, SEARCH_DEFAULT_ENGINE);
    if (g_strcmp0(got, expected) != 0) {
        fprintf(stderr, "FAIL %-40s got %s, want %s\n", typed, got ? got : "(null)", expected ? expected : "(null)");
        failures++;
    }
    g_free(got);
}

int main(void) {
    // Words are a search, not a place.
    check("hello world", "https://www.google.com/search?q=hello%20world");
    check("todo", "https://www.google.com/search?q=todo");
    check("   spaced   ", "https://www.google.com/search?q=%20%20%20spaced%20%20%20");
    check("", NULL);
    check("   ", NULL);

    // Addresses get a scheme, https unless it is this machine or the network.
    check("example.com", "https://example.com");
    check("www.example.com/a?b=1#c", "https://www.example.com/a?b=1#c");
    check("example.com:8080/x", "https://example.com:8080/x");
    check("https://example.com/x", "https://example.com/x");
    check("http://example.com", "http://example.com");
    check("file:///tmp/x.html", "file:///tmp/x.html");
    check("about:blank", "about:blank");
    check("data:text/plain,hi", "data:text/plain,hi");
    check("search://history", "search://history");

    check("localhost:3000", "http://localhost:3000");
    check("localhost", "http://localhost");
    check("127.0.0.1:8080", "http://127.0.0.1:8080");
    check("0.0.0.0:8000", "http://0.0.0.0:8000");
    check("192.168.1.5", "http://192.168.1.5");
    check("10.0.0.2", "http://10.0.0.2");
    check("172.16.0.1", "http://172.16.0.1");
    check("172.32.0.1", "https://172.32.0.1");
    check("printer.local", "http://printer.local");
    check("nas.lan", "http://nas.lan");
    check("home.internal", "http://home.internal");
    check("[::1]:3000", "http://[::1]:3000");

    // Not hosts: a version number, an email, a word with punctuation.
    check("1.2.3", "https://www.google.com/search?q=1.2.3");
    check("foo@example.com", "https://www.google.com/search?q=foo%40example.com");
    check("hello!", "https://www.google.com/search?q=hello%21");
    check("exa_mple.com", "https://www.google.com/search?q=exa_mple.com");
    check("-bad.com", "https://www.google.com/search?q=-bad.com");

    // Searches quote everything a query string can't hold.
    check("a&b=c", "https://www.google.com/search?q=a%26b%3Dc");
    check("grüße", "https://www.google.com/search?q=gr%C3%BC%C3%9Fe");

    // International domains are accepted typed in their own letters and sent
    // as punycode; punycode written out stays as it is.
    check("münchen.de", "https://xn--mnchen-3ya.de");
    check("münchen.de:8080/x", "https://xn--mnchen-3ya.de:8080/x");
    check("https://münchen.de/a?x=1", "https://xn--mnchen-3ya.de/a?x=1");
    check("例え.jp", "https://xn--r8jz45g.jp");
    check("https://xn--mnchen-3ya.de/", "https://xn--mnchen-3ya.de/");

    // Keywords and commands are handled by the field before the address
    // parser; on their own they still search as words.
    check("@yt cats", "https://www.google.com/search?q=%40yt%20cats");
    check("priv tab", "https://www.google.com/search?q=priv%20tab");

    // A custom engine's template.
    char *duck = address_url_from_text("a b", "https://duckduckgo.com/?q=%s");
    if (g_strcmp0(duck, "https://duckduckgo.com/?q=a%20b") != 0) {
        fprintf(stderr, "FAIL custom template got %s\n", duck);
        failures++;
    }
    g_free(duck);

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("address: all passed\n");
    return 0;
}
