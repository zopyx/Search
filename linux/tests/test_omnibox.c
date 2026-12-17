#include "omnibox.h"

#include <glib/gstdio.h>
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

static void expect_str(const char *got, const char *want, const char *what) {
    if (g_strcmp0(got, want) != 0) {
        fprintf(stderr, "FAIL %s: got %s, want %s\n", what, got ? got : "(null)",
                want ? want : "(null)");
        failures++;
    }
}

static void test_keywords(void) {
    char *dir = g_dir_make_tmp("search-keywords-XXXXXX", NULL);
    char *path = g_build_filename(dir, "keywords.ini", NULL);
    KeywordBook *book = keyword_book_open(path);
    EXPECT(keyword_book_count(book) == 0, "new keyword book is empty");

    // Templates need http(s), one %s and the words outside the host.
    EXPECT(keyword_template_valid("https://www.youtube.com/results?search_query=%s"),
           "youtube template valid");
    EXPECT(keyword_template_valid("http://example.com/search?q=%s#top"), "fragment %s valid");
    EXPECT(!keyword_template_valid("www.example.com/search?q=%s"), "missing scheme invalid");
    EXPECT(!keyword_template_valid("https://example.com/search?q=hi"), "missing %s invalid");
    EXPECT(!keyword_template_valid("https://example.com/search?q=%s&x=%s"), "two %s invalid");
    EXPECT(!keyword_template_valid("https://%s.example.com/"), "host %s invalid");
    EXPECT(!keyword_template_valid("https://user@example.com/?q=%s"), "userinfo invalid");
    EXPECT(!keyword_template_valid("ftp://example.com/?q=%s"), "ftp invalid");

    char *norm = keyword_normalize_template("www.youtube.com/results?search_query=%s");
    expect_str(norm, "https://www.youtube.com/results?search_query=%s", "normalized template");
    g_free(norm);

    // Problem messages catch empty/space/duplicate entries.
    EXPECT(keyword_book_problem(book, "", "https://x.test/?q=%s") != NULL, "empty word rejected");
    EXPECT(keyword_book_problem(book, "you tube", "https://x.test/?q=%s") != NULL, "space rejected");
    EXPECT(keyword_book_problem(book, "yt", "https://x.test/?q=no") != NULL, "bad template rejected");
    EXPECT(keyword_book_add(book, "yt", "www.youtube.com/results?search_query=%s"), "add yt");
    EXPECT(keyword_book_problem(book, "YT", "https://x.test/?q=%s") != NULL, "duplicate rejected");
    EXPECT(keyword_book_add(book, "gh", "https://github.com/search?q=%s"), "add gh");
    EXPECT(keyword_book_count(book) == 2, "two keywords saved");

    char *matched = NULL;
    char *url = keyword_expand("@yt cats & dogs", book, &matched);
    expect_str(url, "https://www.youtube.com/results?search_query=cats%20%26%20dogs", "keyword url");
    expect_str(matched, "yt", "keyword matched name");
    g_free(url);
    g_free(matched);

    url = keyword_expand("  @GH  rust lang  ", book, NULL);
    expect_str(url, "https://github.com/search?q=rust%20lang", "case-insensitive keyword");
    g_free(url);
    EXPECT(keyword_expand("@yt", book, NULL) == NULL, "keyword needs words after it");
    EXPECT(keyword_expand("@yt   ", book, NULL) == NULL, "blank words after keyword");
    EXPECT(keyword_expand("@nope cats", book, NULL) == NULL, "unknown keyword");
    EXPECT(keyword_expand("yt cats", book, NULL) == NULL, "keyword requires @");
    EXPECT(keyword_expand("plain words", book, NULL) == NULL, "plain words");

    keyword_book_save(book);
    keyword_book_free(book);
    KeywordBook *again = keyword_book_open(path);
    EXPECT(keyword_book_count(again) == 2, "keywords persisted");
    const Keyword *first = keyword_book_get(again, 0);
    EXPECT(first != NULL && strcmp(first->word, "yt") == 0, "order kept");
    EXPECT(keyword_book_remove(again, "YT"), "remove is case-insensitive");
    EXPECT(keyword_book_count(again) == 1, "one after remove");
    keyword_book_free(again);
    KeywordBook *third = keyword_book_open(path);
    EXPECT(keyword_book_count(third) == 1, "removal persisted");
    keyword_book_free(third);

    g_remove(path);
    g_rmdir(dir);
    g_free(path);
    g_free(dir);
}

