// Go to a selected address (GoToSelection.swift, SelectedAddressTests.swift):
// which selections are a place to go, and what the item says.
#include "gotoselection.h"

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

static gboolean go_is(const char *text, const char *want) {
    char *got = gotoselection_url(text);
    gboolean ok = g_strcmp0(got, want) == 0;
    if (!ok) fprintf(stderr, "  go(%s) -> %s, want %s\n", text, got ? got : "(null)",
                     want ? want : "(null)");
    g_free(got);
    return ok;
}

int main(void) {
    // An address selected whole.
    EXPECT(go_is("example.com", "https://example.com"), "domain alone");
    EXPECT(go_is("  www.example.com/docs?x=1 \n", "https://www.example.com/docs?x=1"), "www with path");
    EXPECT(go_is("http://example.com/a", "http://example.com/a"), "http kept");
    EXPECT(go_is("localhost:3000/x", "http://localhost:3000/x"), "localhost is http");
    EXPECT(go_is("printer.local", "http://printer.local"), "lan name is http");

    // What prose puts around it.
    EXPECT(go_is("example.com.", "https://example.com"), "full stop after");
    EXPECT(go_is("(example.com)", "https://example.com"), "in brackets");
    EXPECT(go_is("\xe2\x80\x9c" "example.com/docs" "\xe2\x80\x9d,", "https://example.com/docs"),
           "curly quotes and comma");
    EXPECT(go_is("<https://example.com/a>", "https://example.com/a"), "angle brackets");
    EXPECT(go_is("en.wikipedia.org/wiki/Swift_(language)", "https://en.wikipedia.org/wiki/Swift_(language)"),
           "closing bracket kept when opened");

    // An address broken over two lines.
    EXPECT(go_is("example.com/a-very-\nlong-path", "https://example.com/a-very-long-path"),
           "lines joined");

    // One address among words.
    EXPECT(go_is("See example.com/docs for more.", "https://example.com/docs"), "one among prose");
    EXPECT(go_is("Read https://example.com/a and then https://example.com/a again",
                 "https://example.com/a"),
           "same address twice is one");
    EXPECT(go_is("It runs at localhost:3000/x now", "http://localhost:3000/x"), "localhost in prose");
    EXPECT(go_is("The router is 192.168.1.1/admin.", "http://192.168.1.1/admin"), "number in prose");
    EXPECT(go_is("I wrote it in Node.js today", NULL), "Node.js is no website");

    // Nothing to go to.
    EXPECT(go_is("", NULL), "empty");
    EXPECT(go_is("hello world", NULL), "prose");
    EXPECT(go_is("version 1.2.3", NULL), "version number");
    EXPECT(go_is("todo", NULL), "bare word");
    EXPECT(go_is("someone@example.com", NULL), "email address");
    EXPECT(go_is("mailto:someone@example.com", NULL), "mailto");
    EXPECT(go_is("javascript:alert(1)", NULL), "javascript scheme");
    EXPECT(go_is("file:///etc/passwd", NULL), "file scheme");
    EXPECT(go_is("example.com or example.org", NULL), "two places");

    // A page selected whole is no address.
    GString *huge = g_string_new(NULL);
    for (int i = 0; i < 2100; i++) g_string_append_c(huge, 'a');
    EXPECT(go_is(huge->str, NULL), "over 2048 characters");
    g_string_free(huge, TRUE);

    // The item's name.
    char *title = gotoselection_title("https://example.com/");
    EXPECT(g_strcmp0(title, "Go to example.com") == 0, "title without scheme or lone slash");
    g_free(title);
    title = gotoselection_title("https://example.com/docs");
    EXPECT(g_strcmp0(title, "Go to example.com/docs") == 0, "title with path");
    g_free(title);
    GString *long_url = g_string_new("https://example.com/");
    for (int i = 0; i < 80; i++) g_string_append_c(long_url, 'a');
    title = gotoselection_title(long_url->str);
    EXPECT(strstr(title, "\xe2\x80\xa6") != NULL, "long title cut in the middle");
    EXPECT(g_utf8_strlen(title, -1) <= g_utf8_strlen("Go to ", -1) + 40, "long title stays short");
    g_free(title);
    g_string_free(long_url, TRUE);

    // WebKitGTK's search item, above which the entry goes (English and German).
    EXPECT(gotoselection_is_search_title("_Search the Web"), "English search item");
    EXPECT(gotoselection_is_search_title("Im Netz _suchen"), "German search item");
    EXPECT(!gotoselection_is_search_title("Copy"), "copy is no search item");
    EXPECT(!gotoselection_is_search_title("Element _untersuchen"), "German inspect is no search item");
    EXPECT(!gotoselection_is_search_title(NULL), "NULL is no search item");

    if (failures > 0) {
        fprintf(stderr, "test_gotoselection: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_gotoselection: all passed\n");
    return 0;
}
