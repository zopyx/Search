#include "address.h"
#include "taboffers.h"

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

static void relevance(const char *label, const char *address, const char *typed, int want) {
    int got = taboffers_relevance(label, address, typed);
    if (got != want) {
        fprintf(stderr, "FAIL relevance(%s, %s, %s) got %d, want %d\n", label, address, typed, got,
                want);
        failures++;
    }
}

static void check_pretty(const char *url, const char *want) {
    char *got = address_pretty(url);
    if (g_strcmp0(got, want) != 0) {
        fprintf(stderr, "FAIL pretty(%s) got %s, want %s\n", url, got ? got : "(null)", want);
        failures++;
    }
    g_free(got);
}

static void check_editable(const char *url, const char *want) {
    char *got = address_editable(url);
    if (g_strcmp0(got, want) != 0) {
        fprintf(stderr, "FAIL editable(%s) got %s, want %s\n", url, got ? got : "(null)", want);
        failures++;
    }
    g_free(got);
}

static const TabOfferInput BASE[] = {
    {"t1", "Alpha Docs", "https://alpha.example/docs", FALSE, 100, FALSE},
    {"t2", "Beta Video", "https://www.beta.example/watch", FALSE, 200, FALSE},
    {"t3", "Gamma Mail", "https://mail.gamma.example/inbox", FALSE, 300, FALSE},
    {"t4", "Alpha Notes", "https://notes.example/alpha", FALSE, 50, FALSE},
    {"p1", "Pinned Alpha", "https://pin.example/alpha", TRUE, 10, FALSE},
    {"p2", "Pinned Beta", "https://pin.example/beta", TRUE, 20, FALSE},
    {"t5", "New Tab", NULL, FALSE, 400, TRUE},
};

static TabOffer *offer_at(GPtrArray *offers, guint i) {
    return i < offers->len ? g_ptr_array_index(offers, i) : NULL;
}

