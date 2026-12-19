#include "titles.h"

#include <stdio.h>
#include <string.h>

static int failures = 0;
#define EXPECT(cond, what)                                                       \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FAIL %s (line %d)\n", what, __LINE__);              \
            failures++;                                                          \
        }                                                                        \
    } while (0)

static void expect_eq(const char *got, const char *want, const char *what) {
    if (g_strcmp0(got, want) != 0) {
        fprintf(stderr, "FAIL %s: got \"%s\", want \"%s\" (line %d)\n", what,
                got ? got : "(null)", want ? want : "(null)", __LINE__);
        failures++;
    }
}

int main(void) {
    char *s;

    // Whitespace is normalised, not destroyed, and NULL is safe.
    s = titles_trim("  Hello\n\tworld   again  ");
    expect_eq(s, "Hello world again", "trim collapses whitespace");
    g_free(s);
    s = titles_trim("   \n\t ");
    expect_eq(s, "", "trim all whitespace");
    g_free(s);
    s = titles_trim(NULL);
    expect_eq(s, "", "trim NULL");
    g_free(s);

    // Leading unread counters and bullets are removed.
    s = titles_strip_noise("(3) Inbox - Gmail");
    expect_eq(s, "Inbox", "unread counter and Gmail suffix");
    g_free(s);
    s = titles_strip_noise("\xe2\x97\x8f (12) News | GitHub");
    expect_eq(s, "News", "bullet and bracket counter and GitHub suffix");
    g_free(s);
    s = titles_strip_noise("[4,2] Items");
    expect_eq(s, "Items", "bracket counter removed");
    g_free(s);

    // Known site suffixes after common separators go; unknown ones stay.
    s = titles_strip_noise("How to bake bread - YouTube");
    expect_eq(s, "How to bake bread", "YouTube suffix");
    g_free(s);
    s = titles_strip_noise("Pull Request #12 | GitHub");
    expect_eq(s, "Pull Request #12", "GitHub suffix");
    g_free(s);
    s = titles_strip_noise("Some page \xe2\x80\x94 Wikipedia");
    expect_eq(s, "Some page", "em dash Wikipedia suffix");
    g_free(s);
    s = titles_strip_noise("My blog - Some Unknown Place");
    expect_eq(s, "My blog - Some Unknown Place", "unknown suffix kept");
    g_free(s);
    s = titles_strip_noise("Just a title");
    expect_eq(s, "Just a title", "plain title unchanged");
    g_free(s);

    // UTF-8 is preserved byte for byte; invalid input becomes valid UTF-8.
    s = titles_tidy("  Gr\xc3\xbc\xc3\x9f\xc3\x9f\xc3\xa9 aus M\xc3\xbcnchen - YouTube  ");
    expect_eq(s, "Gr\xc3\xbc\xc3\x9f\xc3\x9f\xc3\xa9 aus M\xc3\xbcnchen", "umlauts kept");
    g_free(s);
    s = titles_tidy("Caf\xc3\xa9 \xe2\x98\x95 - YouTube");
    expect_eq(s, "Caf\xc3\xa9 \xe2\x98\x95", "emoji kept");
    g_free(s);
    s = titles_tidy("Bad \xff\xfe bytes - YouTube");
    EXPECT(g_utf8_validate(s, -1, NULL), "invalid input yields valid UTF-8");
    g_free(s);

    // Length limit counts characters, cuts at a word boundary and adds an ellipsis.
    s = titles_limit("one two three four five", 12);
    expect_eq(s, "one two\xe2\x80\xa6", "limit word boundary");
    g_free(s);
    s = titles_limit("short", 12);
    expect_eq(s, "short", "limit leaves short title");
    g_free(s);
    s = titles_limit("gr\xc3\xbcne gr\xc3\xbcne gr\xc3\xbcne gr\xc3\xbcne", 12);
    EXPECT(g_utf8_validate(s, -1, NULL), "limit utf8 safe");
    EXPECT(strstr(s, "\xe2\x80\xa6") != NULL, "limit adds ellipsis");
    g_free(s);
    s = titles_limit("abcdef", 1);
    expect_eq(s, "\xe2\x80\xa6", "limit one char");
    g_free(s);
    s = titles_limit(NULL, 10);
    expect_eq(s, "", "limit NULL");
    g_free(s);

    // The full pass combines everything and caps very long titles.
    s = titles_tidy("  (7) A very long page title that goes on and on and on and should be "
                    "shortened for the tab strip - YouTube  ");
    EXPECT(g_utf8_strlen(s, -1) <= TITLES_DEFAULT_MAX, "tidy respects max length");
    EXPECT(g_str_has_prefix(s, "A very long page title"), "tidy keeps beginning");
    EXPECT(strstr(s, "YouTube") == NULL, "tidy strips YouTube");
    EXPECT(strstr(s, "\xe2\x80\xa6") != NULL, "tidy ellipsizes long title");
    g_free(s);
    s = titles_tidy(NULL);
    expect_eq(s, "", "tidy NULL");
    g_free(s);

    // Mac TidyTitles.plain: only leading counters/bullets go; an all-counter
    // title keeps its text.
    s = titles_plain("(3) Inbox - Example Mail");
    expect_eq(s, "Inbox - Example Mail", "plain strips unread count");
    g_free(s);
    s = titles_plain("[12] \xe2\x80\xa2 Inbox");
    expect_eq(s, "Inbox", "plain strips bracket count and bullet");
    g_free(s);
    s = titles_plain("(99+) Inbox");
    expect_eq(s, "Inbox", "plain strips 99+ count");
    g_free(s);
    s = titles_plain("(Draft) Inbox");
    expect_eq(s, "(Draft) Inbox", "plain keeps worded bracket");
    g_free(s);
    s = titles_plain("(3)");
    expect_eq(s, "(3)", "plain keeps a lone count");
    g_free(s);
    s = titles_plain(NULL);
    expect_eq(s, "", "plain NULL");
    g_free(s);

    // Mac TidyTitles.place: host and path only, for http/https addresses.
    s = titles_place("https://kitchen.example/sourdough?q=secret#step-3");
    expect_eq(s, "kitchen.example/sourdough", "place keeps host and path");
    g_free(s);
    s = titles_place("https://kitchen.example");
    expect_eq(s, "kitchen.example", "place without path");
    g_free(s);
    s = titles_place("file:///Users/someone/Documents/notes.html");
    expect_eq(s, "", "place refuses local files");
    g_free(s);
    s = titles_place(NULL);
    expect_eq(s, "", "place NULL");
    g_free(s);

    // Mac TidyTitles.clean: answer clean-up and the three-quarter rule.
    const char *long_title =
        "How to bake sourdough bread at home: a beginner's guide | The Kitchen Blog";
    s = titles_clean_answer("Short title: \"Sourdough bread guide.\"\nand more", long_title);
    expect_eq(s, "Sourdough bread guide", "clean strips prefix, quotes and stop");
    g_free(s);
    s = titles_clean_answer("  \xe2\x80\x9cInbox\xe2\x80\x9d ", long_title);
    expect_eq(s, "Inbox", "clean trims curly quotes");
    g_free(s);
    s = titles_clean_answer("YouTube", "YouTube");
    expect_eq(s, "", "clean rejects an answer as long as the title");
    g_free(s);
    s = titles_clean_answer("", long_title);
    expect_eq(s, "", "clean empty answer");
    g_free(s);
    s = titles_clean_answer("Twenty-six letters, near", "Twenty-six letters, nearly");
    expect_eq(s, "", "clean rejects over three quarters");
    g_free(s);
    s = titles_clean_answer("Twenty-six", "Twenty-six letters, nearly");
    expect_eq(s, "Twenty-six", "clean keeps a short enough answer");
    g_free(s);
    s = titles_clean_answer("word word word word word word word word word word word word word word",
                            "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"
                            "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx");
    EXPECT(g_str_has_suffix(s, "\xe2\x80\xa6"), "clean long answer gets an ellipsis");
    EXPECT(g_utf8_strlen(s, -1) <= TITLES_LONGEST + 1, "clean long answer respects longest");
    g_free(s);
    s = titles_clean_answer("Sourdough bread guide.", long_title);
    expect_eq(s, "Sourdough bread guide", "clean strips trailing full stop");
    g_free(s);
    s = titles_clean_answer("Sourdough bread guide\xe3\x80\x82", long_title);
    expect_eq(s, "Sourdough bread guide", "clean strips CJK full stop");
    g_free(s);

    // The Mac's thresholds: shortEnough 24, longest 48.
    EXPECT(TITLES_SHORT_ENOUGH == 24, "shortEnough matches the Mac");
    EXPECT(TITLES_LONGEST == 48, "longest matches the Mac");
    s = titles_limit("word word word word word word word word word word word word word word", 48);
    EXPECT(g_utf8_strlen(s, -1) <= 48, "limit 48 matches longest");
    g_free(s);

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("titles: all passed\n");
    return 0;
}