static void test_email_typo(void) {
    struct {
        const char *in;
        const char *want;
    } cases[] = {
        {"ana@gmial.com", "ana@gmail.com"},
        {"ana@gnail.com", "ana@gmail.com"},
        {"ana@GMAL.com", "ana@gmail.com"},
        {"ana@gmail.con", "ana@gmail.com"},
        {"ana@studio.cmo", "ana@studio.com"},
        {"ana@example.col", "ana@example.com"},
        {"ana@outlok.com", "ana@outlook.com"},
        {"ana@yaho.com", "ana@yahoo.com"},
        {"ana@gmail.com", NULL},
        {"ana@my-real-domain.example", NULL},
        {"ana@mail.com", NULL},
        {"ana@gmail.org", NULL},
        {"no-at-sign.example", NULL},
        {"ana@.com", NULL},
        {"ana@example.", NULL},
        {"@gmial.com", NULL},
    };
    for (gsize i = 0; i < G_N_ELEMENTS(cases); i++) {
        char *got = email_typo_suggest(cases[i].in);
        expect_str(got, cases[i].want, cases[i].in);
        g_free(got);
    }
    EXPECT(email_typo_distance("gmial", "gmail") == 1, "transposition is one edit");
    EXPECT(email_typo_distance("gmail", "gmail") == 0, "same is zero");
    EXPECT(email_typo_distance("yaho", "yahoo") == 1, "missing letter is one edit");
}

static void test_clean_link(void) {
    struct {
        const char *in;
        const char *want;
    } cases[] = {
        {"https://example.com/page?utm_source=x&id=2&fbclid=abc#frag",
         "https://example.com/page?id=2#frag"},
        {"https://example.com/page?utm_source=x&utm_medium=y&id=2",
         "https://example.com/page?id=2"},
        {"https://example.com/page?utm_source=x", "https://example.com/page"},
        {"https://example.com/page?id=2&gclid=abc&msclkid=z", "https://example.com/page?id=2"},
        {"https://example.com/?si=1", "https://example.com/?si=1"},
        {"https://youtu.be/abc?si=share&t=42", "https://youtu.be/abc?t=42"},
        {"https://www.youtube.com/watch?v=1&si=share", "https://www.youtube.com/watch?v=1"},
        {"https://open.spotify.com/track/1?si=share", "https://open.spotify.com/track/1"},
        {"https://example.com/?MKT_TOK=1&x=2", "https://example.com/?x=2"},
        {"https://example.com/?X-Amz-Signature=abc&utm_source=x",
         "https://example.com/?X-Amz-Signature=abc&utm_source=x"},
        {"https://example.com/?sig=abc&utm_source=x", "https://example.com/?sig=abc&utm_source=x"},
        {"https://example.com/?x=1&y=2", "https://example.com/?x=1&y=2"},
        {"https://example.com/?utm_source=a%20b&x=1", "https://example.com/?x=1"},
        {"https://example.com/?a=1&&utm_campaign=z", "https://example.com/?a=1&"},
        {"https://example.com/path", "https://example.com/path"},
        {"http://example.com/?%75tm_source=x&keep=1", "http://example.com/?keep=1"},
        {"file:///tmp/x?utm_source=x", "file:///tmp/x?utm_source=x"},
        {"not a url", "not a url"},
    };
    for (gsize i = 0; i < G_N_ELEMENTS(cases); i++) {
        char *got = clean_link(cases[i].in);
        expect_str(got, cases[i].want, cases[i].in);
        g_free(got);
    }
    EXPECT(clean_link(NULL) == NULL, "clean link null");
}

static void test_idn(void) {
    EXPECT(idn_is_international("xn--mnchen-3ya.de"), "punycode is international");
    EXPECT(idn_is_international("münchen.de"), "unicode host is international");
    EXPECT(!idn_is_international("example.com"), "plain ascii host");

    char *ascii = idn_ascii_host("münchen.de");
    expect_str(ascii, "xn--mnchen-3ya.de", "unicode host to punycode");
    g_free(ascii);
    ascii = idn_ascii_host("MÜNCHEN.de");
    expect_str(ascii, "xn--mnchen-3ya.de", "uppercase unicode host to punycode");
    g_free(ascii);

    char *shown = idn_display_host("xn--mnchen-3ya.de");
    expect_str(shown, "münchen.de", "punycode shown in unicode");
    g_free(shown);
    shown = idn_display_host("xn--bcher-kva.example");
    expect_str(shown, "bücher.example", "punycode label decoded");
    g_free(shown);
    shown = idn_display_host("xn--r8jz45g.jp");
    expect_str(shown, "例え.jp", "CJK punycode shown");
    g_free(shown);
    EXPECT(idn_display_host("example.com") == NULL, "ascii host has no unicode form");
    // Cyrillic look-alikes are not displayed in their own letters.
    EXPECT(idn_display_host("xn--80ak6aa92e.com") == NULL, "cyrillic lookalike stays punycode");
    EXPECT(!idn_label_safe("аррӏе"), "cyrillic label unsafe");
    EXPECT(!idn_label_safe("pаypal"), "mixed latin/cyrillic unsafe");
    EXPECT(!idn_label_safe("paypaŀ"), "lookalike latin letter unsafe");

    char *url = idn_display_url("https://xn--mnchen-3ya.de/a?x=1#f");
    expect_str(url, "https://münchen.de/a?x=1#f", "display url decodes host");
    g_free(url);
    url = idn_display_url("https://xn--80ak6aa92e.com/a");
    expect_str(url, "https://xn--80ak6aa92e.com/a", "unsafe host kept as punycode");
    g_free(url);
}