int main(void) {
    // Address display forms, as the Mac's Address.pretty / Address.editable.
    check_pretty("https://www.beta.example/watch", "beta.example/watch");
    check_pretty("https://example.com/", "example.com");
    check_pretty("https://example.com", "example.com");
    check_pretty("http://localhost:3000/app?x=1", "localhost/app");
    check_pretty("file:///tmp/x.html", "file:///tmp/x.html");
    check_editable("https://example.com/", "example.com");
    check_editable("https://example.com", "example.com");
    check_editable("https://example.com/a?b=1#c", "example.com/a?b=1#c");
    check_editable("http://localhost:3000/x", "localhost:3000/x");
    check_editable("file:///tmp/x.html", "file:///tmp/x.html");

    // Mac Browser.relevance: 3 for a prefix, 2 for word starts, 1 for words
    // somewhere in two or more letters; one letter only counts at a word start.
    relevance("Alpha Docs", "https://alpha.example/docs", "alp", 3);
    relevance("Alpha Docs", "https://alpha.example/docs", "alpha.example", 3);
    relevance("Alpha Docs", "https://alpha.example/docs", "do", 2);
    relevance("Alpha Docs", "https://alpha.example/docs", "al do", 2);
    relevance("Alpha Docs", "https://alpha.example/docs", "ph", 1);
    relevance("Alpha Docs", "https://alpha.example/docs", "x", 0);
    relevance("Alpha Docs", "https://alpha.example/docs", "a", 3); // starts the name
    relevance("Alpha Docs", "https://alpha.example/docs", "l", 0); // not a word start
    relevance("Alpha Docs", "https://alpha.example/docs", "e", 2); // starts "example"
    relevance("Alpha Docs", "https://alpha.example/docs", "", 0);
    relevance("Alpha Docs", "https://alpha.example/docs", "   ", 0);
    relevance("Alpha Docs", "https://alpha.example/docs", "zzz", 0);
    relevance("GRÜSSE Seite", "https://example.com/x", "grü", 3);
    relevance("Alpha Docs", "https://alpha.example/docs", "  ALP  ", 3);

    GPtrArray *offers = taboffers_collect(BASE, G_N_ELEMENTS(BASE), "t3", "alp");
    // Open tabs before pins; between equal scores the one looked at last.
    EXPECT(offers->len == 3, "alpha: two open tabs and one pin");
    EXPECT(strcmp(offer_at(offers, 0)->id, "t1") == 0, "alpha: prefix on the name comes first");
    EXPECT(strcmp(offer_at(offers, 1)->id, "t4") == 0, "alpha: second open tab");
    EXPECT(strcmp(offer_at(offers, 2)->id, "p1") == 0, "alpha: pin after the open tabs");
    EXPECT(offer_at(offers, 2)->pinned, "alpha: pin marked pinned");
    EXPECT(strcmp(offer_at(offers, 1)->address, "notes.example/alpha") == 0,
           "alpha: offer carries the pretty address");
    g_ptr_array_unref(offers);

    offers = taboffers_collect(BASE, G_N_ELEMENTS(BASE), "t3", "");
    EXPECT(offers->len == 0, "nothing offered for an empty field");
    g_ptr_array_unref(offers);

    offers = taboffers_collect(BASE, G_N_ELEMENTS(BASE), "t3", "zzz");
    EXPECT(offers->len == 0, "nothing offered without a match");
    g_ptr_array_unref(offers);

    // The active tab is left out: editing Gamma Mail cannot offer itself.
    offers = taboffers_collect(BASE, G_N_ELEMENTS(BASE), "t3", "gamma");
    EXPECT(offers->len == 0, "the tab being edited is never offered");
    g_ptr_array_unref(offers);

    // Dots in the address are word boundaries ("notes.example/alpha").
    offers = taboffers_collect(BASE, G_N_ELEMENTS(BASE), "t3", "watch");
    EXPECT(offers->len == 1 && strcmp(offer_at(offers, 0)->id, "t2") == 0,
           "word in the address finds its tab");
    g_ptr_array_unref(offers);

    // A blank new tab is skipped even when its id would be the active match.
    offers = taboffers_collect(BASE, G_N_ELEMENTS(BASE), "t1", "new tab");
    EXPECT(offers->len == 0, "blank new tab never offered");
    g_ptr_array_unref(offers);

    // Five open tabs answer "site": only the best three are offered, the
    // last looked at first between equals.
    const TabOfferInput MANY[] = {
        {"a", "Site One", "https://one.example/", FALSE, 10, FALSE},
        {"b", "Site Two", "https://two.example/", FALSE, 30, FALSE},
        {"c", "Site Three", "https://three.example/", FALSE, 20, FALSE},
        {"d", "Site Four", "https://four.example/", FALSE, 40, FALSE},
        {"p1", "Site Pin One", "https://p1.example/", TRUE, 5, FALSE},
        {"p2", "Site Pin Two", "https://p2.example/", TRUE, 15, FALSE},
        {"p3", "Site Pin Three", "https://p3.example/", TRUE, 25, FALSE},
    };
    offers = taboffers_collect(MANY, G_N_ELEMENTS(MANY), NULL, "site");
    EXPECT(offers->len == 5, "three open tabs and two pins at most");
    EXPECT(strcmp(offer_at(offers, 0)->id, "d") == 0, "most recently looked at open tab first");
    EXPECT(strcmp(offer_at(offers, 1)->id, "b") == 0, "second open tab");
    EXPECT(strcmp(offer_at(offers, 2)->id, "c") == 0, "third open tab");
    EXPECT(strcmp(offer_at(offers, 3)->id, "p3") == 0, "most recently looked at pin first");
    EXPECT(strcmp(offer_at(offers, 4)->id, "p2") == 0, "second pin");
    g_ptr_array_unref(offers);

    // A whole-name prefix beats a word-start match regardless of recency.
    const TabOfferInput RANK[] = {
        {"newer", "Other Site", "https://other.example/", FALSE, 900, FALSE},
        {"older", "Site", "https://site.example/", FALSE, 100, FALSE},
    };
    offers = taboffers_collect(RANK, G_N_ELEMENTS(RANK), NULL, "site");
    EXPECT(offers->len == 2 && strcmp(offer_at(offers, 0)->id, "older") == 0,
           "prefix beats word match");
    g_ptr_array_unref(offers);

    // A tab with no address is never offered; a NULL list is no offers.
    const TabOfferInput NOADDR[] = {{"x", "Nowhere", NULL, FALSE, 1, FALSE}};
    offers = taboffers_collect(NOADDR, G_N_ELEMENTS(NOADDR), NULL, "nowhere");
    EXPECT(offers->len == 0, "tab without an address not offered");
    g_ptr_array_unref(offers);
    offers = taboffers_collect(NULL, 0, NULL, "anything");
    EXPECT(offers->len == 0, "empty list yields no offers");
    g_ptr_array_unref(offers);

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("taboffers: all passed\n");
    return 0;
}