static void test_fuzzy(void) {
    EXPECT(fuzzy_match_score("github", "https://github.com") == 1, "exact word");
    EXPECT(fuzzy_match_score("githb", "https://github.com") == 0, "one typo forgiven");
    EXPECT(fuzzy_match_score("cofee", "https://coffee.example/") == 0, "missing letter forgiven");
    EXPECT(fuzzy_match_score("wikipedia", "https://en.wikipedia.org") == 1, "word in title");
    EXPECT(fuzzy_match_score("githb", "https://example.com") == -1, "no match");
    EXPECT(fuzzy_match_score("xyz", "https://example.com") == -1, "short word needs exact");
    EXPECT(fuzzy_match_score("coffee shop", "https://coffee.example/shop") == 1,
           "all words present");
    EXPECT(fuzzy_match_score("cofee shop", "https://coffee.example/shop") == 0,
           "one word slipped");
    EXPECT(fuzzy_match_score("settign", "https://settings.example/") == 0, "transposed word");
    EXPECT(fuzzy_match_score("new prviate", "https://example.com/") == -1, "two typos one word");
    EXPECT(fuzzy_abbreviates("dwn", "downloads"), "abbreviation matches");
    EXPECT(fuzzy_abbreviates("dl", "downloads"), "two-letter abbreviation");
    EXPECT(!fuzzy_abbreviates("xwn", "downloads"), "abbreviation starts with first letter");
    EXPECT(!fuzzy_abbreviates("dwx", "downloads"), "abbreviation keeps order");
}

static void test_commands(void) {
    gsize count = 0;
    const OmniCommand *table = omnibox_commands(&count);
    EXPECT(count > 10 && table != NULL, "command table present");
    EXPECT(omnibox_command_find("new-private-tab") != NULL, "command lookup");
    EXPECT(omnibox_command_find("nope") == NULL, "unknown command");

    EXPECT(g_strcmp0(omnibox_command_match("priv tab"), "new-private-tab") == 0, "priv tab");
    EXPECT(g_strcmp0(omnibox_command_match("private tab"), "new-private-tab") == 0,
           "private tab alias");
    EXPECT(g_strcmp0(omnibox_command_match("hide el"), "hide-elements") == 0, "hide el");
    EXPECT(g_strcmp0(omnibox_command_match("hide elements"), "hide-elements") == 0,
           "hide elements");
    EXPECT(g_strcmp0(omnibox_command_match("SETTINGS"), "settings") == 0, "settings exact");
    EXPECT(g_strcmp0(omnibox_command_match("preferences"), "settings") == 0, "preferences alias");
    EXPECT(g_strcmp0(omnibox_command_match("hist"), "show-history") == 0, "history prefix");
    EXPECT(g_strcmp0(omnibox_command_match("new tab"), "new-tab") == 0, "new tab exact");
    EXPECT(g_strcmp0(omnibox_command_match("new pr"), "new-private-tab") == 0,
           "new pr partial private");
    EXPECT(omnibox_command_match("hello world") == NULL, "ordinary search is not a command");
    EXPECT(omnibox_command_match("example.com") == NULL, "address is not a command");
    EXPECT(omnibox_command_match("/tmp/hide el") == NULL, "path is not a command");
    EXPECT(omnibox_command_match("@yt hide el") == NULL, "keyword is not a command");
    EXPECT(omnibox_command_match("helloworld") == NULL, "long word is not a command");
    EXPECT(g_strcmp0(omnibox_command_match("sett"), "settings") == 0, "3-letter prefix");
    EXPECT(omnibox_command_match("se") == NULL, "too short to guess");
    EXPECT(g_strcmp0(omnibox_command_match("summarize page"), "summarize-page") == 0,
           "summarize page command");
    EXPECT(g_strcmp0(omnibox_command_match("ask about this page"), "ask-about-page") == 0,
           "ask about page command");
    EXPECT(g_strcmp0(omnibox_command_match("draft page"), "draft-from-page") == 0,
           "draft page command");

    GPtrArray *suggest = omnibox_command_suggest("priv tab", 4);
    gboolean found = FALSE;
    for (guint i = 0; i < suggest->len; i++) {
        if (strcmp(g_ptr_array_index(suggest, i), "new-private-tab") == 0) found = TRUE;
    }
    EXPECT(found, "completion offers private tab");
    g_ptr_array_unref(suggest);
    suggest = omnibox_command_suggest("example.com", 4);
    EXPECT(suggest->len == 0, "completion offers nothing for an address");
    g_ptr_array_unref(suggest);
}

int main(void) {
    test_keywords();
    test_email_typo();
    test_clean_link();
    test_idn();
    test_fuzzy();
    test_commands();
    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("omnibox: all passed\n");
    return 0;
}
